'use strict'

/*
    generate-manifest.cjs - build server-manifest.json from the staged tree and
    the curated source list (docs/MANIFEST-ARCHITECTURE.md, sections 2, 3, 9.1).

    The manifest is generated, never hand-edited - hand-edited hashes are wrong
    hashes. Everything a human decides lives in publish/manifest-source.json;
    everything measurable (payload hashes, prerequisite hashes, install order,
    version serial) is measured here, at ship time, from the bytes actually
    being shipped.

    Every refusal in this script is the doc's RELEASE BLOCKED semantics: a
    cycle in the dependency graph, a dependency naming no component, a schema
    violation, a missing prerequisite zip - each one means the ship stops here,
    before anything is signed or uploaded, because each one would otherwise
    surface as an undiagnosable failure on a player's machine.

    Output is deterministic: stable key order, 2-space indent, trailing
    newline, files sorted by path. Re-running on identical inputs yields
    identical bytes, which is what lets Ship.ps1's sign-then-verify gate and
    any later audit reason about the artifact instead of its timestamp.

    Usage:
        node generate-manifest.cjs
            --staged <dir>                  staged mod tree (ModPayload staging dir)
            --source <manifest-source.json> the curated component list
            --out <server-manifest.json>    where the manifest is written
            --release <vX.Y.Z>              the release this manifest ships on
            --channel <production|staging|development>
            --protocol-client <hex>         client kIdentifier for this build
            --protocol-server <hex>         server kIdentifier for this build
            [--min-launcher <ver>]          oldest launcher allowed to verify
            [--payload-zip <path>]          ModPayload.zip, for the archive entry
            [--previous-manifest <path>]    last manifest, for same-day serials
            [--modlist <modlist.json>]      the curated Nexus list, so an entry whose
                                            requires would install something the
                                            compatibility section calls critically
                                            incompatible is refused HERE rather than
                                            discovered on a player's machine

    Deliberately dependency-free: pure node:crypto does the hashing, so this
    can run anywhere Node 20+ exists - no install step between "checkout" and
    "a ship can generate its manifest". Signing (which does need tweetnacl) is
    sign.cjs's job, kept separate for exactly that reason.
*/

const crypto = require('node:crypto')
const fs = require('node:fs')
const path = require('node:path')

function usage (message) {
  console.error(message)
  console.error('Run with no arguments mis-set; see the header of this file for the full usage.')
  process.exit(2)
}

// The doc's RELEASE BLOCKED wording appears verbatim so a failed ship's log
// grep-matches the architecture document that explains what to do about it.
function blocked (message) {
  console.error(`RELEASE BLOCKED: ${message}`)
  process.exit(1)
}

// ---------------------------------------------------------------------------
// Arguments
// ---------------------------------------------------------------------------

const FLAGS = {
  '--staged': 'staged',
  '--source': 'source',
  '--out': 'out',
  '--release': 'release',
  '--channel': 'channel',
  '--protocol-client': 'protocolClient',
  '--protocol-server': 'protocolServer',
  '--min-launcher': 'minLauncher',
  '--payload-zip': 'payloadZip',
  '--previous-manifest': 'previousManifest',
  // Optional: the curated Nexus list, checked against the compatibility entries so a
  // mod whose requires would drag in something critically incompatible is refused on
  // the list rather than discovered on a player's machine.
  '--modlist': 'modlist'
}

const args = {}
for (let i = 2; i < process.argv.length; i += 2) {
  const flag = process.argv[i]
  const value = process.argv[i + 1]
  if (!(flag in FLAGS)) usage(`Unknown option: ${flag}`)
  if (value === undefined) usage(`${flag} needs a value.`)
  args[FLAGS[flag]] = value
}

for (const required of ['staged', 'source', 'out', 'release', 'channel', 'protocolClient', 'protocolServer']) {
  if (!args[required]) usage(`Missing required option --${required.replace(/[A-Z]/g, c => '-' + c.toLowerCase())}.`)
}

if (!/^v\d+\.\d+\.\d+$/.test(args.release)) usage(`--release must look like vX.Y.Z, got "${args.release}".`)
if (!['production', 'staging', 'development'].includes(args.channel)) usage(`--channel must be production, staging or development, got "${args.channel}".`)

