/**
 * scriptcompile.js - did the game's scripts compile, and if not, whose fault was it.
 *
 * Pure and Electron-free so scriptcompile.selftest.mjs can aim it at a temp tree.
 *
 * THIS MODULE DOES NOT COMPILE ANYTHING AND MUST NOT. tools\CheckScripts.ps1 is the
 * authority on whether the redscript compiles, and it earned that position the hard way
 * - it knows that scc's exit code is a lie from Start-Process, that a modal
 * "REDscript migration" dialog is indistinguishable from a slow compile except by CPU
 * time, and that accepting that dialog rewrites other mods' installed scripts in place.
 * Reimplementing any of that here would produce a second, worse judge whose verdict
 * could disagree with the gate that actually guards the ship.
 *
 * There is a harder reason the launcher must not run scc itself: on failure scc puts a
 * modal "REDScript compilation has failed" MessageBox on the screen and BLOCKS on it.
 * A health check that can freeze behind a dialog box is not a health check. So:
 *
 *   - For EVIDENCE, read the log the game's own compile already wrote. Free, instant,
 *     and it is a record of the real thing rather than a simulation of it.
 *   - For a VERDICT on repo sources, hand CheckScripts.ps1's own output through
 *     unchanged. The launcher repeats its words; it does not form an opinion.
 *
 * WHAT THE LOG LOOKS LIKE, measured on this machine 2026-12-26:
 *
 *   [INFO - ...] Running REDScript 1.0.0-preview.22
 *   [INFO - ...] Compiling 134 files:
 *   <one path per line>
 *   [ERROR - ...] [DUP_FN_ANN] At ...\Codeware\Scripts\Codeware.Global.reds:43015:13
 *   [INFO - ...] Completed with 498 warnings and 14 errors
 *
 * Three things in that are worth more than they look:
 *
 * 1. "Completed with N warnings and M errors" IS THE VERDICT. Counting [ERROR lines
 *    gets a near-miss (15 against a declared 14 on the run above, because an error can
 *    carry two locations), so the declared count is used and the counted one is only
 *    corroboration.
 *
 * 2. THE FAILING FILE IS OFTEN NOT OURS. Every one of those 14 errors is in Codeware's
 *    own Codeware.Global.reds. "The scripts do not compile" and "the scripts do not
 *    compile and none of the broken ones are ours" are different problems with different
 *    fixes, and a report that cannot tell them apart sends people to read our code over
 *    a framework bug.
 *
 * 3. THE LOG MAY NOT BE THE GAME'S. CheckScripts.ps1 runs the same scc binary, so IT
 *    writes redscript_rCURRENT.log too - from a staging copy under TEMP\check_scc. A
 *    launcher quoting that log as "your game's last compile" would be describing a
 *    developer's inner loop. Detected by name, and said out loud when it happens.
 */

import { existsSync, readFileSync, statSync } from 'node:fs'
import path from 'node:path'

/**
 * CheckScripts.ps1's scratch directory, which is how a tooling run is recognised.
 *
 * COUPLED TO tools\CheckScripts.ps1 BY NAME, deliberately and with its eyes open: that
 * script builds "$env:TEMP\check_scc" and compiles a copy of the sources from inside it.
 * If that name ever changes, the consequence here is that a tooling run stops being
 * recognised as one and gets described as the game's compile - wrong, but wrong in a
 * way that reads as a stale log rather than as a lie. That is the cheapest available
 * coupling; the alternative is parsing the script.
 */
export const TOOLING_SCRATCH = 'check_scc'

/** The redscript log for the most recent run, game's or tooling's. */
export function findRedscriptLog (aGameDir) {
  const current = path.join(aGameDir, 'r6', 'logs', 'redscript_rCURRENT.log')
  return existsSync(current) ? current : null
}

/**
 * Everything the redscript log says about the last compile.
 *
 * `complete` means the compiler reached the end and said so. It is NOT the same as
 * success: the log above is complete AND carries 14 errors. A compile that was killed
 * (CheckScripts does kill scc, on purpose, the moment an error appears) is incomplete
 * and its error list is a prefix rather than the whole story - which the caller has to
 * know before it quotes a count at anybody.
 */
