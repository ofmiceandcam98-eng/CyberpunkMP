'use strict'

/*
    regate.cjs - re-issue the PUBLISHED manifest with a different game gate.

    The launcher decides whether a game version may launch from two fields of the signed
    manifest on the latest release - game.supportedVersion and game.enforce (main.js,
    gameVersionVerdict). So a game patch is blocked, or blessed, by replacing two release
    assets: no launcher ship, no mod ship. This is the tool for that replacement.

    Usage:
        node tools/manifest/regate.cjs              build, sign and check the new pair; upload nothing
        node tools/manifest/regate.cjs --publish    the same, then replace the pair on the latest
                                                    release and confirm through the launcher's URL

    WHERE THE GATE COMES FROM: publish/manifest-source.json, never the command line. Edit
    the game block there first. The next mod ship generates its manifest from that file, so
    a gate set anywhere else would be put back by the next release without a word.

    WHAT CHANGES: game.supportedVersion, game.enforce, manifestVersion and generatedAt.
    Nothing else. The payload and component hashes describe bytes that are already
    published, so the published text must round-trip through the generator's own
    formatting byte for byte before anything is edited, and the result is compared field
    by field afterwards.

    WHAT IT CHECKS BEFORE IT WILL UPLOAD:
      - the published pair verifies against the keys the launcher pins (read from main.js)
      - the new pair verifies against the same keys
      - the launcher's own evaluateManifestState accepts new-after-old as 'valid' and
        refuses old-after-new as 'rollback', so no player's launcher can take it for a
        downgrade

    AN ARMED SERVER MUST MOVE WITH IT. A game server holding config/server-manifest.json
    refuses every client whose manifest version differs (GameServer.cpp,
    kManifestMismatch), and this bumps the version. Read each server's boot log for
    "manifest checks disabled" first; an armed one needs the new manifest copied in and a
    restart in the same sitting.

    THE SWAP IS NOT ATOMIC. GitHub replaces the two assets one after the other, so for a
    second or two a launcher can fetch a manifest and a signature that do not belong
    together and report a failed verification. It fetches again by itself.

    Exit codes: 0 = done, or a clean dry run. 1 = refused. 3 = nothing to change.

    For tests and odd days: --source <file>, --in <manifest> (skips the download; its .sig
    must sit beside it), --pins <file>, --repo <owner/name>, --work <dir>,
    --today <YYYY-MM-DD>.
*/

const { spawnSync } = require('node:child_process')
const fs = require('node:fs')
const os = require('node:os')
const path = require('node:path')
const { pathToFileURL } = require('node:url')

const repoRoot = path.join(__dirname, '..', '..')
const launcherDir = path.join(repoRoot, 'code', 'launcher-lite')

// The generator's list (generate-manifest.cjs, VALID_ENFORCE); regate.selftest.cjs fails
// if the two drift. The launcher reads "block" as refuse and everything else but "off"
// as its warning dialog - so "allow" still warns, and "off" cannot be published.
const VALID_ENFORCE = ['allow', 'warn', 'block']

// The four fields this tool may touch. The field-by-field comparison below removes
// exactly these and demands that what is left is identical.
const TOUCHED = ['game', 'manifestVersion', 'generatedAt']

class Refusal extends Error {
  constructor (what, where, fix) {
    super(what)
    this.where = where
    this.fix = fix
  }
}

class NothingToChange extends Error {}

/**
 * The version after `previousVersion`, dated `todayUtc` (YYYY-MM-DD).
 *
 * The same date.serial scheme the generator uses, with one addition: it never goes
 * backwards. A launcher refuses a manifest older than the last one it accepted, so a
 * build box with a slow clock must not be able to publish one - a previous version dated
 * today OR LATER keeps its date and takes the next serial.
 */
