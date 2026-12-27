#!/usr/bin/env node
/*
 * Reports protocol messages wired at one end only. Exit 1 if any are.
 *
 * Run from the repo root:  node tools/protocol-ends/check.mjs
 *
 * The logic is in library.mjs and is exercised by selftest.mjs against inline fixtures. This
 * file only does the I/O: find the sources, concatenate each side, print.
 */

import { readFileSync, readdirSync, statSync } from 'node:fs'
import path from 'node:path'
import { auditDirection, problems, describe } from './library.mjs'

/*
 * Messages that are deliberately one-ended, each with the reason. An entry here is a claim
 * that somebody checked and decided; it is NOT a way to quiet the gate. The audit still
 * records the real verdict, so an exemption never makes the list lie about what is wired.
 */
const EXEMPT = {
  // (empty - add as `MessageName: 'why'`)
}

const SOURCE_EXTENSIONS = new Set(['.cpp', '.h', '.hpp', '.cc', '.inl'])

function collect (aRoot) {
  const parts = []

  const walk = (dir) => {
    let entries
    try { entries = readdirSync(dir, { withFileTypes: true }) } catch { return }

    for (const e of entries) {
      const full = path.join(dir, e.name)

      // Build output and vendored third-party code are not ours and would both add noise
      // and, worse, make a vendored sample look like a real send.
      if (e.isDirectory()) {
        if (['build', 'vendor', 'node_modules', '.git', 'distrib'].includes(e.name)) continue
        walk(full)
        continue
      }

      if (SOURCE_EXTENSIONS.has(path.extname(e.name))) {
        try { parts.push(readFileSync(full, 'utf8')) } catch { /* unreadable: not a send */ }
      }
    }
  }

  walk(aRoot)
  return parts.join('\n')
}

const repo = process.cwd()
const serverProto = readFileSync(path.join(repo, 'code/protocol/server.proto'), 'utf8')
const clientProto = readFileSync(path.join(repo, 'code/protocol/client.proto'), 'utf8')

const serverSource = collect(path.join(repo, 'code/server'))
const clientSource = collect(path.join(repo, 'code/client'))

const exemptNames = Object.keys(EXEMPT)

const audit = [
  // server.proto: the SERVER sends, the CLIENT handles.
  ...auditDirection({
    protoText: serverProto,
    senderText: serverSource,
    handlerText: clientSource,
    direction: 'server->client',
    exempt: exemptNames
  }),
  // client.proto: the CLIENT sends, the SERVER handles.
  ...auditDirection({
    protoText: clientProto,
    senderText: clientSource,
    handlerText: serverSource,
    direction: 'client->server',
    exempt: exemptNames
  })
]

const bad = problems(audit)

console.log(`routed messages: ${audit.length}  (server->client ` +
            `${audit.filter((e) => e.direction === 'server->client').length}, client->server ` +
            `${audit.filter((e) => e.direction === 'client->server').length})`)
console.log(`wired both ends: ${audit.filter((e) => e.verdict === 'wired').length}`)
console.log(`exempted:        ${audit.filter((e) => e.exempt && e.verdict !== 'wired').length}`)
console.log('')

if (bad.length === 0) {
  console.log('Every routed message has both halves.')
  process.exit(0)
}

console.log(`${bad.length} message(s) wired at ONE END ONLY:`)
console.log('')
for (const e of bad) console.log(`  - ${describe(e)}`)
console.log('')
console.log('Either half alone compiles, links and passes every test, and does nothing at')
console.log('runtime. Add the missing half, or record the message in EXEMPT with the reason.')

process.exit(1)
