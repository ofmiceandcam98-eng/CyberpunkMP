/**
 * red4extlog.selftest.mjs - exercises red4extlog.js under plain node, no Electron.
 * Run with:  node red4extlog.selftest.mjs
 *
 * The primary fixture is the real loader log from this machine on 2026-12-26, copied
 * verbatim - the run where Codeware, input_loader and zzzCyberpunkMP were all on disk,
 * all absent from the log, and the game started with no mod in it. Including the
 * GameNetworkingSockets.dll line matters: it is attempted and never loaded on a HEALTHY
 * install, and it is the reason the "attempted but refused" state is only reported for
 * plugins we need.
 *
 * Temp trees here carry controlled mtimes. The staleness rule compares the log's
 * timestamp against each plugin folder's, so leaving them to whatever the filesystem
 * happens to do would make the result depend on how fast the test ran.
 */

import { mkdtempSync, mkdirSync, writeFileSync, rmSync, utimesSync, existsSync } from 'node:fs'
import os from 'node:os'
import path from 'node:path'

import {
  findLoaderLog,
  parseLoaderLog,
  pluginFoldersOnDisk,
  pluginLoadStatus,
  describePluginLoading,
  corroborateIgnoredPlugins
} from './red4extlog.js'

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

// The real log, as found on disk. Do not tidy it - the formatting IS the fixture.
const REAL_LOG = `[2026-12-26 15:32:28.464] [info    ] [ 41000] [RED4ext] RED4ext (v1.30.0+master.c52c8d8.20261208T143741Z) is initializing...
[2026-12-26 15:32:28.464] [info    ] [ 41000] [RED4ext] Product version: 2.51
[2026-12-26 15:32:28.464] [info    ] [ 41000] [RED4ext] File version: 3.0.88.65183
[2026-12-26 15:32:28.465] [info    ] [ 41000] [RED4ext] Loading game's addresses from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\bin\\x64\\cyberpunk2077_addresses.json'...
[2026-12-26 15:32:30.747] [info    ] [ 41000] [RED4ext] 913949 game addresses loaded
[2026-12-26 15:32:30.784] [info    ] [ 41000] [RED4ext] RED4ext has been successfully initialized
[2026-12-26 15:32:30.883] [info    ] [ 41000] [RED4ext] RED4ext is starting up...
[2026-12-26 15:32:30.883] [info    ] [ 41000] [RED4ext] Loading plugins...
[2026-12-26 15:32:30.886] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\red4ext\\plugins\\ArchiveXL\\ArchiveXL.dll'...
[2026-12-26 15:32:31.624] [info    ] [ 41000] [RED4ext] ArchiveXL (version: 1.28.6, author(s): psiberx) has been loaded
[2026-12-26 15:32:31.624] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\red4ext\\plugins\\Open77\\GameNetworkingSockets.dll'...
[2026-12-26 15:32:31.626] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\red4ext\\plugins\\Open77\\Open77.dll'...
[2026-12-26 15:32:32.221] [info    ] [ 41000] [RED4ext] Open77 (version: 0.0.1, author(s): Open77 contributors) has been loaded
[2026-12-26 15:32:32.221] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\red4ext\\plugins\\TweakXL\\TweakXL.dll'...
[2026-12-26 15:32:32.453] [info    ] [ 41000] [RED4ext] TweakXL (version: 1.12.0, author(s): psiberx) has been loaded
[2026-12-26 15:32:32.453] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\bin\\x64\\Cyberpunk2077.exe'...
[2026-12-26 15:32:32.453] [info    ] [ 41000] [RED4ext] 3 plugin(s) loaded
[2026-12-26 15:32:32.458] [info    ] [ 41000] [RED4ext] RED4ext has been started
[2026-12-26 15:32:43.836] [info    ] [ 41000] [RED4ext] scc invoked successfully, 255 source refs were registered
[2026-12-26 15:32:43.836] [info    ] [ 41000] [RED4ext] Scripts blob path was updated to 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\r6\\cache\\final.redscripts.modded'
`

const trees = []

