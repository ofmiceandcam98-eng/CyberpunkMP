/**
 * frameworkversions.js - "the files are all there, but are they the RIGHT ones".
 *
 * Pure and Electron-free so frameworkversions.selftest.mjs can aim it at a temp tree.
 *
 * missingPrerequisites in main.js answers whether each framework EXISTS. That was the
 * whole question while the game sat still. It does not any more: Cyberpunk auto-updates
 * through Steam, psiberx ships a new ArchiveXL within days of each patch, and the
 * install that results is six present files of which some are built for a different
 * game. Every presence check passes. The mod does not load, or loads and crashes, and
 * nothing anywhere says which of the six is the wrong one.
 *
 * Measured on this machine, 2026-12-26, with every file present and every presence
 * check green:
 *
 *   game         2.51          manifest says 2.5      (and the repo source still says 2.31)
 *   RED4ext      1.30.0        manifest says 1.31.0   <- MISMATCH
 *   redscript    1.0.0-pre.22  manifest says 0.5.32   <- MISMATCH, and a major one
 *   ArchiveXL    1.28.6        manifest says 1.28.6
 *   TweakXL      1.12.0        manifest says 1.12.0
 *   Codeware     1.21.2        manifest says 1.21.2
 *   input_loader 0.2.6         manifest says 0.2.6
 *
 * TWO RULES THIS MODULE IS BUILT ON, both learned from the files rather than assumed:
 *
 * 1. NEVER TRUST THE MANIFEST ABOUT WHAT IS INSTALLED. The manifest is the REQUIREMENT.
 *    What is on disk is read from the binary on disk, every time. The two disagreeing
 *    is the entire finding; a check that reads the requirement twice finds nothing.
 *
 * 2. WHICH VERSION FIELD IS AUTHORITATIVE IS PER-FILE AND NOT GUESSABLE. input_loader's
 *    ProductVersion is "2.50" - the GAME version it targets - while its FileVersion is
 *    "0.2.6", its own. Read ProductVersion for that one and the launcher reports Input
 *    Loader 2.50 against a required 0.2.6 and sends people to fix a healthy file. The
 *    psiberx plugins are the other way round: ProductVersion is the clean "1.28.6" and
 *    FileVersion carries a build stamp. So each entry names its own field, with the
 *    measurement that settled it.
 */

import { existsSync } from 'node:fs'
import path from 'node:path'

import { readVersionInfo, versionSatisfies } from './peversion.js'

/**
 * Every framework whose version can be read from a binary, keyed by the manifest
 * component id so the requirement and the measurement can be matched up.
 *
 * `field` is which of the two version strings is the plugin's OWN version, and the
 * comment on each is the value measured on 2026-12-26 - so a future reader can tell at
 * a glance whether the file changed or this table is wrong.
 */
export const FRAMEWORK_BINARIES = [
  {
    id: 'red4ext',
    name: 'RED4ext',
    file: path.join('bin', 'x64', 'winmm.dll'),
    field: 'fileVersion' // 1.30.0 - both fields agree on this one
  },
  {
    id: 'codeware',
    name: 'Codeware',
    file: path.join('red4ext', 'plugins', 'Codeware', 'Codeware.dll'),
    field: 'productVersion' // 1.21.2; FileVersion is 1.21.2.2610282001
  },
  {
    id: 'archive_xl',
    name: 'ArchiveXL',
    file: path.join('red4ext', 'plugins', 'ArchiveXL', 'ArchiveXL.dll'),
    field: 'productVersion' // 1.28.6; FileVersion is 1.28.6.2612081749
  },
  {
    id: 'tweak_xl',
    name: 'TweakXL',
    file: path.join('red4ext', 'plugins', 'TweakXL', 'TweakXL.dll'),
    field: 'productVersion' // 1.12.0; FileVersion is 1.12.0.2612081740
  },
  {
    id: 'input_loader',
    name: 'Input Loader',
    // FileVersion, NOT ProductVersion. ProductVersion here is "2.50", the game build it
    // was made for - reading it would compare the plugin's version against the game's.
    file: path.join('red4ext', 'plugins', 'input_loader', 'input_loader.dll'),
    field: 'fileVersion' // 0.2.6
  }
]