// Protocol hashes arrive as hex however the caller happened to format them and
// leave normalised, because the manifest's whole point here is diagnosability:
// a support conversation comparing "0x8579FF3E" against "8579ff3e" by eye is
// the failure mode being retired.
function normaliseProtocol (flag, value) {
  const match = /^(0x)?([0-9a-fA-F]{1,16})$/.exec(value)
  if (!match) usage(`${flag} must be a hex value of up to 16 digits, got "${value}".`)
  return '0x' + match[2].toLowerCase()
}
const protocolClient = normaliseProtocol('--protocol-client', args.protocolClient)
const protocolServer = normaliseProtocol('--protocol-server', args.protocolServer)

if (!fs.existsSync(args.staged) || !fs.statSync(args.staged).isDirectory()) blocked(`--staged directory not found: ${args.staged}`)
if (!fs.existsSync(args.source)) blocked(`--source file not found: ${args.source}`)
if (args.payloadZip && !fs.existsSync(args.payloadZip)) blocked(`--payload-zip file not found: ${args.payloadZip}`)

// ---------------------------------------------------------------------------
// Hashing
// ---------------------------------------------------------------------------

function sha256File (file) {
  return crypto.createHash('sha256').update(fs.readFileSync(file)).digest('hex')
}

// Directory walk with sorted, forward-slash relative paths. The sort is what
// makes the output independent of filesystem enumeration order - NTFS happens
// to iterate sorted, but determinism must not lean on a filesystem habit.
function walk (dir, prefix) {
  const out = []
  for (const entry of fs.readdirSync(dir, { withFileTypes: true })) {
    const rel = prefix ? `${prefix}/${entry.name}` : entry.name
    const full = path.join(dir, entry.name)
    if (entry.isDirectory()) out.push(...walk(full, rel))
    else if (entry.isFile()) out.push(rel)
    else blocked(`the staged tree contains something that is neither a file nor a directory: ${full}. Nothing like that can ship.`)
  }
  return out.sort()
}

const stagedFiles = walk(args.staged, '')
if (stagedFiles.length === 0) blocked(`the staged tree at ${args.staged} is empty - a manifest promising zero payload files means the staging step upstream broke.`)

// Manifest paths are game-root-relative with forward slashes, the same
// convention mods-installed.json already uses, so the launcher's ownership
// index never has to translate between two path dialects.
const payloadFiles = stagedFiles.map(rel => {
  const full = path.join(args.staged, rel)
  return {
    path: 'red4ext/plugins/zzzCyberpunkMP/' + rel,
    sha256: sha256File(full),
    size: fs.statSync(full).size
  }
})

let payloadArchive = null
if (args.payloadZip) {
  payloadArchive = {
    name: path.basename(args.payloadZip),
    sha256: sha256File(args.payloadZip),
    size: fs.statSync(args.payloadZip).size
  }
}

// ---------------------------------------------------------------------------
// Source validation
//
// All violations are collected and reported together: a curator fixing a
// component list should see the whole bill at once, not one refusal per run.
// ---------------------------------------------------------------------------

const VALID_TYPES = ['red4ext_plugin', 'redscript', 'archive', 'tweak', 'input', 'native_dll', 'config', 'resource', 'multiplayer_core']
const VALID_CLASSES = ['payload', 'bundled', 'nexus']
const VALID_IMPACT = ['none', 'low', 'medium', 'high', 'critical']
const VALID_AUDIENCE = ['all', 'dev', 'server']
const VALID_ENFORCE = ['allow', 'warn', 'block']

let source
try {
  source = JSON.parse(fs.readFileSync(args.source, 'utf8'))
} catch (err) {
  blocked(`${args.source} is not valid JSON: ${err.message}`)
}

const problems = []
function problem (message) { problems.push(message) }

if (!Array.isArray(source.components) || source.components.length === 0) problem('source has no components array (or it is empty)')
if (!Array.isArray(source.loadRules)) problem('source has no loadRules array')
if (!source.compatibility || !Array.isArray(source.compatibility.entries)) problem('source has no compatibility.entries array')
if (!source.policy || !VALID_ENFORCE.includes(source.policy.unknownMods)) problem('source policy.unknownMods must be allow, warn or block')
if (!source.game || typeof source.game.id !== 'string' || typeof source.game.supportedVersion !== 'string' || !VALID_ENFORCE.includes(source.game.enforce)) {
  problem('source game section must carry id, supportedVersion and enforce (allow|warn|block)')
}

