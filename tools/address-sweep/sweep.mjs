#!/usr/bin/env node
// Address-library sweep for the NCO client.
//
// WHY THIS EXISTS
//   RED4ext resolves a raw address hash LAZILY, on the first call, and an unresolved hash
//   does not throw - vendor/RED4ext.SDK/include/RED4ext/Relocation-inl.hpp:56-64 puts up a
//   MessageBox and calls TerminateProcess. So a hash that CDPR dropped in a patch produces a
//   mod that loads fine, reaches the menu, and kills the game the instant the code path that
//   uses it runs. Nothing at build time or startup tells you. This tool is the thing that
//   tells you, offline, in seconds, against the address library of the game that is actually
//   installed.
//
// WHAT IT DOES
//   1. Indexes <game>/bin/x64/cyberpunk2077_addresses.json (hash -> symbol, ~134 MB, one pass).
//   2. Collects every address hash OUR code references (code/client, code/server by default):
//        - Core::RawFunc<N, ...>      (raw function address)
//        - Core::RawVFunc<N, ...>     (N resolves to a VTABLE OFFSET, not an address)
//        - Red::UniversalRelocPtr/Func/Vtbl<T> name(N)
//        - RED4ext::Detail::AddressHashes::<Name> constants, resolved through the SDK header
//   3. Reports each as PRESENT (with the symbol the library names) or MISSING.
//
//   Vendored upstream (RED4ext.SDK, Codeware, ArchiveXL, TweakXL) is EXCLUDED by default and
//   reported separately under --include-vendor. Those ship known-good and we do not maintain
//   them; folding them in inflates the surface with findings nobody here can action.
//
// THE PARSER TRAP (this cost a rewrite - do not undo it)
//   The library is one ~134 MB JSON line holding 1,007,628 entries. Three things bite:
//     - the hash is a JSON STRING, not a number;
//     - every entry also carries a "secondary hash", which a loose regex happily matches;
//     - a symbol pattern with a nested alternation (e.g. "((?:[^"\\]|\\.)*)") backtracks out
//       inside V8 and FAILS SILENTLY on most entries. The first cut of this tool matched 76
//       of 1,007,628 that way and confidently reported core RED4ext symbols as missing.
//   So: entries are located by marker scan, fields are sliced positionally, and the run
//   ABORTS on the self-check below rather than ever returning a quiet wrong answer again.
//
// NAMES ARE ALMOST ALL MISSING - READ THIS BEFORE HUNTING A REPLACEMENT BY NAME
//   Of the 1,007,628 entries, exactly 76 carry a "symbol" field. The rest are hash + secondary
//   hash + offset and nothing else. The 76 named ones are the REDengine core entry points
//   (rtti::*, red::memory::*, GpuApi::Present, spawn::Set::*...), not the gameplay functions a
//   mod hooks. Consequences, and they are the whole shape of a patch-break investigation:
//     - --find / --find-re searches those 76 only. A no-match means "not one of the 76", NOT
//       "absent from the game"; and a hash reported MISSING cannot be re-found by name.
//     - the hash is NOT derivable from the pretty name: FNV1a-32, FNV1-32, FNV1a-64-low and
//       CRC32 of 'wWinMain', 'GpuApi::Present', 'red::memory::DefaultAllocator::Allocate' and
//       'spawn::Set::SpawnObject' were each tested against their known hashes and none match.
//       It is presumably taken from the decorated name in the linker map the header names, and
//       neither that map nor a PDB ships with the game - checked bin/x64 and the install root.
//     - so there is no offline route from "the hash I had" to "the hash I want". Calling the
//       function through RTTI, which resolves by NAME at runtime, is the only approach that
//       survives a patch at all. A raw address is a liability by construction.
//
// SELF-CHECK (abort-on-failure, always runs)
//   - the file must hold at least 500,000 entries
//   - control hashes 1247874916 (CRTTISystem::Get), 1759447004 (CNamePool::Get) and
//     2468877568 (GpuApi::Present, our own Rendering.h pointer) must all resolve PRESENT, the
//     named one with exactly that symbol string; and a bogus hash must NOT resolve.
//   The first two are the heart of RED4ext: if they were genuinely absent, no RED4ext mod
//   would load at all. Reporting them missing means the parser is broken, not the game.
//
// USAGE
//   node tools/address-sweep/sweep.mjs                     # sweep our code, human-readable
//   node tools/address-sweep/sweep.mjs --json              # machine-readable
//   node tools/address-sweep/sweep.mjs --quiet             # only the MISSING ones
//   node tools/address-sweep/sweep.mjs --include-vendor    # add vendored upstream, flagged
//   node tools/address-sweep/sweep.mjs --find 'SetKinematic'      # symbol substring search
//   node tools/address-sweep/sweep.mjs --find-re 'Set.*Kinematic' # symbol regex search
//   node tools/address-sweep/sweep.mjs --hash 1585713002          # what is this hash?
//   node tools/address-sweep/sweep.mjs --addresses <path> --root <repo root>
//
// EXIT CODES
//   0 = every hash our code references is present
//   1 = at least one is MISSING (a crash waiting for the right code path)
//   2 = the tool could not run, or the self-check failed - trust nothing it printed
//
// It writes nothing. It reads the game's address library and the repo's sources.

