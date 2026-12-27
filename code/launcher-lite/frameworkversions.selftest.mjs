/**
 * frameworkversions.selftest.mjs - exercises frameworkversions.js under plain node.
 * Run with:  node frameworkversions.selftest.mjs
 *
 * The temp-tree half builds a game folder whose "DLLs" are nothing but a version
 * resource, which is all this module reads, and checks every classification and every
 * sentence. The live half points the same code at the real install and the real cached
 * manifest and prints the verdict it produces, asserting only what cannot go stale:
 * that each version it reports is the one actually in the file it names.
 *
 * The live half deliberately does NOT assert "RED4ext is 1.30.0" even though it is
 * today. Pinning this machine's current state into an assertion makes the selftest fail
 * the moment somebody fixes the thing it is reporting, and a test that fails on a fix
 * is a test people delete.
 */

import { mkdtempSync, mkdirSync, writeFileSync, rmSync, existsSync, readFileSync } from 'node:fs'
import os from 'node:os'
import path from 'node:path'

import { readVersionInfo } from './peversion.js'
import {
  FRAMEWORK_BINARIES,
  readGameVersion,
  requiredFrameworkVersions,
  readInstalledFrameworks,
  frameworkVersionReport,
  describeFrameworkVersions,
  describeGameVersion
} from './frameworkversions.js'

let ran = 0
let failures = 0
let skipped = 0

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

function skip (what, why) {
  skipped++
  console.log(`  SKIP  ${what} - ${why}`)
}

function u16 (text) {
  const b = Buffer.alloc(text.length * 2 + 2)
  b.write(text, 0, 'utf16le')
  return b
}

/** A stand-in binary: just a version resource, which is all peversion.js looks at. */
function fakeBinary ({ fileVersion = null, productVersion = null } = {}) {
  const parts = [u16('VS_VERSION_INFO')]
  if (fileVersion) parts.push(u16('FileVersion'), Buffer.alloc(2), u16(fileVersion))
  if (productVersion) parts.push(u16('ProductVersion'), Buffer.alloc(2), u16(productVersion))
  return Buffer.concat(parts)
}

const trees = []

/**
 * Builds a game tree. `versions` maps a framework id to what its binary should report;
 * omit an id to leave that file off disk entirely.
 */
function gameTree (versions = {}, gameVersion = '2.51') {
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-frameworkversions-'))
  trees.push(root)

  if (gameVersion) {
    mkdirSync(path.join(root, 'bin', 'x64'), { recursive: true })
    writeFileSync(path.join(root, 'bin', 'x64', 'Cyberpunk2077.exe'),
      fakeBinary({ fileVersion: '3.0.5832351', productVersion: gameVersion }))
  }

  for (const entry of FRAMEWORK_BINARIES) {
    if (!(entry.id in versions)) continue
    const full = path.join(root, entry.file)
    mkdirSync(path.dirname(full), { recursive: true })

    // Written into the field the table says is authoritative, plus a DIFFERENT value in
    // the other field - so a module reading the wrong one is caught rather than passing
    // by luck. This is the input_loader trap, reproduced for every entry.
    writeFileSync(full, fakeBinary(
      entry.field === 'fileVersion'
        ? { fileVersion: versions[entry.id], productVersion: '9.9.9-wrong-field' }
        : { productVersion: versions[entry.id], fileVersion: '9.9.9-wrong-field' }
    ))
  }

  return root
}

/** A manifest shaped like the real generated one, carrying only what this module reads. */
function manifest (componentVersions, supportedVersion = '2.51', manifestVersion = '2026.12.26.01') {
  return {
    manifestVersion,
    game: { id: 'cyberpunk2077', supportedVersion, enforce: 'warn' },
    components: Object.entries(componentVersions).map(([id, version]) => ({ id, version }))
  }
}

const PINNED = {
  red4ext: '1.31.0',
  codeware: '1.21.2',
  archive_xl: '1.28.6',
  tweak_xl: '1.12.0',
  input_loader: '0.2.6',
  redscript: '0.5.32'
}

