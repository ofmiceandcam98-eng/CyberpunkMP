/**
 * red4extlog.js - what the loader actually did, last time the game ran.
 *
 * Pure and Electron-free so red4extlog.selftest.mjs can aim it at a temp tree.
 *
 * installhealth.js answers "has RED4ext been TOLD to skip us", by reading the ignore
 * list out of its config. That catches the OPEN//77 case and nothing else, because it
 * reads an instruction rather than an outcome. There is a second, quieter failure with
 * the same symptom: the plugin is on disk, it is not ignored, RED4ext picks it up - and
 * then does not load it. A DLL built against a different game build refuses its own
 * init and says so in one line of a log nobody opens.
 *
 * The loader log separates the two, and it is the only thing that can. On this machine,
 * 2026-12-26, red4ext-2026-12-26-15-32-28.log reads:
 *
 *   RED4ext (v1.30.0+master.c52c8d8.20261208T143741Z) is initializing...
 *   Product version: 2.51
 *   Loading plugin from '...\ArchiveXL\ArchiveXL.dll'...
 *   ArchiveXL (version: 1.28.6, author(s): psiberx) has been loaded
 *   Loading plugin from '...\Open77\GameNetworkingSockets.dll'...
 *   Loading plugin from '...\Open77\Open77.dll'...
 *   Open77 (version: 0.0.1, author(s): Open77 contributors) has been loaded
 *   Loading plugin from '...\TweakXL\TweakXL.dll'...
 *   TweakXL (version: 1.12.0, author(s): psiberx) has been loaded
 *   3 plugin(s) loaded
 *
 * Codeware, input_loader and zzzCyberpunkMP are all on disk and are not in that log at
 * ALL - not even attempted. That is the ignore list, and it is the evidence for what
 * installhealth.js infers from the config.
 *
 * THREE STATES, THREE DIFFERENT FIXES - which is why they are not collapsed:
 *
 *   never attempted  the loader was told to skip it (or the folder has no DLL)
 *   attempted, never loaded  the DLL itself refused - usually built for another game build
 *   loaded  fine, and the log says which version
 *
 * GameNetworkingSockets.dll is why the middle state cannot simply be reported for
 * everything: it is attempted and never "loaded" on a perfectly healthy Open77 install,
 * because it is a support library sitting in a plugin folder rather than a plugin. So
 * the middle state is only ever reported for plugins we actually need.
 */

import { existsSync, readdirSync, readFileSync, statSync } from 'node:fs'
import path from 'node:path'

import { PLUGINS_WE_NEED_LOADED } from './installhealth.js'

/**
 * The newest loader log, or null.
 *
 * RED4ext writes one log per RUN named red4ext-<timestamp>.log, and a SEPARATE log per
 * plugin named <plugin>-<timestamp>.log in the same folder. On this machine the plugin
 * logs are the big ones - open77-*.log at 10MB each, against 3KB for the loader - so
 * matching loosely would both pick the wrong file and read ten megabytes to do it.
 * The prefix is anchored for exactly that reason.
 */
export function findLoaderLog (aGameDir) {
  const dir = path.join(aGameDir, 'red4ext', 'logs')
  if (!existsSync(dir)) return null

  let newest = null
  let newestAt = -1

  let entries
  try { entries = readdirSync(dir) } catch { return null }

  for (const name of entries) {
    if (!/^red4ext-.*\.log$/i.test(name)) continue
    const full = path.join(dir, name)
    try {
      const at = statSync(full).mtimeMs
      if (at > newestAt) { newest = full; newestAt = at }
    } catch { /* vanished between readdir and stat */ }
  }

  return newest
}

/**
 * Everything this module can learn from a loader log's text.
 *
 * Parsed with anchored patterns rather than loose substring tests: a plugin is free to
 * log a line containing the words "has been loaded", and the loader's own lines all
 * carry the [RED4ext] tag. Reading a plugin's chatter as the loader's verdict would be
 * a confident wrong answer, which is the only kind worth guarding against here.
 */