import fs from 'node:fs';
import path from 'node:path';
import process from 'node:process';

// ---------------------------------------------------------------------------- args

const argv = process.argv.slice(2);
const opt = (name, fallback = null) => {
  const i = argv.indexOf(`--${name}`);
  return i >= 0 && i + 1 < argv.length ? argv[i + 1] : fallback;
};
const flag = (name) => argv.includes(`--${name}`);

const SELF_DIR = path.dirname(new URL(import.meta.url).pathname.replace(/^\/([A-Za-z]:)/, '$1'));

if (flag('help') || flag('h')) {
  console.log(fs.readFileSync(path.join(SELF_DIR, 'sweep.mjs'), 'utf8')
    .split('\n').filter((l) => l.startsWith('//')).map((l) => l.replace(/^\/\/ ?/, '')).join('\n'));
  process.exit(0);
}

const REPO_ROOT = path.resolve(opt('root', path.resolve(SELF_DIR, '..', '..')));

const ADDRESS_LIBRARY_CANDIDATES = [
  opt('addresses'),
  process.env.CP2077_ADDRESSES,
  'C:/Program Files (x86)/Steam/steamapps/common/Cyberpunk 2077/bin/x64/cyberpunk2077_addresses.json',
  'C:/Program Files/Steam/steamapps/common/Cyberpunk 2077/bin/x64/cyberpunk2077_addresses.json',
  'C:/GOG Games/Cyberpunk 2077/bin/x64/cyberpunk2077_addresses.json',
  'D:/Steam/steamapps/common/Cyberpunk 2077/bin/x64/cyberpunk2077_addresses.json',
].filter(Boolean);

function findAddressLibrary() {
  for (const c of ADDRESS_LIBRARY_CANDIDATES) {
    try { if (fs.statSync(c).isFile()) return c; } catch { /* next candidate */ }
  }
  return null;
}

const LIB_PATH = findAddressLibrary();
if (!LIB_PATH) {
  console.error('FAIL: no cyberpunk2077_addresses.json found.');
  console.error('  what:  the sweep has nothing to check hashes against.');
  console.error('  where: looked in ' + ADDRESS_LIBRARY_CANDIDATES.join(', '));
  console.error('  fix:   pass --addresses <path to bin/x64/cyberpunk2077_addresses.json>, or set');
  console.error('         CP2077_ADDRESSES. The file ships with the game; RED4ext reads the same');
  console.error('         one at runtime, so it must be the INSTALLED game\'s copy.');
  process.exit(2);
}

import { openLibrary, HASH_MARKER } from './library.mjs';

