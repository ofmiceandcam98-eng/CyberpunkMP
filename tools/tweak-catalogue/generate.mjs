/**
 * generate.mjs - builds the committed TweakDB catalogue from the game's own sources.
 *
 *   node tools/tweak-catalogue/generate.mjs              # regenerate from the installed game
 *   node tools/tweak-catalogue/generate.mjs --check      # verify the committed files, no game needed
 *   node tools/tweak-catalogue/generate.mjs --all <dir>  # dump every package, for browsing
 *
 * ## Why this exists
 *
 * "DO NOT INVENT ITEM IDs" has been a standing rule enforced by somebody remembering it.
 * An id that does not exist fails silently - the item simply never appears - so a typo in
 * a starter kit survives every test we have and surfaces as a player with no trousers.
 *
 * ## Where the data comes from
 *
 * The game ships the authoring sources for the entire tweak database as plaintext:
 * `tools\redmod\tweaks\` under the game root, 2753 `.tweak` files, split base/ and ep1/.
 * Records read as a `package X` header plus `Name : Parent { flat = value; }` bodies, so
 * the full record id is `X.Name`.
 *
 * This matters more than it sounds. It means no CET, no scc, no WolvenKit, and no game
 * launch - and CDPR rewrites the tree on patch, in lockstep with tweakdb.bin, so it
 * refreshes itself rather than waiting on somebody to regenerate a community dump.
 *
 * ## What is committed, and why only some of it
 *
 * The full database is 75,306 records across 632 packages, 2.8 MB as flat text. Only the
 * `Items` package is committed (11,996 ids, the one the inventory rules are about) plus
 * the handful of constants we actually read. The rest is a `--all` dump on demand,
 * because committing 2.8 MB to validate forty strings is the wrong trade.
 *
 * The committed files are what `--check` reads. Only REGENERATION needs the game, so a
 * machine without it - which is most of them, and the build boxes - still gates the rule.
 */

import { readFileSync, writeFileSync, readdirSync, existsSync, mkdirSync, statSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const HERE = path.dirname(fileURLToPath(import.meta.url))
const REPO = path.resolve(HERE, '..', '..')

const IDS_DIR = path.join(HERE, 'ids')
const PACKAGES_FILE = path.join(HERE, 'packages.txt')
const CATALOGUE_FILE = path.join(HERE, 'catalogue.json')

// Candidate game roots, in the order worth trying. A missing game is not an error for
// --check; it is only an error for a regenerate.
const GAME_ROOTS = [
  'C:/Program Files (x86)/Steam/steamapps/common/Cyberpunk 2077',
  'C:/Program Files/Steam/steamapps/common/Cyberpunk 2077',
  'C:/GOG Games/Cyberpunk 2077'
]

// The constants we read, by the name the game gives them. Recorded with their values so
// a patch that changes one shows up as a diff in review rather than as a number drifting
// silently inside somebody's head.
const CONSTANTS_WANTED = [
  ['Price.RespecBase', 'value'],
  ['Price.RespecSinglePerk', 'value']
]

// Strings that LOOK like a tweak id in our source but are not one. Each needs a reason:
// an unexplained entry here is how a genuinely broken id gets waved through.
const NOT_TWEAK_IDS = new Map([
  ['Character.Player_Puppet',
   'a PREFIX, not a record: NetworkWorldSystem.cpp matches it with rfind(..., 0) == 0 to ' +
   'catch the whole Player_Puppet_Base / _Glamdoc / _Inventory / _Menu / _Photomode family']
])

// --------------------------------------------------------------------------

function findGameRoot () {
  const fromEnv = process.env.CYBERPUNK_DIR
  const candidates = fromEnv ? [fromEnv, ...GAME_ROOTS] : GAME_ROOTS

  for (const root of candidates) {
    if (existsSync(path.join(root, 'tools', 'redmod', 'tweaks'))) return root
  }
  return null
}

function tweakFiles (tweakRoot) {
  const out = []
  const walk = (dir) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const full = path.join(dir, entry.name)
      if (entry.isDirectory()) walk(full)
      else if (entry.name.endsWith('.tweak')) out.push(full)
    }
  }
  walk(tweakRoot)
  return out.sort()
}

