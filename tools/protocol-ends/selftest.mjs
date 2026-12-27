/*
 * Selftest for the one-end-only protocol check.
 *
 * Fixtures are inline strings, not the real repo: a check that can only be exercised against
 * the tree it is checking is a check that silently stops working the day the tree changes
 * shape. Every case here is one the real code has actually produced.
 */

import {
  routedMessages, handles, sends, auditDirection, problems, describe
} from './library.mjs'

let checks = 0
let failed = 0

function expect (aCondition, acWhat) {
  ++checks
  if (aCondition) console.log(`ok    ${acWhat}`)
  else { ++failed; console.log(`FAIL  ${acWhat}`) }
}

// --- routedMessages -------------------------------------------------------

const proto = `
syntax = "proto3";

message Attribute {
    uint32 type = 1;
}

message NotifyMoney {
    int64 amount = 1;
}

message Protocol {
    oneof content {
        AuthenticationResponse authentication_response = 1;
        NotifyMoney notify_money = 20;
        NotifyQuestSkip notify_quest_skip = 21;
        // NotifyRetired notify_retired = 22;
        NotifyInteraction notify_interaction = 19;
    }
}
`

{
  const routed = routedMessages(proto)

  expect(routed.length === 4, 'only the routed messages are listed, not every declared type')

  expect(!routed.some((m) => m.type === 'Attribute'),
         'a type that is merely nested is NOT treated as routable - it is never sent on its own')

  expect(!routed.some((m) => m.type === 'NotifyRetired'),
         'a commented-out field is not read as a live one')

  const money = routed.find((m) => m.type === 'NotifyMoney')
  expect(money && money.field === 'notify_money' && money.number === 20,
         'the field name and number come through, so a report can name the wire field')
}

{
  // The brace walk: the oneof is nested inside `message Protocol {`, and stopping at the
  // first closing brace would truncate the list.
  const nested = `
message Protocol {
    oneof content {
        A a = 1;
        B b = 2;
    }
    message Inner { uint32 x = 1; }
}
`
  expect(routedMessages(nested).length === 2,
         'the block is found by walking braces, not by matching to the first close')

  expect(routedMessages('message Protocol { }').length === 0,
         'a proto with no oneof yields nothing rather than throwing')
}

// --- handles --------------------------------------------------------------

{
  expect(handles('void NetworkWorldSystem::HandleInteraction(const PacketEvent<server::NotifyInteraction>& m)',
                 'NotifyInteraction'),
         'a handler definition is recognised')

  expect(handles('void HandleMove(PacketEvent<client::MoveEntityRequest>& aMessage) noexcept;',
                 'MoveEntityRequest'),
         'so is a declaration, with no const and a different namespace')

  expect(handles('PacketEvent< const server::NotifyMoney >', 'NotifyMoney'),
         'whitespace inside the angle brackets does not hide it')

  expect(!handles('PacketEvent<server::NotifyMoneyExtra>', 'NotifyMoney'),
         'a LONGER type name is not a match - NotifyMoney must not be satisfied by NotifyMoneyExtra')
}

// --- sends ----------------------------------------------------------------

{
  expect(sends('    server::NotifyQuestSkip notify;', 'NotifyQuestSkip'),
         'constructing the message counts as sending it')

  expect(sends('client::AuthenticationRequest request;', 'AuthenticationRequest'),
         'and so does the client-side equivalent')

  expect(!sends('void HandleX(const PacketEvent<server::NotifyInteraction>& m) { }', 'NotifyInteraction'),
         'A HANDLER IS NOT A SENDER. This is the whole trap: the receiving side names the same ' +
         'type, and counting it would make every handler look like a sender and report nothing')

  expect(!sends('// server::NotifyMoney money; - removed, see MAP', 'NotifyMoney'),
         'a mention with no declaration shape is not a send')
}

// --- auditDirection + problems -------------------------------------------

{
  const senderText = `
    server::NotifyMoney money;
    server::NotifyQuestSkip notify;
    server::AuthenticationResponse response;
  `

  const handlerText = `
    void HandleMoney(const PacketEvent<server::NotifyMoney>& m);
    void HandleInteraction(const PacketEvent<server::NotifyInteraction>& m);
    void HandleAuth(const PacketEvent<server::AuthenticationResponse>& m);
  `

  const audit = auditDirection({
    protoText: proto, senderText, handlerText, direction: 'server->client'
  })

  const byType = Object.fromEntries(audit.map((e) => [e.type, e]))

  expect(byType.NotifyMoney.verdict === 'wired',
         'a message with both halves is wired')

  expect(byType.NotifyQuestSkip.verdict === 'sent-but-never-handled',
         'NotifyQuestSkip: sent by the server, handled by nobody - the real bug, caught')

  expect(byType.NotifyInteraction.verdict === 'handled-but-never-sent',
         'NotifyInteraction: a handler nothing triggers - the other real bug, caught')

  const bad = problems(audit)
  expect(bad.length === 2, 'exactly the two broken ones are reported')

  expect(describe(byType.NotifyQuestSkip).includes('code/client'),
         'the message names the tree the MISSING half belongs in, not just the type')

  expect(describe(byType.NotifyInteraction).includes('NOTHING triggers'),
         'and says which half is missing, because the two need opposite fixes')
}

{
  // Exemptions, for a message that is deliberately one-ended and documented as such.
  const audit = auditDirection({
    protoText: proto,
    senderText: 'server::NotifyMoney money;',
    handlerText: '',
    direction: 'server->client',
    exempt: ['NotifyMoney']
  })

  const money = audit.find((e) => e.type === 'NotifyMoney')
  expect(money.verdict === 'sent-but-never-handled' && money.exempt === true,
         'an exemption records the verdict rather than hiding it, so the list stays honest')

  expect(!problems(audit).some((e) => e.type === 'NotifyMoney'),
         'but an exempted message does not fail the gate')
}

console.log(`\n${checks} checks, ${failed} failed`)
process.exit(failed === 0 ? 0 : 1)
