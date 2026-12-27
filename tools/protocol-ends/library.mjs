/*
 * Which protocol messages are wired at ONE END ONLY.
 *
 * A message needs two halves to do anything: somebody constructs and sends it, and somebody
 * on the other side has a handler registered for it. Either half alone compiles, links,
 * passes every test we have, and does nothing at runtime - which is the worst shape a bug
 * can take, because there is no error to go looking for.
 *
 * Two exist right now and both were found by hand, months apart:
 *
 *   NotifyQuestSkip     the server builds and sends it; NOTHING in code/client handles it,
 *                       so the skip never reaches the player.
 *   NotifyInteraction   the client has a handler; NOBODY sends it, so the handler has never
 *                       run once.
 *
 * Nothing detects this. A protocol change is already a flag day by convention, and this is
 * the check that makes the convention mean something.
 *
 * Pure on purpose: every function takes text and returns data, so the selftest beside this
 * file can exercise the whole thing without a repo, a compiler or the game.
 */

/**
 * The messages a `oneof content { ... }` block routes.
 *
 * Only the routed ones matter. A message type that is merely NESTED inside another (an
 * Attribute inside a CharacterSummary) is not independently sent or handled, and listing it
 * here would make every such type a false positive.
 */
export function routedMessages (aProtoText) {
  const start = aProtoText.indexOf('oneof content')
  if (start < 0) return []

  const open = aProtoText.indexOf('{', start)
  if (open < 0) return []

  // Walk braces rather than regexing to the first '}': the block is nested inside `message
  // Protocol {`, and a naive match stops at whichever brace comes first.
  let depth = 0
  let end = -1

  for (let i = open; i < aProtoText.length; ++i) {
    if (aProtoText[i] === '{') ++depth
    else if (aProtoText[i] === '}') {
      --depth
      if (depth === 0) { end = i; break }
    }
  }

  if (end < 0) return []

  const body = aProtoText.slice(open + 1, end)
  const out = []

  for (const raw of body.split('\n')) {
    // Strip comments before matching, so a commented-out field is not read as a live one.
    const line = raw.replace(/\/\/.*$/, '').trim()
    if (!line) continue

    const m = line.match(/^([A-Za-z_][A-Za-z0-9_.]*)\s+([a-z_][a-z0-9_]*)\s*=\s*(\d+)\s*;/)
    if (!m) continue

    out.push({ type: m[1], field: m[2], number: Number(m[3]) })
  }

  return out
}

/**
 * Does this source text HANDLE the message - i.e. register a handler keyed on its type?
 *
 * Matched on PacketEvent<...> because that is the one shape every handler in both trees
 * uses, declaration and definition alike. `const` and whitespace vary; the namespace does
 * not always appear.
 */
export function handles (aSourceText, aType) {
  const text = withoutComments(aSourceText)

  const re = new RegExp(
    'PacketEvent\\s*<\\s*(?:const\\s+)?(?:[A-Za-z_][A-Za-z0-9_]*\\s*::\\s*)?' +
    escapeForRegex(aType) + '\\s*>'
  )
  return re.test(text)
}

/**
 * Does this source text SEND the message - i.e. construct one?
 *
 * A send is a declaration: `server::NotifyQuestSkip notify;`. Deliberately NOT counted:
 * anything inside a PacketEvent<>, which is the receiving side naming the same type, and
 * would otherwise make every handler look like a sender too.
 */
export function sends (aSourceText, aType) {
  const stripped = withoutComments(aSourceText).replace(
    /PacketEvent\s*<\s*(?:const\s+)?(?:[A-Za-z_][A-Za-z0-9_]*\s*::\s*)?[A-Za-z_][A-Za-z0-9_]*\s*>/g,
    ' '
  )

  const re = new RegExp(
    '\\b[A-Za-z_][A-Za-z0-9_]*\\s*::\\s*' + escapeForRegex(aType) +
    '\\s+[A-Za-z_][A-Za-z0-9_]*\\s*[;({=]'
  )
  return re.test(stripped)
}

/**
 * Source with its comments removed.
 *
 * Needed by BOTH sides of the audit, and the selftest found out why: a commented-out send
 * (`// server::NotifyMoney money;`) matched the send pattern, so a message somebody had
 * deliberately stopped sending still counted as sent - which hides the exact
 * handled-but-never-sent bug this file exists to find. A dead handler behind a comment would
 * hide the mirror case.
 *
 * Block comments first, then line comments: doing it the other way round leaves the interior
 * of a multi-line block behind whenever its opening line also carries a //.
 */
function withoutComments (aSourceText) {
  return String(aSourceText)
    .replace(/\/\*[\s\S]*?\*\//g, ' ')
    .replace(/\/\/.*$/gm, ' ')
}
function escapeForRegex (aText) {
  return String(aText).replace(/[.*+?^${}()|[\]\\]/g, '\\$&')
}

/**
 * Compare one direction.
 *
 * aSenderText and aHandlerText are the CONCATENATED sources of each side. Returns one entry
 * per routed message with both answers, so a caller can report, count, or gate on it.
 */
export function auditDirection ({ protoText, senderText, handlerText, direction, exempt = [] }) {
  const skip = new Set(exempt)

  return routedMessages(protoText).map((msg) => {
    const isSent = sends(senderText, msg.type)
    const isHandled = handles(handlerText, msg.type)

    let verdict = 'wired'
    if (!isSent && !isHandled) verdict = 'orphaned'
    else if (!isSent) verdict = 'handled-but-never-sent'
    else if (!isHandled) verdict = 'sent-but-never-handled'

    return {
      ...msg,
      direction,
      sent: isSent,
      handled: isHandled,
      verdict,
      exempt: skip.has(msg.type)
    }
  })
}

/** Just the ones that are a problem and not exempted. */
export function problems (aAudit) {
  return aAudit.filter((e) => e.verdict !== 'wired' && !e.exempt)
}

/** One player-free, developer-facing line per problem, saying which half is missing. */
export function describe (aEntry) {
  const where = aEntry.direction === 'server->client'
    ? { sender: 'code/server', handler: 'code/client' }
    : { sender: 'code/client', handler: 'code/server' }

  if (aEntry.verdict === 'sent-but-never-handled') {
    return `${aEntry.type} (${aEntry.direction}, field ${aEntry.number}) is SENT by ${where.sender} ` +
           `and handled by nothing in ${where.handler}. It reaches the other side and is dropped.`
  }

  if (aEntry.verdict === 'handled-but-never-sent') {
    return `${aEntry.type} (${aEntry.direction}, field ${aEntry.number}) has a handler in ` +
           `${where.handler} that NOTHING triggers - no code in ${where.sender} ever sends it.`
  }

  return `${aEntry.type} (${aEntry.direction}, field ${aEntry.number}) is routed by the protocol ` +
         `but neither sent by ${where.sender} nor handled by ${where.handler}.`
}