console.log('frameworkversions selftest')

// --------------------------------------------------------------------------
// The table itself, so an edit cannot quietly change which field is read.
equal('five binaries are covered', FRAMEWORK_BINARIES.length, 5)
check('input_loader reads FileVersion, never ProductVersion',
  FRAMEWORK_BINARIES.find((e) => e.id === 'input_loader').field === 'fileVersion')
check('the psiberx plugins read ProductVersion',
  ['codeware', 'archive_xl', 'tweak_xl']
    .every((id) => FRAMEWORK_BINARIES.find((e) => e.id === id).field === 'productVersion'))
check('redscript is NOT in the binary table - scc.exe has no version resource',
  !FRAMEWORK_BINARIES.some((e) => e.id === 'redscript'))

// --------------------------------------------------------------------------
// Reading the requirement.
equal('versions are pulled out of the manifest by component id',
  requiredFrameworkVersions(manifest(PINNED)), PINNED)
equal('a manifest with no components yields nothing',
  requiredFrameworkVersions({ manifestVersion: 'x' }), {})
equal('a null manifest yields nothing', requiredFrameworkVersions(null), {})
equal('a component with no version is skipped',
  requiredFrameworkVersions({ components: [{ id: 'payload' }, { id: 'tweak_xl', version: '1.12.0' }] }),
  { tweak_xl: '1.12.0' })

// --------------------------------------------------------------------------
// The all-clear. This has to stay silent or nothing below it will be read.
{
  const root = gameTree({
    red4ext: '1.31.0',
    codeware: '1.21.2',
    archive_xl: '1.28.6',
    tweak_xl: '1.12.0',
    input_loader: '0.2.6'
  })
  const m = manifest(PINNED)

  const report = frameworkVersionReport(root, m, { redscript: '0.5.32' })
  equal('every framework matches', report.mismatched, [])
  equal('nothing is unknown', report.unknown, [])
  equal('all six are matched', report.matched.length, 6)
  equal('a matching install reports no problems',
    describeFrameworkVersions(root, m, { redscript: '0.5.32' }), [])
  equal('a matching game version reports no problems', describeGameVersion(root, m), [])
  equal('and the game version is read from the exe', readGameVersion(root), '2.51')
}

// --------------------------------------------------------------------------
// The build-stamp case - the one that would have cried wolf on every psiberx plugin.
{
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-frameworkversions-'))
  trees.push(root)
  const full = path.join(root, 'red4ext', 'plugins', 'ArchiveXL', 'ArchiveXL.dll')
  mkdirSync(path.dirname(full), { recursive: true })
  // ProductVersion exactly as the real file carries it, FileVersion with the stamp.
  writeFileSync(full, fakeBinary({ productVersion: '1.28.6', fileVersion: '1.28.6.2612081749' }))

  const report = frameworkVersionReport(root, manifest({ archive_xl: '1.28.6' }))
  equal('a build stamp is not a mismatch', report.mismatched, [])
  equal('it is a match', report.matched.map((e) => e.id), ['archive_xl'])
}