export function parseLoaderLog (aText) {
  const text = String(aText || '')

  // Only lines the LOADER wrote. Everything else in this file is someone else talking.
  const ours = text.split(/\r?\n/).filter((line) => line.includes('[RED4ext]'))

  const result = {
    loaderVersion: null,
    gameProductVersion: null,
    gameFileVersion: null,
    attempted: [],
    loaded: [],
    declaredCount: null,
    sccInvoked: false
  }

  for (const line of ours) {
    let m

    if (!result.loaderVersion && (m = /RED4ext \(v([^)+\s]+)/.exec(line))) {
      result.loaderVersion = m[1]
      continue
    }
    if (!result.gameProductVersion && (m = /Product version:\s*(\S+)/.exec(line))) {
      result.gameProductVersion = m[1]
      continue
    }
    if (!result.gameFileVersion && (m = /File version:\s*(\S+)/.exec(line))) {
      result.gameFileVersion = m[1]
      continue
    }
    if ((m = /Loading plugin from '([^']+)'/.exec(line))) {
      const full = m[1]
      // The folder is the identity. RED4ext names a plugin by its DLL's own report, which
      // need not match the folder - zzzCyberpunkMP's DLL reports "CyberpunkMP" - and the
      // folder is the only half we can also see on disk.
      const parts = full.split(/[\\/]/)
      result.attempted.push({
        path: full,
        file: parts[parts.length - 1],
        folder: parts.length > 1 ? parts[parts.length - 2] : null
      })
      continue
    }
    if ((m = /^.*?\[RED4ext\]\s+(.+?) \(version:\s*([^,]+?),\s*author\(s\):\s*(.*?)\) has been loaded/.exec(line))) {
      result.loaded.push({ name: m[1].trim(), version: m[2].trim(), author: m[3].trim() })
      continue
    }
    if ((m = /(\d+) plugin\(s\) loaded/.exec(line))) {
      result.declaredCount = Number(m[1])
      continue
    }
    if (/scc invoked successfully/.test(line)) {
      result.sccInvoked = true
    }
  }

  return result
}

/** Plugin folders that actually hold a DLL. A folder with no DLL is inert, not broken. */
export function pluginFoldersOnDisk (aGameDir) {
  const root = path.join(aGameDir, 'red4ext', 'plugins')
  if (!existsSync(root)) return []

  let entries
  try { entries = readdirSync(root, { withFileTypes: true }) } catch { return [] }

  return entries
    .filter((e) => e.isDirectory())
    .filter((e) => {
      try {
        return readdirSync(path.join(root, e.name)).some((f) => /\.dll$/i.test(f))
      } catch { return false }
    })
    .map((e) => e.name)
}

/**
 * Sorts the plugins we need into what the loader did with each, with the log it read.
 *
 * `stale` is the honesty guard and it matters more than it looks. The log describes the
 * LAST RUN. Install a fix and press Verify without launching, and the log still shows
 * the broken install - so a report drawn from it would describe a problem that has
 * already been fixed, which is worse than saying nothing. Anything newer than the log
 * means the log cannot speak for it.
 */
export function pluginLoadStatus (aGameDir) {
  const logPath = findLoaderLog(aGameDir)

  if (!logPath) {
    return { logPath: null, log: null, stale: false, onDisk: pluginFoldersOnDisk(aGameDir), neverAttempted: [], refused: [], loaded: [] }
  }

  let text = ''
  try { text = readFileSync(logPath, 'utf8') } catch { /* unreadable: parsed as empty */ }

  const log = parseLoaderLog(text)
  const onDisk = pluginFoldersOnDisk(aGameDir)

  let logAt = 0
  try { logAt = statSync(logPath).mtimeMs } catch { /* treated as epoch - everything stale */ }

  const attemptedFolders = new Set(log.attempted.map((a) => (a.folder || '').toLowerCase()))
  const loadedNames = new Set(log.loaded.map((l) => l.name.toLowerCase()))

  const neverAttempted = []
  const refused = []
  const loaded = []
  const stalePlugins = []

  for (const want of PLUGINS_WE_NEED_LOADED) {
    const folder = onDisk.find((d) => d.toLowerCase() === want.toLowerCase())

    // Not on disk at all is missingPrerequisites' business, not this module's.
    if (!folder) continue

    // A plugin folder changed since the log was written: the log describes a different
    // install of it and must not be quoted about this one.
    let folderAt = 0
    try { folderAt = statSync(path.join(aGameDir, 'red4ext', 'plugins', folder)).mtimeMs } catch { /* 0 */ }

    if (folderAt > logAt) {
      stalePlugins.push(folder)
      continue
    }

    if (loadedNames.has(want.toLowerCase())) { loaded.push(folder); continue }
    if (attemptedFolders.has(folder.toLowerCase())) { refused.push(folder); continue }
    neverAttempted.push(folder)
  }

  return { logPath, log, logAt, stale: stalePlugins.length > 0, stalePlugins, onDisk, neverAttempted, refused, loaded }
}

