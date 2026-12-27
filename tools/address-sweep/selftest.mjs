#!/usr/bin/env node
// Selftest for the address-library reader.
//
// The first cut of sweep.mjs used a symbol regex with a nested alternation, which backtracked
// out inside V8 and matched 76 of 1,007,628 entries. It then reported core RED4ext symbols as
// absent - with no error, no warning and a confident verdict. Every case below exists because
// it would have caught that, or a near relative of it.
//
//   node tools/address-sweep/selftest.mjs            # fixtures + the installed library
//   node tools/address-sweep/selftest.mjs --fixtures # fixtures only, no game needed
//
// Exit 0 = all passed, 1 = a failure (each prints what / where / fix).

import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import process from 'node:process';
import { openLibrary } from './library.mjs';

let failures = 0;
const results = [];

function check(name, got, want, fix) {
  const ok = JSON.stringify(got) === JSON.stringify(want);
  if (!ok) failures++;
  results.push({ ok, name, got, want, fix });
}

// --------------------------------------------------------------------------- fixtures

const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'address-sweep-selftest-'));
const fixture = (name, body) => {
  const p = path.join(tmp, `${name}.json`);
  fs.writeFileSync(p, body, 'latin1');
  return p;
};

const entry = (hash, symbol, offset) =>
  `{"hash": "${hash}","secondary hash": "${'ab'.repeat(32)}"${symbol === null ? '' : `,"symbol": "${symbol}"`},"offset": "${offset}"}`;

const doc = (entries) =>
  `{"Linker map timestamp": "deadbeef (Mon Nov 30 20:32:24 2026)","Preferred load address": "0000000140000000","Code constant offset": "1000","Addresses": [${entries.join(',')}]}`;

// 1. A named entry parses, and both fields come back.
{
  const lib = openLibrary(fixture('named', doc([entry('111', 'GpuApi::Present', '0001:038fb200')])));
  const hit = lib.lookup('111');
  check('named entry: symbol', hit && hit.symbol, 'GpuApi::Present', 'field slicing in openLibrary');
  check('named entry: offset', hit && hit.offset, '0001:038fb200', 'field slicing in openLibrary');
}

// 2. THE ONE THAT MATTERED. The symbol field is OPTIONAL - only 76 of the real library's
//    1,007,628 entries have one. An unnamed entry must still resolve as PRESENT; treating
//    "no symbol" as "no entry" is exactly the bug that reported CRTTISystem::Get missing.
{
  const lib = openLibrary(fixture('unnamed', doc([
    entry('222', null, '0001:002a1140'),
    entry('333', null, '0001:002a1150'),
    entry('444', 'rtti::ClassType::CreateObject', '0001:002fdb60'),
  ])));
  check('unnamed entries count', lib.entries, 3, 'the marker scan is skipping entries without a symbol');
  check('unnamed entry resolves', Boolean(lib.lookup('222')), true, 'lookup must not require a symbol field');
  check('unnamed entry symbol is null', lib.lookup('222').symbol, null, 'an absent symbol must not be invented');
  check('unnamed entry offset', lib.lookup('222').offset, '0001:002a1140', 'offset must be read without a symbol present');
  check('named entry among unnamed', lib.lookup('444').symbol, 'rtti::ClassType::CreateObject', 'field slicing across mixed entries');
}

// 3. '"secondary hash": "' must not be mistaken for a primary-hash marker: it would double
//    every count and let a sha256 be looked up as though it were an address hash.
{
  const lib = openLibrary(fixture('secondary', doc([entry('555', 'a', '0001:1'), entry('666', null, '0001:2')])));
  check('secondary hash not counted', lib.entries, 2, "the marker must be '\"hash\": \"', quote included");
  check('secondary hash not looked up', lib.lookup('ab'.repeat(32)), null, 'lookup is matching the secondary hash field');
}

// 4. Prefix collision: a lookup for 123 must not match 1234, or a dead hash reads as present.
{
  const lib = openLibrary(fixture('prefix', doc([entry('1234', 'Long', '0001:1')])));
  check('prefix does not match', lib.lookup('123'), null, 'lookup must include the closing quote');
  check('exact still matches', lib.lookup('1234').symbol, 'Long', 'exact lookup broken');
  check('suffix does not match', lib.lookup('234'), null, 'lookup must anchor on the marker');
}