/**
 * Reads every record id out of the tweak sources, as package -> Set of names.
 *
 * A file with no `package` header declares nothing addressable, so it is counted and
 * skipped rather than silently dropped - a sudden jump in that count means the format
 * changed and this parser is now reading the wrong thing.
 */
function readPackages (tweakRoot) {
  const packages = new Map()
  const flats = new Map()
  let headerless = 0

  for (const file of tweakFiles(tweakRoot)) {
    const text = readFileSync(file, 'utf8')
    const header = /^[ \t]*package[ \t]+([A-Za-z_][\w.]*)/m.exec(text)

    if (!header) { headerless++; continue }
    const pkg = header[1]

    if (!packages.has(pkg)) packages.set(pkg, new Set())
    const names = packages.get(pkg)

    // Top-level declarations only: a record at column zero, `Name : Parent`. Nested
    // bodies are indented, so anchoring to the line start is what separates a record
    // from a flat inside one.
    for (const m of text.matchAll(/^([A-Za-z_]\w*)[ \t]*:[ \t]*\S/gm)) {
      names.add(m[1])

      // Capture scalar flats for the records we were asked about. Cheap enough to do in
      // the same pass, and it keeps the constants honest to their source file.
      const id = `${pkg}.${m[1]}`
      const wanted = CONSTANTS_WANTED.find(([name]) => name === id)
      if (!wanted) continue

      const body = text.slice(m.index)
      const brace = body.indexOf('}')
      const flat = new RegExp(`\\b${wanted[1]}\\s*=\\s*([^;]+);`).exec(
        brace > 0 ? body.slice(0, brace) : body
      )
      if (flat) flats.set(id, { value: flat[1].trim(), source: path.relative(tweakRoot, file).replace(/\\/g, '/') })
    }
  }

  return { packages, flats, headerless }
}

/**
 * Blanks out comments while keeping every byte in place, so line numbers still match.
 *
 * Needed because a tweak id written in a comment is documentation, not a lookup the game
 * will ever perform. StarterKit.h carries a frozen note saying "Items.HandgunAmmo was
 * absent while Ammo.HandgunAmmo was present" - a true and useful sentence that a naive
 * scan reports as nine broken ids. C++ and redscript share this comment syntax.
 *
 * String state is tracked because `"http://x"` is not a comment, and a checker that
 * thought it was would blank the rest of the line and miss real ids after it.
 */
function blankComments (text) {
  let out = ''
  let i = 0
  let state = 'code'   // code | line | block | string | char

  while (i < text.length) {
    const c = text[i]
    const next = text[i + 1]

    if (state === 'code') {
      if (c === '/' && next === '/') { state = 'line'; out += '  '; i += 2; continue }
      if (c === '/' && next === '*') { state = 'block'; out += '  '; i += 2; continue }
      if (c === '"') state = 'string'
      else if (c === "'") state = 'char'
      out += c; i++; continue
    }

    if (state === 'line') {
      if (c === '\n') { state = 'code'; out += c } else out += ' '
      i++; continue
    }

    if (state === 'block') {
      if (c === '*' && next === '/') { state = 'code'; out += '  '; i += 2; continue }
      out += (c === '\n' ? c : ' '); i++; continue
    }

    // Inside a literal. A backslash escape cannot end it.
    if (c === '\\') { out += c + (next ?? ''); i += 2; continue }
    if ((state === 'string' && c === '"') || (state === 'char' && c === "'")) state = 'code'
    out += c; i++
  }

  return out
}

/**
 * Every tweak id our source actually hands to the game, as id -> the places it is written.
 *
 * Only ids inside a string literal count. A tweak id reaches the game as text - either
 * `TweakId("Items.X")` in C++ or `t"Items.X"` in redscript - so anything unquoted is
 * ordinary code that happens to look similar. That distinction is what separates a real
 * reference from `Items.size()` and `Items.push_back()` on a C++ container, which is
 * exactly how a container named Items reads to a pattern match.
 */