// --------------------------------------------------------------------------
// THE LIVE FINDING, reproduced in a temp tree: RED4ext behind the pin.
{
  const root = gameTree({
    red4ext: '1.30.0',
    codeware: '1.21.2',
    archive_xl: '1.28.6',
    tweak_xl: '1.12.0',
    input_loader: '0.2.6'
  })
  const m = manifest(PINNED)

  const report = frameworkVersionReport(root, m, { redscript: '1.0.0-preview.22' })

  equal('RED4ext and redscript are both flagged',
    report.mismatched.map((e) => e.id).sort(), ['red4ext', 'redscript'])
  equal('and the other four are not', report.matched.length, 4)

  const said = describeFrameworkVersions(root, m, { redscript: '1.0.0-preview.22' })
  equal('two problem lines', said.length, 2)

  const red4ext = said.find((s) => s.startsWith('RED4ext'))
  check('the line names what is installed', red4ext.includes('1.30.0'))
  check('the line names what is needed', red4ext.includes('1.31.0'))
  check('the line names the file it measured', red4ext.includes(path.join('bin', 'x64', 'winmm.dll')))
  check('the line names which field it read', red4ext.includes('FileVersion'))
  check('the line names the manifest that set the requirement', red4ext.includes('2026.12.26.01'))
  check('the line says what to do', red4ext.includes('Install everything'))

  const reds = said.find((s) => s.startsWith('redscript'))
  check('redscript is measured from its log, and says so', reds.includes('its own log'))
  check('and a major-version gap is caught', reds.includes('1.0.0-preview.22') && reds.includes('0.5.32'))
}

// --------------------------------------------------------------------------
// Unknown is its own answer, and must not read as a mismatch.
{
  // A file on disk carrying no version resource at all - our own DLL's situation.
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-frameworkversions-'))
  trees.push(root)
  const full = path.join(root, 'red4ext', 'plugins', 'TweakXL', 'TweakXL.dll')
  mkdirSync(path.dirname(full), { recursive: true })
  writeFileSync(full, Buffer.from('not a PE at all'))

  const m = manifest({ tweak_xl: '1.12.0' })
  const report = frameworkVersionReport(root, m)

  equal('an unreadable version is unknown, not mismatched', report.mismatched, [])
  equal('it lands in unknown', report.unknown.map((e) => e.id), ['tweak_xl'])

  const said = describeFrameworkVersions(root, m)
  equal('one line for the unknowns', said.length, 1)
  check('it does not claim a fault', said[0].includes('not a fault on its own'))
  check('it does say the gap it leaves', said[0].includes('would go unnoticed'))
}
{
  // Several unknowns share ONE line - six "could not read" lines would bury a real one.
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-frameworkversions-'))
  trees.push(root)
  for (const id of ['tweak_xl', 'archive_xl', 'codeware']) {
    const entry = FRAMEWORK_BINARIES.find((e) => e.id === id)
    const full = path.join(root, entry.file)
    mkdirSync(path.dirname(full), { recursive: true })
    writeFileSync(full, Buffer.from('not a PE at all'))
  }
  const said = describeFrameworkVersions(root, manifest(PINNED))
  equal('three unknowns are one line', said.length, 1)
  check('naming all three', ['TweakXL', 'ArchiveXL', 'Codeware'].every((n) => said[0].includes(n)))
}

// --------------------------------------------------------------------------
// Absent files are left to missingPrerequisites - no duplicate line.
{
  const root = gameTree({ red4ext: '1.31.0' }) // the other four simply are not there
  const m = manifest(PINNED)
  const report = frameworkVersionReport(root, m)

  equal('the four missing files are absent, not mismatched', report.mismatched, [])
  equal('they are listed as absent',
    report.absent.map((e) => e.id).sort(), ['archive_xl', 'codeware', 'input_loader', 'tweak_xl'])
  equal('and nothing is said about them here', describeFrameworkVersions(root, m), [])
}

// --------------------------------------------------------------------------
// A framework the manifest does not pin is not this module's business.
{
  const root = gameTree({ red4ext: '1.30.0' })
  const report = frameworkVersionReport(root, manifest({ codeware: '1.21.2' }))
  equal('an unpinned framework is unpinned, not mismatched', report.mismatched, [])
  equal('and is reported as such', report.unpinned.map((e) => e.id), ['red4ext'])
}

