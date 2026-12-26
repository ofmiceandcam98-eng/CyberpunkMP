/**
 * check.mjs - are our vanilla-altering hooks gated on a multiplayer session?
 *
 *   node tools/hook-gate/check.mjs            # check against the committed baseline
 *   node tools/hook-gate/check.mjs --list     # list every ungated hook
 *   node tools/hook-gate/check.mjs --bless    # rewrite the baseline to the current count
 *
 * ## The rule
 *
 * `@wrapMethod` and `@replaceMethod` change what the GAME does. An ungated one changes it
 * for everybody, all the time - install the mod, never connect to anything, and vanilla
 * single-player behaves differently. That breaks the helper rule (nothing load-bearing)
 * and the spirit of the footprint rule (uninstall leaves nothing), and it is invisible,
 * because the mod works fine and only solo play is quietly wrong.
 *
 * OPEN//77 solves this with one property, stated in their own policy header: the predicate
 * is native, follows the authenticated session, and is persisted nowhere - so disconnecting
 * makes every wrapper fall through to vanilla again. 214 KB of their policy code is that
 * same three-line shape repeated. We have the predicate already (`IsConnected()`,
 * `IsMultiplayer()`); we just do not use it consistently.
 *
 * ## Why a ratchet and not a hard rule
 *
 * Some hooks MUST be ungated and always will be. `MainMenu.PopulateMenuItemList` adds the
 * MULTIPLAYER entry, which by definition has to appear before anybody is connected. So a
 * check that demanded a gate on all of them would be wrong, and a wrong check gets
 * disabled.
 *
 * Instead: the count may not GROW. A new hook must either carry a gate or say in one line
 * why it does not. The existing ones are a debt recorded at its real size rather than
 * papered over with rationales nobody actually checked - annotating them is work that
 * LOWERS the baseline, and `--bless` is how that gets recorded.
 *
 * ## The exemption marker
 *
 *   // ungated: the MULTIPLAYER entry has to exist before anybody is connected
 *   @wrapMethod(SingleplayerMenuGameController)
 *
 * On any of the three lines above the hook. The reason is not optional - `// ungated:` with
 * nothing after it does not count, because the whole point is that somebody thought about it.
 */

import { readFileSync, writeFileSync, readdirSync, existsSync } from 'node:fs'
import path from 'node:path'
import { fileURLToPath } from 'node:url'

const HERE = path.dirname(fileURLToPath(import.meta.url))
const REPO = path.resolve(HERE, '..', '..')
const SCRIPTS = path.join(REPO, 'code', 'assets', 'redscript')
const BASELINE_FILE = path.join(HERE, 'baseline.json')