const components = Array.isArray(source.components) ? source.components : []
const seenIds = new Set()
for (const comp of components) {
  const label = comp && typeof comp.id === 'string' ? comp.id : JSON.stringify(comp).slice(0, 60)
  if (!comp || typeof comp.id !== 'string' || comp.id.length === 0) { problem(`component ${label}: missing id`); continue }
  if (seenIds.has(comp.id)) problem(`component ${comp.id}: duplicate id`)
  seenIds.add(comp.id)

  if (typeof comp.name !== 'string' || comp.name.length === 0) problem(`component ${comp.id}: missing name`)
  if (!Array.isArray(comp.types) || comp.types.length === 0) problem(`component ${comp.id}: types must be a non-empty array (primary loading mechanism first)`)
  else for (const t of comp.types) if (!VALID_TYPES.includes(t)) problem(`component ${comp.id}: unknown type "${t}" (valid: ${VALID_TYPES.join(', ')})`)
  if (!VALID_CLASSES.includes(comp.class)) problem(`component ${comp.id}: class must be one of ${VALID_CLASSES.join(', ')}`)
  if (typeof comp.required !== 'boolean') problem(`component ${comp.id}: required must be true or false, explicitly`)
  if (!VALID_IMPACT.includes(comp.networkImpact)) problem(`component ${comp.id}: networkImpact must be one of ${VALID_IMPACT.join(', ')}`)
  if (!VALID_AUDIENCE.includes(comp.audience)) problem(`component ${comp.id}: audience must be one of ${VALID_AUDIENCE.join(', ')}`)
  for (const field of ['author', 'source', 'license']) {
    if (typeof comp[field] !== 'string' || comp[field].length === 0) problem(`component ${comp.id}: missing ${field} (attribution is mandatory - we did not write most of these)`)
  }

  // The payload's version is stamped from --release below, and bundled
  // versions name zips we redistribute, so both are mandatory. A nexus
  // component may lack a version until its curation pass (doc section 3.3)
  // records what was actually served - blocking on that today would make the
  // first manifest impossible to generate before the curation tooling exists,
  // so the gap is a loud warning below instead of a refusal.
  if (comp.class === 'bundled' && (typeof comp.version !== 'string' || comp.version.length === 0)) problem(`component ${comp.id}: missing version`)
  if (comp.class === 'nexus' && comp.version !== undefined && (typeof comp.version !== 'string' || comp.version.length === 0)) problem(`component ${comp.id}: version, when present, must be a non-empty string`)
  if (comp.class === 'bundled' && (!comp.archive || typeof comp.archive.name !== 'string')) problem(`component ${comp.id}: bundled components must carry archive.name (the prerequisite zip to hash)`)
  if (comp.class === 'nexus' && (!comp.nexus || typeof comp.nexus.modId !== 'number')) problem(`component ${comp.id}: nexus components must carry nexus.modId`)

  if (comp.dependencies !== undefined) {
    if (!Array.isArray(comp.dependencies)) problem(`component ${comp.id}: dependencies must be an array`)
    else for (const dep of comp.dependencies) {
      if (!dep || typeof dep.id !== 'string') problem(`component ${comp.id}: every dependency needs an id`)
      if (dep && dep.version !== undefined && typeof dep.version !== 'string') problem(`component ${comp.id}: dependency versions are strings like ">=1.29.0"`)
    }
  }
}

const payloadComponents = components.filter(c => c && c.class === 'payload')
if (payloadComponents.length !== 1) problem(`there must be exactly one class:payload component, found ${payloadComponents.length}`)

// install_order is a generated artifact; a hand-written one in the source
// would be a second source of truth waiting to disagree with the graph.
if (Array.isArray(source.loadRules) && source.loadRules.some(r => r && r.rule === 'install_order')) {
  problem('the source carries an install_order rule - install order is DERIVED from the dependency graph at generation time, remove it from the source')
}

// Dependencies must name components that exist. A typo here would otherwise
// become a launcher that can never satisfy the graph.
for (const comp of components) {
  if (!comp || !Array.isArray(comp.dependencies)) continue
  for (const dep of comp.dependencies) {
    if (dep && typeof dep.id === 'string' && !seenIds.has(dep.id)) {
      problem(`component ${comp.id} depends on "${dep.id}", which matches no component id`)
    }
  }
}

