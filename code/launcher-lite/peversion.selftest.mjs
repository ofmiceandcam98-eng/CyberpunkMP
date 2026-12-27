/**
 * peversion.selftest.mjs - exercises peversion.js under plain node, no Electron.
 * Run with:  node peversion.selftest.mjs
 *
 * Two halves, deliberately.
 *
 * The synthetic half builds version resources byte by byte and covers the parser edges:
 * the padding, the anchor, a key that is absent, a second translation block.
 *
 * The LIVE half points the reader at the real binaries in the game install and compares
 * what it gets against the values measured with PowerShell's
 * (Get-Item $p).VersionInfo on 2026-12-26. That half is the whole reason this module
 * exists - a parser that agrees with its own fixtures and disagrees with Windows is
 * worse than no parser - and it SKIPS rather than fails when the game is not installed,
 * because this selftest has to pass on a build machine too.
 */

import { existsSync } from 'node:fs'
import path from 'node:path'

import { readVersionKey, readVersionInfo, versionSatisfies } from './peversion.js'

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
  ran++
  if (actual === expected) return
  failures++
  console.error(`  FAIL  ${what}\n        expected ${JSON.stringify(expected)}\n        actual   ${JSON.stringify(actual)}`)
}

function skip (what, why) {
  skipped++
  console.log(`  SKIP  ${what} - ${why}`)
}

/** UTF-16LE with its terminating NUL, the way the resource stores every string. */
function u16 (text) {
  const b = Buffer.alloc(text.length * 2 + 2)
  b.write(text, 0, 'utf16le')
  return b
}

/**
 * A minimal version resource: the anchor, then key/value pairs with the NUL padding a
 * real String struct carries between the key and its value.
 */
function resource (pairs, { anchor = true, lead = 0, pad = 2 } = {}) {
  const parts = [Buffer.alloc(lead)]
  if (anchor) parts.push(u16('VS_VERSION_INFO'))
  for (const [key, value] of pairs) {
    parts.push(u16(key), Buffer.alloc(pad), u16(value))
  }
  return Buffer.concat(parts)
}

console.log('peversion selftest')

// --------------------------------------------------------------------------
// The parser.
{
  const buf = resource([['FileVersion', '1.28.6.2612081749'], ['ProductVersion', '1.28.6']])
  equal('FileVersion is read', readVersionKey(buf, 'FileVersion'), '1.28.6.2612081749')
  equal('ProductVersion is read', readVersionKey(buf, 'ProductVersion'), '1.28.6')
  equal('a key that is not there is null', readVersionKey(buf, 'CompanyName'), null)
}
{
  // No padding at all between key and value - the walk must not eat the first char.
  const buf = resource([['FileVersion', '1.2.3']], { pad: 0 })
  equal('a value with no padding before it is read whole',
    readVersionKey(buf, 'FileVersion'), '1.2.3')
}
{
  // Six NUL bytes of padding, which is what a 4-byte alignment can produce.
  const buf = resource([['FileVersion', '1.2.3']], { pad: 6 })
  equal('a value behind six bytes of padding is read',
    readVersionKey(buf, 'FileVersion'), '1.2.3')
}
{
  const buf = resource([['FileVersion', '1.2.3']], { anchor: false })
  equal('without the VS_VERSION_INFO anchor nothing is read',
    readVersionKey(buf, 'FileVersion'), null)
}
{
  // THE ANCHOR'S PURPOSE: a plausible "FileVersion" earlier in the file, as a blob of
  // someone else's data would carry, must not be mistaken for the answer.
  const decoy = Buffer.concat([u16('FileVersion'), Buffer.alloc(2), u16('9.9.9')])
  const real = resource([['FileVersion', '1.2.3']])
  const buf = Buffer.concat([decoy, real])
  equal('a FileVersion before the anchor is ignored',
    readVersionKey(buf, 'FileVersion'), '1.2.3')
}
{
  // Two translation blocks, as a localized binary carries. Either answer is correct;
  // what must not happen is null.
  const buf = resource([
    ['FileVersion', '1.2.3'],
    ['FileVersion', '1.2.3']
  ])
  equal('a repeated key still yields a value', readVersionKey(buf, 'FileVersion'), '1.2.3')
}
{
  // A key whose value is empty - the resource exists but says nothing.
  const buf = Buffer.concat([u16('VS_VERSION_INFO'), u16('FileVersion'), Buffer.alloc(16)])
  equal('an empty value reads as null', readVersionKey(buf, 'FileVersion'), null)
}
{
  const buf = Buffer.alloc(0)
  equal('an empty buffer is null, not a throw', readVersionKey(buf, 'FileVersion'), null)
}

