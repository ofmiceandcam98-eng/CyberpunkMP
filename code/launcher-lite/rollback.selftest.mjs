/**
 * rollback.selftest.mjs - exercises rollback.js under plain node, no Electron.
 * Run with:  node rollback.selftest.mjs
 *
 * Every case here builds a real mod folder and a real snapshot root and then LOOKS AT
 * THE FILES, because the bug class this module exists for is an install path that
 * reported success without writing anything. A test that trusted captureSnapshot's
 * return value would be the same mistake one layer up, so the assertions read the disk.
 *
 * The central case is the one the module was written for: wipe the payload directories
 * the way extractPayloadClean does, fail the extract, and get back to a working install
 * without the network.
 */

import {
  mkdtempSync, mkdirSync, writeFileSync, readFileSync, rmSync, existsSync, readdirSync
} from 'node:fs'
import os from 'node:os'
import path from 'node:path'

import {
  PAYLOAD_MEMBERS,
  snapshotRoot,
  captureSnapshot,
  readSnapshotRecord,
  verifySnapshot,
  restoreSnapshot,
  describeRollback,
  snapshotSummary
} from './rollback.js'

let ran = 0
let failures = 0

function check (what, condition) {
  ran++
  if (condition) return
  failures++
  console.error(`  FAIL  ${what}`)
}

function equal (what, actual, expected) {
  const a = JSON.stringify(actual)
  const e = JSON.stringify(expected)
  ran++
  if (a === e) return
  failures++
  console.error(`  FAIL  ${what}\n        expected ${e}\n        actual   ${a}`)
}

const trees = []

function temp (prefix) {
  const root = mkdtempSync(path.join(os.tmpdir(), prefix))
  trees.push(root)
  return root
}

/** A mod folder shaped like a real payload install. */
function modFolder (contents = {}) {
  const root = temp('nco-rollback-mod-')
  const files = {
    'CyberpunkMP.dll': 'the mod itself, v1',
    'assets/redscript/Chat.reds': 'module Chat\n',
    'assets/redscript/World/VehicleSystem.reds': 'module World\n',
    'assets/archive/mod.archive': 'binary-ish',
    'Rpc/server.proto': 'syntax = "proto3";\n',
    // Things a mod folder legitimately holds that the payload does NOT carry. These must
    // not be snapshotted and must survive a restore.
    '.nco-version': 'v0.3.128',
    'logs/launcher-trail.log': 'a runtime log\n',
    ...contents
  }
  for (const [rel, body] of Object.entries(files)) {
    const full = path.join(root, rel.split('/').join(path.sep))
    mkdirSync(path.dirname(full), { recursive: true })
    writeFileSync(full, body, 'utf8')
  }
  return root
}

/** Every file under a folder, as posix relative paths - used to compare before/after. */
function tree (root) {
  const out = []
  const walk = (dir, prefix) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const rel = prefix ? `${prefix}/${entry.name}` : entry.name
      if (entry.isDirectory()) walk(path.join(dir, entry.name), rel)
      else out.push(rel)
    }
  }
  walk(root, '')
  return out.sort()
}

console.log('rollback selftest')

// --------------------------------------------------------------------------
// The payload members, so an edit cannot quietly drop half a restore.
equal('a payload is the DLL, the assets and the Rpc definitions',
  PAYLOAD_MEMBERS, ['CyberpunkMP.dll', 'assets', 'Rpc'])
check('the snapshot root is under the folder it is given',
  snapshotRoot('C:\\users\\x\\AppData\\Roaming\\NCO')
    .startsWith('C:\\users\\x\\AppData\\Roaming\\NCO'))

// --------------------------------------------------------------------------
// Capture, then LOOK at what landed.
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')

  const got = captureSnapshot(mod, root, { version: 'v0.3.128', reason: 'before update' })

  check('the capture reports success', got.ok === true)
  equal('it counted the five payload files', got.count, 5)
  check('it measured some bytes', got.bytes > 0)

  // THE ARTIFACT CHECK. Not the return value - the disk.
  equal('the payload is on disk in the snapshot',
    tree(path.join(root, 'files')),
    ['CyberpunkMP.dll', 'Rpc/server.proto', 'assets/archive/mod.archive',
     'assets/redscript/Chat.reds', 'assets/redscript/World/VehicleSystem.reds'])
  check('and the record is beside it', existsSync(path.join(root, 'snapshot.json')))
  equal('the DLL copied byte for byte',
    readFileSync(path.join(root, 'files', 'CyberpunkMP.dll'), 'utf8'), 'the mod itself, v1')

  const record = readSnapshotRecord(root)
  equal('the record names the version', record.version, 'v0.3.128')
  equal('and why it was taken', record.reason, 'before update')
  equal('and every file with a hash',
    record.files.filter((f) => /^[0-9a-f]{64}$/.test(f.sha256)).length, 5)

  // The runtime files the payload does not own are NOT in the snapshot. Keeping them
  // would make a restore put back a stale .nco-version and lie about what is installed.
  check('.nco-version is not snapshotted',
    !record.files.some((f) => f.path === '.nco-version'))
  check('runtime logs are not snapshotted',
    !record.files.some((f) => f.path.startsWith('logs/')))

  check('and it verifies', verifySnapshot(root).ok === true)
  check('the summary names the version and says it is intact',
    snapshotSummary(root).includes('v0.3.128') && snapshotSummary(root).includes('intact'))
}