function referencedIds () {
  const roots = ['code/server/native', 'code/client', 'code/assets/redscript']
  // Inside a double-quoted literal: open quote, the id, then the close quote. Anchoring
  // on both quotes keeps a bare `Items.size` out even on a line that also has a string.
  const pattern = /"([A-Za-z_]\w*)\.([A-Za-z_]\w*)"/g
  const found = new Map()

  const walk = (dir) => {
    if (!existsSync(dir)) return
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const full = path.join(dir, entry.name)
      if (entry.isDirectory()) { walk(full); continue }
      if (!/\.(cpp|h|hpp|reds)$/.test(entry.name)) continue

      const text = blankComments(readFileSync(full, 'utf8'))
      const rel = path.relative(REPO, full).replace(/\\/g, '/')

      for (const m of text.matchAll(pattern)) {
        const id = `${m[1]}.${m[2]}`
        // Which line, so a failure points at something openable.
        const line = text.slice(0, m.index).split('\n').length
        if (!found.has(id)) found.set(id, [])
        found.get(id).push(`${rel}:${line}`)
      }
    }
  }

  for (const root of roots) walk(path.join(REPO, root))
  return found
}

/** The packages our source references, which is what the catalogue needs to cover. */
function referencedPackages () {
  return new Set([...referencedIds().keys()].map((id) => id.split('.')[0]))
}

/**
 * The records OUR OWN tweaks add, which exist at runtime just as surely as the game's.
 *
 * Leaving these out made the first version of this check wrong in the worst direction:
 * it reported `Character.MaMuppet` as an invented id when in fact we declare it in
 * `code/assets/Tweaks/CyberpunkMP.tweak`, inheriting from Panam. A check that fails a
 * correct build is worse than no check, because the next person learns to ignore it.
 *
 * Our files use fully-qualified names (`Character.MaMuppet : Character.Panam`) rather
 * than the game's `package` header plus a bare name, so both spellings are read. These
 * are deliberately NOT committed to the catalogue - they live in the repo already, and a
 * second copy is a second thing to keep in step.
 */
function ownRecords () {
  const out = new Set()
  const dir = path.join(REPO, 'code', 'assets', 'Tweaks')
  if (!existsSync(dir)) return out

  const walk = (d) => {
    for (const entry of readdirSync(d, { withFileTypes: true })) {
      const full = path.join(d, entry.name)
      if (entry.isDirectory()) { walk(full); continue }
      if (!/\.(tweak|yaml|yml)$/.test(entry.name)) continue

      const text = blankComments(readFileSync(full, 'utf8'))
      const header = /^[ \t]*package[ \t]+([A-Za-z_][\w.]*)/m.exec(text)

      for (const m of text.matchAll(/^([A-Za-z_][\w.]*)[ \t]*:[ \t]*\S/gm)) {
        // Qualified already, or bare under a package header. A bare name with no header
        // declares nothing addressable, so it is skipped rather than guessed at.
        if (m[1].includes('.')) out.add(m[1])
        else if (header) out.add(`${header[1]}.${m[1]}`)
      }
    }
  }

  walk(dir)
  return out
}

// --------------------------------------------------------------------------

/**
 * Narrows quoted `Foo.Bar` strings down to the ones that are actually tweak ids.
 *
 * The package list does the work. `"ChatSystem.cpp"`, `"xinput1_4.dll"` and
 * `"imgui.dx12"` are all quoted dotted strings in this codebase, and no pattern can tell
 * them from `"Items.HandgunAmmo"` by shape alone - but the game knows that Items and
 * QuickHack are packages and that ChatSystem and xinput1_4 are not. So the committed
 * package list, which is 632 names and 8 KB, is what makes the scan precise, and it is
 * committed for exactly that reason: the filter has to work on a machine with no game.
 */
function tweakReferences (knownPackages) {
  const out = new Map()
  for (const [id, sites] of referencedIds()) {
    if (knownPackages.has(id.split('.')[0])) out.set(id, sites)
  }
  return out
}