// --------------------------------------------------------------------- self-check
//
// Any failure here aborts with exit 2. A sweep that cannot prove it read the library is worse
// than no sweep: it reports MISSING for everything and sends somebody hunting a patch break
// that does not exist.

const CONTROLS = [
  // symbol: null means "must resolve", not "must be named" - see NAMES ARE ALMOST ALL MISSING.
  ['1247874916', null, 'CRTTISystem::Get - RED4ext cannot function without it'],
  ['1759447004', null, 'CNamePool::Get - RED4ext cannot function without it'],
  // The one named control. Its symbol string proves the field slicing, not just the lookup.
  ['2468877568', 'GpuApi::Present', "the client's own Rendering.h pointer, known good on this install"],
];
// Must NOT resolve, or `lookup` is matching something it should not.
const NEGATIVE_CONTROL = '99999999999';

function selfCheck(lib) {
  const problems = [];
  if (lib.entries < 500000) {
    problems.push(`only ${lib.entries} entries in the file - that is not a full address library`);
  }
  for (const [hash, symbol, why] of CONTROLS) {
    const hit = lib.lookup(hash);
    if (!hit) problems.push(`control hash ${hash} did not resolve (${why})`);
    else if (hit.hash !== hash) problems.push(`control hash ${hash} resolved to ${hit.hash} - lookup is matching a prefix`);
    else if (symbol && hit.symbol !== symbol) problems.push(`control hash ${hash} gave symbol ${JSON.stringify(hit.symbol)}, expected ${JSON.stringify(symbol)} - field slicing is wrong`);
    else if (!hit.offset) problems.push(`control hash ${hash} resolved but carries no offset - field slicing is wrong`);
  }
  if (lib.lookup(NEGATIVE_CONTROL)) {
    problems.push(`negative control ${NEGATIVE_CONTROL} resolved - lookup is matching hashes that are not there`);
  }
  if (!problems.length) return;

  console.error('FAIL: address-sweep self-check failed. NOTHING this run would report is trustworthy.');
  console.error('  what:');
  for (const p of problems) console.error(`         - ${p}`);
  console.error(`  where: ${LIB_PATH}`);
  console.error('  fix:   the library PARSER is the suspect, not the game. Cross-check from a shell:');
  console.error(`           grep -o '${HASH_MARKER}' cyberpunk2077_addresses.json | wc -l`);
  console.error(`           grep -c '${HASH_MARKER}1247874916"' cyberpunk2077_addresses.json`);
  console.error('         If the shell finds them and this tool does not, fix indexLibrary() - see');
  console.error('         THE PARSER TRAP at the top of this file for the failure that already');
  console.error('         happened once (a backtracking symbol regex matching 76 of 1,007,628).');
  process.exit(2);
}

// ------------------------------------------------------------- collect source hashes

function walk(dir, exts, out = []) {
  let entries;
  try { entries = fs.readdirSync(dir, { withFileTypes: true }); } catch { return out; }
  for (const e of entries) {
    const p = path.join(dir, e.name);
    if (e.isDirectory()) {
      if (e.name === '.git' || e.name === 'build' || e.name === 'node_modules') continue;
      walk(p, exts, out);
    } else if (exts.some((x) => e.name.endsWith(x))) {
      out.push(p);
    }
  }
  return out;
}

