/**
 * rollback.js - a known-good install that survives a failed upgrade.
 *
 * Pure and Electron-free so rollback.selftest.mjs can aim it at a temp tree.
 *
 * WHAT THE LAUNCHER ALREADY HAS, and why none of it is this. Audited 2026-12-26 by
 * reading every path that writes to the mod folder:
 *
 *   Tools > Test builds > Restore (prerelease:restore)
 *       Returns to the public release. It does this by DOWNLOADING the latest release
 *       and re-extracting it, for a documented and correct reason: the DLL and the
 *       scripts declare natives to each other, and the only pair guaranteed to agree is
 *       the latest release's two halves. It is therefore a forward fetch, not a
 *       rollback. It needs the network, and it is gated on the dev role, so a player
 *       has no access to it at all.
 *
 *   CyberpunkMP.dll.shipped
 *       A first-write-wins copy of the DLL, created ONLY by prerelease:install. Its own
 *       comment calls it "possibly stale" and uses it solely as the offline fallback for
 *       Restore. It is one file out of a payload of hundreds, it is never created by the
 *       normal update path, and a DLL restored under newer scripts makes RED4ext refuse
 *       to start the game at all ("invalid native definitions", measured 2026-08-20).
 *
 *   manifestState.state === 'rollback'
 *       Unrelated. That is the signed-manifest replay defence - an OLD manifest being
 *       served onto the channel - and it protects the manifest, not the install.
 *
 * SO THE GAP IS THE ORDINARY UPDATE. applyUpdate calls extractPayloadClean, which wipes
 * every top-level directory the payload owns (assets, Rpc) and then extracts over the
 * top. Between the wipe and a successful extract the install does not exist. If the
 * extract throws, or the audit that follows finds files missing, the recorded recovery
 * is "Settings > Remove the mod, then install again" - a fresh download. On a flaky
 * connection, on patch day, or behind a release that has just been pulled, that is a
 * player with no working install and nothing local to go back to.
 *
 * A snapshot fixes that, and it has exactly two requirements that are easy to get wrong:
 *
 *   1. IT MUST LIVE OUTSIDE THE MOD FOLDER. The event it insures against is a wipe of
 *      the payload directories. A snapshot kept inside one of them is destroyed by the
 *      very failure it exists for. The caller passes a root under the launcher's own
 *      userData.
 *
 *   2. IT MUST BE TAKEN FROM AN INSTALL ALREADY PROVEN GOOD. Snapshotting whatever
 *      happens to be on disk preserves a broken install as the thing to fall back to.
 *      captureSnapshot therefore records the version and the hash of every file it
 *      copied, and verifySnapshot re-checks those hashes before restoreSnapshot is
 *      allowed to be offered - so "there is a snapshot" can never be a claim nobody has
 *      checked.
 *
 * FOOTPRINT RULE. Everything this writes is under the single root the caller gives it,
 * and `snapshotRoot` is exported so the uninstall footprint can name one directory and
 * be complete. Nothing here writes anywhere else, ever.
 */

import {
  existsSync, readdirSync, readFileSync, writeFileSync, mkdirSync,
  copyFileSync, statSync, rmSync
} from 'node:fs'
import path from 'node:path'
import crypto from 'node:crypto'

/**
 * What a payload install consists of, as verifyInstall's own required[] list names it.
 * The DLL sits at the zip root; the other two are the directories extractPayloadClean
 * wipes. Together they are what ModPayload.zip carries and what a restore must put back
 * - the DLL alone is the trap documented on prerelease:restore.
 */
export const PAYLOAD_MEMBERS = ['CyberpunkMP.dll', 'assets', 'Rpc']

/** The one directory everything here writes to. Named so the footprint can be complete. */
export function snapshotRoot (aUserDataDir) {
  return path.join(aUserDataDir, 'known-good')
}

function recordPath (aRoot) {
  return path.join(aRoot, 'snapshot.json')
}

function filesRoot (aRoot) {
  return path.join(aRoot, 'files')
}

function sha256 (aFile) {
  return crypto.createHash('sha256').update(readFileSync(aFile)).digest('hex')
}

/** Every file under a payload member, as posix-style paths relative to the mod folder. */
function walkMember (aModDir, aMember) {
  const full = path.join(aModDir, aMember)
  if (!existsSync(full)) return []

  let info
  try { info = statSync(full) } catch { return [] }
  if (info.isFile()) return [aMember]

  const out = []
  const walk = (dir, prefix) => {
    let entries
    try { entries = readdirSync(dir, { withFileTypes: true }) } catch { return }
    for (const entry of entries) {
      const rel = `${prefix}/${entry.name}`
      if (entry.isDirectory()) walk(path.join(dir, entry.name), rel)
      else if (entry.isFile()) out.push(rel)
    }
  }
  walk(full, aMember)
  return out
}