function regenerate () {
  const game = findGameRoot()
  if (!game) {
    console.error('FAIL  the game is not installed where this script looks for it')
    console.error('      what   the catalogue can only be regenerated from the game\'s own tweak sources')
    console.error(`      where  tried: ${GAME_ROOTS.join(', ')}`)
    console.error('      fix    set CYBERPUNK_DIR to the game folder, or run this on a machine with the game')
    return 1
  }

  const tweakRoot = path.join(game, 'tools', 'redmod', 'tweaks')
  const binary = path.join(game, 'tools', 'redmod', 'tweakdb.bin')

  console.log(`reading ${tweakRoot}`)
  const { packages, flats, headerless } = readPackages(tweakRoot)

  if (packages.size === 0 || !packages.has('Items')) {
    console.error('FAIL  the tweak sources parsed to nothing recognisable')
    console.error('      what   the tree was read but no Items package came out of it, so the format has changed under this parser')
    console.error(`      where  ${tweakRoot}`)
    console.error('      fix    open one .tweak file and compare it against the record regex in this script')
    return 1
  }

  // Which packages to commit ids for: the ones our source actually names. Derived rather
  // than listed, so a new reference pulls its package in on the next regenerate instead
  // of needing somebody to remember to add it here.
  // Empty packages are excluded for the same reason they are kept out of packages.txt:
  // the game has one named `vehicles` that declares nothing, and committing an empty
  // ids/vehicles.txt only invites somebody to wonder what is missing from it.
  const wanted = [...referencedPackages()]
    .filter((p) => (packages.get(p)?.size ?? 0) > 0)
    .sort()
  const totalRecords = [...packages.values()].reduce((a, s) => a + s.size, 0)

  mkdirSync(IDS_DIR, { recursive: true })
  const committed = {}

  for (const pkg of wanted) {
    const ids = [...packages.get(pkg)].sort().map((n) => `${pkg}.${n}`)
    writeFileSync(path.join(IDS_DIR, `${pkg}.txt`), ids.join('\n') + '\n', 'utf8')
    committed[pkg] = ids.length
  }

  // Only packages that actually declare something. A `package` header over a file of
  // nothing but flat overrides yields an empty set, and an empty package in the filter is
  // worse than useless - the game has one literally named `vehicles`, which made the scan
  // read the string "vehicles.json" as a tweak id and report a config filename as broken.
  const declaring = [...packages.entries()].filter(([, names]) => names.size > 0).map(([p]) => p)
  writeFileSync(PACKAGES_FILE, declaring.sort().join('\n') + '\n', 'utf8')

  const catalogue = {
    // A stamp, so a stale catalogue is visible rather than inferred.
    generated: new Date().toISOString().slice(0, 10),
    gameVersion: readGameVersion(game),
    source: {
      tweakFiles: tweakFiles(tweakRoot).length,
      headerlessFiles: headerless,
      packages: packages.size,
      records: totalRecords,
      // tweakdb.bin is rewritten on patch in lockstep with these sources, so its size is
      // the cheapest "has the game changed since we generated this" signal there is.
      tweakdbBytes: existsSync(binary) ? statSync(binary).size : null
    },
    committedPackages: committed,
    constants: Object.fromEntries(
      CONSTANTS_WANTED.map(([name]) => [name, flats.get(name) ?? null])
    ),
    notTweakIds: Object.fromEntries(NOT_TWEAK_IDS)
  }

  writeFileSync(CATALOGUE_FILE, JSON.stringify(catalogue, null, 2) + '\n', 'utf8')

  console.log(`game ${catalogue.gameVersion ?? 'version unknown'}: ${packages.size} packages, ${totalRecords} records`)
  console.log(`wrote ${packages.size} package names to ${path.relative(REPO, PACKAGES_FILE)}`)
  for (const [pkg, n] of Object.entries(committed)) {
    console.log(`  ids/${pkg}.txt  ${n}`)
  }
  for (const [name, flat] of Object.entries(catalogue.constants)) {
    console.log(`  ${name} = ${flat ? flat.value : 'NOT FOUND'}`)
  }
  return 0
}

/** The game's product version, read from the same place RED4ext reads it. */
function readGameVersion (game) {
  const metadata = path.join(game, 'bin', 'x64', 'version.dll')
  // No reliable plaintext source for this; the loader log carries it, so take it from
  // there when one is present rather than claiming a version we did not read.
  const logs = path.join(game, 'red4ext', 'logs')
  if (!existsSync(logs)) return null

  try {
    const newest = readdirSync(logs)
      .filter((f) => /^red4ext-.*\.log$/.test(f))
      .map((f) => ({ f, t: statSync(path.join(logs, f)).mtimeMs }))
      .sort((a, b) => b.t - a.t)[0]
    if (!newest) return null

    const text = readFileSync(path.join(logs, newest.f), 'utf8')
    return (/Product version:\s*([\d.]+)/.exec(text) ?? [])[1] ?? null
  } catch {
    return null
  }
  void metadata
}