function nextVersion (previousVersion, todayUtc) {
  const match = /^(\d{4})\.(\d{2})\.(\d{2})\.(\d+)$/.exec(previousVersion || '')
  if (!match) {
    throw new Refusal(
      `the published manifest's version ("${previousVersion}") is not date.serial`,
      'manifestVersion in the published server-manifest.json',
      'that manifest was not written by generate-manifest.cjs - ship a fresh one with tools\\Ship.ps1 instead of re-issuing it')
  }
  if (!/^\d{4}-\d{2}-\d{2}$/.test(todayUtc || '')) {
    throw new Refusal(`"${todayUtc}" is not a date`, '--today', 'pass YYYY-MM-DD, or leave it off to use today (UTC)')
  }

  const previousDay = `${match[1]}-${match[2]}-${match[3]}`
  const sameOrLater = previousDay >= todayUtc
  const day = sameOrLater ? previousDay : todayUtc
  const serial = sameOrLater ? parseInt(match[4], 10) + 1 : 1

  return {
    manifestVersion: `${day.replace(/-/g, '.')}.${String(serial).padStart(2, '0')}`,
    generatedAt: `${day}T00:00:00Z`
  }
}

/**
 * The published manifest's text, with the game gate replaced by `wantGame`.
 * Returns { text, manifestVersion, changes[] }. Pure: no files, no network.
 */
function regate (publishedText, wantGame, todayUtc) {
  let manifest
  try {
    manifest = JSON.parse(publishedText)
  } catch (err) {
    throw new Refusal(`the published manifest is not JSON (${err.message})`, 'server-manifest.json on the release',
      'look at the asset on GitHub - if it is damaged, ship a fresh manifest with tools\\Ship.ps1')
  }

  // The edit below re-serialises the whole document. That is only safe if serialising
  // the UNCHANGED document gives back the published bytes - otherwise this would
  // silently reformat fields it claims not to touch.
  if (JSON.stringify(manifest, null, 2) + '\n' !== publishedText) {
    throw new Refusal(
      'the published manifest is not in the generator\'s own formatting, so a re-issue could not prove it changed nothing else',
      'server-manifest.json on the release',
      'it was edited by hand or written by a different generator - ship a fresh manifest with tools\\Ship.ps1')
  }

  const have = manifest.game
  if (!have || typeof have.id !== 'string' || typeof have.supportedVersion !== 'string' || typeof have.enforce !== 'string') {
    throw new Refusal('the published manifest has no complete game section', 'game in the published server-manifest.json',
      'it predates the game gate - ship a fresh manifest with tools\\Ship.ps1')
  }
  if (!wantGame || typeof wantGame.id !== 'string' || typeof wantGame.supportedVersion !== 'string' ||
      wantGame.supportedVersion === '' || !VALID_ENFORCE.includes(wantGame.enforce)) {
    throw new Refusal(
      `the source's game section must carry id, supportedVersion and enforce (${VALID_ENFORCE.join('|')})`,
      'game in publish/manifest-source.json', 'fix that block and run this again')
  }
  if (wantGame.id !== have.id) {
    throw new Refusal(`the source names game "${wantGame.id}" and the published manifest "${have.id}"`,
      'game.id in publish/manifest-source.json', 'a re-issue moves the gate, never the game - put the id back')
  }

  const changes = []
  for (const field of ['supportedVersion', 'enforce']) {
    if (have[field] !== wantGame[field]) changes.push({ field: `game.${field}`, from: have[field], to: wantGame[field] })
  }
  if (changes.length === 0) {
    throw new NothingToChange(`the published manifest already says supportedVersion ${have.supportedVersion}, enforce ${have.enforce}`)
  }

  const before = JSON.parse(publishedText)
  const next = nextVersion(manifest.manifestVersion, todayUtc)

  // Assigned in place, so the key order - and with it every untouched byte - survives.
  manifest.game.supportedVersion = wantGame.supportedVersion
  manifest.game.enforce = wantGame.enforce
  changes.push({ field: 'manifestVersion', from: manifest.manifestVersion, to: next.manifestVersion })
  manifest.manifestVersion = next.manifestVersion
  if (manifest.generatedAt !== next.generatedAt) {
    changes.push({ field: 'generatedAt', from: manifest.generatedAt, to: next.generatedAt })
    manifest.generatedAt = next.generatedAt
  }

  const rest = (doc) => {
    const copy = JSON.parse(JSON.stringify(doc))
    for (const key of TOUCHED) delete copy[key]
    return JSON.stringify(copy)
  }
  if (rest(before) !== rest(manifest) || before.game.id !== manifest.game.id ||
      Object.keys(before).join() !== Object.keys(manifest).join() ||
      Object.keys(before.game).join() !== Object.keys(manifest.game).join()) {
    throw new Refusal('the re-issue changed something outside the game gate and the version', 'regate() in tools/manifest/regate.cjs',
      'this is a bug in the tool, not in your input - do not publish; run node tools/manifest/regate.selftest.cjs')
  }

  return { text: JSON.stringify(manifest, null, 2) + '\n', manifestVersion: next.manifestVersion, changes }
}