/**
 * A game tree with a loader log and plugin folders.
 *
 * Every plugin folder is stamped an hour BEFORE the log unless `newer` names it, so the
 * staleness rule has a definite answer instead of a race with the clock.
 */
function gameTree ({ logs = { 'red4ext-2026-12-26-15-32-28.log': REAL_LOG }, plugins = [], newer = [] } = {}) {
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-red4extlog-'))
  trees.push(root)

  const logDir = path.join(root, 'red4ext', 'logs')
  mkdirSync(logDir, { recursive: true })

  const logStamp = new Date('2026-12-26T15:32:28Z')
  const older = new Date('2026-12-26T14:32:28Z')
  const later = new Date('2026-12-26T16:32:28Z')

  for (const [name, text] of Object.entries(logs)) {
    const full = path.join(logDir, name)
    writeFileSync(full, text, 'utf8')
    utimesSync(full, logStamp, logStamp)
  }

  for (const name of plugins) {
    const dir = path.join(root, 'red4ext', 'plugins', name)
    mkdirSync(dir, { recursive: true })
    writeFileSync(path.join(dir, `${name}.dll`), 'not really a dll')
    const when = newer.includes(name) ? later : older
    utimesSync(dir, when, when)
  }

  return root
}

console.log('red4extlog selftest')

// --------------------------------------------------------------------------
// Parsing the real log.
{
  const log = parseLoaderLog(REAL_LOG)

  equal('the loader version is read without its build suffix', log.loaderVersion, '1.30.0')
  equal('the game product version is read', log.gameProductVersion, '2.51')
  equal('the game file version is read', log.gameFileVersion, '3.0.88.65183')
  equal('the declared plugin count is read', log.declaredCount, 3)
  check('scc is recorded as having run', log.sccInvoked === true)

  equal('three plugins are recorded as loaded',
    log.loaded.map((l) => `${l.name} ${l.version}`),
    ['ArchiveXL 1.28.6', 'Open77 0.0.1', 'TweakXL 1.12.0'])
  equal('and the author is kept', log.loaded[0].author, 'psiberx')
  check('the count the loader declared matches what it listed',
    log.declaredCount === log.loaded.length)

  equal('every "Loading plugin from" is captured, including the exe probe',
    log.attempted.map((a) => a.file),
    ['ArchiveXL.dll', 'GameNetworkingSockets.dll', 'Open77.dll', 'TweakXL.dll', 'Cyberpunk2077.exe'])
  equal('the folder is taken from the path',
    log.attempted.map((a) => a.folder),
    ['ArchiveXL', 'Open77', 'Open77', 'TweakXL', 'x64'])

  // The addresses line also says "loaded" and names a path; it must not be mistaken
  // for a plugin.
  check('the addresses line is not read as a plugin',
    !log.attempted.some((a) => a.file.endsWith('.json')) &&
    !log.loaded.some((l) => /address/i.test(l.name)))
}

// --------------------------------------------------------------------------
// Only the loader's own lines count.
{
  const noisy = REAL_LOG +
    "[2026-12-26 15:32:44.000] [info    ] [ 41000] [Open77] FakePlugin (version: 9.9.9, author(s): nobody) has been loaded\n" +
    '[2026-12-26 15:32:44.000] [info    ] [ 41000] [Open77] 99 plugin(s) loaded\n'
  const log = parseLoaderLog(noisy)
  equal('a plugin claiming a load is not believed', log.loaded.length, 3)
  equal('nor is a plugin claiming a count', log.declaredCount, 3)
}
{
  equal('empty text parses to nothing', parseLoaderLog('').loaded, [])
  equal('null text parses to nothing', parseLoaderLog(null).declaredCount, null)
}