// RED4ext::Detail::AddressHashes::<Name> = <value>; - several vendored copies of the SDK each
// carry one of these headers and they are not guaranteed identical, so every copy is parsed
// and a disagreement is recorded rather than silently resolved. Values appear as hex
// (0xABCD1234) and as decimal (1234UL).
function indexAddressHashConstants(root) {
  const headers = [
    path.join(root, 'vendor', 'RED4ext.SDK', 'include', 'RED4ext', 'Detail', 'AddressHashes.hpp'),
    path.join(root, 'vendor', 'Codeware', 'vendor', 'RED4ext.SDK', 'include', 'RED4ext', 'Detail', 'AddressHashes.hpp'),
    path.join(root, 'vendor', 'ArchiveXL', 'vendor', 'RED4ext.SDK', 'include', 'RED4ext', 'Detail', 'AddressHashes.hpp'),
    path.join(root, 'vendor', 'TweakXL', 'vendor', 'RED4ext.SDK', 'include', 'RED4ext', 'Detail', 'AddressHashes.hpp'),
  ];
  const consts = new Map(); // name -> { hash, header, conflict? }
  for (const h of headers) {
    let text;
    try { text = fs.readFileSync(h, 'utf8'); } catch { continue; }
    const RE = /constexpr\s+(?:std::)?u?int32_t\s+([A-Za-z_][A-Za-z_0-9]*)\s*=\s*(0[xX][0-9a-fA-F]+|\d+)\s*U?L?\s*;/g;
    let m;
    while ((m = RE.exec(text)) !== null) {
      const name = m[1];
      const hash = BigInt(m[2]).toString();
      const prior = consts.get(name);
      if (!prior) consts.set(name, { hash, header: path.relative(root, h) });
      else if (prior.hash !== hash) prior.conflict = (prior.conflict || []).concat(`${hash} in ${path.relative(root, h)}`);
    }
  }
  return consts;
}

const OUR_ROOTS = ['code/client', 'code/server'];
const VENDOR_ROOTS = ['vendor/RED4ext.SDK', 'vendor/Codeware', 'vendor/ArchiveXL', 'vendor/TweakXL'];

