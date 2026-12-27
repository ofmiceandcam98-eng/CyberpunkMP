// Address-library reader for cyberpunk2077_addresses.json. Split out of sweep.mjs so the
// parser can be exercised by selftest.mjs against fixtures - the bug this file's comments
// describe shipped a confident, wrong verdict, and a fixture test is what catches that class
// of error. See sweep.mjs for the full background.

import fs from 'node:fs';

// ------------------------------------------------------- index the address library
//
// Entries are found by scanning for the primary-hash marker. '"hash": "' cannot collide with
// '"secondary hash": "' because the character before `hash` there is a space, not a quote.
// Each record then runs from its own marker to the next one, and symbol/offset are sliced out
// of that window - so a symbol containing a comma, a brace or an escaped quote cannot throw
// the scan off, and nothing in the hot loop can backtrack.

const HASH_MARKER = '"hash": "';
const SYMBOL_MARKER = '"symbol": "';
const OFFSET_MARKER = '"offset": "';

// Buffer#indexOf (memmem in C++), never String#indexOf, and NEVER a full million-entry index.
// Two measurements drove this shape:
//   - String#indexOf over the same scan on a 134 MB one-byte string ran for minutes;
//     Buffer#indexOf counts all 1,007,628 markers in ~0.3 s.
//   - Materialising every record into Maps (1M keys, 2M strings, 1M arrays) ran for minutes
//     again on GC alone - and the sweep only ever asks about ~40 hashes.
// So the sweep does TARGETED exact-match lookups: one memmem per hash it cares about, ~30 ms
// each. Symbol search does the same thing from the other end. Nothing walks every record.
const B_HASH = Buffer.from(HASH_MARKER, 'latin1');
const B_SYMBOL = Buffer.from(SYMBOL_MARKER, 'latin1');
const B_OFFSET = Buffer.from(OFFSET_MARKER, 'latin1');
const QUOTE = 0x22;

function openLibrary(file) {
  const buf = fs.readFileSync(file);

  const tsMatch = /"Linker map timestamp":\s*"([^"]*)"/.exec(buf.toString('latin1', 0, 4096));
  const timestamp = tsMatch ? tsMatch[1] : 'unknown';

  // Entry count, measured exactly the way the shell cross-check measures it
  // (grep -o '"hash": "' | wc -l -> 1007628 on 2.51). '"hash": "' cannot collide with
  // '"secondary hash": "': the byte before `hash` there is a space, not a quote.
  let entries = 0;
  for (let i = buf.indexOf(B_HASH, 0); i !== -1; i = buf.indexOf(B_HASH, i + B_HASH.length)) entries++;

  // Reads one record, given the index of its '"hash": "' marker. The record runs from its own
  // marker to the next one, so no field can be read out of a neighbouring record.
  const readAt = (at) => {
    const next = buf.indexOf(B_HASH, at + B_HASH.length);
    const end = next === -1 ? buf.length : next;
    const hs = at + B_HASH.length;
    const he = buf.indexOf(QUOTE, hs);
    if (he === -1 || he > end) return null;

    let symbol = null;
    let offset = null;
    const om = buf.indexOf(B_OFFSET, he);
    const sm = buf.indexOf(B_SYMBOL, he);
    if (sm !== -1 && sm < end) {
      const ss = sm + B_SYMBOL.length;
      // Layout is  "symbol": "SYM","offset": "..."  - the symbol's closing quote sits two
      // bytes before the offset marker. Terminating there rather than on the next quote is
      // what lets a symbol containing a quote or a comma parse correctly.
      const se = om !== -1 && om <= end && om - 2 >= ss ? om - 2 : buf.indexOf(QUOTE, ss);
      if (se > ss) symbol = buf.toString('latin1', ss, se);
    }
    if (om !== -1 && om < end) {
      const os = om + B_OFFSET.length;
      const oe = buf.indexOf(QUOTE, os);
      if (oe !== -1 && oe <= end) offset = buf.toString('latin1', os, oe);
    }
    return { hash: buf.toString('latin1', hs, he), symbol, offset, at };
  };

  // Exact match on the full hash string, closing quote included, so 123 cannot match 1234.
  const lookup = (hash) => {
    const at = buf.indexOf(Buffer.from(`${HASH_MARKER}${hash}"`, 'latin1'), 0);
    return at === -1 ? null : readAt(at);
  };

  // Symbol substring search, from the other end: find the needle in the raw bytes, then walk
  // back to the record it sits in. Hits are few, so this stays cheap.
  const findSymbol = (needle, limit) => {
    const nb = Buffer.from(needle, 'latin1');
    const out = [];
    const seen = new Set();
    let i = buf.indexOf(nb, 0);
    while (i !== -1 && out.length < limit) {
      const start = buf.lastIndexOf(B_HASH, i);
      if (start !== -1 && !seen.has(start)) {
        seen.add(start);
        const rec = readAt(start);
        // Only count it if the needle really landed in the symbol field - a hex "secondary
        // hash" or an offset can contain the same bytes.
        if (rec && rec.symbol && rec.symbol.includes(needle)) out.push(rec);
      }
      i = buf.indexOf(nb, i + 1);
    }
    return out;
  };

  // Regex over symbols. This one DOES have to look at every record, so it is deliberately not
  // on any hot path - it exists for hunting a renamed symbol, which is a once-per-patch job.
  const findSymbolRe = (re, limit) => {
    const out = [];
    let i = buf.indexOf(B_SYMBOL, 0);
    while (i !== -1 && out.length < limit) {
      const ss = i + B_SYMBOL.length;
      const om = buf.indexOf(B_OFFSET, ss);
      const se = om !== -1 && om - 2 >= ss ? om - 2 : buf.indexOf(QUOTE, ss);
      const symbol = se > ss ? buf.toString('latin1', ss, se) : '';
      if (symbol && re.test(symbol)) {
        const start = buf.lastIndexOf(B_HASH, i);
        const rec = start === -1 ? null : readAt(start);
        if (rec) out.push(rec);
      }
      i = om === -1 ? -1 : buf.indexOf(B_SYMBOL, om);
    }
    return out;
  };

  return { timestamp, entries, lookup, findSymbol, findSymbolRe };
}

export { openLibrary, HASH_MARKER, SYMBOL_MARKER, OFFSET_MARKER };
