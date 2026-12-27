/**
 * scriptcompile.selftest.mjs - exercises scriptcompile.js under plain node, no Electron.
 * Run with:  node scriptcompile.selftest.mjs
 *
 * NOTHING HERE RUNS scc. That is the point of the module and it is the point of the
 * test: scc pops a modal dialog on failure and blocks on it, so a selftest that invoked
 * it would hang a build machine behind a window nobody is there to close. The fixtures
 * are logs scc already wrote.
 *
 * The CheckScripts half feeds this module that script's REAL output - both verdicts,
 * copied from tools\CheckScripts.ps1's own Write-Host lines - and checks that the
 * launcher repeats them rather than forming its own opinion.
 */

import { mkdtempSync, mkdirSync, writeFileSync, rmSync, existsSync, readFileSync } from 'node:fs'
import os from 'node:os'
import path from 'node:path'

import {
  TOOLING_SCRATCH,
  findRedscriptLog,
  parseRedscriptLog,
  attributeErrors,
  failingFiles,
  describeScriptCompile,
  checkScriptsInvocation,
  summariseCheckScripts,
  readRedscriptVersion
} from './scriptcompile.js'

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

const GAME_ROOT = 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077'

// A clean game compile, shaped exactly like the real one.
const CLEAN_LOG = `[INFO - 2026-12-27T00:07:17Z] Running REDScript 1.0.0-preview.22
[INFO - 2026-12-27T00:07:17Z] The final.redscripts file is not ours, copying it to '${GAME_ROOT}\\r6\\cache\\final.redscripts.bk'
[INFO - 2026-12-27T00:07:17Z] Compiling 134 files:
r6\\scripts\\Open77\\Open77Dash.reds
red4ext\\plugins\\zzzCyberpunkMP\\assets\\redscript\\Chat.reds
red4ext\\plugins\\Codeware\\Scripts\\Codeware.Global.reds
[INFO - 2026-12-27T00:07:40Z] Completed with 498 warnings and 0 errors
`

// THE MEASURED FAILURE: 14 errors, every one of them in Codeware's own script.
const THEIRS_LOG = `[INFO - 2026-12-27T03:13:50Z] Running REDScript 1.0.0-preview.22
[INFO - 2026-12-27T03:13:50Z] Compiling 134 files:
r6\\scripts\\Open77\\Open77Dash.reds
red4ext\\plugins\\Codeware\\Scripts\\Codeware.Global.reds
[ERROR - 2026-12-27T03:13:51Z] [DUP_FN_ANN] At ${GAME_ROOT}\\red4ext\\plugins\\Codeware\\Scripts\\Codeware.Global.reds:43015:13
[ERROR - 2026-12-27T03:13:51Z] [DUP_FN_ANN] At ${GAME_ROOT}\\red4ext\\plugins\\Codeware\\Scripts\\Codeware.Global.reds:43019:13
[INFO - 2026-12-27T03:13:51Z] Completed with 498 warnings and 14 errors
`

// A tooling run: the file list is a staging copy under TEMP.
const TOOLING_LOG = `[INFO - 2026-12-27T03:09:48Z] Running REDScript 1.0.0-preview.22
[INFO - 2026-12-27T03:09:48Z] Compiling 134 files:
C:\\Users\\Cam\\AppData\\Local\\Temp\\${TOOLING_SCRATCH}\\redscript\\Ink\\MultiplayerGameController.reds
C:\\Users\\Cam\\AppData\\Local\\Temp\\${TOOLING_SCRATCH}\\redscript\\Chat.reds
[ERROR - 2026-12-27T03:09:48Z] [SYNTAX_ERR] At C:\\Users\\Cam\\AppData\\Local\\Temp\\${TOOLING_SCRATCH}\\redscript\\Ink\\MultiplayerGameController.reds:616:13
[INFO - 2026-12-27T03:09:48Z] Completed with 498 warnings and 121 errors
`

const trees = []

function gameTree (log = null) {
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-scriptcompile-'))
  trees.push(root)
  if (log !== null) {
    mkdirSync(path.join(root, 'r6', 'logs'), { recursive: true })
    writeFileSync(path.join(root, 'r6', 'logs', 'redscript_rCURRENT.log'), log, 'utf8')
  }
  return root
}

console.log('scriptcompile selftest')