export function parseRedscriptLog (aText) {
  const text = String(aText || '')
  const lines = text.split(/\r?\n/)

  const result = {
    toolVersion: null,
    compilingCount: null,
    compiledPaths: [],
    errors: [],
    declaredErrors: null,
    declaredWarnings: null,
    complete: false,
    ranFromTooling: false
  }

  let inFileList = false

  for (const line of lines) {
    let m

    if ((m = /Running REDScript ([^\s]+)/i.exec(line))) {
      result.toolVersion = m[1]
      continue
    }
    if ((m = /Compiling (\d+) files/i.exec(line))) {
      result.compilingCount = Number(m[1])
      inFileList = true
      continue
    }
    if ((m = /Completed with (\d+) warnings? and (\d+) errors?/i.exec(line))) {
      result.declaredWarnings = Number(m[1])
      result.declaredErrors = Number(m[2])
      result.complete = true
      inFileList = false
      continue
    }
    if ((m = /^\[ERROR[^\]]*\]\s*(?:\[([A-Z_]+)\])?\s*At\s+(.+?):(\d+):(\d+)\s*$/.exec(line))) {
      result.errors.push({
        code: m[1] || null,
        file: m[2],
        line: Number(m[3]),
        column: Number(m[4])
      })
      inFileList = false
      continue
    }
    // A bracketed log line of any other kind ends the file list.
    if (/^\[(INFO|WARN|ERROR|DEBUG)\b/i.test(line)) {
      inFileList = false
      continue
    }
    if (inFileList && line.trim()) {
      result.compiledPaths.push(line.trim())
    }
  }

  result.ranFromTooling =
    result.compiledPaths.some((p) => p.toLowerCase().includes(`\\${TOOLING_SCRATCH}\\`)) ||
    result.errors.some((e) => e.file.toLowerCase().includes(`\\${TOOLING_SCRATCH}\\`))

  return result
}

/**
 * Splits the errors into ours and everybody else's, by the path each one is in.
 *
 * `aModDir` is the installed mod folder, and an error inside it is ours. Everything
 * else - a framework's own Scripts folder, another multiplayer mod's r6\scripts - is
 * somebody else's file failing in a compilation we happen to share. Both stop the game
 * having any scripts at all, so both matter; only one of them is a bug we can fix.
 */
export function attributeErrors (aErrors, aModDir) {
  const ours = []
  const theirs = []

  // A tooling run compiles a COPY of our sources out of TEMP, so ownership there is the
  // scratch directory rather than the mod folder - the files are still ours.
  const mine = aModDir ? path.resolve(aModDir).toLowerCase() : null

  for (const error of aErrors) {
    const where = error.file.toLowerCase()
    const isOurs =
      where.includes(`\\${TOOLING_SCRATCH}\\`) ||
      (mine && where.startsWith(mine))

    ;(isOurs ? ours : theirs).push(error)
  }

  return { ours, theirs }
}

/** The .reds files that failed, named once each, in the order they first appear. */
export function failingFiles (aErrors) {
  const seen = new Set()
  const out = []
  for (const error of aErrors) {
    const name = error.file.split(/[\\/]/).pop()
    if (seen.has(name)) continue
    seen.add(name)
    out.push(name)
  }
  return out
}

/**
 * The problem lines for a failed script compilation, with the evidence behind them.
 *
 * This reports what ALREADY HAPPENED. It never runs a compiler, so it can never hang
 * behind scc's modal dialog, and the worst case is that it describes a run that has
 * since been fixed - which is why the staleness of the log is stated rather than hidden.
 */