/**
 * The problem lines for a plugin that is installed and did not load, with the evidence.
 *
 * `aIgnoredPlugins` is installhealth.js's answer, passed in rather than re-read: when a
 * plugin was skipped BECAUSE it is on the ignore list, describeInstallConflicts has
 * already said so in better words and said what to do about it. Repeating it here as a
 * second problem turns one fault into two and splits the fix across two lines. What this
 * adds in that case is the corroboration - the loader log agreeing - and only when the
 * ignore list does NOT explain it does this raise a problem of its own.
 */
export function describePluginLoading (aGameDir, aIgnoredPlugins = []) {
  const status = pluginLoadStatus(aGameDir)
  if (!status.logPath) return []

  const ignored = new Set(aIgnoredPlugins.map((n) => String(n).toLowerCase()))
  const where = path.relative(aGameDir, status.logPath) || status.logPath
  const problems = []

  // THE REFUSAL CASE: RED4ext picked the DLL up and the DLL declined. This is the one a
  // version mismatch produces, and nothing else in the launcher could see it.
  if (status.refused.length > 0) {
    problems.push(
      `RED4ext tried to load ${status.refused.join(', ')} and ${status.refused.length === 1 ? 'it' : 'they'} ` +
      'did not load. A plugin that is found and then refuses itself is almost always built for a ' +
      'different game build than the one installed. Reinstall the frameworks with "Install everything" ' +
      `in Settings. (The loader log ${where} has a "Loading plugin from" line for ` +
      `${status.refused.length === 1 ? 'it' : 'each'} and no "has been loaded" line` +
      `${status.log.declaredCount !== null ? `; it finished with ${status.log.declaredCount} plugin(s) loaded` : ''}.)`
    )
  }

  // THE SKIPPED CASE, only when the ignore list does not already explain it.
  const unexplained = status.neverAttempted.filter((name) => !ignored.has(name.toLowerCase()))

  if (unexplained.length > 0) {
    problems.push(
      `${unexplained.join(', ')} ${unexplained.length === 1 ? 'is' : 'are'} installed but RED4ext did not ` +
      `even try to load ${unexplained.length === 1 ? 'it' : 'them'} the last time the game ran, and the ` +
      'ignore list does not explain why. Check that the folder holds its .dll and that the file is not ' +
      `quarantined by anti-virus. (Evidence: the loader log ${where} has no "Loading plugin from" line ` +
      `naming ${unexplained.length === 1 ? 'that folder' : 'those folders'}` +
      `${status.log.declaredCount !== null ? `, and finished with ${status.log.declaredCount} plugin(s) loaded` : ''}.)`
    )
  }

  return problems
}

/**
 * One line of corroboration for a conflict the config already explained.
 *
 * Kept apart from describePluginLoading because it is not a problem - it is the proof
 * for one. describeInstallConflicts says "RED4ext is set to skip X, so the mod will not
 * load"; this says what the loader then did, which is the difference between a claim and
 * a measurement. Returns null when there is nothing to corroborate.
 */
export function corroborateIgnoredPlugins (aGameDir, aIgnoredPlugins = []) {
  if (aIgnoredPlugins.length === 0) return null

  const status = pluginLoadStatus(aGameDir)
  if (!status.logPath) return null

  const ignored = new Set(aIgnoredPlugins.map((n) => String(n).toLowerCase()))
  const confirmed = status.neverAttempted.filter((name) => ignored.has(name.toLowerCase()))
  if (confirmed.length === 0) return null

  const where = path.relative(aGameDir, status.logPath) || status.logPath

  return `Confirmed by the loader: ${where} shows ${status.log.declaredCount ?? 'some'} plugin(s) loaded` +
         `${status.log.loaded.length ? ` (${status.log.loaded.map((l) => `${l.name} ${l.version}`).join(', ')})` : ''} ` +
         `and no attempt to load ${confirmed.join(', ')}.`
}