// --------------------------------------------------------------------------
// readVersionInfo's failure contract: never throws, says whether it could read.
{
  const missing = readVersionInfo(path.join('definitely', 'not', 'a', 'file.dll'))
  equal('a missing file is not readable', missing.readable, false)
  equal('and reports no file version', missing.fileVersion, null)
  equal('and reports no product version', missing.productVersion, null)
}
{
  // This source file itself: readable, and carrying no version resource. Both halves
  // matter - "readable but unversioned" is exactly what our own CyberpunkMP.dll is.
  const self = readVersionInfo(new URL('./peversion.js', import.meta.url).pathname.replace(/^\/(\w:)/, '$1'))
  equal('a readable file with no version resource still reads', self.readable, true)
  equal('and reports no version', self.fileVersion, null)
}

// --------------------------------------------------------------------------
// versionSatisfies - the comparison rule, written from what the real files do.
check('an exact match satisfies', versionSatisfies('1.28.6', '1.28.6') === true)
check('a build stamp appended to the required fields satisfies',
  versionSatisfies('1.28.6.2612081749', '1.28.6') === true)
check('a different patch field does not satisfy',
  versionSatisfies('1.28.5', '1.28.6') === false)
check('a different major field does not satisfy',
  versionSatisfies('1.0.0-preview.22', '0.5.32') === false)
check('fewer fields than required does not satisfy',
  versionSatisfies('1.28', '1.28.6') === false)
check('a required version with fewer fields matches the prefix',
  versionSatisfies('1.30.0', '1.30') === true)
check('an unknown installed version cannot be judged',
  versionSatisfies(null, '1.28.6') === null)
check('an unknown requirement cannot be judged',
  versionSatisfies('1.28.6', null) === null)
check('whitespace around either side is ignored',
  versionSatisfies('  1.28.6 ', ' 1.28.6 ') === true)

// --------------------------------------------------------------------------
// THE LIVE HALF. Measured against PowerShell on 2026-12-26; skipped off a game machine.
const GAME = 'C:\\Program Files (x86)\\Steam\\steamapps\\common\\Cyberpunk 2077'

// file -> [expected FileVersion, expected ProductVersion], exactly as
// (Get-Item $p).VersionInfo reported them.
const MEASURED = [
  ['bin\\x64\\winmm.dll', '1.30.0', '1.30.0'],
  ['red4ext\\plugins\\ArchiveXL\\ArchiveXL.dll', '1.28.6.2612081749', '1.28.6'],
  ['red4ext\\plugins\\TweakXL\\TweakXL.dll', '1.12.0.2612081740', '1.12.0'],
  // Codeware re-measured 2026-12-27 after updating 1.21.2 -> 1.23.0 on this machine, which is
  // the version that compiles under REDscript 1.0 (1.22.0 is where 2.51 support landed). This
  // fixture is a SNAPSHOT of one machine's installed files, so it breaks whenever a framework
  // there is updated - and that is the point: it is the only check that holds our PE parser
  // against what Windows actually reports, rather than against itself.
  ['red4ext\\plugins\\Codeware\\Codeware.dll', '1.23.0.122519', '1.23.0'],
  // input_loader's ProductVersion is the GAME version it targets, not its own. Pinned
  // here because that trap is what frameworkversions.js keys on.
  ['red4ext\\plugins\\input_loader\\input_loader.dll', '0.2.6', '2.50'],
  ['bin\\x64\\Cyberpunk2077.exe', '3.0.5832351', '2.51']
]

if (!existsSync(GAME)) {
  skip('the live binaries', 'Cyberpunk 2077 is not installed at the measured path')
} else {
  for (const [rel, wantFile, wantProduct] of MEASURED) {
    const full = path.join(GAME, rel)
    if (!existsSync(full)) {
      skip(rel, 'not installed on this machine')
      continue
    }
    const got = readVersionInfo(full)
    equal(`${rel} FileVersion matches what Windows reports`, got.fileVersion, wantFile)
    equal(`${rel} ProductVersion matches what Windows reports`, got.productVersion, wantProduct)
  }

  // Our own DLL: readable, and carrying nothing. This is why the launcher cannot
  // version-check itself from the binary and uses the .nco-version marker instead.
  const ours = path.join(GAME, 'red4ext\\plugins\\zzzCyberpunkMP\\CyberpunkMP.dll')
  if (existsSync(ours)) {
    const got = readVersionInfo(ours)
    equal('our own DLL is readable', got.readable, true)
    equal('our own DLL carries no FileVersion', got.fileVersion, null)
  } else {
    skip('CyberpunkMP.dll', 'the mod is not installed here')
  }
}

console.log(`peversion selftest: ${ran - failures}/${ran} passed` +
            (skipped ? `, ${skipped} skipped` : ''))
process.exit(failures === 0 ? 0 : 1)