export function describeScriptCompile (aGameDir, aModDir = null) {
  const logPath = findRedscriptLog(aGameDir)
  if (!logPath) return []

  let text = ''
  try { text = readFileSync(logPath, 'utf8') } catch { return [] }

  const log = parseRedscriptLog(text)
  const where = path.relative(aGameDir, logPath) || logPath
  const problems = []

  // A tooling run says nothing about the player's game, so say that and stop. Reporting
  // a developer's inner-loop failure as "your install is broken" is a false alarm, and
  // reporting its SUCCESS as the game's is worse - a green light nobody earned.
  if (log.ranFromTooling) {
    if ((log.declaredErrors ?? 0) > 0 || log.errors.length > 0) {
      const names = failingFiles(log.errors)
      problems.push(
        `The most recent script compile on this machine was a tooling run (CheckScripts), not the ` +
        `game's, and it reported ${log.declaredErrors ?? log.errors.length} error(s)` +
        `${names.length ? ` in ${names.slice(0, 4).join(', ')}${names.length > 4 ? ', and more' : ''}` : ''}. ` +
        'That tells you nothing about this install either way - launch the game once and press ' +
        `Verify again to get a real answer. (Read from ${where}, whose file list is a staging copy ` +
        `under ${TOOLING_SCRATCH}.)`
      )
    }
    return problems
  }

  const errorCount = log.declaredErrors ?? (log.errors.length || 0)

  if (errorCount === 0 && log.complete) return []

  if (!log.complete && log.errors.length === 0) {
    // Nothing to report: an incomplete log with no errors is a compile that was still
    // running, or one whose log we caught mid-write. Silence is the honest answer.
    return []
  }

  const { ours, theirs } = attributeErrors(log.errors, aModDir)

  const symptom =
    'One bad .reds aborts the WHOLE compilation, so the game starts with no scripts at all - ' +
    'no MULTIPLAYER entry, no chat, no HUD - which looks exactly like the mod doing nothing.'

  if (ours.length === 0 && theirs.length > 0) {
    // The Codeware.Global.reds case measured here: the compile fails and not one of the
    // failing files is ours. Reinstalling our mod cannot fix this and must not be the
    // advice.
    const names = failingFiles(theirs)
    problems.push(
      `The game's scripts did not compile - ${errorCount} error(s) - and none of the failing files ` +
      `belong to this mod. The errors are in ${names.slice(0, 4).join(', ')}` +
      `${names.length > 4 ? ', and more' : ''}, which ${names.length === 1 ? 'belongs' : 'belong'} to ` +
      'another mod or a framework. ' + symptom + ' ' +
      'Reinstalling this mod will not fix it: use "Install everything" in Settings to put the pinned ' +
      'framework versions back, and remove any other mod that adds scripts. ' +
      `(Read from ${where}${log.toolVersion ? `, written by REDScript ${log.toolVersion}` : ''}` +
      `${log.compilingCount ? `, which was compiling ${log.compilingCount} files` : ''}.)`
    )
  } else if (ours.length > 0) {
    const ourNames = failingFiles(ours)
    const theirNames = failingFiles(theirs)
    problems.push(
      `The game's scripts did not compile - ${errorCount} error(s), ${ours.length} of them in this ` +
      `mod's own files (${ourNames.slice(0, 4).join(', ')}${ourNames.length > 4 ? ', and more' : ''})` +
      `${theirNames.length ? ` and the rest in ${theirNames.slice(0, 3).join(', ')}` : ''}. ` +
      symptom + ' ' +
      'Use Settings > Reinstall mod files; if it persists the build itself is broken and is worth ' +
      `reporting. (Read from ${where}${log.toolVersion ? `, written by REDScript ${log.toolVersion}` : ''}; ` +
      `first error: ${ours[0].code || 'error'} at ${ours[0].file.split(/[\\/]/).pop()}:${ours[0].line}.)`
    )
  } else {
    // A declared error count with no parsed locations - the shape changed, or the log was
    // truncated. Say exactly that rather than inventing a cause.
    problems.push(
      `The game's scripts did not compile - ${errorCount} error(s) reported, but no file could be ` +
      `read out of the log. ` + symptom + ` Open ${where} and read the first [ERROR] line in it.`
    )
  }

  return problems
}

/**
 * How main.js should invoke the authority, and nothing more.
 *
 * Returned rather than executed because this module is pure, and spelled out because
 * the project has lost builds to a relative path resolving to nothing - this session's
 * cwd is the repo's PARENT. Everything here is absolute.
 *
 * -Full is NOT passed: the default already prints the first 30 error lines plus the
 * what/where/fix block, and the full log is thousands of lines that would bury it.
 */
