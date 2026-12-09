/**
 * menupaths.selftest.mjs - when the launcher tells somebody where to go in Settings, the
 * place exists.
 * Run with:  node menupaths.selftest.mjs
 *
 * WHY THIS EXISTS. On 2026-12-08 the second player was stuck on a test build. The launcher's
 * refusal told him, twice, to use "Tools > Test builds > Install" and "Tools > Test builds >
 * Restore". There is no Test builds under Tools: the Settings rework moved it to the Dev
 * tab, and five messages went on naming the old place. He opened Tools, found nothing, and
 * reported that the test build could not be uninstalled. Nothing was broken except the
 * directions.
 *
 * Text is not checked by any compiler, so this reads the Settings tabs and the tools in
 * each out of index.html, then reads every "Settings > ..." and "<Tab> > ..." the launcher's
 * own files contain - messages and comments both, because a comment with the old place in it
 * is how the next message gets written wrong - and fails on one that names a tab or a tool
 * that is not there.
 *
 * HOW TO WRITE A PATH SO THIS CAN READ IT. "Settings > Tab" or "Settings > Tab > Tool", with
 * the tab's and the tool's names as the window shows them, and punctuation (or the end of
 * the sentence) straight after the tab when no tool follows. Another program's own menu -
 * "Discord > Settings > Authorized Apps" - is left alone.
 *
 * Reads files only. Needs nothing from node_modules.
 */

import { readFileSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const here = path.dirname(fileURLToPath(import.meta.url))
const read = (name) => readFileSync(path.join(here, name), 'utf8').split('\r\n').join('\n')

let passed = 0
let failed = 0

function check (name, actual, expected) {
  const a = JSON.stringify(actual)
  const e = JSON.stringify(expected)
  if (a === e) {
    passed++
  } else {
    failed++
    console.log(`FAIL: ${name}\n  expected ${e}\n  got      ${a}`)
  }
}

// The Settings tabs, in order, each with the names of the tools on its pane.
function settingsMap (html) {
  const tabs = []
  for (const match of html.matchAll(/<button data-tab="([\w-]+)"[^>]*>([^<]+)<\/button>/g)) {
    tabs.push({ key: match[1], label: match[2].trim(), tools: [] })
  }

  const panes = [...html.matchAll(/<section class="panel[^"]*"[^>]*data-pane="([\w-]+)"/g)]
    .map((match) => ({ key: match[1], at: match.index }))
    .sort((a, b) => a.at - b.at)

  panes.forEach((pane, index) => {
    const end = index + 1 < panes.length ? panes[index + 1].at : html.length
    const tab = tabs.find((t) => t.key === pane.key)
    if (!tab) return
    for (const match of html.slice(pane.at, end).matchAll(/class="tool-name"[^>]*>([^<]+)</g)) {
      tab.tools.push(match[1].trim())
    }
  })

  return tabs
}

// A path read out of text, joined back up if a comment wrapped it over two lines.
function after (text, from) {
  return text.slice(from, from + 90)
    .replace(/\n\s*(?:\/\/|\*)?\s*/g, ' ')
    .replace(/^["'`]/, '')
}

const escape = (word) => word.replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
const startsWithName = (text, name) => new RegExp(`^${escape(name)}(?![A-Za-z])`).test(text)

// Every path in `text` that names a tab or a tool the map does not have.
function wrongPaths (text, tabs) {
  const found = []
  const lineOf = (index) => text.slice(0, index).split('\n').length
  const labels = tabs.map((t) => t.label)
  const report = (index, said, problem) => found.push({ line: lineOf(index), said: said.trim(), problem })

  // "Settings > X": X is a tab, named exactly, unless it is another program's Settings.
  for (const match of text.matchAll(/Settings > /g)) {
    if (/[A-Za-z] > $/.test(text.slice(Math.max(0, match.index - 12), match.index))) continue

    const rest = after(text, match.index + match[0].length)
    const phrase = rest.split(/ > |[.,;:()'"`!?]|$/)[0].trim()

    if (!labels.includes(phrase)) {
      report(match.index, `Settings > ${phrase}`,
        `Settings has no tab called "${phrase}" (its tabs are ${labels.join(', ')})`)
    }
  }

  // "<Tab> > X": X is a tool on that tab.
  const tabPath = new RegExp(`(?<![A-Za-z])(${labels.map(escape).join('|')}) > `, 'g')
  for (const match of text.matchAll(tabPath)) {
    const tab = tabs.find((t) => t.label === match[1])
    const rest = after(text, match.index + match[0].length)

    if (!tab.tools.some((tool) => startsWithName(rest, tool))) {
      const phrase = rest.split(/ > |[.,;:()'"`!?]|$/)[0].trim()
      const home = tabs.find((t) => t.tools.some((tool) => startsWithName(rest, tool)))
      report(match.index, `${tab.label} > ${phrase}`,
        home
          ? `that is under ${home.label}, not ${tab.label}`
          : `the ${tab.label} tab has no tool by that name (it has ${tab.tools.join(', ')})`)
    }
  }

  return found
}

// ---------------------------------------------------------------------------
// Part 1 - the reader finds a wrong place and leaves a right one alone.

const SAMPLE = [
  { key: 'tools', label: 'Tools', tools: ['Install everything', 'Deep clean'] },
  { key: 'dev', label: 'Dev', tools: ['Test builds'] },
  { key: 'remove', label: 'Remove', tools: ['Remove the mod'] }
]
const problems = (text) => wrongPaths(text, SAMPLE).map((p) => `${p.said}: ${p.problem}`)

check('the right tab and tool pass', problems("'Go to Settings > Dev > Test builds > Install.'"), [])
check('a tab alone passes', problems("'See Settings > Tools.'"), [])
check('a quoted tool name passes', problems('Use Settings > Remove > "Remove the mod", then install again.'), [])
check('a tool named under the wrong tab is found, and its real home is given',
  problems("'To move: Tools > Test builds > Install.'"), ['Tools > Test builds: that is under Dev, not Tools'])
check('a tool given as if it were a tab is found',
  problems('// Settings > Deep clean: the same sweep'), ['Settings > Deep clean: Settings has no tab called "Deep clean" (its tabs are Tools, Dev, Remove)'])
check('a tab run together with other words is found',
  problems("'Settings > Remove mod, then Install everything.'"), ['Settings > Remove mod: Settings has no tab called "Remove mod" (its tabs are Tools, Dev, Remove)'])
check('a tool that exists nowhere is found',
  problems("'Open Tools > Repair.'"), ['Tools > Repair: the Tools tab has no tool by that name (it has Install everything, Deep clean)'])
check('a path a comment wrapped over two lines is still read',
  problems('// the ways off are Tools > Test\n  // builds (to move between them)'), ['Tools > Test builds: that is under Dev, not Tools'])
check("another program's own Settings menu is left alone",
  problems("'Discord > Settings > Authorized Apps.'"), [])
check('the line is reported', wrongPaths('a\nb\nc Tools > Test builds', SAMPLE)[0].line, 3)

// ---------------------------------------------------------------------------
// Part 2 - the launcher's own files.

const tabs = settingsMap(read('index.html'))

check('index.html still has Settings tabs this can read', tabs.length >= 4, true)
check('and every tab but the first-named has tools on it', tabs.filter((t) => t.tools.length === 0).map((t) => t.label), [])

for (const name of ['main.js', 'index.html', 'manifest.js', 'preload.mjs']) {
  const wrong = wrongPaths(read(name), tabs)

  if (wrong.length === 0) {
    passed++
    continue
  }

  failed++
  console.log(`FAIL: ${name} sends people to ${wrong.length} place(s) in Settings that are not there`)
  for (const p of wrong) console.log(`  ${name}:${p.line}  "${p.said}" - ${p.problem}`)
  console.log('  what:  somebody following these words opens the wrong tab, finds nothing, and reports')
  console.log('         the feature as broken. It is how a player stuck on a test build stayed stuck.')
  console.log('  fix:   name the tab and the tool as the window shows them: "Settings > Tab > Tool".')
}

console.log(`${passed} passed, ${failed} failed`)
process.exit(failed ? 1 : 0)