// IS EVERY DECLARED DEPENDENCY CONSTRAINT ACTUALLY SATISFIED BY WHAT WE PIN?
//
// The constraints in the source ("red4ext >=1.31.0") were, until this gate, prose: the
// generator type-checked them as strings and the launcher never parses them at all
// (manifest.js compares only client.minLauncher). So a framework bump that outran its own
// prerequisite was undetectable until a player's game failed to load a plugin.
//
// That is not hypothetical - it is the exact shape of the 2.51 upgrade. ArchiveXL 1.29.x,
// TweakXL 1.13.x, Codeware 1.22.0+ and Input Loader 0.2.7 every one of them declare
// "RED4ext 1.32.0+" in their own README, and RED4ext 1.32.0 is also the release that RAISED
// its minimum game version to 2.51. Bumping any one of those four while leaving red4ext
// pinned at 1.31.0 produces a prerequisite set whose own authors say it cannot work, and
// the manifest would have shipped it without a word.
//
// So: resolve each constraint against the version this manifest actually pins for the
// named component, and refuse the ship when it is not met. The holder is irrelevant - what
// matters is that the pinned graph is internally consistent before it is signed.
//
// Skipped deliberately:
//   - a target with no pinned version. That is the payload (stamped from --release further
//     down) and any nexus component still awaiting its curation pass (doc 3.3). Neither is
//     a constraint violation, and blocking on one would make the first manifest of a newly
//     catalogued mod impossible to generate.
//   - a constraint whose operator this does not understand. Reported in the unresolved list
//     below rather than refused, for the same reason every other unjudgeable thing is: an
//     unparsed range is not proof of a conflict, and refusing on a guess teaches people to
//     route around the gate. Everything the source uses today is ">=".
function parseConstraint (raw) {
  const match = /^\s*(>=|<=|==|=|>|<)?\s*v?(\d+(?:\.\d+)*)\s*$/.exec(String(raw))
  if (!match) return null
  return { op: match[1] || '==', version: match[2] }
}

// Numeric-dotted compare, zero-padded to equal length. Same shape as the launcher's
// version triple, and deliberately nothing fancier: every version in this file is
// dotted numerals, and a semver library would be a dependency this script refuses to have.
function compareVersions (a, b) {
  const pa = a.split('.').map(Number)
  const pb = b.split('.').map(Number)
  for (let i = 0; i < Math.max(pa.length, pb.length); i++) {
    const x = pa[i] || 0
    const y = pb[i] || 0
    if (x !== y) return x < y ? -1 : 1
  }
  return 0
}

function constraintSatisfied (have, { op, version }) {
  const c = compareVersions(have, version)
  switch (op) {
    case '>=': return c >= 0
    case '>': return c > 0
    case '<=': return c <= 0
    case '<': return c < 0
    default: return c === 0
  }
}

const unsatisfiedConstraints = []
for (const comp of components) {
  if (!comp || typeof comp.id !== 'string' || !Array.isArray(comp.dependencies)) continue
  for (const dep of comp.dependencies) {
    if (!dep || typeof dep.id !== 'string' || dep.version === undefined) continue
    const target = components.find(c => c && c.id === dep.id)
    if (!target) continue // already a problem above; do not report it twice
    if (typeof target.version !== 'string' || target.version === '') continue // see "skipped deliberately"

    const constraint = parseConstraint(dep.version)
    if (!constraint) {
      unsatisfiedConstraints.push(`component ${comp.id}: dependency "${dep.id}" carries version range "${dep.version}", which this generator cannot parse - it understands >=, >, <=, <, = and a bare version`)
      continue
    }

    if (!constraintSatisfied(target.version, constraint)) {
      problem(`component ${comp.id} requires ${dep.id} ${dep.version}, but this manifest pins ${dep.id} ${target.version}. ` +
              `The prerequisite set contradicts itself: either bump ${dep.id} (and its zip in fullinstall-base/prerequisites, which the generator hashes), ` +
              `or hold ${comp.id} at a version whose requirement ${dep.id} ${target.version} meets. ` +
              'Nothing downstream re-checks this - the launcher does not parse dependency ranges - so a manifest that ships inconsistent here ships a broken install.')
    }
  }
}

// WOULD SATISFYING A REQUIREMENT INSTALL SOMETHING WE CALL INCOMPATIBLE?
//
// The compatibility entries compare components that are PRESENT, so CET-vs-payload is
// caught only once a player has already installed CET. Nothing asked the other question at
// curation time: does anything on our list REQUIRE a thing the list itself calls critically
// incompatible? Mod 22114 was exactly that shape and was caught by hand.
//
// Catching it here costs a ship nothing. Catching it at the door costs a player their
// evening, halfway through an install of something we should never have recommended.
//
// Only error+ severities refuse. A "minor" note is advice; critical means the two cannot
// be on one machine, and requiring one of them is therefore a curation mistake, not a
// runtime surprise. Anything that cannot be RESOLVED to a known id is reported as a
// warning instead of a refusal - an unknown id might be a typo or might be a mod we have
// never catalogued, and blocking a ship on a guess would train people to skip the gate.
const REFUSING_SEVERITIES = ['critical', 'error']

