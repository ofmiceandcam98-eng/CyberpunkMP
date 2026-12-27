/**
 * peversion.js - what version a Windows binary on disk SAYS it is.
 *
 * Pure, Electron-free, and deliberately free of any child process, so
 * peversion.selftest.mjs can aim it at real DLLs and at synthetic buffers under plain
 * node. The launcher already had a version probe - readGameProductVersion in main.js -
 * and it shells out to PowerShell for every single file. That is ~300ms of process
 * startup per binary, it needs PowerShell to exist and be allowed to run, and it
 * returns null on any failure, which every caller correctly treats as "do not block".
 * Six prerequisites behind that probe is six chances to silently learn nothing.
 *
 * This reads the bytes instead. Measured 2026-12-26 against
 * (Get-Item $p).VersionInfo on all five installed frameworks plus the 87MB game exe:
 * identical answers, 0.33s for the lot.
 *
 * WHY THE STRING TABLE AND NOT VS_FIXEDFILEINFO. The fixed struct packs each version
 * field into 16 bits. The ArchiveXL installed here reports FileVersion
 * "1.28.6.2612081749" - a date-time build stamp that does not fit in a word, so it
 * cannot be coming from that struct and is not readable there. .NET's
 * FileVersionInfo.FileVersion reads the StringFileInfo table, which is why PowerShell
 * agrees with this and would not have agreed with a fixed-struct reader.
 */

import { readFileSync } from 'node:fs'

/** "VS_VERSION_INFO" as it appears in the resource: UTF-16LE, NUL-terminated. */
const VERSION_INFO_ANCHOR = utf16z('VS_VERSION_INFO')

function utf16z (aText) {
  const bytes = Buffer.alloc(aText.length * 2 + 2) // zero-filled: the NUL comes free
  bytes.write(aText, 0, 'utf16le')
  return bytes
}

/**
 * The UTF-16LE string that follows `aKey` inside the version resource.
 *
 * ANCHORED AT VS_VERSION_INFO ON PURPOSE. A bare search for "FileVersion" across a
 * whole binary is a search across 87MB of someone else's data, and a match in the
 * middle of a resource blob or a compiled string literal would be read as the answer
 * with no way to tell. Every key of a version resource sits after that marker, so
 * starting there is both faster and the only way the result can be trusted.
 *
 * Returns null when the key is absent - which is a real and common answer, not an
 * error: our own CyberpunkMP.dll carries no version resource at all (measured
 * 2026-12-26), and neither does scc.exe.
 */
export function readVersionKey (aBuffer, aKey) {
  const anchor = aBuffer.indexOf(VERSION_INFO_ANCHOR)
  if (anchor < 0) return null

  const needle = utf16z(aKey)

  // A key may legitimately appear more than once - one StringFileInfo block per
  // translation - so keep looking until one of them yields something version-shaped
  // rather than trusting the first hit.
  let from = anchor

  for (let guard = 0; guard < 16; guard++) {
    const at = aBuffer.indexOf(needle, from)
    if (at < 0) return null

    const value = readStringAfter(aBuffer, at + needle.length)
    if (value) return value

    from = at + needle.length
  }

  return null
}

/**
 * Reads the String struct's value, which starts after the key's NUL and the padding
 * that aligns it to a 32-bit boundary.
 *
 * The padding is skipped by walking over NUL words rather than by computing the
 * alignment, because the alignment is relative to the START OF THE RESOURCE and this
 * function only has a file offset. Walking cannot overshoot into the value: a UTF-16
 * string cannot begin with a NUL, so the first non-NUL word is the first character.
 */
function readStringAfter (aBuffer, aOffset) {
  let at = aOffset

  // Bounded so a buffer that is all zeroes from here on cannot walk the whole file.
  const padLimit = Math.min(aBuffer.length - 1, at + 8)
  while (at < padLimit && aBuffer.readUInt16LE(at) === 0) at += 2

  const codes = []
  while (at + 1 < aBuffer.length && codes.length < 256) {
    const code = aBuffer.readUInt16LE(at)
    if (code === 0) break
    codes.push(code)
    at += 2
  }

  if (codes.length === 0) return null
  return String.fromCharCode(...codes).trim() || null
}

/**
 * { fileVersion, productVersion } for a binary on disk, each possibly null.
 *
 * Never throws. A missing file, an unreadable one and one with no version resource are
 * all "I cannot tell you", and the callers in frameworkversions.js all treat that as a
 * reason to say nothing rather than a reason to accuse an install - a launcher that
 * blocks because its own probe failed is worse than the mismatch it was guarding.
 */
export function readVersionInfo (aFile) {
  let bytes
  try {
    bytes = readFileSync(aFile)
  } catch {
    return { fileVersion: null, productVersion: null, readable: false }
  }

  return {
    fileVersion: readVersionKey(bytes, 'FileVersion'),
    productVersion: readVersionKey(bytes, 'ProductVersion'),
    readable: true
  }
}

/**
 * Whether an installed version satisfies a required one, compared on as many
 * dotted fields as the REQUIREMENT declares.
 *
 * This rule is written from what the real files do. The manifest pins archive_xl at
 * "1.28.6"; the DLL on disk reports FileVersion "1.28.6.2612081749", because psiberx's
 * build appends a date-time stamp as a fourth field. Those are the same build. A plain
 * string compare calls them different and sends a player hunting for an upgrade that
 * does not exist, which is the failure mode that makes people stop reading warnings.
 *
 * Fields beyond the requirement's length are therefore ignored, and nothing else is:
 * "1.0.0-preview.22" against a required "0.5.32" is a mismatch on the first field and
 * is reported as one.
 */
export function versionSatisfies (aInstalled, aRequired) {
  if (!aInstalled || !aRequired) return null // cannot judge - not the same as "fine"

  const want = String(aRequired).trim().split('.')
  const have = String(aInstalled).trim().split('.')

  if (have.length < want.length) return false

  return want.every((field, i) => field === have[i])
}
