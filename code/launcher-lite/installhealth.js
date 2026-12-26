/**
 * installhealth.js - "is this install actually going to load", as pure functions.
 *
 * Kept out of main.js and free of Electron so installhealth.selftest.mjs can aim it at
 * a temp tree under plain node, the same way manifest.js and its selftest work.
 *
 * Everything here answers one question the file-presence checks cannot: the files are
 * all there, so why is the game starting without the mod in it? RED4ext will decline to
 * load a plugin whose name sits on an ignore list in its own config, and it reports that
 * nowhere a player would look. The launcher installs cleanly, every integrity check
 * passes, and the mod is simply absent.
 *
 * This is not hypothetical. OPEN//77's installer writes
 *
 *   [plugins]
 *   ignored = ["Codeware", "CyberpunkMP", "input_loader", "zzzCyberpunkMP"]
 *
 * into red4ext\config.ini of the game folder it shares with us - naming our plugin under
 * both the names it could be matched by, plus two of the frameworks we are built on. The
 * loader log then reads "3 plugin(s) loaded" and none of them are ours.
 */

import { existsSync, readFileSync } from 'node:fs'
import path from 'node:path'

// Every name RED4ext could be told to ignore that would stop US loading. Two of ours,
// because the ignore list matches either the plugin folder or the name the DLL reports,
// and config.ini has been seen carrying both. The four frameworks are here because
// ignoring one of those is indistinguishable from not installing it: the scripts that
// import it fail, redscript abandons the whole compilation, and the game starts with no
// scripts at all - the exact silence the missing-prerequisites check was written for,
// except the files are all present, so that check passes.
export const PLUGINS_WE_NEED_LOADED = [
  'zzzCyberpunkMP',
  'CyberpunkMP',
  'Codeware',
  'ArchiveXL',
  'TweakXL',
  'input_loader'
]

// Other multiplayer plugins, by the folder each installs into. Named rather than
// guessed: an unfamiliar plugin folder is not evidence of anything, and treating one as
// a rival would turn every unrelated mod into a scary warning.
export const RIVAL_MULTIPLAYER_PLUGINS = ['Open77', 'CyberMP']

/**
 * Reads the [plugins] ignored list out of red4ext\config.ini.
 *
 * Returns [] when the file is absent, unreadable, or carries no list. The first and
 * last of those mean nothing is ignored, which is the normal case and must not read as
 * a problem. Unreadable is genuinely unknown, and reporting nothing is the honest
 * answer - inventing either one would make the launcher lie in a different direction.
 */
export function red4extIgnoredPlugins (aGameDir) {
  const config = path.join(aGameDir, 'red4ext', 'config.ini')
  if (!existsSync(config)) return []

  let text
  try {
    text = readFileSync(config, 'utf8')
  } catch {
    return []
  }

  // Only the [plugins] section counts. A key of this name under [logging] or [dev]
  // would mean something else entirely. A section runs to the next header or the end of
  // the file, and both endings have to work - the real config.ini ends with [dev].
  const section = /^[ \t]*\[plugins\][ \t]*\r?\n([\s\S]*?)(?=^[ \t]*\[|$(?![\s\S]))/im.exec(text)
  if (!section) return []

  // The value is a TOML-style array and may be wrapped across lines, so match across
  // newlines rather than per line.
  const list = /\bignored[ \t]*=[ \t]*\[([\s\S]*?)\]/i.exec(section[1])
  if (!list) return []

  return [...list[1].matchAll(/"([^"]*)"|'([^']*)'/g)]
    .map((m) => (m[1] ?? m[2]).trim())
    .filter(Boolean)
}

/**
 * Names the plugins our install needs that RED4ext has been told to skip, and any other
 * multiplayer plugin sharing the folder.
 *
 * The two travel together because the fix depends on both. An ignore line with no rival
 * present is leftover config and safe to clear; the same line with another multiplayer
 * plugin installed is that plugin holding the install, and un-ignoring ourselves would
 * load two multiplayer mods into one game rather than fix anything.
 */
export function installConflicts (aGameDir) {
  const ignored = red4extIgnoredPlugins(aGameDir)
  const lowered = new Set(ignored.map((name) => name.toLowerCase()))

  const pluginRoot = path.join(aGameDir, 'red4ext', 'plugins')

  return {
    ignoredPlugins: PLUGINS_WE_NEED_LOADED.filter((name) => lowered.has(name.toLowerCase())),
    rivals: RIVAL_MULTIPLAYER_PLUGINS.filter((name) => existsSync(path.join(pluginRoot, name)))
  }
}

/**
 * The problem lines verifyInstall should report, or [] when the install is free to load.
 *
 * Returned as finished sentences rather than codes because this is what the player
 * reads, and because the launcher is the one-click solution: every line has to say what
 * is wrong and what to do about it without anybody opening a log.
 */
export function describeInstallConflicts (aGameDir) {
  const { ignoredPlugins, rivals } = installConflicts(aGameDir)
  const where = path.join(aGameDir, 'red4ext', 'config.ini')

  if (ignoredPlugins.length > 0) {
    const names = ignoredPlugins.join(', ')

    return [
      rivals.length > 0
        ? `RED4ext is set to skip ${names}, so the mod is installed but will not load. ` +
          `${rivals.join(' and ')} is installed in this same game folder and its installer writes that line. ` +
          'Two multiplayer mods cannot share one install - use a separate copy of the game for each, ' +
          `or remove the other one and clear the ignored list in ${where}.`
        : `RED4ext is set to skip ${names}, so the mod is installed but will not load. ` +
          `Remove those names from the ignored list under [plugins] in ${where}.`
    ]
  }

  if (rivals.length > 0) {
    return [
      `${rivals.join(' and ')} is also installed in this game folder. Two multiplayer mods in one ` +
      'install fight over the same hooks - keep a separate copy of the game for each.'
    ]
  }

  return []
}