module.exports = { regate, nextVersion, VALID_ENFORCE, Refusal, NothingToChange }

// ---------------------------------------------------------------------------
// Everything below talks to files, GitHub and the signing key.
// ---------------------------------------------------------------------------

function parseArgs (argv) {
  const takesValue = ['--source', '--in', '--pins', '--repo', '--work', '--today']
  const args = { publish: false }
  for (let i = 2; i < argv.length; i++) {
    const flag = argv[i]
    if (flag === '--publish') { args.publish = true; continue }
    if (!takesValue.includes(flag) || argv[i + 1] === undefined) {
      throw new Refusal(`unknown or incomplete argument "${flag}"`, 'the command line',
        `use --publish, or one of ${takesValue.join(' ')} followed by a value`)
    }
    args[flag.slice(2)] = argv[++i]
  }
  return args
}

function tool (script, scriptArgs) {
  return spawnSync(process.execPath, [path.join(__dirname, script), ...scriptArgs], { encoding: 'utf8' })
}

function gh (ghArgs) {
  const result = spawnSync('gh', ghArgs, { encoding: 'utf8' })
  if (result.error) {
    throw new Refusal(`could not run gh (${result.error.message})`, 'the GitHub CLI on this machine', 'install gh and sign in with "gh auth login"')
  }
  return result
}

function launcherSource () {
  return fs.readFileSync(path.join(launcherDir, 'main.js'), 'utf8')
}

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms))