// --------------------------------------------------------------------------
// Finding the log, among the plugin logs that share the folder.
{
  const root = gameTree({
    logs: {
      'red4ext-2026-12-26-15-32-28.log': REAL_LOG,
      // The 10MB plugin logs, which must never be picked.
      'open77-2026-12-26-15-32-31.log': 'x'.repeat(5000),
      'open77-crash-probe.log': 'x'.repeat(5000)
    }
  })
  const found = findLoaderLog(root)
  check('the loader log is found', found !== null)
  check('and it is the red4ext- one, not a plugin log',
    path.basename(found).startsWith('red4ext-'))
}
{
  const root = gameTree({ logs: { 'open77-2026-12-26-15-32-31.log': 'x' } })
  equal('with only plugin logs present, there is no loader log', findLoaderLog(root), null)
}
{
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-red4extlog-'))
  trees.push(root)
  equal('no logs folder at all is null, not a throw', findLoaderLog(root), null)
  equal('and the status is empty rather than wrong', pluginLoadStatus(root).logPath, null)
  equal('and nothing is reported', describePluginLoading(root), [])
}

// --------------------------------------------------------------------------
// Plugin folders on disk - a folder with no DLL is inert.
{
  const root = gameTree({ plugins: ['ArchiveXL', 'TweakXL'] })
  mkdirSync(path.join(root, 'red4ext', 'plugins', 'EmptyFolder'), { recursive: true })
  equal('only folders holding a dll count',
    pluginFoldersOnDisk(root).sort(), ['ArchiveXL', 'TweakXL'])
}

// --------------------------------------------------------------------------
// THE REGRESSION: on disk, never attempted - and the ignore list explains it.
{
  const root = gameTree({
    plugins: ['ArchiveXL', 'TweakXL', 'Open77', 'Codeware', 'input_loader', 'zzzCyberpunkMP']
  })

  const status = pluginLoadStatus(root)

  equal('the two that loaded are recorded', status.loaded.sort(), ['ArchiveXL', 'TweakXL'])
  equal('the three that were skipped are named',
    status.neverAttempted.sort(), ['Codeware', 'input_loader', 'zzzCyberpunkMP'])
  equal('nothing was refused', status.refused, [])

  // With the ignore list supplied, this module stays quiet - describeInstallConflicts
  // has already said it, and two lines for one fault splits the fix.
  const ignored = ['zzzCyberpunkMP', 'CyberpunkMP', 'Codeware', 'input_loader']
  equal('an explained skip raises no second problem',
    describePluginLoading(root, ignored), [])

  // But it does corroborate it.
  const proof = corroborateIgnoredPlugins(root, ignored)
  check('the loader corroborates the ignore list', proof !== null)
  check('naming the count it did load', proof.includes('3 plugin(s) loaded'))
  check('naming what did load', proof.includes('ArchiveXL 1.28.6'))
  check('and naming what was never attempted', proof.includes('Codeware'))
}

// --------------------------------------------------------------------------
// The SAME disk state with no ignore list to explain it - now it is a problem.
{
  const root = gameTree({
    plugins: ['ArchiveXL', 'TweakXL', 'Codeware', 'input_loader', 'zzzCyberpunkMP']
  })

  const said = describePluginLoading(root, [])
  equal('an unexplained skip is one problem line', said.length, 1)
  check('it names every skipped plugin',
    ['Codeware', 'input_loader', 'zzzCyberpunkMP'].every((n) => said[0].includes(n)))
  check('it says the ignore list does not explain it',
    said[0].includes('ignore list does not explain'))
  check('it names the log it read', said[0].includes('red4ext-2026-12-26-15-32-28.log'))
  check('it quotes the count as evidence', said[0].includes('3 plugin(s) loaded'))
  check('it says what to check', said[0].includes('anti-virus'))
}