// --------------------------------------------------------------------------
// Parsing.
{
  const log = parseRedscriptLog(CLEAN_LOG)
  equal('the REDScript version is read', log.toolVersion, '1.0.0-preview.22')
  equal('the file count is read', log.compilingCount, 134)
  equal('the declared error count is read', log.declaredErrors, 0)
  equal('the declared warning count is read', log.declaredWarnings, 498)
  check('the compile is complete', log.complete === true)
  equal('the file list is captured', log.compiledPaths.length, 3)
  check('and the "not ours" INFO line is not mistaken for a file',
    !log.compiledPaths.some((p) => p.includes('final.redscripts.bk')))
  check('a clean run is not a tooling run', log.ranFromTooling === false)
}
{
  const log = parseRedscriptLog(THEIRS_LOG)
  equal('the declared error count beats the counted one', log.declaredErrors, 14)
  equal('and the locations actually present are parsed', log.errors.length, 2)
  equal('with their code', log.errors[0].code, 'DUP_FN_ANN')
  equal('their file', log.errors[0].file.split('\\').pop(), 'Codeware.Global.reds')
  equal('their line', log.errors[0].line, 43015)
  equal('and their column', log.errors[0].column, 13)
  check('it still counts as complete - complete is not the same as passing',
    log.complete === true)
}
{
  const log = parseRedscriptLog(TOOLING_LOG)
  check('a staging path marks the run as tooling', log.ranFromTooling === true)
  equal('and its error code is read', log.errors[0].code, 'SYNTAX_ERR')
}
{
  // A compile that was killed: file list, no "Completed with" line. CheckScripts does
  // this on purpose, so it is a shape that really occurs.
  const log = parseRedscriptLog(CLEAN_LOG.replace(/\[INFO[^\n]*Completed with[^\n]*\n/, ''))
  check('a killed compile is not complete', log.complete === false)
  equal('and declares no counts', log.declaredErrors, null)
}
{
  equal('empty text parses to nothing', parseRedscriptLog('').toolVersion, null)
  equal('null text does not throw', parseRedscriptLog(null).errors, [])
}

// --------------------------------------------------------------------------
// Attribution - whose file failed.
{
  const modDir = `${GAME_ROOT}\\red4ext\\plugins\\zzzCyberpunkMP`
  const errors = [
    { code: 'DUP_FN_ANN', file: `${GAME_ROOT}\\red4ext\\plugins\\Codeware\\Scripts\\Codeware.Global.reds`, line: 1, column: 1 },
    { code: 'UNRESOLVED_REF', file: `${modDir}\\assets\\redscript\\Chat.reds`, line: 2, column: 1 },
    { code: 'SYNTAX_ERR', file: `${GAME_ROOT}\\r6\\scripts\\Open77\\Open77Dash.reds`, line: 3, column: 1 }
  ]

  const { ours, theirs } = attributeErrors(errors, modDir)
  equal('our own script is ours', ours.map((e) => e.code), ['UNRESOLVED_REF'])
  equal('a framework script and another mod are theirs',
    theirs.map((e) => e.code), ['DUP_FN_ANN', 'SYNTAX_ERR'])
}
{
  // A tooling run compiles OUR sources out of TEMP; they are still ours.
  const errors = [{ code: 'SYNTAX_ERR', file: `C:\\Temp\\${TOOLING_SCRATCH}\\redscript\\Chat.reds`, line: 1, column: 1 }]
  equal('a staged copy of our sources is still ours',
    attributeErrors(errors, null).ours.length, 1)
}
{
  // With no mod folder known, nothing can be called ours - and nothing is guessed.
  const errors = [{ code: 'X', file: 'C:\\somewhere\\Chat.reds', line: 1, column: 1 }]
  equal('with no mod folder, ownership is not guessed',
    attributeErrors(errors, null).ours.length, 0)
}
equal('failing files are named once each, in order',
  failingFiles([
    { file: 'a\\One.reds' }, { file: 'b\\Two.reds' }, { file: 'c\\One.reds' }
  ]), ['One.reds', 'Two.reds'])

// --------------------------------------------------------------------------
// The report.
{
  const root = gameTree(CLEAN_LOG)
  equal('a clean compile reports nothing', describeScriptCompile(root), [])
  equal('and its version is readable for the framework check',
    readRedscriptVersion(root), '1.0.0-preview.22')
}
{
  const root = gameTree(null)
  equal('no log at all reports nothing', describeScriptCompile(root), [])
  equal('and no version', readRedscriptVersion(root), null)
  equal('and no log is found', findRedscriptLog(root), null)
}
{
  // THE MEASURED CASE: it failed, and none of it is ours.
  const root = gameTree(THEIRS_LOG)
  const said = describeScriptCompile(root, `${root}\\red4ext\\plugins\\zzzCyberpunkMP`)

  equal('a failure not of our making is one problem line', said.length, 1)
  check('it says none of the failing files are ours',
    said[0].includes('none of the failing files'))
  check('it names the file that failed', said[0].includes('Codeware.Global.reds'))
  check('it quotes the declared error count', said[0].includes('14 error'))
  check('it explains the silent symptom', said[0].includes('no scripts at all'))
  check('it does NOT tell them to reinstall this mod',
    said[0].includes('Reinstalling this mod will not fix it'))
  check('it names the log it read', said[0].includes('redscript_rCURRENT.log'))
  check('and the compiler that wrote it', said[0].includes('1.0.0-preview.22'))
}
{
  // Our own file failing: different advice.
  const root = gameTree(THEIRS_LOG.replace(
    `${GAME_ROOT}\\red4ext\\plugins\\Codeware\\Scripts\\Codeware.Global.reds:43015:13`,
    `${GAME_ROOT}\\red4ext\\plugins\\zzzCyberpunkMP\\assets\\redscript\\Chat.reds:12:5`))

  const said = describeScriptCompile(root, `${GAME_ROOT}\\red4ext\\plugins\\zzzCyberpunkMP`)
  equal('our own broken script is one problem line', said.length, 1)
  check('it says how many are ours', said[0].includes('1 of them in this'))
  check('it names our file', said[0].includes('Chat.reds'))
  check('it names the first error precisely', said[0].includes('Chat.reds:12'))
  check('it tells them to reinstall mod files', said[0].includes('Reinstall mod files'))
}
{
  // A tooling run must never be reported as the game's state.
  const root = gameTree(TOOLING_LOG)
  const said = describeScriptCompile(root)
  equal('a tooling failure is reported as one', said.length, 1)
  check('it names CheckScripts', said[0].includes('CheckScripts'))
  check('it says it is not the game', said[0].includes("not the\ngame's") || said[0].includes("not the game's"))
  check('it says the result means nothing for this install',
    said[0].includes('tells you nothing about this install'))
  check('it does not claim the install is broken',
    !said[0].includes('did not compile -'))
}
{
  // A tooling run that PASSED must not be reported as the game passing either - it is
  // simply silence, because this module has nothing to say about the game.
  const root = gameTree(TOOLING_LOG.replace('and 121 errors', 'and 0 errors')
    .replace(/\[ERROR[^\n]*\n/, ''))
  equal('a clean tooling run says nothing about the game', describeScriptCompile(root), [])
}
{
  // Errors declared, no locations in the log at all.
  const root = gameTree(`[INFO - x] Running REDScript 1.0.0-preview.22
[INFO - x] Compiling 134 files:
r6\\scripts\\Thing.reds
[INFO - x] Completed with 0 warnings and 7 errors
`)
  const said = describeScriptCompile(root)
  equal('a count with no locations is reported honestly', said.length, 1)
  check('saying no file could be read', said[0].includes('no file could be'))
  check('and pointing at the log', said[0].includes('redscript_rCURRENT.log'))
}
{
  // An incomplete log with no errors: still running, or caught mid-write. Silence.
  const root = gameTree(`[INFO - x] Running REDScript 1.0.0-preview.22
[INFO - x] Compiling 134 files:
r6\\scripts\\Thing.reds
`)
  equal('a compile still in progress is not a problem', describeScriptCompile(root), [])
}

// --------------------------------------------------------------------------
// The invocation handed to main.js.
{
  const repo = 'C:\\Users\\Cam\\CyberpunkMP'
  const inv = checkScriptsInvocation(repo)
  equal('it names the authority', inv.script, path.join(repo, 'tools', 'CheckScripts.ps1'))
  check('the script path is absolute', path.isAbsolute(inv.script))
  check('it runs non-interactively', inv.args.includes('-NonInteractive'))
  check('with no profile', inv.args.includes('-NoProfile'))
  check('-Full is not passed - it would bury the what/where/fix block',
    !inv.args.includes('-Full'))

  const staged = checkScriptsInvocation(repo, { scriptDir: 'C:\\staged', timeoutSeconds: 900 })
  check('a staged payload can be pointed at', staged.args.includes('C:\\staged'))
  check('and a longer budget passed', staged.args.includes('900'))
}

// --------------------------------------------------------------------------
// Surfacing CheckScripts' verdict - its words, not ours.
{
  // Its real success line.
  const got = summariseCheckScripts({
    stdout: 'OK - redscript compiles (134 files, 61s of a 300s budget)\n',
    exitCode: 0
  })
  check('a pass is a pass', got.ok === true)
  equal('its verdict is kept verbatim', got.verdict,
    'OK - redscript compiles (134 files, 61s of a 300s budget)')
  equal('and nothing is reported as a problem', got.problems, [])
}
{
  // Its real failure block, copied from CheckScripts.ps1.
  const got = summariseCheckScripts({
    stdout: [
      '[ERROR] [UNRESOLVED_REF] At C:\\x\\Chat.reds:12:5',
      'FAIL  redscript does not compile - 3 error line(s), listed above',
      '      what   one bad .reds aborts ALL script compilation, so the game starts with NO scripts',
      '      where  the file:line is in each error line above; full log: C:\\Temp\\check_scc\\scc.out',
      '      fix    fix the first error and re-run; the rest are often cascades of it.',
      ''
    ].join('\n'),
    exitCode: 1
  })
  check('a failure is a failure', got.ok === false)
  check('its verdict line is the one surfaced', got.verdict.startsWith('FAIL  redscript does not compile'))
  equal('its what/where/fix block is kept', got.detail.length, 3)
  equal('one problem line is produced', got.problems.length, 1)
  check('carrying its own words', got.problems[0].includes('3 error line(s)'))
  check('and its own fix', got.problems[0].includes('fix the first error'))
  check('the scc error line above the verdict is not mistaken for it',
    !got.verdict.includes('UNRESOLVED_REF'))
}
{
  // Exit 2: could not run. NOT a statement about the scripts.
  const got = summariseCheckScripts({
    stdout: 'FAIL  scc did not finish within 300s and was killed\n      what   the scripts are NOT known to be broken\n',
    exitCode: 2
  })
  check('exit 2 is reported as could-not-run', got.problems[0].startsWith('The script compile check could not run'))
  check('and not as a compile failure', !got.problems[0].includes('do not compile'))
}
{
  // A zero exit code with no verdict is NOT a pass. This project has a rule about that.
  const got = summariseCheckScripts({ stdout: '', exitCode: 0 })
  check('a silent zero exit is not a pass', got.ok === false)
  check('it is reported as no verdict', got.problems[0].includes('produced no verdict'))
  check('and says the scripts are not known either way',
    got.problems[0].includes('NOT known to be broken'))
}
{
  const got = summariseCheckScripts({})
  check('never having run is not a pass', got.ok === false)
  check('and is reported as not having run', got.problems[0].includes('did not run'))
}

// --------------------------------------------------------------------------
// THE LIVE HALF - the real log, whatever it currently says.
if (!existsSync(GAME_ROOT)) {
  skip('the live redscript log', 'Cyberpunk 2077 is not installed at the measured path')
} else {
  const found = findRedscriptLog(GAME_ROOT)
  if (!found) {
    skip('the live redscript log', 'no redscript_rCURRENT.log present')
  } else {
    let liveText = ''
    try { liveText = readFileSync(found, 'utf8') } catch { /* reported by the checks below */ }
    const log = parseRedscriptLog(liveText)
    check('the live log yields a REDScript version', Boolean(log.toolVersion))
    check('and a file count', Number.isInteger(log.compilingCount))
    check('every parsed error carries a file and a line',
      log.errors.every((e) => e.file && Number.isInteger(e.line)))

    console.log(`  live: REDScript ${log.toolVersion}, ${log.compilingCount} files, ` +
      `complete=${log.complete}, declared ${log.declaredErrors} error(s) / ${log.declaredWarnings} warning(s), ` +
      `tooling run=${log.ranFromTooling}`)
    if (log.errors.length) {
      console.log(`  live: failing files - ${failingFiles(log.errors).join(', ')}`)
    }
    for (const line of describeScriptCompile(GAME_ROOT,
      path.join(GAME_ROOT, 'red4ext', 'plugins', 'zzzCyberpunkMP'))) {
      console.log(`    - ${line}`)
    }
  }
}

for (const root of trees) {
  try { rmSync(root, { recursive: true, force: true }) } catch { /* temp dir */ }
}

console.log(`scriptcompile selftest: ${ran - failures}/${ran} passed` +
            (skipped ? `, ${skipped} skipped` : ''))
process.exit(failures === 0 ? 0 : 1)
