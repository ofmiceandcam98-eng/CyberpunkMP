/**
 * testbuild.selftest.mjs - the ways off a test build say why they failed, and a leftover
 * game process does not block them.
 * Run with:  node testbuild.selftest.mjs
 *
 * WHY THIS EXISTS. On a test build the launcher refuses Update and Install everything on
 * purpose, so the ways off it are Restore (back to the public release) and Remove mod. On
 * 2026-12-08 the second player could do neither, and two faults in those two paths were
 * found by reading them:
 *
 *   Remove mod kept its own tasklist check when isGameRunning was rewritten. tasklist goes
 *   on listing a crashed game's leftover process, so Remove answered "Close Cyberpunk 2077
 *   first" until a reboot, with the game plainly closed.
 *
 *   Restore never asked whether the game was running, and it caught the download AND the
 *   extract under one comment, "offline or API down". A file that could not be written came
 *   out as "Could not fetch the shipped mod and no local backup exists" - after the release
 *   had been fetched without trouble.
 *
 * This lifts both functions out of main.js as text, the way prereq.selftest.mjs does, and
 * runs them with GitHub, the disk and the process check stood in for.
 *
 * Reaches no network, starts no process, writes no file. Needs nothing from node_modules.
 */

import crypto from 'node:crypto'
import { readFileSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const source = readFileSync(path.join(here, 'main.js'), 'utf8').split('\r\n').join('\n')

let passed = 0
let failed = 0

function check (name, actual, expected) {
  const a = JSON.stringify(actual)
  const e = JSON.stringify(expected)
  if (a === e) {
    passed++
  } else {
    failed++
    console.log(`FAIL: ${name}\n  expected ${e}\n  got      ${a}`)
  }
}

// One top-level function of main.js, as text. They all close with a brace in column 0.
function grab (name) {
  const start = source.search(new RegExp(`^(async )?function ${name} `, 'm'))
  if (start < 0) throw new Error(`main.js has no function ${name} - update this selftest`)
  const end = source.indexOf('\n}\n', start)
  return source.slice(start, end + 2)
}

function lift (names, deps) {
  const body = names.map(grab).join('\n\n')
  // eslint-disable-next-line no-new-func
  return new Function(...Object.keys(deps), `'use strict'\n${body}\nreturn { ${names.join(', ')} }`)(...Object.values(deps))
}

const MOD = 'G:\\Game\\red4ext\\plugins\\zzzCyberpunkMP'
const DLL = path.join(MOD, 'CyberpunkMP.dll')
const BACKUP = path.join(MOD, 'CyberpunkMP.dll.shipped')

const locked = (what) => Object.assign(new Error(`EBUSY: resource busy or locked, ${what}`), { code: 'EBUSY' })
const sha256 = (bytes) => crypto.createHash('sha256').update(bytes).digest('hex')

// ---------------------------------------------------------------------------
// Part 1 - Restore.

// A payload big enough to pass the "is this plausibly the mod" guard (1 MiB).
const PAYLOAD = Buffer.alloc(1024 * 1024 + 16, 7)

function restore ({
  gameRunning = false,
  modDir = MOD,
  github = 'payload',          // 'payload' | 'dll' | 'down' | 'limited' | 'empty' | 'corrupt' | 'tiny'
  extract = null,              // an Error the extract throws, or null
  cleanFailures = [],
  backup = false,
  copy = null,                 // an Error copying the backup throws, or null
  tag = 'v0.3.129-worldstate-test.112'
} = {}) {
  const settings = { testBuildTag: tag }
  const log = []
  const disk = { written: [], extracted: 0, copied: 0, removed: [] }
  const asked = []

  const asset = (name, bytes, digest = `sha256:${sha256(bytes)}`) =>
    ({ name, browser_download_url: `https://github.example/${name}`, digest })

  const axios = {
    get: async (url) => {
      asked.push(url.includes('/releases/latest') ? 'latest' : 'download')

      if (github === 'down') throw Object.assign(new Error('Request failed with status code 503'), { response: { status: 503 } })
      if (github === 'limited') throw Object.assign(new Error('Request failed with status code 403'), { response: { status: 403 } })

      if (url.includes('/releases/latest')) {
        if (github === 'empty') return { data: { assets: [asset('notes.txt', Buffer.from('x'))] } }
        if (github === 'dll') return { data: { assets: [asset('CyberpunkMP.dll', Buffer.from('a dll'))] } }
        if (github === 'corrupt') return { data: { assets: [asset('ModPayload.zip', PAYLOAD, 'sha256:' + '0'.repeat(64))] } }
        if (github === 'tiny') return { data: { assets: [asset('ModPayload.zip', Buffer.from('tiny'))] } }
        return { data: { assets: [asset('ModPayload.zip', PAYLOAD), asset('CyberpunkMP.dll', Buffer.from('a dll'))] } }
      }

      if (github === 'dll') return { data: Buffer.from('a dll') }
      if (github === 'tiny') return { data: Buffer.from('tiny') }
      return { data: PAYLOAD }
    }
  }

  const deps = {
    axios,
    crypto,
    path,
    Buffer,
    GITHUB_REPO: 'owner/repo',
    AdmZip: class { constructor (bytes) { this.bytes = bytes } },
    ManifestKit: {
      extractPayloadClean: () => {
        if (extract) throw extract
        disk.extracted++
        return cleanFailures
      },
      // The real one words GitHub's failures; the wording is manifest.selftest.mjs's business.
      releaseChannelError: (err) => err.response && err.response.status === 403
        ? 'GitHub is limiting requests from this connection'
        : 'GitHub is not answering right now'
    },
    findModDir: () => modDir,
    isGameRunning: async () => gameRunning,
    launcherLog: (line) => log.push(line),
    saveSettings: (patch) => Object.assign(settings, patch),
    existsSync: (file) => file === BACKUP && backup,
    unlinkSync: (file) => disk.removed.push(path.basename(file)),
    writeFileSync: (file) => disk.written.push(path.basename(file)),
    copyFileSync: () => { if (copy) throw copy; disk.copied++ }
  }

  const { restoreShippedMod } = lift(['restoreShippedMod'], deps)
  return { run: restoreShippedMod, settings, log, disk, asked, tag }
}

const stillOnTestBuild = (r) => r.settings.testBuildTag === r.tag
// What the person was told, or nothing - so a wrongly successful result fails a check instead
// of crashing this file.
const said = (result) => String(result.error || '')

{
  const r = restore()
  const result = await r.run()
  check('Restore puts the whole release payload back', [result.ok, result.source, r.disk.extracted], [true, 'latest release payload', 1])
  check('and only then takes the test-build mark off', r.settings.testBuildTag, undefined)
  check('and says so in the log', r.log.includes('restore: public release put back (whole payload)'), true)
}

{
  const r = restore({ github: 'dll' })
  const result = await r.run()
  check('a release with only a DLL restores the DLL', [result.ok, result.source, r.disk.written], [true, 'latest release', ['CyberpunkMP.dll']])
}

{
  const r = restore({ gameRunning: true })
  const result = await r.run()
  check('with the game running Restore refuses before touching anything',
    [result.ok, result.error, r.asked, r.disk.extracted],
    [false, 'Close Cyberpunk 2077 first - the game is holding the mod files open.', [], 0])
  check('and the test-build mark stays', stillOnTestBuild(r), true)
}

{
  // THE BUG: the release downloads fine, and the files cannot be written.
  const r = restore({ extract: locked("unlink 'CyberpunkMP.dll'") })
  const result = await r.run()
  check('a locked file is reported as the files being held, with the system code',
    [result.ok, said(result).includes('could not be put in place (EBUSY)'), said(result).includes('restart the PC')], [false, true, true])
  check('and NOT as a download that failed', /fetch|download|GitHub/i.test(said(result)), false)
  check('the test-build mark stays, because nothing was restored', stillOnTestBuild(r), true)
  check('the backup is not reached for as if the download had failed', r.disk.copied, 0)
  check('and the log carries the real error', r.log.some((line) => line.startsWith('restore: could not write the mod files - EBUSY')), true)
}

{
  const r = restore({ cleanFailures: [{ dir: 'assets', message: 'EPERM: operation not permitted' }] })
  const result = await r.run()
  check('a folder that could not be cleared first is logged by name', [result.ok, r.log[0]],
    [true, 'restore: could not clear assets before extracting - EPERM: operation not permitted'])
}

{
  const r = restore({ github: 'down' })
  const result = await r.run()
  check('GitHub down and no backup: says what stopped the fetch, and that there is no backup',
    [result.ok, result.error], [false, 'Could not fetch the public release (GitHub is not answering right now) and no local backup exists. Try again in a minute. You are still on the test build.'])
  check('and the test-build mark stays', stillOnTestBuild(r), true)
  // "Reinstall mod files" IS Install everything, which refuses on a test build.
  check('and it does not send them to a button that would refuse them', /Reinstall|Install everything/.test(said(result)), false)
}

{
  const r = restore({ github: 'limited' })
  const result = await r.run()
  check('GitHub rate-limiting is named as that', said(result).includes('GitHub is limiting requests from this connection'), true)
}

{
  const r = restore({ github: 'down', backup: true })
  const result = await r.run()
  check('GitHub down with a backup: the backup DLL goes back',
    [result.ok, r.disk.copied, r.disk.removed, r.settings.testBuildTag], [true, 1, ['CyberpunkMP.dll.shipped'], undefined])
}

{
  const r = restore({ github: 'down', backup: true, copy: locked("copyfile 'CyberpunkMP.dll.shipped'") })
  const result = await r.run()
  check('a backup that cannot be copied over a held DLL is reported as the files being held',
    [result.ok, said(result).includes('could not be put in place (EBUSY)'), stillOnTestBuild(r)], [false, true, true])
}

for (const [github, words] of [
  ['corrupt', 'did not match the checksum'],
  ['tiny', 'too small to be the mod'],
  ['empty', 'carries neither ModPayload.zip nor CyberpunkMP.dll']
]) {
  const r = restore({ github })
  const result = await r.run()
  check(`a release that is ${github}: not installed, and the reason is in the message`,
    [result.ok, said(result).includes(words), r.disk.extracted, stillOnTestBuild(r)], [false, true, 0, true])
}

{
  const r = restore({ modDir: null })
  check('no mod folder: says so', await r.run(), { ok: false, error: 'Mod folder not found.' })
}

// ---------------------------------------------------------------------------
// Part 2 - Remove mod asks the one check that can tell a dead process from a live game.

function remover ({ gameRunning = false, confirm = 1 } = {}) {
  const started = []
  const settings = { testBuildTag: 'v0.3.129-worldstate-test.112', installedStamp: 'x', installedVersion: 'y' }
  const removed = []

  const deps = {
    findModDir: () => MOD,
    isGameRunning: async () => gameRunning,
    // Anything started here is the old private check coming back.
    spawn: (command) => { started.push(command); return { stdout: { on: () => {} }, on: () => {} } },
    dialog: { showMessageBox: async () => ({ response: confirm }) },
    mainWindow: null,
    isSafeModDir: () => true,
    rmSync: (dir) => removed.push(dir),
    saveSettings: (patch) => Object.assign(settings, patch)
  }

  const { uninstallMod } = lift(['uninstallMod'], deps)
  return { run: uninstallMod, started, settings, removed }
}

{
  const r = remover({ gameRunning: false, confirm: 0 })
  const result = await r.run()
  check('Remove mod removes the folder and takes the test-build mark with it',
    [result.removed, r.removed, r.settings.testBuildTag, r.settings.installedStamp], [true, [MOD], undefined, null])
  check('and starts no process check of its own - tasklist cannot tell a dead game from a live one', r.started, [])
}

{
  const r = remover({ gameRunning: true })
  let said = null
  try { await r.run() } catch (err) { said = err.message }
  check('with the game really running it refuses', [said, r.removed], ['Close Cyberpunk 2077 first.', []])
}

{
  const r = remover({ confirm: 1 })
  check('Cancel removes nothing and keeps the mark', [(await r.run()).removed, r.removed, r.settings.testBuildTag],
    [false, [], 'v0.3.129-worldstate-test.112'])
}

check('uninstallMod does not name tasklist', /tasklist/.test(grab('uninstallMod').replace(/^\s*\/\/.*$/gm, '')), false)

// ---------------------------------------------------------------------------
// Part 3 - anybody on a test build can go back to the public release.
//
// Restore is in the Dev tab, which is on the page only for somebody the launcher currently
// sees as a dev. With a sign-in that had run out, or a role lookup that failed, Update and
// Install everything refused and there was no way off a test build at all.

function leaver ({ tag = 'v0.3.128-worldstate-test.106', answer = 0, restored = { ok: true, source: 'latest release payload' } } = {}) {
  const asked = []
  const log = []
  let restores = 0

  // isAdmin is deliberately NOT here: a function that asks it throws a ReferenceError.
  const deps = {
    loadSettings: () => ({ testBuildTag: tag }),
    dialog: { showMessageBox: async (_window, options) => { asked.push(options); return { response: answer } } },
    mainWindow: null,
    launcherLog: (line) => log.push(line),
    restoreShippedMod: async () => { restores++; return restored }
  }

  const { leaveTestBuild } = lift(['leaveTestBuild'], deps)
  // A throw - asking for a role that is not in scope here, say - reads as a failed check.
  const run = async () => {
    try { return await leaveTestBuild() } catch (err) { return { ok: false, error: `threw ${err.name}: ${err.message}` } }
  }
  return { run, asked, log, restores: () => restores }
}

{
  const l = leaver()
  const result = await l.run()
  check('on a test build, with no dev role anywhere in sight: yes puts the public release back',
    [result, l.restores()], [{ ok: true, source: 'latest release payload' }, 1])
  // Nothing asked at all must read as failed checks here, not stop the file.
  const question = l.asked[0] || {}
  const detail = String(question.detail || '')
  check('it asked first, with Cancel as the answer a stray Enter gives',
    [l.asked.length, question.buttons, question.defaultId, question.cancelId],
    [1, ['Return to the public release', 'Cancel'], 1, 1])
  check('the question names the build and says what it costs',
    [detail.includes('v0.3.128-worldstate-test.106'), detail.includes('cannot connect to the test server'),
      detail.includes('needs the dev role')], [true, true, true])
  check('and the log says what was done', l.log, ['leaving test build v0.3.128-worldstate-test.106 for the public release'])
}

{
  const l = leaver({ answer: 1 })
  check('Cancel changes nothing', [await l.run(), l.restores()], [{ ok: false, cancelled: true }, 0])
}

{
  const l = leaver({ tag: null })
  const result = await l.run()
  check('not on a test build: nothing is asked and nothing is restored',
    [result.ok, said(result), l.asked.length, l.restores()],
    [false, 'You are not on a test build - the public release is what is installed.', 0, 0])
}

{
  const l = leaver({ restored: { ok: false, error: 'Close Cyberpunk 2077 first - the game is holding the mod files open.' } })
  check("a restore that fails comes back with restore's own reason",
    await l.run(), { ok: false, error: 'Close Cyberpunk 2077 first - the game is holding the mod files open.' })
}

check('leaveTestBuild never asks for the dev role', /isAdmin/.test(grab('leaveTestBuild')), false)
check('the window can reach it', [
  /ipcMain\.handle\('testbuild:leave', \(\) => leaveTestBuild\(\)\)/.test(source),
  /leaveTestBuild: \(\) => ipcRenderer\.invoke\('testbuild:leave'\)/.test(readFileSync(path.join(here, 'preload.mjs'), 'utf8'))
], [true, true])
check('installing a test build still needs the dev role',
  /ipcMain\.handle\('prerelease:install', async \(_event, tag\) => \{\s+if \(!isAdmin\(\)\) return/.test(source), true)

console.log(`${passed} passed, ${failed} failed`)
if (failed) {
  console.log('The rules: a way off a test build refuses while the game is running, says a write failure')
  console.log('as a write failure, and never clears the test-build mark for a restore that did not happen.')
  console.log('Run it from code\\launcher-lite: node testbuild.selftest.mjs')
}
process.exit(failed ? 1 : 0)
