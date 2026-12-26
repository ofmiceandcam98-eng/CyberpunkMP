/**
 * installhealth.selftest.mjs - exercises installhealth.js under plain node, no Electron.
 * Run with:  node installhealth.selftest.mjs
 *
 * Every case builds a real temp game tree rather than stubbing the filesystem, because
 * the thing under test is a parser pointed at a file somebody else writes, and the bug
 * class it exists to catch is "the parser did not see the line that was there".
 *
 * The first fixture is the exact config.ini found in Cam's game install on 2026-12-26,
 * byte for byte including the comment line and the [dev] section that follows. It is
 * the regression that started this: the mod was installed, intact, current, and not
 * loading, and nothing we had reported anything at all.
 */

import { mkdtempSync, mkdirSync, writeFileSync, rmSync } from 'node:fs'
import os from 'node:os'
import path from 'node:path'

import {
  red4extIgnoredPlugins,
  installConflicts,
  describeInstallConflicts,
  PLUGINS_WE_NEED_LOADED,
  RIVAL_MULTIPLAYER_PLUGINS
} from './installhealth.js'

let ran = 0
let failures = 0

function check (what, condition) {
  ran++
  if (condition) return
  failures++
  console.error(`  FAIL  ${what}`)
}

function equal (what, actual, expected) {
  const a = JSON.stringify(actual)
  const e = JSON.stringify(expected)
  ran++
  if (a === e) return
  failures++
  console.error(`  FAIL  ${what}\n        expected ${e}\n        actual   ${a}`)
}

/** Builds a throwaway game tree. `config` null means no config.ini at all. */
function gameTree ({ config = null, plugins = [] } = {}) {
  const root = mkdtempSync(path.join(os.tmpdir(), 'nco-installhealth-'))
  mkdirSync(path.join(root, 'red4ext', 'plugins'), { recursive: true })

  if (config !== null) {
    writeFileSync(path.join(root, 'red4ext', 'config.ini'), config, 'utf8')
  }
  for (const name of plugins) {
    mkdirSync(path.join(root, 'red4ext', 'plugins', name), { recursive: true })
  }
  return root
}

const trees = []
function tree (options) {
  const root = gameTree(options)
  trees.push(root)
  return root
}

// The real file, as found on disk. Do not tidy it - the formatting IS the fixture.
const REAL_CONFIG = `# See https://docs.red4ext.com/getting-started/configuration for more options or information.

version = 0

[logging]
level = "info"
flush_on = "info"
max_files = 5
max_file_size = 10

[plugins]
enabled = true
ignored = ["Codeware", "CyberpunkMP", "input_loader", "zzzCyberpunkMP"]

[dev]
console = false
wait_for_debugger = false
`

console.log('installhealth selftest')

// --------------------------------------------------------------------------
// The regression itself.
{
  const root = tree({ config: REAL_CONFIG, plugins: ['Open77', 'ArchiveXL', 'TweakXL'] })

  equal('the real config.ini yields all four ignored names',
    red4extIgnoredPlugins(root),
    ['Codeware', 'CyberpunkMP', 'input_loader', 'zzzCyberpunkMP'])

  const { ignoredPlugins, rivals } = installConflicts(root)

  equal('all four are plugins we need loaded', ignoredPlugins,
    ['zzzCyberpunkMP', 'CyberpunkMP', 'Codeware', 'input_loader'])
  equal('Open77 is spotted as the rival holding the install', rivals, ['Open77'])

  const said = describeInstallConflicts(root)
  check('one problem line is reported', said.length === 1)
  check('it names the rival', said[0].includes('Open77'))
  check('it says the mod will not load', said[0].includes('will not load'))
  check('it says two cannot share one install', said[0].includes('cannot share one install'))
  check('it gives the path to fix', said[0].includes(path.join('red4ext', 'config.ini')))
}

// --------------------------------------------------------------------------
// The clean install - the case that must stay silent.
{
  const root = tree({ config: REAL_CONFIG.replace(/^ignored.*$/m, 'ignored = []') })

  equal('an empty list is empty', red4extIgnoredPlugins(root), [])
  equal('a clean install reports nothing', describeInstallConflicts(root), [])
}
{
  const root = tree({ config: null, plugins: ['ArchiveXL'] })
  equal('no config.ini at all is not a problem', describeInstallConflicts(root), [])
}
{
  const root = tree({ config: '[plugins]\nenabled = true\n' })
  equal('a [plugins] section with no ignored key is not a problem',
    describeInstallConflicts(root), [])
}
{
  const root = tree({ config: 'version = 0\n' })
  equal('a config with no [plugins] section at all is not a problem',
    describeInstallConflicts(root), [])
}