// 5. A symbol containing a comma, a brace and a quote must not derail the scan. Terminating
//    the symbol at the offset marker rather than the next quote is what makes this work.
{
  const nasty = 'ns::fn<a,b>::op(int, char*){}\\"q\\"';
  const lib = openLibrary(fixture('nasty', doc([entry('777', nasty, '0001:3'), entry('888', null, '0001:4')])));
  check('awkward symbol: next entry survives', Boolean(lib.lookup('888')), true, 'the record window is being overrun');
  check('awkward symbol: count', lib.entries, 2, 'the record window is being overrun');
}

// 6. Search finds a named symbol, and finds nothing for an unnamed one.
{
  const lib = openLibrary(fixture('search', doc([
    entry('901', 'spawn::Set::SpawnObject', '0001:5'),
    entry('902', 'spawn::Set::DespawnObject', '0001:6'),
    entry('903', null, '0001:7'),
  ])));
  check('find substring', lib.findSymbol('spawn::Set::', 10).map((r) => r.hash).sort(), ['901', '902'], 'findSymbol');
  check('find regex', lib.findSymbolRe(/Despawn/, 10).map((r) => r.hash), ['902'], 'findSymbolRe');
  check('find misses unnamed', lib.findSymbol('903', 10).length, 0, 'findSymbol must search symbols, not hashes');
}

// 7. An empty library must not look like a healthy one.
{
  const lib = openLibrary(fixture('empty', doc([])));
  check('empty library entries', lib.entries, 0, 'the entry count must be able to reach zero');
  check('empty library lookup', lib.lookup('111'), null, 'lookup on an empty library');
}

fs.rmSync(tmp, { recursive: true, force: true });

// ------------------------------------------------- the installed library, if there is one

if (!process.argv.includes('--fixtures')) {
  const LIB = process.env.CP2077_ADDRESSES
    || 'C:/Program Files (x86)/Steam/steamapps/common/Cyberpunk 2077/bin/x64/cyberpunk2077_addresses.json';
  if (!fs.existsSync(LIB)) {
    results.push({ ok: true, name: `installed library not found, skipped (${LIB})`, got: 'skipped', want: 'skipped' });
  } else {
    const lib = openLibrary(LIB);
    // Shell cross-check these two:
    //   grep -o '"hash": "' cyberpunk2077_addresses.json | wc -l
    //   grep -o '"symbol": "' cyberpunk2077_addresses.json | wc -l
    check('installed: entry count is plausible', lib.entries > 500000, true,
          'the reader is seeing a fraction of the file - cross-check with grep -o');
    check('installed: CRTTISystem::Get present', Boolean(lib.lookup('1247874916')), true,
          'no RED4ext mod could load if this were really absent - suspect the reader');
    check('installed: CNamePool::Get present', Boolean(lib.lookup('1759447004')), true,
          'no RED4ext mod could load if this were really absent - suspect the reader');
    check('installed: GpuApi::Present named', lib.lookup('2468877568')?.symbol, 'GpuApi::Present',
          'field slicing against the real file');
    check('installed: bogus hash absent', lib.lookup('99999999999'), null,
          'lookup is matching hashes that are not in the file');
    // The eight our client declares, as measured on 2.51. If a future patch restores one this
    // fails LOUDLY, which is the point - that is news, not a bug.
    const DEAD_ON_251 = ['2710710832', '1934369954', '3029088864', '4039776020', '1585713002',
                         '394336209', '1337337421', '523315084'];
    const stillDead = DEAD_ON_251.filter((h) => !lib.lookup(h));
    check('installed: the 8 hashes dead on 2.51 are still absent', stillDead.length, 8,
          `${DEAD_ON_251.length - stillDead.length} of them now RESOLVE. If the game was patched that is good news: re-run the sweep and update this list. If the game was NOT patched, the reader is wrong.`);
  }
}

// ----------------------------------------------------------------------------- report

for (const r of results) {
  console.log(`${r.ok ? 'pass' : 'FAIL'}  ${r.name}`);
  if (!r.ok) {
    console.log(`        what:  got ${JSON.stringify(r.got)}, expected ${JSON.stringify(r.want)}`);
    console.log(`        where: tools/address-sweep/library.mjs`);
    console.log(`        fix:   ${r.fix}`);
  }
}
console.log('');
console.log(`${results.length - failures}/${results.length} passed`);
process.exit(failures ? 1 : 0);