/**
 * redscript is the one framework with NO version in its binary at all.
 *
 * engine\tools\scc.exe carries no version resource (measured 2026-12-26: both fields
 * null, the file perfectly readable). The tool does state its version, but only in the
 * log it writes when it runs - "Running REDSCript 1.0.0-preview.22" - so the caller
 * reads that from scriptcompile.js and passes it in. Hard-coded here as a reminder that
 * its absence from FRAMEWORK_BINARIES is a measured fact and not an oversight.
 */
export const FRAMEWORK_WITHOUT_A_VERSION_RESOURCE = 'redscript'

/** The game's own version, as the exe reports it. Same string RED4ext logs ("2.51"). */
export function readGameVersion (aGameDir) {
  const exe = path.join(aGameDir, 'bin', 'x64', 'Cyberpunk2077.exe')
  if (!existsSync(exe)) return null
  return readVersionInfo(exe).productVersion
}

/**
 * What the manifest REQUIRES, as { id: version }.
 *
 * Only components that declare a version, which in practice is the bundled
 * prerequisites - the payload has no version field and content mods must never be
 * load-bearing, so neither belongs in a version gate.
 */
export function requiredFrameworkVersions (aManifest) {
  const out = {}
  for (const component of aManifest?.components || []) {
    if (component?.id && component?.version) out[component.id] = String(component.version)
  }
  return out
}

/**
 * What is ACTUALLY installed, read from the binaries.
 *
 * `aExtraVersions` carries versions that cannot come from a binary - today just
 * `{ redscript: '1.0.0-preview.22' }` from the redscript log. Absent means unknown, and
 * unknown is reported as unknown.
 */
export function readInstalledFrameworks (aGameDir, aExtraVersions = {}) {
  const found = FRAMEWORK_BINARIES.map((entry) => {
    const full = path.join(aGameDir, entry.file)

    if (!existsSync(full)) {
      return { ...entry, present: false, version: null, source: `${entry.file} (not on disk)` }
    }

    const info = readVersionInfo(full)

    return {
      ...entry,
      present: true,
      version: info[entry.field] || null,
      source: `${entry.file} ${entry.field === 'fileVersion' ? 'FileVersion' : 'ProductVersion'}`
    }
  })

  for (const [id, version] of Object.entries(aExtraVersions)) {
    if (!version) continue
    if (found.some((f) => f.id === id)) continue
    found.push({
      id,
      name: id === 'redscript' ? 'redscript' : id,
      file: null,
      field: null,
      present: true,
      version: String(version),
      source: 'its own log - the binary carries no version resource'
    })
  }

  return found
}

/**
 * Installed against required, sorted into the four answers that need different wording.
 *
 * `unknown` is its own bucket rather than being folded into `mismatched` because the
 * two mean opposite things to whoever reads the report: a mismatch is something to fix,
 * and an unknown is something the launcher could not measure - our own DLL, for
 * instance, carries no version resource at all. Calling the second one a mismatch is how
 * a launcher starts crying wolf.
 */
export function frameworkVersionReport (aGameDir, aManifest, aExtraVersions = {}) {
  const required = requiredFrameworkVersions(aManifest)
  const installed = readInstalledFrameworks(aGameDir, aExtraVersions)

  const report = { matched: [], mismatched: [], unknown: [], absent: [], unpinned: [] }

  for (const entry of installed) {
    const want = required[entry.id] || null

    if (!entry.present) {
      report.absent.push({ ...entry, required: want })
      continue
    }
    if (!want) {
      report.unpinned.push({ ...entry, required: null })
      continue
    }

    const verdict = versionSatisfies(entry.version, want)

    if (verdict === true) report.matched.push({ ...entry, required: want })
    else if (verdict === false) report.mismatched.push({ ...entry, required: want })
    else report.unknown.push({ ...entry, required: want })
  }

  return report
}

/**
 * The problem lines for a framework version mismatch, with the evidence behind each.
 *
 * Finished sentences, because the launcher is the one-click solution and the next
 * person reading this has none of our context. Each line names the file it measured,
 * which field it read, what it found, what was wanted and who said so - so the reader
 * can check the claim without being told to open a log, and so a WRONG claim is
 * falsifiable rather than merely alarming.
 *
 * ABSENT FILES ARE NOT REPORTED HERE. missingPrerequisites already says a framework is
 * missing, in better words, and two lines about one file reads as two problems.
 */