function collectReferences(root, consts, includeVendor) {
  const refs = new Map(); // hash -> { hash, kind, sites, names, vendor }

  const add = (hash, kind, site, name, vendor) => {
    let r = refs.get(hash);
    if (!r) refs.set(hash, (r = { hash, kind, sites: [], names: new Set(), vendor: true }));
    // A hash used both as an address and as a vtable offset would be a bug; keep both claims
    // visible rather than letting whichever was seen first win.
    if (r.kind !== kind) r.kind = `${r.kind}+${kind}`;
    r.sites.push(site);
    if (name) r.names.add(name);
    if (!vendor) r.vendor = false; // ours if ANY reference is ours
  };

  const RAWFUNC = /\b(RawFunc|RawVFunc)\s*<\s*(\d+)\s*U?L?\s*[,>]/g;
  // Hashes resolved through a guard instead of Core::RawFunc, i.e. ones we KNOW are dead and
  // have deliberately made non-fatal. They must stay in the sweep: a guarded hash still means
  // a feature is silently degraded, and if a patch ever restores one we want to be told so the
  // guard can come out. Convention is `constexpr uint32_t kHash_<Name> = <N>UL;`.
  const GUARDED = /\bk?Hash_([A-Za-z_][A-Za-z_0-9]*)\s*=\s*(\d+)\s*U?L?\s*;/g;
  const RELOC = /\bUniversal(Reloc(?:Ptr|Func|Vtbl))\s*<[^;{}]*?>\s*[A-Za-z_][A-Za-z_0-9]*\s*\(\s*(\d+)\s*U?L?\s*\)/g;
  const CONSTREF = /AddressHashes::([A-Za-z_][A-Za-z_0-9]*)/g;
  const COMMENTED = /^\s*(\/\/|\*)/;

  const roots = includeVendor ? [...OUR_ROOTS, ...VENDOR_ROOTS] : OUR_ROOTS;
  for (const rel of roots) {
    const vendor = VENDOR_ROOTS.includes(rel);
    for (const f of walk(path.join(root, rel), ['.cpp', '.hpp', '.h', '.inl'])) {
      const lines = fs.readFileSync(f, 'utf8').split(/\r?\n/);
      lines.forEach((line, i) => {
        const site = `${path.relative(root, f).replace(/\\/g, '/')}:${i + 1}`;
        const tagged = COMMENTED.test(line) ? `${site} [commented out]` : site;
        let m;
        RAWFUNC.lastIndex = 0;
        while ((m = RAWFUNC.exec(line)) !== null) {
          add(m[2], m[1] === 'RawVFunc' ? 'vtable-offset' : 'address', tagged, declaredName(line), vendor);
        }
        GUARDED.lastIndex = 0;
        while ((m = GUARDED.exec(line)) !== null) {
          add(m[2], 'guarded', tagged, m[1], vendor);
        }
        RELOC.lastIndex = 0;
        while ((m = RELOC.exec(line)) !== null) {
          add(m[2], m[1] === 'RelocVtbl' ? 'vtable' : m[1] === 'RelocPtr' ? 'data-pointer' : 'address', tagged, declaredName(line), vendor);
        }
        if (COMMENTED.test(line)) return;
        CONSTREF.lastIndex = 0;
        while ((m = CONSTREF.exec(line)) !== null) {
          const c = consts.get(m[1]);
          if (c) add(c.hash, 'sdk-constant', site, m[1], vendor);
        }
      });
    }
  }

  // Second pass: CALL sites, which are what liveness actually turns on.
  //
  // Core::RawFunc resolves LAZILY, on first call (code/client/Core/Raw.hpp:58). A declaration
  // that nothing ever invokes therefore never resolves and never kills anything, however dead
  // its hash is. Judging liveness from whether the DECLARATION is commented out - which is
  // what the first cut of this tool did - calls three harmless dead declarations fatal and
  // sends somebody reverse-engineering functions nobody calls. So: find the identifier each
  // hash is bound to, then look for `name(` anywhere other than its own declaration.
  const declLines = new Set();
  for (const r of refs.values()) for (const s of r.sites) declLines.add(s.replace(' [commented out]', ''));

  const byName = new Map(); // declared name -> [ref, ...]
  for (const r of refs.values()) {
    for (const n of r.names) {
      let list = byName.get(n);
      if (!list) byName.set(n, (list = []));
      list.push(r);
      r.callSites = r.callSites || [];
    }
  }
  if (byName.size) {
    const CALL = new RegExp(`\\b(${[...byName.keys()].map((n) => n.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')).join('|')})\\s*\\(`, 'g');
    for (const rel of roots) {
      for (const f of walk(path.join(root, rel), ['.cpp', '.hpp', '.h', '.inl'])) {
        const lines = fs.readFileSync(f, 'utf8').split(/\r?\n/);
        lines.forEach((line, i) => {
          if (COMMENTED.test(line)) return;
          const site = `${path.relative(root, f).replace(/\\/g, '/')}:${i + 1}`;
          if (declLines.has(site)) return; // the declaration itself is not a call
          let m;
          CALL.lastIndex = 0;
          while ((m = CALL.exec(line)) !== null) {
            for (const r of byName.get(m[1]) || []) if (!r.callSites.includes(site)) r.callSites.push(site);
          }
        });
      }
    }
  }
  return refs;
}

// Best-effort: the identifier a RawFunc is bound to, i.e. our own name for the symbol.
function declaredName(line) {
  let m = /\b(?:constexpr\s+)?auto\s+([A-Za-z_][A-Za-z_0-9]*)\s*=/.exec(line);
  if (m) return m[1];
  m = />\s*([A-Za-z_][A-Za-z_0-9]*)\s*;/.exec(line);
  if (m) return m[1];
  m = /\b([A-Za-z_][A-Za-z_0-9]*)\s*\(\s*\d+\s*U?L?\s*\)/.exec(line);
  return m ? m[1] : null;
}

// --------------------------------------------------------------------------- lookups

const lib = openLibrary(LIB_PATH);
selfCheck(lib);

if (opt('hash')) {
  const raw = opt('hash').trim().replace(/UL?$/i, '');
  const key = /^0x/i.test(raw) ? BigInt(raw).toString() : raw;
  const hit = lib.lookup(key);
  console.log(hit ? `${key}  PRESENT  ${hit.symbol}  @ ${hit.offset}` : `${key}  MISSING from ${path.basename(LIB_PATH)}`);
  process.exit(hit ? 0 : 1);
}