const hostilePairs = (source.compatibility && Array.isArray(source.compatibility.entries) ? source.compatibility.entries : [])
  .filter(e => e && e.status === 'known_incompatible' && REFUSING_SEVERITIES.includes(e.severity))
  .map(e => ({ a: e.a && e.a.id, b: e.b && e.b.id, severity: e.severity, reason: e.reason }))
  .filter(p => typeof p.a === 'string' && typeof p.b === 'string')

// Every id this manifest knows about, so "resolves to something we ship" is answerable.
const componentById = new Map(components.filter(c => c && typeof c.id === 'string').map(c => [c.id, c]))
const componentByModId = new Map(components.filter(c => c && c.nexus && typeof c.nexus.modId === 'number').map(c => [c.nexus.modId, c]))

// The curated Nexus list, when the caller passes one. Optional on purpose: the generator
// must keep working from the source alone, and a missing list is a warning, not a refusal.
let modlist = null
if (args.modlist) {
  if (!fs.existsSync(args.modlist)) blocked(`--modlist file not found: ${args.modlist}`)
  try {
    modlist = JSON.parse(fs.readFileSync(args.modlist, 'utf8'))
  } catch (err) {
    blocked(`${args.modlist} is not valid JSON: ${err.message}`)
  }
}

const unresolvedRequirements = []

function checkRequirement (holderLabel, holderId, requirement) {
  // A requirement is either an id string, a bare number (a Nexus mod id), or an
  // object carrying one of those - the three shapes the source and the modlist use.
  let id = null
  if (typeof requirement === 'string') id = requirement
  else if (typeof requirement === 'number') id = componentByModId.has(requirement) ? componentByModId.get(requirement).id : `nexus:${requirement}`
  else if (requirement && typeof requirement === 'object') {
    if (typeof requirement.id === 'string') id = requirement.id
    else if (typeof requirement.modId === 'number') id = componentByModId.has(requirement.modId) ? componentByModId.get(requirement.modId).id : `nexus:${requirement.modId}`
    else if (typeof requirement.nexusModId === 'number') id = componentByModId.has(requirement.nexusModId) ? componentByModId.get(requirement.nexusModId).id : `nexus:${requirement.nexusModId}`
  }

  if (!id) {
    unresolvedRequirements.push(`${holderLabel}: a requirement is not an id, a mod id, or an object carrying one (${JSON.stringify(requirement).slice(0, 80)})`)
    return
  }

  for (const pair of hostilePairs) {
    const other = pair.a === id ? pair.b : (pair.b === id ? pair.a : null)
    if (other === null) continue

    // The requirement IS one side of an incompatibility. It only matters if the other
    // side is something this manifest ships, or the requirer itself.
    if (componentById.has(other) || other === holderId) {
      problem(`${holderLabel} requires "${id}", which is ${pair.severity}ly incompatible with "${other}"` +
              (componentById.has(other) ? ' (a component this manifest ships)' : '') +
              ` - satisfying it would install something the compatibility list refuses. ${pair.reason || ''}`.trimEnd())
      return
    }
  }

  // Not hostile, but is it even a thing we know? Only say so for ids that name nothing,
  // and only as a warning - see the note above.
  if (!componentById.has(id) && !hostilePairs.some(p => p.a === id || p.b === id)) {
    unresolvedRequirements.push(`${holderLabel}: requirement "${id}" matches no component and no compatibility entry - cannot judge it`)
  }
}

for (const comp of components) {
  if (!comp || typeof comp.id !== 'string') continue
  for (const dep of (Array.isArray(comp.dependencies) ? comp.dependencies : [])) checkRequirement(`component ${comp.id}`, comp.id, dep)
  for (const req of (Array.isArray(comp.requires) ? comp.requires : [])) checkRequirement(`component ${comp.id}`, comp.id, req)
}