async function main () {
  const args = parseArgs(process.argv)
  const today = args.today || new Date().toISOString().slice(0, 10)

  const sourcePath = args.source || path.join(repoRoot, 'publish', 'manifest-source.json')
  let wantGame
  try {
    wantGame = JSON.parse(fs.readFileSync(sourcePath, 'utf8')).game
  } catch (err) {
    throw new Refusal(`could not read the manifest source (${err.message})`, sourcePath, 'it must be the JSON file the generator reads')
  }

  // The pins and the repository are read from the launcher itself, the way Ship.ps1 reads
  // them, so this tool and the launcher cannot disagree about who is trusted or where
  // the manifest is fetched from.
  let pinFile = args.pins
  let pinLines
  const work = args.work || fs.mkdtempSync(path.join(os.tmpdir(), 'nco-regate-'))
  fs.mkdirSync(work, { recursive: true })
  if (pinFile) {
    pinLines = fs.readFileSync(pinFile, 'utf8').split(/\r?\n/).filter((line) => line.startsWith('ed25519-public:'))
  } else {
    pinLines = [...launcherSource().matchAll(/'(ed25519-public:[^']+)'/g)].map((m) => m[1])
    pinFile = path.join(work, 'pinned-keys.txt')
    fs.writeFileSync(pinFile, pinLines.join('\n') + '\n', 'ascii')
  }
  if (pinLines.length === 0) {
    throw new Refusal('no pinned manifest keys found', args.pins || 'MANIFEST_PUBKEYS in code/launcher-lite/main.js',
      'without a pin nothing this signs could be verified by any launcher')
  }

  // --- the published pair ---------------------------------------------------
  let publishedPath = args.in
  let tag = null
  let repo = args.repo
  if (!publishedPath) {
    if (!repo) repo = (/GITHUB_REPO\s*=\s*'([^']+)'/.exec(launcherSource()) || [])[1]
    if (!repo) throw new Refusal('could not tell which repository to read', 'GITHUB_REPO in code/launcher-lite/main.js', 'pass --repo <owner/name>')

    const view = gh(['release', 'view', '--repo', repo, '--json', 'tagName,isDraft,isPrerelease'])
    if (view.status !== 0) {
      throw new Refusal('could not read the latest release', `gh release view --repo ${repo}`, (view.stderr || '').trim() || 'check "gh auth status" and the network')
    }
    const release = JSON.parse(view.stdout)
    tag = release.tagName

    const publishedDir = path.join(work, 'published')
    fs.mkdirSync(publishedDir, { recursive: true })
    const download = gh(['release', 'download', tag, '--repo', repo, '--dir', publishedDir, '--clobber',
      '--pattern', 'server-manifest.json', '--pattern', 'server-manifest.json.sig'])
    publishedPath = path.join(publishedDir, 'server-manifest.json')
    if (download.status !== 0 || !fs.existsSync(publishedPath) || !fs.existsSync(publishedPath + '.sig')) {
      throw new Refusal(`release ${tag} carries no signed manifest to re-issue`, `the assets of ${tag} in ${repo}`,
        'a release without a manifest has no gate to move - ship one with tools\\Ship.ps1')
    }
  }

  const publishedBytes = fs.readFileSync(publishedPath)
  const publishedSig = fs.readFileSync(publishedPath + '.sig', 'utf8')
  const publishedCheck = tool('verify.cjs', [publishedPath, pinFile])
  if (publishedCheck.status !== 0) {
    throw new Refusal('the PUBLISHED manifest does not verify against the launcher\'s pinned keys', publishedPath,
      'do not build on it - find out who replaced the release assets before doing anything else')
  }

  // --- the new pair ---------------------------------------------------------
  const result = regate(publishedBytes.toString('utf8'), wantGame, today)

  const newDir = path.join(work, 'new')
  fs.mkdirSync(newDir, { recursive: true })
  const newPath = path.join(newDir, 'server-manifest.json')
  fs.writeFileSync(newPath, result.text, 'utf8')

  const signed = tool('sign.cjs', [newPath])
  if (signed.status !== 0) {
    throw new Refusal('signing failed', 'tools/manifest/sign.cjs', (signed.stderr || signed.stdout || '').trim())
  }
  const newCheck = tool('verify.cjs', [newPath, pinFile])
  if (newCheck.status !== 0) {
    throw new Refusal('the new manifest does not verify against the launcher\'s pinned keys', newPath + '.sig',
      'this machine\'s signing key is not one the launcher trusts - sign on a machine whose key is in MANIFEST_PUBKEYS')
  }

  const newBytes = fs.readFileSync(newPath)
  const newSig = fs.readFileSync(newPath + '.sig', 'utf8')

  // --- what a player's launcher will make of it -----------------------------
  const kit = await import(pathToFileURL(path.join(launcherDir, 'manifest.js')).href)
  const oldManifest = JSON.parse(publishedBytes.toString('utf8'))
  const newManifest = JSON.parse(result.text)

  const forward = kit.evaluateManifestState({ fetchedBytes: newBytes, fetchedSigText: newSig, cached: oldManifest, pinnedPubkeyLines: pinLines })
  const backward = kit.evaluateManifestState({ fetchedBytes: publishedBytes, fetchedSigText: publishedSig, cached: newManifest, pinnedPubkeyLines: pinLines })
  if (forward.state !== 'valid' || backward.state !== 'rollback') {
    throw new Refusal(
      `the launcher would not take this as an update (new after old: ${forward.state}, old after new: ${backward.state})`,
      'evaluateManifestState in code/launcher-lite/manifest.js',
      forward.warning || 'the new version must compare greater than the published one')
  }

  console.log(`Published: ${tag ? `release ${tag}` : publishedPath}, manifest ${oldManifest.manifestVersion} - verifies against the launcher's pins`)
  console.log(`Gate now:  supportedVersion ${oldManifest.game.supportedVersion}, enforce ${oldManifest.game.enforce}`)
  console.log(`Gate next: supportedVersion ${newManifest.game.supportedVersion}, enforce ${newManifest.game.enforce}   (from ${path.relative(repoRoot, sourcePath) || sourcePath})`)
  for (const change of result.changes) console.log(`  changed   ${change.field}: ${change.from} -> ${change.to}`)
  console.log(`  unchanged everything else: ${newManifest.components.length} components, payload ${String(newManifest.client?.payload?.archive?.sha256 || 'unhashed').slice(0, 12)}, release ${newManifest.release}`)
  console.log(`Launcher:  new after old = ${forward.state} (key ${forward.keyid}); old after new = ${backward.state}`)
  console.log(`Digest:    ${kit.computeInstallDigest(oldManifest).slice(0, 12)} -> ${kit.computeInstallDigest(newManifest).slice(0, 12)} (it includes the version; only an ARMED server compares it)`)
  if (newManifest.game.enforce === 'allow') console.log('NOTE: the launcher shows its warning dialog for "allow" too - only "block" behaves differently.')
  console.log(`New pair:  ${newPath} (+ .sig)`)

  if (!args.publish) {
    console.log('')
    console.log('DRY RUN - nothing was uploaded. Before --publish: every armed game server must take the new manifest in the same sitting.')
    return 0
  }

  if (!tag) throw new Refusal('--publish needs the release it downloaded from', '--in', 'drop --in so the published pair is fetched from the latest release')

  // --- publish, then go and look --------------------------------------------
  const upload = gh(['release', 'upload', tag, newPath, newPath + '.sig', '--repo', repo, '--clobber'])
  if (upload.status !== 0) {
    throw new Refusal(`the upload to ${tag} failed`, `gh release upload ${tag} --repo ${repo}`,
      `${(upload.stderr || '').trim()} - the release may now hold a mismatched pair: run this again at once`)
  }

  // A zero exit code is not evidence: fetch through the URL the launcher uses and compare.
  const served = { 'server-manifest.json': newBytes, 'server-manifest.json.sig': Buffer.from(newSig, 'utf8') }
  const deadline = Date.now() + 60000
  let lastProblem = ''
  for (;;) {
    lastProblem = ''
    for (const [name, expected] of Object.entries(served)) {
      const url = `https://github.com/${repo}/releases/latest/download/${name}`
      try {
        const response = await fetch(url, { cache: 'no-store', redirect: 'follow' })
        const body = Buffer.from(await response.arrayBuffer())
        if (!response.ok) lastProblem = `${url} answered ${response.status}`
        else if (!body.equals(expected)) lastProblem = `${url} serves ${body.length} bytes that are not the ${expected.length} just uploaded`
      } catch (err) {
        lastProblem = `${url}: ${err.message}`
      }
      if (lastProblem) break
    }
    if (!lastProblem) break
    if (Date.now() > deadline) {
      throw new Refusal('the release does not serve what was uploaded', lastProblem,
        `look at the assets of ${tag} on GitHub; if the pair there is the new one this is a cache and will pass on a re-run, otherwise run --publish again`)
    }
    await sleep(5000)
  }

  console.log('')
  console.log(`PUBLISHED to ${tag}. Confirmed: https://github.com/${repo}/releases/latest/download/server-manifest.json and its .sig serve the new pair byte for byte.`)
  console.log('Launchers pick it up at their next manifest refresh (at most ten minutes, or at once on restart).')
  return 0
}

if (require.main === module) {
  main().then((code) => process.exit(code), (err) => {
    if (err instanceof NothingToChange) {
      console.log(`Nothing to change: ${err.message}.`)
      console.log('The gate is read from publish/manifest-source.json - edit the game block there, then run this again.')
      process.exit(3)
    }
    if (err instanceof Refusal) {
      console.error(`REFUSED: ${err.message}`)
      if (err.where) console.error(`  where: ${err.where}`)
      if (err.fix) console.error(`  fix:   ${err.fix}`)
      process.exit(1)
    }
    console.error(err)
    process.exit(1)
  })
}