const findRe = opt('find-re') ? new RegExp(opt('find-re')) : null;
const findSub = opt('find');
if (findRe || findSub) {
  const limit = Number(opt('limit', '200'));
  const hits = findRe ? lib.findSymbolRe(findRe, limit + 1) : lib.findSymbol(findSub, limit + 1);
  hits.sort((a, b) => (a.symbol || '').localeCompare(b.symbol || '') || a.hash.localeCompare(b.hash));
  const shown = hits.slice(0, limit);
  console.log(`${hits.length > limit ? `${limit}+` : hits.length} symbol(s) match in ${path.basename(LIB_PATH)} (${lib.timestamp}, ${lib.entries} entries)`);
  for (const h of shown) console.log(`  ${h.hash.padStart(10)}  ${h.offset}  ${h.symbol}`);
  if (hits.length > limit) console.log(`  ... more than ${limit} matches (--limit N to widen)`);
  process.exit(hits.length ? 0 : 1);
}

// ---------------------------------------------------------------------------- sweep

const includeVendor = flag('include-vendor');
const consts = indexAddressHashConstants(REPO_ROOT);
const refs = collectReferences(REPO_ROOT, consts, includeVendor);

const rows = [...refs.values()].map((r) => {
  const hit = lib.lookup(r.hash);
  return {
    hash: r.hash,
    kind: r.kind,
    ourName: [...r.names].join(' / ') || '(unnamed)',
    vendor: r.vendor,
    present: Boolean(hit),
    symbol: hit ? hit.symbol : null,
    offset: hit ? hit.offset : null,
    // An SDK constant has no identifier of ours to search for, so a reference IS a call for
    // those; for our own RawFuncs, only an actual invocation counts.
    callSites: r.kind === 'sdk-constant'
      ? r.sites.filter((s) => !s.endsWith('[commented out]'))
      : (r.callSites || []),
    sites: r.sites,
  };
});
rows.sort((a, b) => Number(a.vendor) - Number(b.vendor) || Number(a.present) - Number(b.present) || a.ourName.localeCompare(b.ourName));

const ours = rows.filter((r) => !r.vendor);
const vendored = rows.filter((r) => r.vendor);
// A guarded hash is one we already know is dead and have deliberately made non-fatal, so it
// does not fail the gate - it is reported separately, because a gate that is permanently red
// stops being read. An UNGUARDED missing hash is the thing that kills the game.
const missingOurs = ours.filter((r) => !r.present && r.kind !== 'guarded');
const missingOursLive = missingOurs.filter((r) => r.callSites.length > 0);
const guardedMissing = ours.filter((r) => !r.present && r.kind === 'guarded');
// A guard whose hash came BACK is news: the guard can go, and so can the degraded behaviour.
const guardedRestored = ours.filter((r) => r.present && r.kind === 'guarded');
const missingVendor = vendored.filter((r) => !r.present);

if (flag('json')) {
  console.log(JSON.stringify({
    library: LIB_PATH,
    linkerMapTimestamp: lib.timestamp,
    libraryEntries: lib.entries,
    selfCheck: 'passed',
    ourReferenced: ours.length,
    ourMissing: missingOurs.length,
    ourMissingOnLivePaths: missingOursLive.length,
    guardedMissing: guardedMissing.length,
    guardedRestored: guardedRestored.length,
    vendorReferenced: vendored.length,
    vendorMissing: missingVendor.length,
    rows,
  }, null, 2));
  process.exit(missingOurs.length ? 1 : 0);
}

console.log('address-sweep');
console.log(`  library   : ${LIB_PATH}`);
console.log(`  linker map: ${lib.timestamp}`);
console.log(`  entries   : ${lib.entries}`);
console.log(`  self-check: passed (${CONTROLS.map(([h]) => h).join(', ')} all present)`);
console.log(`  scope     : ${OUR_ROOTS.join(', ')}${includeVendor ? ' + vendored upstream' : '  (vendored upstream excluded; --include-vendor to add)'}`);
console.log(`  referenced: ${ours.length} distinct hash(es) in our code${includeVendor ? `, ${vendored.length} vendor-only` : ''}`);
console.log('');