export function checkScriptsInvocation (aRepoDir, { scriptDir = null, timeoutSeconds = null } = {}) {
  const script = path.join(aRepoDir, 'tools', 'CheckScripts.ps1')

  const args = [
    '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
    '-File', script
  ]
  if (scriptDir) args.push('-ScriptDir', scriptDir)
  if (timeoutSeconds) args.push('-TimeoutSeconds', String(timeoutSeconds))

  return { exists: existsSync(script), script, command: 'powershell', args }
}

/**
 * CheckScripts.ps1's verdict, surfaced - not re-derived.
 *
 * The one judgement made here is which of ITS lines is the verdict, and even that is
 * read from its own words rather than from the scc output underneath: CheckScripts
 * prints exactly one line beginning "OK - " or "FAIL" and then its own what/where/fix
 * block. Those lines are passed through as written, because they were written for
 * somebody with none of our context and nothing here can improve on them.
 *
 * THE EXIT CODE IS NOT THE VERDICT ON ITS OWN. CheckScripts exits 2 when it cannot run
 * at all (no scc.exe, no sources) and 1 when the compile failed - a distinction that
 * matters, because the first is not a statement about the scripts. And a zero exit code
 * is not evidence here any more than anywhere else in this project: a run that printed
 * no verdict at all is reported as having produced none, not as having passed.
 */
export function summariseCheckScripts ({ stdout = '', stderr = '', exitCode = null } = {}) {
  const text = `${stdout}\n${stderr}`
  const lines = text.split(/\r?\n/).map((l) => l.replace(/\s+$/, ''))

  const verdictAt = lines.findIndex((l) => /^\s*(OK - |FAIL\b)/.test(l))

  if (verdictAt < 0) {
    return {
      ran: exitCode !== null,
      ok: false,
      verdict: null,
      detail: [],
      problems: [
        'The script compile check produced no verdict' +
        (exitCode === null ? ' and did not run.' : ` (it exited ${exitCode}).`) +
        ' The scripts are NOT known to be broken and NOT known to be fine. Run ' +
        '.\\tools\\CheckScripts.ps1 -Full from the repo and read its output.'
      ]
    }
  }

  const verdict = lines[verdictAt].trim()
  const ok = verdict.startsWith('OK - ')

  // Its indented what/where/fix block, which is the part written for the next reader.
  const detail = []
  for (let i = verdictAt + 1; i < lines.length; i++) {
    if (!/^\s{2,}\S/.test(lines[i])) break
    detail.push(lines[i].trim())
  }

  // Exit 2 is "could not run", which CheckScripts reports with its own message and which
  // must not be dressed up as a compile failure.
  const couldNotRun = exitCode === 2

  return {
    ran: true,
    ok: ok && exitCode === 0,
    verdict,
    detail,
    problems: ok && exitCode === 0
      ? []
      : [
          (couldNotRun ? 'The script compile check could not run: ' : 'The mod\'s scripts do not compile: ') +
          verdict.replace(/^FAIL\s+/, '') +
          (detail.length ? ` - ${detail.join(' ')}` : '')
        ]
  }
}

/**
 * The redscript version, for frameworkversions.js, which cannot read it from a binary.
 *
 * scc.exe carries no version resource at all (measured 2026-12-26), so the log it
 * writes is the only place the installed redscript states its version. Returns null
 * when there is no log - which is the normal state of a game that has not been launched
 * since the scripts were installed, not a fault.
 */
export function readRedscriptVersion (aGameDir) {
  const logPath = findRedscriptLog(aGameDir)
  if (!logPath) return null
  try {
    // The version is on the first line; there is no reason to read thousands more.
    const head = readFileSync(logPath, 'utf8').slice(0, 4096)
    return parseRedscriptLog(head).toolVersion
  } catch { return null }
}

/** When the log was last written, so a caller can say how old its evidence is. */
export function redscriptLogAge (aGameDir) {
  const logPath = findRedscriptLog(aGameDir)
  if (!logPath) return null
  try { return statSync(logPath).mtimeMs } catch { return null }
}
