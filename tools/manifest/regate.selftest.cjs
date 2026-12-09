'use strict'

/*
    regate.selftest.cjs - prove regate.cjs moves the game gate and nothing else, and
    that every way of misusing it is refused.

    regate.cjs replaces the signed manifest every launcher trusts, in place, on the
    public release. A mistake in it reaches every player within ten minutes, so both
    directions are checked: the good path produces exactly the intended change, and the
    bad paths refuse.

    Usage:
        node tools/manifest/regate.selftest.cjs

    Everything happens in a temp directory with a throwaway signing key (keygen is
    pointed at a temp file through NCO_MANIFEST_KEY_FILE). Nothing is ever uploaded: the
    command-line runs use --in, and regate refuses --publish together with --in - which
    is itself one of the checks.
*/

const { spawnSync } = require('node:child_process')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')

const { regate, nextVersion, VALID_ENFORCE, Refusal, NothingToChange } = require('./regate.cjs')

const here = __dirname
const failures = []
let passed = 0

function check (name, ok, detail) {
  if (ok) {
    passed++
    console.log(`PASS  ${name}`)
  } else {
    console.log(`FAIL  ${name}${detail ? ` - ${String(detail).trim().slice(0, 400)}` : ''}`)
    failures.push(name)
  }
}

function run (script, args, env) {
  return spawnSync(process.execPath, [path.join(here, script), ...args], {
    encoding: 'utf8',
    env: { ...process.env, ...(env || {}) }
  })
}

// What a call threw, or null - so a call that wrongly succeeds is a FAIL, not a crash.
function thrown (fn) {
  try { fn(); return null } catch (err) { return err }
}

const sha = (ch) => ch.repeat(64)

// The shape the generator writes, with the fields the launcher's checks read.
function published (overrides) {
  return Object.assign({
    schema: 1,
    manifestVersion: '2026.11.10.01',
    channel: 'production',
    generatedAt: '2026-11-10T00:00:00Z',
    release: 'v0.0.1',
    game: { id: 'cyberpunk2077', supportedVersion: '2.5', enforce: 'warn' },
    protocol: { client: '0x1', server: '0x2' },
    client: { minLauncher: '0.3.97', payload: { archive: { name: 'ModPayload.zip', sha256: sha('a') }, files: [{ path: 'red4ext/plugins/zzzCyberpunkMP/CyberpunkMP.dll', sha256: sha('b') }] } },
    components: [
      { id: 'cyberpunk_multiplayer', class: 'payload', version: 'v0.0.1', required: true, audience: 'all', archive: { sha256: sha('a') } },
      { id: 'red4ext', class: 'bundled', version: '1.0.0', required: true, audience: 'all', archive: { sha256: sha('c') } }
    ],
    loadRules: [],
    compatibility: { entries: [] },
    policy: { unknownMods: 'warn' }
  }, overrides)
}

const text = (doc) => JSON.stringify(doc, null, 2) + '\n'
const block = { id: 'cyberpunk2077', supportedVersion: '2.5', enforce: 'block' }
const TODAY = '2026-12-09'