// --------------------------------------------------------------------------
// THE CASE THIS EXISTS FOR: the payload directories are wiped, the extract fails.
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')

  captureSnapshot(mod, root, { version: 'v0.3.128' })
  const before = tree(mod)

  // extractPayloadClean, reproduced: wipe every top-level directory the payload owns,
  // then have the extract throw before writing anything.
  for (const member of ['assets', 'Rpc']) {
    rmSync(path.join(mod, member), { recursive: true, force: true })
  }
  writeFileSync(path.join(mod, 'CyberpunkMP.dll'), 'half a download')

  check('the install really is broken now', !existsSync(path.join(mod, 'assets')))

  const put = restoreSnapshot(root, mod)

  check('the restore reports success', put.ok === true)
  equal('it put five files back', put.restored.length, 5)
  equal('and names the version it restored', put.version, 'v0.3.128')

  // THE ARTIFACT CHECK again: is the install actually whole?
  equal('every payload file is back where it belongs', tree(mod), before)
  equal('the DLL is the known-good one, not the half download',
    readFileSync(path.join(mod, 'CyberpunkMP.dll'), 'utf8'), 'the mod itself, v1')
  equal('a nested script came back too',
    readFileSync(path.join(mod, 'assets', 'redscript', 'World', 'VehicleSystem.reds'), 'utf8'),
    'module World\n')
  check('and the runtime files were never touched',
    readFileSync(path.join(mod, 'logs', 'launcher-trail.log'), 'utf8') === 'a runtime log\n')
}

// --------------------------------------------------------------------------
// A restore must not leave a file the snapshot does not carry.
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  captureSnapshot(mod, root, { version: 'v0.3.128' })

  // A newer build shipped an extra script; rolling back must remove it. Two definitions
  // of one class stop the whole mod compiling, so a leftover is not harmless.
  writeFileSync(path.join(mod, 'assets', 'redscript', 'NewInThisBuild.reds'), 'module New\n')

  const put = restoreSnapshot(root, mod)
  check('the restore succeeds', put.ok === true)
  check('and the newer build\'s extra script is gone',
    !existsSync(path.join(mod, 'assets', 'redscript', 'NewInThisBuild.reds')))
}

// --------------------------------------------------------------------------
// The snapshot lives outside the mod folder - the wipe cannot reach it.
{
  const mod = modFolder()
  const data = temp('nco-rollback-data-')
  const root = path.join(data, 'known-good')
  captureSnapshot(mod, root, { version: 'v0.3.128' })

  // The worst realistic case: the whole mod folder is removed.
  rmSync(mod, { recursive: true, force: true })

  check('the snapshot survives the mod folder being deleted', verifySnapshot(root).ok === true)

  const put = restoreSnapshot(root, mod)
  check('and can rebuild the folder from nothing', put.ok === true)
  check('the DLL is back', existsSync(path.join(mod, 'CyberpunkMP.dll')))
  check('and so are the scripts', existsSync(path.join(mod, 'assets', 'redscript', 'Chat.reds')))
}

// --------------------------------------------------------------------------
// A damaged snapshot must REFUSE, not restore something broken over something working.
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  captureSnapshot(mod, root, { version: 'v0.3.128' })

  // A bit rot / partial write in the snapshot itself.
  writeFileSync(path.join(root, 'files', 'CyberpunkMP.dll'), 'corrupted')

  const verdict = verifySnapshot(root)
  check('the damage is detected', verdict.ok === false)
  equal('and the file named', verdict.corrupt, ['CyberpunkMP.dll'])

  const put = restoreSnapshot(root, mod)
  check('the restore refuses', put.ok === false)
  check('saying the snapshot is not intact', put.error.includes('not intact'))
  check('and saying nothing was restored', put.error.includes('nothing was restored'))
  equal('the working install is untouched',
    readFileSync(path.join(mod, 'CyberpunkMP.dll'), 'utf8'), 'the mod itself, v1')

  const said = describeRollback(root, mod)
  equal('the health report says it is damaged', said.length, 1)
  check('naming the count', said[0].includes('1 file(s) changed'))
  check('and the first file', said[0].includes('CyberpunkMP.dll'))
  check('and where that was checked', said[0].includes('snapshot.json'))
}
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  captureSnapshot(mod, root, { version: 'v0.3.128' })

  rmSync(path.join(root, 'files', 'Rpc', 'server.proto'), { force: true })

  const verdict = verifySnapshot(root)
  check('a missing file is detected', verdict.ok === false)
  equal('and named', verdict.missing, ['Rpc/server.proto'])
  check('the restore refuses', restoreSnapshot(root, mod).ok === false)
  check('and the summary says DAMAGED', snapshotSummary(root).includes('DAMAGED'))
}