// --------------------------------------------------------------------------
// Leftover config with no rival - a different fix, so a different sentence.
{
  const root = tree({ config: '[plugins]\nignored = ["zzzCyberpunkMP"]\n' })

  const said = describeInstallConflicts(root)
  check('a stale ignore line is still reported', said.length === 1)
  check('with no rival named', !RIVAL_MULTIPLAYER_PLUGINS.some((n) => said[0].includes(n)))
  check('and it says to clear the line', said[0].includes('Remove those names'))
}

// --------------------------------------------------------------------------
// A rival present but nothing ignored - a warning, not a blocker.
{
  const root = tree({ config: '[plugins]\nignored = []\n', plugins: ['Open77'] })

  const said = describeInstallConflicts(root)
  check('a rival alone is reported', said.length === 1)
  check('it names the rival', said[0].includes('Open77'))
  check('it does NOT claim the mod will not load', !said[0].includes('will not load'))
}
{
  const root = tree({ config: '[plugins]\nignored = []\n', plugins: ['Open77', 'CyberMP'] })
  const said = describeInstallConflicts(root)
  check('two rivals are both named', said[0].includes('Open77') && said[0].includes('CyberMP'))
}

// --------------------------------------------------------------------------
// Parser edges. Each of these has a plausible real-world writer behind it.
{
  const root = tree({ config: '[plugins]\nignored = [\n  "zzzCyberpunkMP",\n  "Codeware"\n]\n' })
  equal('a list wrapped across lines is read', red4extIgnoredPlugins(root),
    ['zzzCyberpunkMP', 'Codeware'])
}
{
  const root = tree({ config: "[plugins]\nignored = ['zzzCyberpunkMP']\n" })
  equal('single quotes are read', red4extIgnoredPlugins(root), ['zzzCyberpunkMP'])
}
{
  const root = tree({ config: '[plugins]\nIGNORED = ["zzzCyberpunkMP"]\n' })
  equal('the key is matched case-insensitively', red4extIgnoredPlugins(root),
    ['zzzCyberpunkMP'])
}
{
  const root = tree({ config: '[plugins]\nignored = ["ZZZCYBERPUNKMP"]\n' })
  equal('a differently-cased plugin name still matches ours',
    installConflicts(root).ignoredPlugins, ['zzzCyberpunkMP'])
}
{
  const root = tree({ config: '[plugins]\nignored = ["  zzzCyberpunkMP  "]\n' })
  equal('padding inside the quotes is trimmed',
    installConflicts(root).ignoredPlugins, ['zzzCyberpunkMP'])
}
{
  // The key under a DIFFERENT section must not count. [logging] has no ignore list in
  // reality, but reading one from the wrong section would accuse an innocent install.
  const root = tree({ config: '[logging]\nignored = ["zzzCyberpunkMP"]\n\n[plugins]\nenabled = true\n' })
  equal('an ignored key outside [plugins] is not ours to read',
    red4extIgnoredPlugins(root), [])
}
{
  // [plugins] last in the file, no trailing newline - the section has to run to EOF.
  const root = tree({ config: 'version = 0\n\n[plugins]\nignored = ["zzzCyberpunkMP"]' })
  equal('a final section with no trailing newline is still read',
    red4extIgnoredPlugins(root), ['zzzCyberpunkMP'])
}
{
  // CRLF, because the file is written on Windows by somebody else's installer.
  const root = tree({ config: REAL_CONFIG.replace(/\n/g, '\r\n') })
  equal('a CRLF config reads the same as LF', red4extIgnoredPlugins(root),
    ['Codeware', 'CyberpunkMP', 'input_loader', 'zzzCyberpunkMP'])
}
{
  const root = tree({ config: '[plugins]\nignored = ["SomeOtherMod"]\n' })
  equal('a mod we do not need is not our problem',
    installConflicts(root).ignoredPlugins, [])
  equal('and nothing is reported', describeInstallConflicts(root), [])
}

// --------------------------------------------------------------------------
// The tables themselves, so a future edit cannot quietly drop a name.
check('both of our plugin names are on the needed list',
  PLUGINS_WE_NEED_LOADED.includes('zzzCyberpunkMP') &&
  PLUGINS_WE_NEED_LOADED.includes('CyberpunkMP'))
check('all four frameworks are on the needed list',
  ['Codeware', 'ArchiveXL', 'TweakXL', 'input_loader']
    .every((n) => PLUGINS_WE_NEED_LOADED.includes(n)))

for (const root of trees) {
  try { rmSync(root, { recursive: true, force: true }) } catch { /* temp dir */ }
}

console.log(`installhealth selftest: ${ran - failures}/${ran} passed`)
process.exit(failures === 0 ? 0 : 1)