async function main () {
  // --- the change itself ----------------------------------------------------
  const before = text(published())
  // Caught, so a tool that refuses its own good path is a FAIL with its reason and the
  // rest still runs - not a crash that hides every other result.
  let out = { text: '{}', manifestVersion: '', changes: [{}] }
  const goodPath = thrown(() => { out = regate(before, block, TODAY) })
  check('gate: the published manifest is re-issued', !goodPath, goodPath && `${goodPath.message} (${goodPath.where})`)
  const after = JSON.parse(out.text)
  after.game = after.game || {}

  check('gate: enforce moves to block', after.game.enforce === 'block' && after.game.supportedVersion === '2.5')
  check('gate: version becomes today, serial 01', out.manifestVersion === '2026.12.09.01' && after.manifestVersion === '2026.12.09.01')
  check('gate: generatedAt follows the version\'s day', after.generatedAt === '2026-12-09T00:00:00Z')

  const beforeLines = before.split('\n')
  const afterLines = out.text.split('\n')
  const differing = beforeLines.map((line, i) => (line === afterLines[i] ? null : line.trim().split(':')[0])).filter(Boolean)
  check('gate: exactly three lines of the published text change, in place',
    beforeLines.length === afterLines.length && differing.join() === '"manifestVersion","generatedAt","enforce"', differing.join())
  check('gate: the report names every change',
    out.changes.map((c) => c.field).join() === 'game.enforce,manifestVersion,generatedAt' && out.changes[0].from === 'warn' && out.changes[0].to === 'block')
  check('gate: the result is still in the generator\'s formatting', text(after) === out.text)

  let both = null
  const bothFailed = thrown(() => { both = regate(before, { id: 'cyberpunk2077', supportedVersion: '2.51', enforce: 'warn' }, TODAY) })
  check('gate: a new supported version moves too',
    !!both && JSON.parse(both.text).game.supportedVersion === '2.51' && both.changes.map((c) => c.field).join() === 'game.supportedVersion,manifestVersion,generatedAt',
    bothFailed && bothFailed.message)

  // --- the version never goes backwards -------------------------------------
  check('version: an older published one gives today.01', nextVersion('2026.11.10.07', TODAY).manifestVersion === '2026.12.09.01')
  check('version: a second one the same day takes the next serial', nextVersion('2026.12.09.01', TODAY).manifestVersion === '2026.12.09.02')
  check('version: serial 09 becomes 10, not 010', nextVersion('2026.12.09.09', TODAY).manifestVersion === '2026.12.09.10')
  const ahead = nextVersion('2026.12.20.03', TODAY)
  check('version: a published one dated AFTER today keeps its date (a slow clock cannot publish a downgrade)',
    ahead.manifestVersion === '2026.12.20.04' && ahead.generatedAt === '2026-12-20T00:00:00Z')
  check('version: a published version that is not date.serial is refused', thrown(() => nextVersion('banana', TODAY)) instanceof Refusal)
  check('version: a today that is not a date is refused', thrown(() => nextVersion('2026.11.10.01', '9 December')) instanceof Refusal)

  // --- refusals ---------------------------------------------------------------
  const same = thrown(() => regate(before, { id: 'cyberpunk2077', supportedVersion: '2.5', enforce: 'warn' }, TODAY))
  check('refuses: the gate already published is "nothing to change", not a new version', same instanceof NothingToChange)

  const reformatted = thrown(() => regate(JSON.stringify(published()), block, TODAY))
  check('refuses: a published manifest not in the generator\'s formatting', reformatted instanceof Refusal && /formatting/.test(reformatted.message), reformatted && reformatted.message)
  const crlf = thrown(() => regate(before.replace(/\n/g, '\r\n'), block, TODAY))
  check('refuses: a published manifest with other line endings', crlf instanceof Refusal)
  check('refuses: published bytes that are not JSON', thrown(() => regate('{ nope', block, TODAY)) instanceof Refusal)
  check('refuses: a published manifest with no game section', thrown(() => regate(text(published({ game: undefined })), block, TODAY)) instanceof Refusal)

  const otherGame = thrown(() => regate(before, { id: 'witcher3', supportedVersion: '2.5', enforce: 'block' }, TODAY))
  check('refuses: a source naming a different game', otherGame instanceof Refusal && /game/.test(otherGame.message))
  for (const bad of ['off', 'BLOCK', '', undefined]) {
    check(`refuses: enforce ${JSON.stringify(bad)}`, thrown(() => regate(before, { id: 'cyberpunk2077', supportedVersion: '2.5', enforce: bad }, TODAY)) instanceof Refusal)
  }
  check('refuses: an empty supported version', thrown(() => regate(before, { id: 'cyberpunk2077', supportedVersion: '', enforce: 'block' }, TODAY)) instanceof Refusal)
  check('refuses: a source with no game section', thrown(() => regate(before, undefined, TODAY)) instanceof Refusal)

  const refusal = thrown(() => regate(JSON.stringify(published()), block, TODAY))
  check('refusals say what, where and the fix', !!refusal && !!refusal.message && !!refusal.where && !!refusal.fix)

  // --- the two lists that must agree ------------------------------------------
  const generator = fs.readFileSync(path.join(here, 'generate-manifest.cjs'), 'utf8')
  const generatorList = (/const VALID_ENFORCE = \[([^\]]*)\]/.exec(generator) || [])[1] || ''
  check('enforce values are the generator\'s own list',
    generatorList.replace(/['\s]/g, '') === VALID_ENFORCE.join(','), `generator: ${generatorList} - regate: ${VALID_ENFORCE.join(',')}`)

  // --- what the launcher makes of the result ----------------------------------
  const kit = await import(pathToFileURL(path.join(here, '..', '..', 'code', 'launcher-lite', 'manifest.js')).href)
  check('launcher: the new version compares greater than the published one', kit.compareManifestVersion(out.manifestVersion, '2026.11.10.01') === 1)
  check('launcher: so does a same-day and a clock-behind one',
    kit.compareManifestVersion(nextVersion('2026.12.09.09', TODAY).manifestVersion, '2026.12.09.09') === 1 &&
    kit.compareManifestVersion(ahead.manifestVersion, '2026.12.20.03') === 1)

  // --- the command line, end to end, with a throwaway key ---------------------
  const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'nco-regate-selftest-'))
  try {
    const keyPath = path.join(tmp, 'signing-key')
    const keyEnv = { NCO_MANIFEST_KEY_FILE: keyPath }
    const kg = run('keygen.cjs', [], keyEnv)
    const pubLine = (kg.stdout || '').split(/\r?\n/)[0]
    const pins = path.join(tmp, 'pins.txt')
    fs.writeFileSync(pins, pubLine + '\n')

    const publishedPath = path.join(tmp, 'published', 'server-manifest.json')
    fs.mkdirSync(path.dirname(publishedPath), { recursive: true })
    fs.writeFileSync(publishedPath, before, 'utf8')
    const signedOk = run('sign.cjs', [publishedPath], keyEnv).status === 0

    const source = (game) => {
      const file = path.join(tmp, `source-${game.enforce}-${game.supportedVersion}.json`)
      fs.writeFileSync(file, JSON.stringify({ game }, null, 2))
      return file
    }
    const cli = (extra, env, work) => run('regate.cjs',
      ['--in', publishedPath, '--pins', pins, '--work', path.join(tmp, work || 'work'), '--today', TODAY, ...extra], env || keyEnv)

    const dry = cli(['--source', source(block)])
    const newPath = path.join(tmp, 'work', 'new', 'server-manifest.json')
    check('cli: a dry run builds and signs the new pair', kg.status === 0 && signedOk && dry.status === 0 &&
      fs.existsSync(newPath) && fs.existsSync(newPath + '.sig'), dry.stderr || dry.stdout)
    check('cli: the dry run says it uploaded nothing', /DRY RUN - nothing was uploaded/.test(dry.stdout))
    check('cli: it reports the launcher\'s own verdict both ways', /new after old = valid/.test(dry.stdout) && /old after new = rollback/.test(dry.stdout), dry.stdout)
    check('cli: the new pair verifies against the pin', dry.status === 0 && run('verify.cjs', [newPath, pins]).status === 0)
    check('cli: the new manifest carries the gate from the source file',
      dry.status === 0 && JSON.parse(fs.readFileSync(newPath, 'utf8')).game.enforce === 'block')
    check('cli: the published file is left as it was', fs.readFileSync(publishedPath, 'utf8') === before)

    const noop = cli(['--source', source({ id: 'cyberpunk2077', supportedVersion: '2.5', enforce: 'warn' })], keyEnv, 'work-noop')
    check('cli: the gate already published exits 3 and signs nothing',
      noop.status === 3 && !fs.existsSync(path.join(tmp, 'work-noop', 'new', 'server-manifest.json')), noop.stderr || noop.stdout)

    const withIn = cli(['--source', source(block), '--publish'], keyEnv, 'work-publish')
    check('cli: --publish with --in is refused, so a test run can never upload',
      withIn.status === 1 && /REFUSED/.test(withIn.stderr) && /where:/.test(withIn.stderr) && /fix:/.test(withIn.stderr), withIn.stderr || withIn.stdout)

    // A second key the pin list does not know: the published pair is fine, the new one is not.
    const strangerKey = path.join(tmp, 'stranger-key')
    run('keygen.cjs', [], { NCO_MANIFEST_KEY_FILE: strangerKey })
    const stranger = cli(['--source', source(block)], { NCO_MANIFEST_KEY_FILE: strangerKey }, 'work-stranger')
    check('cli: a signing key the launcher does not pin is refused',
      stranger.status === 1 && /pinned keys/.test(stranger.stderr) && /MANIFEST_PUBKEYS/.test(stranger.stderr), stranger.stderr || stranger.stdout)

    const missingKey = cli(['--source', source(block)], { NCO_MANIFEST_KEY_FILE: path.join(tmp, 'no-such-key') }, 'work-nokey')
    check('cli: no signing key is refused', missingKey.status === 1 && /signing failed/.test(missingKey.stderr), missingKey.stderr || missingKey.stdout)

    const unknownFlag = cli(['--source', source(block), '--enforce', 'block'])
    check('cli: the gate cannot be given on the command line', unknownFlag.status === 1 && /REFUSED/.test(unknownFlag.stderr), unknownFlag.stderr || unknownFlag.stdout)

    // Last, because it damages the fixture: one changed byte in the published manifest.
    fs.writeFileSync(publishedPath, before.replace('"release": "v0.0.1"', '"release": "v0.0.2"'), 'utf8')
    const tampered = cli(['--source', source(block)], keyEnv, 'work-tampered')
    check('cli: a published manifest that fails its signature is not built on',
      tampered.status === 1 && /PUBLISHED manifest does not verify/.test(tampered.stderr) &&
      !fs.existsSync(path.join(tmp, 'work-tampered', 'new', 'server-manifest.json')), tampered.stderr || tampered.stdout)
  } finally {
    fs.rmSync(tmp, { recursive: true, force: true })
  }

  console.log('')
  if (failures.length > 0) {
    console.log(`${failures.length} FAILED, ${passed} passed:`)
    for (const name of failures) console.log(`  - ${name}`)
    process.exit(1)
  }
  console.log(`regate selftest: all ${passed} checks passed`)
}

main().catch((err) => {
  console.error(err)
  process.exit(1)
})