// --------------------------------------------------------------------------
// Capture replaces, never merges - an orphan from the previous build must not survive.
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  captureSnapshot(mod, root, { version: 'v0.3.127' })

  check('the old build\'s script is in the first snapshot',
    existsSync(path.join(root, 'files', 'assets', 'redscript', 'Chat.reds')))

  // The next build drops Chat.reds and adds something else.
  rmSync(path.join(mod, 'assets', 'redscript', 'Chat.reds'), { force: true })
  writeFileSync(path.join(mod, 'assets', 'redscript', 'Chat2.reds'), 'module Chat2\n')

  const again = captureSnapshot(mod, root, { version: 'v0.3.128' })
  check('the second capture succeeds', again.ok === true)
  check('the dropped script is gone from the snapshot',
    !existsSync(path.join(root, 'files', 'assets', 'redscript', 'Chat.reds')))
  check('and the new one is in it',
    existsSync(path.join(root, 'files', 'assets', 'redscript', 'Chat2.reds')))
  equal('the record names the newer version', readSnapshotRecord(root).version, 'v0.3.128')
  check('and it verifies', verifySnapshot(root).ok === true)
}

// --------------------------------------------------------------------------
// Refusals, each with its own sentence.
{
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  const got = captureSnapshot(path.join('nowhere', 'at', 'all'), root)
  check('snapshotting a folder that is not there fails', got.ok === false)
  check('naming the folder', got.error.includes('nowhere'))
  check('and nothing is written', !existsSync(root))
}
{
  // A mod folder holding none of the payload: an empty install must not be preserved as
  // the thing to fall back to.
  const empty = temp('nco-rollback-mod-')
  writeFileSync(path.join(empty, '.nco-version'), 'v0.3.128')
  const root = path.join(temp('nco-rollback-data-'), 'known-good')

  const got = captureSnapshot(empty, root)
  check('an empty install is refused', got.ok === false)
  check('saying it holds none of the payload', got.error.includes('none of'))
  check('and naming what it looked for', got.error.includes('CyberpunkMP.dll'))
}
{
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  equal('no snapshot reads as no record', readSnapshotRecord(root), null)
  equal('and verifies as not ok', verifySnapshot(root).ok, false)
  equal('with the reason given', verifySnapshot(root).reason, 'no snapshot recorded')
  equal('the summary says none is kept', snapshotSummary(root), 'none kept yet')

  const put = restoreSnapshot(root, temp('nco-rollback-mod-'))
  check('restoring from nothing fails', put.ok === false)
  check('and says so', put.error.includes('no snapshot recorded'))
}
{
  // A record pointing at files that were never written - the "confident pointer at a
  // partial directory" case the capture order exists to prevent.
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  mkdirSync(root, { recursive: true })
  writeFileSync(path.join(root, 'snapshot.json'), JSON.stringify({
    version: 'v0.3.128', takenAt: 'then', members: ['CyberpunkMP.dll'],
    files: [{ path: 'CyberpunkMP.dll', sha256: 'a'.repeat(64), bytes: 10 }]
  }), 'utf8')

  const verdict = verifySnapshot(root)
  check('a record with no files behind it does not verify', verdict.ok === false)
  equal('and the file is reported missing', verdict.missing, ['CyberpunkMP.dll'])
  check('restoring refuses', restoreSnapshot(root, temp('nco-rollback-mod-')).ok === false)
}
{
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  mkdirSync(root, { recursive: true })
  writeFileSync(path.join(root, 'snapshot.json'), 'not json at all', 'utf8')
  equal('an unreadable record is no record', readSnapshotRecord(root), null)
  check('and nothing throws', verifySnapshot(root).ok === false)
}

// --------------------------------------------------------------------------
// The health report's wording.
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')

  const said = describeRollback(root, mod)
  equal('no snapshot yet is one line', said.length, 1)
  check('it explains what the risk is', said[0].includes('clears the payload folders'))
  check('it says one will be kept automatically', said[0].includes('kept automatically'))
  check('it does not read as a fault', !said[0].includes('problem') && !said[0].includes('broken'))
  check('and it says where it looked', said[0].includes('known-good'))
}
{
  const mod = modFolder()
  const root = path.join(temp('nco-rollback-data-'), 'known-good')
  captureSnapshot(mod, root, { version: 'v0.3.127' })

  equal('an intact snapshot of the previous build is reported as nothing at all',
    describeRollback(root, mod, { installedVersion: 'v0.3.128' }), [])
  equal('and so is one of the current build',
    describeRollback(root, mod, { installedVersion: 'v0.3.127' }), [])
}

for (const root of trees) {
  try { rmSync(root, { recursive: true, force: true }) } catch { /* temp dir */ }
}

console.log(`rollback selftest: ${ran - failures}/${ran} passed`)
process.exit(failures === 0 ? 0 : 1)