/**
 * Copies the current payload aside as the known-good configuration.
 *
 * REPLACES ANY PREVIOUS SNAPSHOT, which is the opposite of CyberpunkMP.dll.shipped's
 * first-write-wins rule, and deliberately so. That rule is right for ITS job - keeping
 * the release DLL safe across a run of test builds - and wrong for this one: a snapshot
 * kept from months ago is a version whose scripts and DLL no longer match anything, and
 * restoring it would reproduce the "invalid native definitions" failure the Restore
 * comment warns about. The most recent PROVEN-GOOD install is the only useful fallback,
 * so each successful update supersedes the last.
 *
 * Writes the record LAST. A record is the claim that a snapshot exists; writing it
 * before the files means a crash mid-copy leaves a confident pointer at a partial
 * directory, and `verifySnapshot` would then be checking a promise rather than a copy.
 */
export function captureSnapshot (aModDir, aRoot, { version = null, reason = null } = {}) {
  if (!existsSync(aModDir)) {
    return { ok: false, error: `No mod folder at ${aModDir} - nothing to snapshot.` }
  }

  const members = PAYLOAD_MEMBERS.filter((m) => existsSync(path.join(aModDir, m)))
  if (members.length === 0) {
    return { ok: false, error: `The mod folder at ${aModDir} holds none of ${PAYLOAD_MEMBERS.join(', ')} - refusing to snapshot an empty install.` }
  }

  const target = filesRoot(aRoot)

  try {
    // The previous snapshot goes first, not last. Merging a new payload over an old one
    // would keep files the new build no longer ships - the same orphan class that made
    // extractPayloadClean necessary in the first place.
    rmSync(aRoot, { recursive: true, force: true, maxRetries: 3, retryDelay: 120 })
    mkdirSync(target, { recursive: true })
  } catch (err) {
    return { ok: false, error: `Could not prepare ${aRoot} - ${err.code || err.message}.` }
  }

  const files = []
  let bytes = 0

  for (const member of members) {
    for (const rel of walkMember(aModDir, member)) {
      const from = path.join(aModDir, rel.split('/').join(path.sep))
      const to = path.join(target, rel.split('/').join(path.sep))
      try {
        mkdirSync(path.dirname(to), { recursive: true })
        copyFileSync(from, to)
        const size = statSync(to).size
        files.push({ path: rel, sha256: sha256(to), bytes: size })
        bytes += size
      } catch (err) {
        // A snapshot with a hole in it is not a known-good configuration, and offering
        // it as one is worse than having none. Fail the whole capture and say which file.
        try { rmSync(aRoot, { recursive: true, force: true }) } catch { /* best effort */ }
        return { ok: false, error: `Could not copy ${rel} into the snapshot - ${err.code || err.message}. No snapshot was kept.` }
      }
    }
  }

  const record = {
    version: version ? String(version) : null,
    takenAt: new Date().toISOString(),
    reason: reason ? String(reason) : null,
    modDir: aModDir,
    members,
    files
  }

  try {
    writeFileSync(recordPath(aRoot), JSON.stringify(record, null, 2), 'utf8')
  } catch (err) {
    try { rmSync(aRoot, { recursive: true, force: true }) } catch { /* best effort */ }
    return { ok: false, error: `Copied the payload but could not record it - ${err.code || err.message}. No snapshot was kept.` }
  }

  return { ok: true, root: aRoot, count: files.length, bytes, record }
}

/** The snapshot's own record of itself, or null when there is none. */
export function readSnapshotRecord (aRoot) {
  try {
    const record = JSON.parse(readFileSync(recordPath(aRoot), 'utf8'))
    return record && Array.isArray(record.files) ? record : null
  } catch { return null }
}

/**
 * Re-checks every byte the snapshot claims to hold.
 *
 * A ZERO EXIT CODE IS NOT EVIDENCE and neither is a record file. The whole value of a
 * known-good configuration is that it is known, so the check is the hashes and not the
 * presence of a directory. Anything less and "you have a rollback available" is a
 * sentence nobody has verified - which is exactly the class of claim that let an
 * installer record a successful install without writing files.
 */
export function verifySnapshot (aRoot) {
  const record = readSnapshotRecord(aRoot)
  if (!record) return { ok: false, record: null, missing: [], corrupt: [], reason: 'no snapshot recorded' }

  const target = filesRoot(aRoot)
  const missing = []
  const corrupt = []

  for (const file of record.files) {
    const full = path.join(target, file.path.split('/').join(path.sep))
    if (!existsSync(full)) { missing.push(file.path); continue }
    try {
      if (sha256(full) !== file.sha256) corrupt.push(file.path)
    } catch {
      missing.push(file.path)
    }
  }

  return {
    ok: missing.length === 0 && corrupt.length === 0 && record.files.length > 0,
    record,
    missing,
    corrupt,
    reason: record.files.length === 0 ? 'the snapshot records no files' : null
  }
}

/**
 * Puts the known-good payload back.
 *
 * VERIFIES FIRST AND REFUSES A BAD SNAPSHOT. Restoring from a snapshot whose hashes do
 * not match would replace a broken install with a differently broken one and report
 * success - and the install it overwrote is gone by then.
 *
 * Clears each payload member before writing, for the same reason extractPayloadClean
 * does: a file the snapshot does not carry must not survive underneath it. Two
 * definitions of one redscript class stop the whole mod compiling.
 */