if (modlist && Array.isArray(modlist.mods)) {
  for (const mod of modlist.mods) {
    if (!mod) continue
    const holderComponent = typeof mod.nexusModId === 'number' ? componentByModId.get(mod.nexusModId) : null
    const holderId = holderComponent ? holderComponent.id : (typeof mod.nexusModId === 'number' ? `nexus:${mod.nexusModId}` : String(mod.name || 'unnamed'))
    const label = `modlist entry ${mod.name || holderId}`
    for (const req of (Array.isArray(mod.requires) ? mod.requires : [])) checkRequirement(label, holderId, req)
  }
}

// THE HELPER RULE (crew decree, 2026-08-22): content mods are never load-bearing -
// "they should be there for helping us, not as a variable." The install digest
// admits every component with required:true + audience:all, and that predicate is
// a protocol constant mirrored byte-identically in the launcher (manifest.js) and
// the server (GameServer.cpp) - it cannot grow a class filter without a flag day.
// So the decree is enforced HERE, where a refusal costs a ship nothing:
//   1. class:nexus + required:true is refused outright - required + audience:all
//      is exactly the digest admission test, and a Nexus mod in the digest makes
//      its exact version join-gating for every player.
//   2. required:true is an allowlist, not a free field: only the payload and the
//      six MIT prerequisites may carry it. Adding a seventh framework is a
//      deliberate edit of the list below and the doc's F7 - never an accident.
//   3. Load-bearing components may not depend on class:nexus ones - that edge
//      direction builds the system on a mod. The reverse (a nexus helper needing
//      a framework) is the point of the graph and stays legal.
const LOAD_BEARING_IDS = ['cyberpunk_multiplayer', 'red4ext', 'redscript', 'codeware', 'archive_xl', 'tweak_xl', 'input_loader']
for (const comp of components) {
  if (!comp) continue
  if (comp.class === 'nexus' && comp.required === true) {
    problem(`component ${comp.id}: class:nexus components can never be required - mods are helpers, not variables (crew decree 2026-08-22)`)
  }
  if (comp.required === true && !LOAD_BEARING_IDS.includes(comp.id)) {
    problem(`component ${comp.id}: required:true is reserved for the payload and the prerequisite frameworks (${LOAD_BEARING_IDS.join(', ')}) - extend the allowlist deliberately or mark this optional`)
  }
  if ((comp.class === 'payload' || comp.class === 'bundled' || comp.required === true) && Array.isArray(comp.dependencies)) {
    for (const dep of comp.dependencies) {
      const target = components.find(c => c && c.id === dep?.id)
      if (target && target.class === 'nexus') {
        problem(`component ${comp.id} depends on "${dep.id}" (class:nexus) - load-bearing components cannot build on content mods (crew decree 2026-08-22)`)
      }
    }
  }
}

// Printed before the refusal check, so they are visible whether the ship stops here or
// not. These are the requirements that could not be JUDGED - an unknown id is not proof
// of a conflict, and refusing on one would teach people to route around the gate.
if (unresolvedRequirements.length > 0) {
  console.log(`  WARNING: ${unresolvedRequirements.length} requirement(s) could not be resolved to a known component or compatibility entry:`)
  for (const note of unresolvedRequirements) console.log(`           ${note}`)
  console.log('           Catalogue them in manifest-source.json (or the compatibility entries) so the next ship can judge them.')
}

// Same posture, different question: these are version ranges whose OPERATOR could not be
// read, so the constraint gate above could not judge them either way. Loud, never silent.
if (unsatisfiedConstraints.length > 0) {
  console.log(`  WARNING: ${unsatisfiedConstraints.length} dependency version range(s) could not be parsed, so nothing checked them:`)
  for (const note of unsatisfiedConstraints) console.log(`           ${note}`)
  console.log('           Rewrite them in a shape the gate reads (>=, >, <=, <, = or a bare version) or the pin is on trust alone.')
}

if (problems.length > 0) {
  blocked(`the source list has ${problems.length} violation(s):\n  - ` + problems.join('\n  - '))
}

// ---------------------------------------------------------------------------
// Bundled prerequisite hashing
//
// The zips live next to the source file under fullinstall-base/prerequisites,
// which is also what Ship.ps1 packs into FullInstall.zip - so the bytes being
// hashed are the bytes a new player will actually receive.
// ---------------------------------------------------------------------------

const prereqDir = path.join(path.dirname(path.resolve(args.source)), 'fullinstall-base', 'prerequisites')