// --------------------------------------------------------------------------
// The game version, detection 4.
{
  const root = gameTree({}, '2.51')
  const said = describeGameVersion(root, manifest(PINNED, '2.31'))
  equal('a game newer than the build is one problem line', said.length, 1)
  check('it names the installed version', said[0].includes('2.51'))
  check('it names the supported version', said[0].includes('2.31'))
  check('it explains the silent symptom', said[0].includes('vanilla main menu'))
  check('it names its evidence', said[0].includes('ProductVersion'))
}
{
  // No manifest read yet. gameVersionVerdict passes silently here; the health report
  // must say that no check ran rather than let silence read as approval.
  const root = gameTree({}, '2.51')
  const said = describeGameVersion(root, null)
  equal('an unread manifest is reported, not passed', said.length, 1)
  check('it says the manifest has not been read', said[0].includes('has not been read'))
  check('and still names what is installed', said[0].includes('2.51'))
}
{
  const root = gameTree({}, null) // no exe at all
  const said = describeGameVersion(root, manifest(PINNED, '2.51'))
  equal('an unreadable game version is reported', said.length, 1)
  check('naming the file it could not read', said[0].includes('Cyberpunk2077.exe'))
}
{
  // The loader saw a different version than the exe now reports: patched since.
  const root = gameTree({}, '2.51')
  const said = describeGameVersion(root, manifest(PINNED, '2.51'), '2.31')
  equal('a patch since the last launch is reported', said.length, 1)
  check('naming both versions', said[0].includes('2.51') && said[0].includes('2.31'))
  check('and saying the game was updated', said[0].includes('updated since'))
}
{
  const root = gameTree({}, '2.51')
  equal('a loader that agrees with the exe adds nothing',
    describeGameVersion(root, manifest(PINNED, '2.51'), '2.51'), [])
}

// --------------------------------------------------------------------------
// THE LIVE HALF.
const GAME = 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077'
const CACHE = path.join(os.homedir(), 'AppData', 'Roaming', 'Night City Online', 'manifest-cache.json')

if (!existsSync(GAME)) {
  skip('the live install', 'Cyberpunk 2077 is not installed at the measured path')
} else {
  const live = readInstalledFrameworks(GAME)

  for (const entry of live) {
    if (!entry.present || !entry.file) continue
    // The claim has to be checkable: whatever version the report prints must be the one
    // in the file it names, read from the field it names. Anything else is a report that
    // cites evidence it did not look at.
    const direct = readVersionInfo(path.join(GAME, entry.file))[entry.field]
    equal(`${entry.name}'s reported version is the one in the file it cites`, entry.version, direct)
  }

  console.log(`  live: game ${readGameVersion(GAME) || 'unreadable'}; ` +
    live.map((e) => `${e.name} ${e.present ? (e.version || 'unknown') : 'absent'}`).join(', '))

  if (!existsSync(CACHE)) {
    skip('the live comparison', 'no manifest has been cached on this machine')
  } else {
    let cached = null
    try { cached = JSON.parse(readFileSync(CACHE, 'utf8')) } catch { /* reported below */ }

    if (!cached) {
      skip('the live comparison', 'the cached manifest is unreadable')
    } else {
      const said = describeFrameworkVersions(GAME, cached)
      const gameSaid = describeGameVersion(GAME, cached)

      // Every line must be checkable by the person reading it, which is the only
      // property of the live verdict that cannot go stale.
      for (const line of [...said, ...gameSaid]) {
        // A full stop, possibly inside the closing bracket of the evidence clause.
        check('every live problem line ends in a full stop', /\.\)?\s*$/.test(line))
        check('every live problem line is a sentence, not a code', line.length > 40)
      }

      console.log(`  live verdict against manifest ${cached.manifestVersion}:`)
      for (const line of [...gameSaid, ...said]) console.log(`    - ${line}`)
      if (said.length === 0 && gameSaid.length === 0) console.log('    - nothing to report')
    }
  }
}

for (const root of trees) {
  try { rmSync(root, { recursive: true, force: true }) } catch { /* temp dir */ }
}

console.log(`frameworkversions selftest: ${ran - failures}/${ran} passed` +
            (skipped ? `, ${skipped} skipped` : ''))
process.exit(failures === 0 ? 0 : 1)