// The predicates that count as a session gate. Narrow on purpose: a hook gated on
// something else entirely (a settings flag, a null check) is not gated for this rule's
// purposes, because none of those fall through to vanilla on disconnect.
const GATES = /\b(IsConnected|IsMultiplayer|IsInSession|MultiplayerPolicyActive)\s*\(/

// How far past the attribute to look for a gate. A wrapper that tests the session does it
// in its first few statements or not at all; reading further starts catching the gates of
// nested helpers and reporting a hook as gated when it is not.
const BODY_LINES = 25

function redscriptFiles () {
  const out = []
  const walk = (dir) => {
    for (const entry of readdirSync(dir, { withFileTypes: true })) {
      const full = path.join(dir, entry.name)
      if (entry.isDirectory()) walk(full)
      else if (entry.name.endsWith('.reds')) out.push(full)
    }
  }
  if (existsSync(SCRIPTS)) walk(SCRIPTS)
  return out.sort()
}

function survey () {
  const gated = []
  const exempt = []
  const ungated = []

  for (const file of redscriptFiles()) {
    const lines = readFileSync(file, 'utf8').split(/\r?\n/)
    const rel = path.relative(REPO, file).replace(/\\/g, '/')

    for (let i = 0; i < lines.length; i++) {
      if (!/@(wrapMethod|replaceMethod)\s*\(/.test(lines[i])) continue

      // What it wraps, for a report that reads like something rather than a line number.
      const target = (/@(?:wrapMethod|replaceMethod)\s*\(\s*([^)]*)\)/.exec(lines[i]) ?? [])[1] ?? '?'
      const signature = (lines[i + 1] ?? '').trim().replace(/\s*\{\s*$/, '')
      const at = { where: `${rel}:${i + 1}`, target, signature }

      // An exemption must carry a reason. The three lines above, because an attribute is
      // often preceded by @if(...) or a blank line.
      const above = lines.slice(Math.max(0, i - 3), i).join('\n')
      const marker = /\/\/\s*ungated:\s*(\S.*)/.exec(above)

      if (marker) { exempt.push({ ...at, reason: marker[1].trim() }); continue }
      if (GATES.test(lines.slice(i, i + BODY_LINES).join('\n'))) { gated.push(at); continue }
      ungated.push(at)
    }
  }

  return { gated, exempt, ungated }
}

function readBaseline () {
  if (!existsSync(BASELINE_FILE)) return null
  try { return JSON.parse(readFileSync(BASELINE_FILE, 'utf8')) } catch { return null }
}

const args = process.argv.slice(2)
const { gated, exempt, ungated } = survey()
const total = gated.length + exempt.length + ungated.length

if (args[0] === '--list') {
  console.log(`${total} vanilla-altering hooks: ${gated.length} gated, ${exempt.length} exempt, ${ungated.length} ungated\n`)
  console.log('UNGATED - each needs a gate, or a "// ungated: <reason>" line above it:')
  for (const h of ungated) console.log(`  ${h.where}\n      ${h.target}  ${h.signature}`)
  if (exempt.length) {
    console.log('\nEXEMPT - ungated on purpose:')
    for (const h of exempt) console.log(`  ${h.where}  ${h.target}\n      ${h.reason}`)
  }
  process.exit(0)
}

if (args[0] === '--bless') {
  const baseline = {
    // What the number MEANS, written down, because a bare integer in a file invites
    // somebody to raise it to make a failure go away.
    note: 'Maximum ungated @wrapMethod/@replaceMethod hooks. This number may go DOWN when a ' +
          'hook gets a session gate or a documented "// ungated:" reason. Raising it means ' +
          'shipping a new hook that silently changes vanilla single-player - do not.',
    maxUngated: ungated.length,
    blessed: new Date().toISOString().slice(0, 10),
    counted: { total, gated: gated.length, exempt: exempt.length, ungated: ungated.length }
  }
  writeFileSync(BASELINE_FILE, JSON.stringify(baseline, null, 2) + '\n', 'utf8')
  console.log(`baseline set: ${ungated.length} ungated of ${total} hooks`)
  process.exit(0)
}

const baseline = readBaseline()

if (!baseline) {
  console.error('FAIL  no hook-gate baseline is committed')
  console.error('      what   nothing stops a new hook silently changing vanilla single-player')
  console.error(`      where  ${path.relative(REPO, BASELINE_FILE)}`)
  console.error('      fix    node tools/hook-gate/check.mjs --bless')
  process.exit(1)
}

if (ungated.length > baseline.maxUngated) {
  const fresh = ungated.slice(-(ungated.length - baseline.maxUngated))

  console.error(`FAIL  ${ungated.length} ungated hooks, baseline allows ${baseline.maxUngated}`)
  console.error('      what   a @wrapMethod with no session gate changes the GAME for everybody - install the')
  console.error('             mod, never connect, and vanilla single-player behaves differently. It is invisible')
  console.error('             because multiplayer works fine and only solo play is quietly wrong.')
  console.error('      where  likely the new one(s):')
  for (const h of fresh) console.error(`             ${h.where}  ${h.target}  ${h.signature}`)
  console.error('      fix    gate it on IsConnected() and fall through to wrappedMethod otherwise, so')
  console.error('             disconnecting restores vanilla. If it MUST always run - a menu entry that has to')
  console.error('             exist before anybody connects - put "// ungated: <why>" on the line above it.')
  console.error('             Full list: node tools/hook-gate/check.mjs --list')
  process.exit(1)
}

const trend = ungated.length < baseline.maxUngated
  ? ` - down from ${baseline.maxUngated}, run --bless to lock it in`
  : ''

console.log(`ok    ${total} vanilla-altering hooks: ${gated.length} gated, ${exempt.length} exempt, ${ungated.length} ungated (max ${baseline.maxUngated})${trend}`)
process.exit(0)