export function describeFrameworkVersions (aGameDir, aManifest, aExtraVersions = {}) {
  const report = frameworkVersionReport(aGameDir, aManifest, aExtraVersions)
  const who = aManifest?.manifestVersion ? `manifest ${aManifest.manifestVersion}` : 'the manifest'
  const problems = []

  for (const entry of report.mismatched) {
    problems.push(
      `${entry.name} is version ${entry.version} but this build needs ${entry.required}. ` +
      `Use "Install everything" in Settings to put the pinned version back. ` +
      `(Read from ${entry.source}; ${who} requires ${entry.required}.)`
    )
  }

  // Unknown gets ONE line for the lot. Six separate "could not read" lines would bury
  // the mismatches above them, and the action is the same for all of them.
  if (report.unknown.length > 0) {
    const names = report.unknown.map((e) => `${e.name} (${e.source})`).join(', ')
    problems.push(
      `Could not read the installed version of: ${names}. That is not a fault on its own - ` +
      'the file may simply carry no version resource - but it does mean a version mismatch ' +
      'there would go unnoticed.'
    )
  }

  return problems
}

/**
 * The problem line for a game the mod was not built against.
 *
 * SEPARATE FROM gameVersionVerdict IN main.js, AND NOT A REPLACEMENT FOR IT. That one
 * is the LAUNCH gate: it decides whether to let somebody press Play, it honours
 * game.enforce, and it treats every uncertainty as "do not block" - correctly, because
 * refusing to start a game over a failed probe is worse than the mismatch. This one is
 * the HEALTH REPORT, which has the opposite duty: Verify exists to say what is wrong,
 * and "your game updated underneath the mod" is the single most likely answer on any
 * day Steam has been near the install. Verify never mentioned it.
 *
 * `aLoaderVersion` is the version RED4ext itself logged seeing. When it disagrees with
 * the exe the loader is the more interesting number - it is what actually ran - and the
 * disagreement is worth a line of its own, because it means the game was patched since
 * the last launch.
 */
export function describeGameVersion (aGameDir, aManifest, aLoaderGameVersion = null) {
  const want = aManifest?.game?.supportedVersion
  const have = readGameVersion(aGameDir)
  const problems = []

  if (have && aLoaderGameVersion && have !== aLoaderGameVersion) {
    problems.push(
      `Cyberpunk 2077 is version ${have} on disk, but the last time it ran RED4ext saw ` +
      `${aLoaderGameVersion} - so the game has been updated since. The mod's scripts are ` +
      'compiled against the game, and a patch can break all of them at once. ' +
      'Press Verify again after the next launch.'
    )
  }

  if (!want) {
    // Worth saying out loud. gameVersionVerdict silently passes in this state, which is
    // right for Play and wrong for a health report: on a machine that has never reached
    // the manifest there is NO game-version check running at all, and a reader is
    // entitled to know that rather than to read silence as approval.
    problems.push(
      'No supported game version could be checked: the manifest has not been read on this ' +
      `machine yet${have ? `, so there is nothing to compare the installed ${have} against` : ''}. ` +
      'Connect once to fetch it.'
    )
    return problems
  }

  if (!have) {
    problems.push(
      `Could not read the installed game version from ${path.join('bin', 'x64', 'Cyberpunk2077.exe')}, ` +
      `so it could not be checked against the required ${want}.`
    )
    return problems
  }

  if (have !== want) {
    problems.push(
      `Cyberpunk 2077 is version ${have}, and this build of the mod is made for ${want}. ` +
      'On patch day every script hook attaches to a class that may have moved, and they all ' +
      'compile as one unit - so the usual symptom is a vanilla main menu with no MULTIPLAYER ' +
      'entry rather than an error. Wait for a build that names your version, or roll the game ' +
      `back in Steam. (Read from Cyberpunk2077.exe ProductVersion; ${aManifest?.manifestVersion ? `manifest ${aManifest.manifestVersion}` : 'the manifest'} ` +
      `declares supportedVersion ${want}.)`
    )
  }

  return problems
}