function check () {
  if (!existsSync(PACKAGES_FILE) || !existsSync(CATALOGUE_FILE)) {
    console.error('FAIL  the committed catalogue is missing')
    console.error('      what   nothing checks our tweak ids, so an invented id reaches players as an item that never appears')
    console.error(`      where  ${path.relative(REPO, PACKAGES_FILE)}`)
    console.error('      fix    regenerate it on a machine with the game: node tools/tweak-catalogue/generate.mjs')
    return 1
  }

  const knownPackages = new Set(readFileSync(PACKAGES_FILE, 'utf8').split(/\r?\n/).filter(Boolean))
  const catalogue = JSON.parse(readFileSync(CATALOGUE_FILE, 'utf8'))
  const excused = new Set(Object.keys(catalogue.notTweakIds ?? {}))

  // One id set per committed package. A package with no committed file cannot be judged,
  // and is reported as uncovered rather than quietly passed.
  const ids = new Map()
  for (const pkg of Object.keys(catalogue.committedPackages ?? {})) {
    const file = path.join(IDS_DIR, `${pkg}.txt`)
    if (!existsSync(file)) continue
    ids.set(pkg, new Set(readFileSync(file, 'utf8').split(/\r?\n/).filter(Boolean)))
  }

  const mine = ownRecords()
  const referenced = tweakReferences(knownPackages)
  const bad = []
  const uncovered = new Set()
  let judged = 0
  let ours = 0

  for (const [id, sites] of referenced) {
    if (excused.has(id)) continue
    // A record our own tweaks add is as real as one the game ships.
    if (mine.has(id)) { ours++; continue }

    const pkg = id.split('.')[0]
    if (!ids.has(pkg)) { uncovered.add(pkg); continue }
    judged++
    if (!ids.get(pkg).has(id)) bad.push([id, sites])
  }

  if (bad.length > 0) {
    console.error(`FAIL  ${bad.length} tweak id(s) in our source do not exist in the game's database`)
    console.error('      what   an id the game does not know fails silently - the item or record never appears, and no test we have would notice')
    for (const [id, sites] of bad) console.error(`      where  ${id}  --  ${sites.join(', ')}`)
    console.error(`      fix    find the real name: grep -rn "^<name> *:" "$CYBERPUNK_DIR/tools/redmod/tweaks" (the package header of the file it is in is the prefix) -- or regenerate if the catalogue predates a patch (generated ${catalogue.generated}, game ${catalogue.gameVersion ?? 'unknown'})`)
    return 1
  }

  const covered = [...ids.keys()].sort().join(', ')
  console.log(`ok    ${judged} game tweak id(s) across ${ids.size} package(s) all exist, plus ${ours} our own tweaks add -- ${covered} (game ${catalogue.gameVersion ?? 'version unknown'}, generated ${catalogue.generated})`)

  if (uncovered.size > 0) {
    // Not a failure: the catalogue only commits ids for packages our source referenced at
    // the last regenerate. A new reference is unjudged until somebody with the game reruns
    // the generator, and saying so is better than passing it silently.
    console.log(`      not judged: ${[...uncovered].sort().join(', ')} - no committed id list; regenerate on a machine with the game to cover them`)
  }
  return 0
}

function dumpAll (outDir) {
  const game = findGameRoot()
  if (!game) { console.error('the game is not installed where this script looks for it'); return 1 }

  const tweakRoot = path.join(game, 'tools', 'redmod', 'tweaks')
  const { packages } = readPackages(tweakRoot)

  mkdirSync(outDir, { recursive: true })
  let total = 0

  for (const [pkg, names] of [...packages].sort()) {
    const ids = [...names].sort().map((n) => `${pkg}.${n}`)
    writeFileSync(path.join(outDir, `${pkg}.txt`), ids.join('\n') + '\n', 'utf8')
    total += ids.length
  }

  console.log(`wrote ${packages.size} packages, ${total} record ids, to ${outDir}`)
  console.log('NOT committed on purpose - this is for browsing, the committed catalogue is what gates the build')
  return 0
}

// --------------------------------------------------------------------------

const args = process.argv.slice(2)

if (args[0] === '--check') process.exit(check())
else if (args[0] === '--all') {
  const out = args[1]
  if (!out) { console.error('--all needs an output directory'); process.exit(2) }
  process.exit(dumpAll(path.resolve(out)))
} else process.exit(regenerate())