const pad = (s, n) => String(s).padEnd(n);
const quiet = flag('quiet');

function table(title, list) {
  if (!list.length) return;
  console.log(title);
  console.log(`  ${pad('HASH', 11)} ${pad('STATUS', 8)} ${pad('KIND', 14)} ${pad('OUR NAME', 40)} LIBRARY SYMBOL`);
  for (const r of list) {
    console.log(`  ${pad(r.hash, 11)} ${pad(r.present ? 'present' : 'MISSING', 8)} ${pad(r.kind, 14)} ${pad(r.ourName.slice(0, 40), 40)} ${r.symbol ?? '-'}`);
  }
  console.log('');
}

table('OUR CODE', quiet ? missingOurs : ours);
if (includeVendor) table('VENDORED UPSTREAM (not ours to fix; an SDK bump, not a patch break)', quiet ? missingVendor : vendored);

// Known-dead and contained. Listed every run, because "guarded" means a feature is quietly
// degraded, not that the problem went away.
if (guardedMissing.length) {
  console.log(`GUARDED: ${guardedMissing.length} hash(es) are dead but non-fatal - resolved through a null check`);
  console.log('         rather than Core::RawFunc, so the feature degrades instead of the game dying.');
  console.log('         These do NOT fail this check. They are still broken features:');
  for (const r of guardedMissing) {
    console.log(`           ${r.hash}  ${r.ourName}`);
    for (const s of r.sites) console.log(`               ${s}`);
  }
  console.log('');
}

if (guardedRestored.length) {
  console.log(`NEWS: ${guardedRestored.length} guarded hash(es) RESOLVE again on this install:`);
  for (const r of guardedRestored) console.log(`        ${r.hash}  ${r.ourName}  ->  ${r.symbol ?? '(unnamed entry)'}`);
  console.log('      A patch has restored them. Drop the guard and the degraded behaviour with it.');
  console.log('');
}

if (missingOurs.length === 0) {
  console.log(`OK: all ${ours.length - guardedMissing.length} unguarded hashes our code references resolve against this install.`);
  if (guardedMissing.length) console.log(`     ${guardedMissing.length} guarded hash(es) remain dead - see above; these are known, contained, and still unfixed.`);
  if (missingVendor.length) console.log(`     (${missingVendor.length} vendored upstream hash(es) are missing - see above.)`);
  process.exit(0);
}

console.log(`FAIL: ${missingOurs.length} hash(es) our code references are MISSING from this address library.`);
console.log('  what:  RED4ext resolves these lazily; an unresolved hash does NOT fail at startup.');
console.log('         vendor/RED4ext.SDK/include/RED4ext/Relocation-inl.hpp:56-64 shows a MessageBox');
console.log('         and TerminateProcess - the game dies the first time one of these paths runs.');
console.log('  where:');
for (const r of missingOurs) {
  const tag = r.callSites.length ? 'LIVE CALL PATH - KILLS THE GAME' : 'declared only, never called - harmless until something calls it';
  console.log(`    ${r.hash}  ${r.ourName}  [${tag}]`);
  for (const s of r.sites) console.log(`        declared  ${s}`);
  for (const s of r.callSites) console.log(`        CALLED    ${s}`);
}
console.log('  fix:   per hash, either (a) call the function through RTTI instead of a raw address');
console.log('         (the only approach that survives a patch - see NAMES ARE ALMOST ALL MISSING');
console.log('         at the top of this file for why a replacement hash cannot be looked up), or');
console.log('         (b) delete the declaration if nothing calls it.');
console.log('');
console.log(`  ${missingOursLive.length} of ${missingOurs.length} are reachable from live code.`);
if (missingVendor.length) console.log(`  ${missingVendor.length} vendored upstream hash(es) are also missing - those need an SDK bump.`);
process.exit(1);