export function restoreSnapshot (aRoot, aModDir) {
  const verdict = verifySnapshot(aRoot)

  if (!verdict.ok) {
    const why = verdict.reason ||
      [verdict.missing.length ? `${verdict.missing.length} file(s) missing from it` : null,
       verdict.corrupt.length ? `${verdict.corrupt.length} file(s) changed since it was taken` : null]
        .filter(Boolean).join(' and ')
    return { ok: false, error: `The known-good snapshot is not intact (${why}) - nothing was restored.` }
  }

  if (!existsSync(aModDir)) {
    try { mkdirSync(aModDir, { recursive: true }) } catch (err) {
      return { ok: false, error: `Could not create ${aModDir} - ${err.code || err.message}.` }
    }
  }

  for (const member of verdict.record.members) {
    try {
      rmSync(path.join(aModDir, member), { recursive: true, force: true, maxRetries: 3, retryDelay: 120 })
    } catch (err) {
      return { ok: false, error: `Could not clear ${member} before restoring - ${err.code || err.message}. Close the game and try again; nothing was changed.` }
    }
  }

  const restored = []
  const target = filesRoot(aRoot)

  for (const file of verdict.record.files) {
    const from = path.join(target, file.path.split('/').join(path.sep))
    const to = path.join(aModDir, file.path.split('/').join(path.sep))
    try {
      mkdirSync(path.dirname(to), { recursive: true })
      copyFileSync(from, to)
      restored.push(file.path)
    } catch (err) {
      return {
        ok: false,
        error: `Restored ${restored.length} of ${verdict.record.files.length} file(s) and then failed on ${file.path} - ${err.code || err.message}. The install is incomplete; close the game and press Restore again.`,
        restored
      }
    }
  }

  // Look at what was supposed to change, rather than trusting the loop that changed it.
  const unwritten = verdict.record.files.filter(
    (f) => !existsSync(path.join(aModDir, f.path.split('/').join(path.sep))))

  if (unwritten.length > 0) {
    return {
      ok: false,
      error: `The restore reported success but ${unwritten.length} file(s) are not on disk afterwards, starting with ${unwritten[0].path}.`,
      restored
    }
  }

  return { ok: true, restored, version: verdict.record.version, takenAt: verdict.record.takenAt }
}

/**
 * What the health report should say about the ability to go back.
 *
 * Not every line here is a fault. "There is no snapshot yet" on a fresh install is
 * simply true and worth knowing before an update rather than after one, so it is
 * reported as a state and worded as one - a launcher that calls every absence a problem
 * teaches people to ignore its problems.
 */
export function describeRollback (aRoot, aModDir, { installedVersion = null } = {}) {
  const verdict = verifySnapshot(aRoot)
  const lines = []

  if (!verdict.record) {
    lines.push(
      'There is no known-good copy of the mod to fall back on. An update clears the ' +
      'payload folders before extracting the new one, so if that extract fails the only ' +
      'recovery is a fresh download. One is kept automatically after the next successful ' +
      `update. (Nothing recorded at ${aRoot}.)`
    )
    return lines
  }

  if (!verdict.ok) {
    const why = [
      verdict.missing.length ? `${verdict.missing.length} file(s) missing (first: ${verdict.missing[0]})` : null,
      verdict.corrupt.length ? `${verdict.corrupt.length} file(s) changed since it was taken (first: ${verdict.corrupt[0]})` : null,
      verdict.reason
    ].filter(Boolean).join('; ')

    lines.push(
      `The known-good copy of the mod is damaged and cannot be restored from: ${why}. ` +
      'It will be replaced after the next successful update; until then there is nothing to ' +
      `fall back on. (Checked every file recorded in ${path.join(aRoot, 'snapshot.json')}.)`
    )
    return lines
  }

  // INTACT IS SILENCE, whichever version it holds.
  //
  // A snapshot of an OLDER build than the one installed is not a discrepancy to report -
  // it is the previous good build, which is the entire point of keeping one. A snapshot
  // of the CURRENT version is equally fine; it just means nothing has been updated since
  // it was taken. `installedVersion` is accepted so a caller can log which pair it has
  // without this function having to guess, and is deliberately not a reason to speak.
  return lines
}

/** A one-line description of the snapshot for the diagnostics panel. Never a problem. */
export function snapshotSummary (aRoot) {
  const verdict = verifySnapshot(aRoot)
  if (!verdict.record) return 'none kept yet'

  const bytes = verdict.record.files.reduce((sum, f) => sum + (f.bytes || 0), 0)
  const mb = (bytes / (1024 * 1024)).toFixed(1)

  return `${verdict.record.version || 'an unrecorded version'}, ` +
    `${verdict.record.files.length} file(s), ${mb} MB, taken ${verdict.record.takenAt}` +
    (verdict.ok ? ' - intact' : ` - DAMAGED (${verdict.missing.length} missing, ${verdict.corrupt.length} changed)`)
}