// --------------------------------------------------------------------------
// THE REFUSAL CASE - detection 3's second half, and the one nothing else could see.
{
  // Codeware attempted and never loaded: the DLL declined itself.
  const refusedLog = REAL_LOG.replace(
    "[2026-12-26 15:32:32.221] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\red4ext\\plugins\\TweakXL\\TweakXL.dll'...",
    "[2026-12-26 15:32:32.221] [info    ] [ 41000] [RED4ext] Loading plugin from 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077\\red4ext\\plugins\\Codeware\\Codeware.dll'...")

  const root = gameTree({
    logs: { 'red4ext-2026-12-26-15-32-28.log': refusedLog },
    plugins: ['ArchiveXL', 'Codeware', 'TweakXL']
  })

  const status = pluginLoadStatus(root)
  equal('the refused plugin is identified', status.refused, ['Codeware'])

  const said = describePluginLoading(root, [])
  check('the refusal is reported', said.some((s) => s.includes('did not load')))

  const line = said.find((s) => s.includes('did not load'))
  check('it names the plugin', line.includes('Codeware'))
  check('it names the likely cause', line.includes('different game build'))
  check('it says what to do', line.includes('Install everything'))
  check('it cites the missing "has been loaded" line', line.includes('has been loaded'))
}
{
  // GameNetworkingSockets is attempted and never loaded on a HEALTHY install. It is not
  // ours, so it must not appear anywhere.
  const root = gameTree({ plugins: ['ArchiveXL', 'TweakXL', 'Open77'] })
  const said = describePluginLoading(root, [])
  equal('a healthy install with a rival present says nothing about loading', said, [])
  check('and GameNetworkingSockets is never named',
    !said.some((s) => s.includes('GameNetworkingSockets')))
  equal('nor is the rival counted as refused', pluginLoadStatus(root).refused, [])
}

// --------------------------------------------------------------------------
// STALENESS - the log cannot speak for an install made after it.
{
  const root = gameTree({
    plugins: ['ArchiveXL', 'TweakXL', 'Codeware'],
    newer: ['Codeware'] // installed AFTER the log was written
  })

  const status = pluginLoadStatus(root)
  check('a plugin newer than the log is flagged stale', status.stale === true)
  equal('and named', status.stalePlugins, ['Codeware'])
  equal('it is not reported as skipped', status.neverAttempted, [])
  equal('and no problem is raised about it', describePluginLoading(root, []), [])
}

// --------------------------------------------------------------------------
// Nothing to corroborate.
{
  const root = gameTree({ plugins: ['ArchiveXL', 'TweakXL'] })
  equal('an empty ignore list corroborates nothing',
    corroborateIgnoredPlugins(root, []), null)
  equal('an ignore list naming nothing on disk corroborates nothing',
    corroborateIgnoredPlugins(root, ['SomeOtherMod']), null)
}

// --------------------------------------------------------------------------
// THE LIVE HALF - the actual log in the actual install.
const GAME = 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077'

if (!existsSync(path.join(GAME, 'red4ext', 'logs'))) {
  skip('the live loader log', 'no RED4ext logs on this machine')
} else {
  const found = findLoaderLog(GAME)

  if (!found) {
    skip('the live loader log', 'no red4ext-*.log present')
  } else {
    check('the live log picked is a loader log, not a plugin log',
      /^red4ext-/.test(path.basename(found)))

    const status = pluginLoadStatus(GAME)
    check('the live log parses to a loader version', Boolean(status.log.loaderVersion))
    check('and to a game version', Boolean(status.log.gameProductVersion))
    check('and the declared count matches the plugins it listed',
      status.log.declaredCount === status.log.loaded.length)

    console.log(`  live: ${path.basename(found)} - RED4ext ${status.log.loaderVersion}, ` +
      `game ${status.log.gameProductVersion}, ${status.log.declaredCount} loaded ` +
      `(${status.log.loaded.map((l) => l.name).join(', ')})`)
    console.log(`  live: on disk ${status.onDisk.join(', ')}`)
    console.log(`  live: loaded [${status.loaded.join(', ')}] ` +
      `never attempted [${status.neverAttempted.join(', ')}] ` +
      `refused [${status.refused.join(', ')}] ` +
      `stale [${(status.stalePlugins || []).join(', ')}]`)
  }
}

for (const root of trees) {
  try { rmSync(root, { recursive: true, force: true }) } catch { /* temp dir */ }
}

console.log(`red4extlog selftest: ${ran - failures}/${ran} passed` +
            (skipped ? `, ${skipped} skipped` : ''))
process.exit(failures === 0 ? 0 : 1)