for (const comp of components) {
  if (comp.class !== 'bundled') continue
  const zip = path.join(prereqDir, comp.archive.name)
  if (!fs.existsSync(zip)) {
    blocked(`component ${comp.id} names prerequisite archive "${comp.archive.name}", but ${zip} does not exist. A manifest cannot vouch for bytes it never saw.`)
  }
  comp.archive.sha256 = sha256File(zip)
  comp.archive.size = fs.statSync(zip).size
}

// The payload component's version is the release being shipped - measured from
// the ship, not curated, because a curated copy would drift the first time
// someone forgot to bump it.
payloadComponents[0].version = args.release.slice(1)

// ...and its archive hash, which is the SAME bytes as client.payload.archive.
//
// THIS IS WHY THE MANIFEST GATE HAS NEVER BEEN ARMABLE. The install digest is
// computed from every component with required:true and audience:"all" as
// `id:version:archive.sha256`, in BOTH implementations. The payload is required, so
// both of them reach it and both of them refuse: the launcher throws
// `install digest: required component "cyberpunk_multiplayer" has no archive.sha256`
// (manifest.js:361) and the server logs "required but missing version/archive hash -
// manifest checks stay disabled" and clears the version (GameServer.cpp:823).
//
// So arming a server with a manifest generated before this line existed does nothing
// at all: it loads, fails to compute a digest, disables checks, and the status endpoint
// keeps reporting ManifestVersion "" - which is exactly what we kept measuring and
// misreading as "nobody has armed it yet".
//
// Only bundled components get a hash above, because only they name a prerequisite zip.
// The payload's bytes are hashed into payloadArchive; the component just needs to carry
// the same object so the digest can see it.
if (payloadArchive) {
  payloadComponents[0].archive = payloadArchive
}

// ---------------------------------------------------------------------------
// Install order - topological sort of the dependency graph
//
// The graph is the single source of truth; this array is a cached result
// shipped so the launcher does not re-derive it (doc section 4). Kahn's
// algorithm with a stable tie-break: among ready components, source order
// wins, so the output cannot flap between runs or Node versions.
// ---------------------------------------------------------------------------

const order = []
const placed = new Set()
const ids = components.map(c => c.id)
const depsOf = new Map(components.map(c => [c.id, (c.dependencies || []).map(d => d.id)]))

while (order.length < ids.length) {
  const ready = ids.find(id => !placed.has(id) && depsOf.get(id).every(dep => placed.has(dep)))
  if (!ready) {
    // Everything unplaced is either on a cycle or downstream of one. Stripping
    // members nothing unplaced depends on, repeatedly, leaves exactly the
    // cycle members - so the refusal names the actual loop, not its victims.
    let loop = ids.filter(id => !placed.has(id))
    for (let trimmed = true; trimmed;) {
      trimmed = false
      for (const id of [...loop]) {
        const isDependedOn = loop.some(other => other !== id && depsOf.get(other).includes(id))
        if (!isDependedOn) { loop = loop.filter(x => x !== id); trimmed = true }
      }
    }
    blocked(`the dependency graph has a cycle involving: ${loop.join(', ')}. No install order can satisfy it.`)
  }
  placed.add(ready)
  order.push(ready)
}

// ---------------------------------------------------------------------------
// Manifest version - date.serial, UTC (doc section 2)
//
// Two manifests can ship in one day; the serial disambiguates. The serial only
// counts against the previous manifest when one is supplied and is same-day,
// which is exactly the information Ship.ps1 has (it downloads the current
// release's manifest anyway for its carry-forward logic).
// ---------------------------------------------------------------------------

const now = new Date()
const day = [
  String(now.getUTCFullYear()),
  String(now.getUTCMonth() + 1).padStart(2, '0'),
  String(now.getUTCDate()).padStart(2, '0')
]

let serial = 1
if (args.previousManifest) {
  if (!fs.existsSync(args.previousManifest)) blocked(`--previous-manifest file not found: ${args.previousManifest}`)
  let previous
  try {
    previous = JSON.parse(fs.readFileSync(args.previousManifest, 'utf8'))
  } catch (err) {
    blocked(`--previous-manifest is not valid JSON (${err.message}) - if the published manifest is corrupt, that needs investigating, not skipping.`)
  }
  const match = /^(\d{4})\.(\d{2})\.(\d{2})\.(\d+)$/.exec(previous.manifestVersion || '')
  if (!match) blocked(`--previous-manifest carries no parseable manifestVersion ("${previous.manifestVersion}").`)
  if (match[1] === day[0] && match[2] === day[1] && match[3] === day[2]) serial = parseInt(match[4], 10) + 1
}

const manifestVersion = `${day.join('.')}.${String(serial).padStart(2, '0')}`

// generatedAt is truncated to the day, deliberately: a to-the-second timestamp
// would make every rerun a different artifact, defeating the determinism the
// sign-and-verify gate relies on. Day precision costs nothing - intra-day
// ordering is already the serial's job.
const generatedAt = `${day.join('-')}T00:00:00Z`

// ---------------------------------------------------------------------------
// Assembly
//
// Key order is fixed by construction, matching the schema layout in doc
// section 2, so diffs between two manifests are always about content.
// Underscore-prefixed keys are curator commentary and stay in the source; the
// shipped manifest carries data only.
// ---------------------------------------------------------------------------

function ordered (obj, keyOrder) {
  const out = {}
  for (const key of keyOrder) if (obj[key] !== undefined) out[key] = obj[key]
  for (const key of Object.keys(obj).sort()) {
    if (!(key in out) && !key.startsWith('_')) out[key] = obj[key]
  }
  return out
}

// Every component the install digest will reach must carry what the digest needs. Both
// consumers refuse a manifest that fails this - the launcher by throwing, the server by
// silently disabling every check - so a manifest that cannot be digested is a manifest
// that ships a dead gate. Refuse to emit one.
for (const comp of components) {
  if (comp.required !== true || (comp.audience || 'all') !== 'all') continue
  const sha = comp.archive && comp.archive.sha256
  if (typeof comp.version !== 'string' || comp.version === '' || typeof sha !== 'string' || sha === '') {
    blocked(`component ${comp.id} is required:true but has no ${!comp.version ? 'version' : 'archive.sha256'}. ` +
            'The install digest is computed from id:version:archive.sha256 for every required component, ' +
            'so both the launcher and the server would refuse this manifest and every manifest check would ' +
            'be silently off. Give it an archive block, or make it optional.')
  }
}

const COMPONENT_KEYS = ['id', 'name', 'types', 'class', 'version', 'required', 'networkImpact', 'audience', 'author', 'source', 'license', 'archive', 'nexus', 'files', 'dependencies']

const manifest = {
  schema: 1,
  manifestVersion,
  channel: args.channel,
  generatedAt,
  release: args.release,
  game: ordered(source.game, ['id', 'supportedVersion', 'enforce']),
  protocol: { client: protocolClient, server: protocolServer },
  client: {
    ...(args.minLauncher ? { minLauncher: args.minLauncher } : {}),
    payload: {
      ...(payloadArchive ? { archive: payloadArchive } : {}),
      files: payloadFiles
    }
  },
  components: components.map(c => ordered(c, COMPONENT_KEYS)),
  loadRules: [
    ...source.loadRules.map(r => ordered(r, ['rule', 'mechanism', 'subject', 'after', 'order', 'severity', 'reason'])),
    { rule: 'install_order', mechanism: 'installer', order }
  ],
  compatibility: {
    entries: source.compatibility.entries.map(e => ordered(e, ['a', 'b', 'status', 'testedVersions', 'severity', 'reason', 'action', 'detection']))
  },
  policy: ordered(source.policy, ['unknownMods'])
}

fs.writeFileSync(args.out, JSON.stringify(manifest, null, 2) + '\n', 'utf8')

console.log(`wrote ${args.out}`)
console.log(`  manifestVersion ${manifestVersion} (${args.channel}, release ${args.release})`)
console.log(`  payload: ${payloadFiles.length} file(s)${payloadArchive ? ` + archive ${payloadArchive.name}` : ''}`)
console.log(`  components: ${components.length}, install order: ${order.join(' -> ')}`)

// Doc section 3.3 makes version pins and curation-time hashes mandatory for
// every nexus component whose networkImpact is medium or above. Until the
// scanner exists to record them this cannot be a refusal, but it must never
// be silent either - a sync-relevant mod nobody pinned is exactly the drift
// this whole system exists to end.
const unpinned = components.filter(c =>
  c.class === 'nexus' &&
  ['medium', 'high', 'critical'].includes(c.networkImpact) &&
  (!c.version || !c.archive || !c.archive.sha256 || !c.nexus.fileId))
if (unpinned.length > 0) {
  console.log(`  WARNING: curation pending for sync-relevant nexus component(s): ${unpinned.map(c => c.id).join(', ')}`)
  console.log('           doc section 3.3 requires their version pin, fileId and hashes; record them via the curation pass before policy leaves "warn".')
}
