# protocol-ends

Finds protocol messages wired at **one end only**.

```
node tools/protocol-ends/check.mjs     # exit 1 if any are
node tools/protocol-ends/selftest.mjs  # 22 checks, inline fixtures, no repo needed
```

## Why this exists

A message needs two halves to do anything: something constructs and sends it, and something on
the other side has a handler registered for it. **Either half alone compiles, links, passes
every test we have, and does nothing at runtime.** There is no error to go looking for, which
is why the two known cases were both found by hand, months apart, and why three more had never
been found at all.

What it found on first run against the tree (2026-12-27):

| message | field | verdict |
|---|---|---|
| `NotifyInteraction` | 19 | handler in `code/client`, **nothing sends it** |
| `NotifyQuestSkip` | 21 | sent by `code/server`, **handled by nothing** |
| `NotifyWeaponEvent` | 27 | sent by `code/server`, **handled by nothing** |
| `NotifyWeaponState` | 28 | sent by `code/server`, **handled by nothing** |
| `NotifyQuickhackResult` | 31 | sent by `code/server`, **handled by nothing** |

The last three were not previously known. All five were confirmed by hand: the three new ones
appear **nowhere** in `code/client`, in C++ or in redscript — only the server mentions them.

## What counts as each half

- **Sent** — the message type is *constructed*: `server::NotifyQuestSkip notify;`
- **Handled** — a handler is keyed on the type: `PacketEvent<server::NotifyQuestSkip>`

**A handler is not a sender.** The receiving side names the same type, and counting that would
make every handler look like a sender, so the check would report nothing and look healthy. That
is the central trap and it has its own assertion in the selftest.

Comments are stripped before matching. The selftest caught why: a commented-out send matched
the send pattern, so a message somebody had deliberately stopped sending still counted as sent
— hiding the exact bug this is for.

## Scope and limits

- Only messages routed by `oneof content` are checked. A type merely *nested* inside another
  (an `Attribute` inside a `CharacterSummary`) is never independently sent, and listing it
  would make every such type a false positive.
- `build/`, `vendor/`, `node_modules/`, `.git/` and `distrib/` are skipped — vendored sample
  code would otherwise read as a real send.
- **It is a lint, not a proof.** It confirms both halves *exist*; it cannot tell you the
  handler does something useful, or that the send is reachable. A message can pass this and
  still be dead.
- **It assumes a send is a DECLARATION** (`server::NotifyX notify;`). Verified against the tree
  on 2026-12-27: every send in `code/server` and `code/client` is written that way, 60 distinct
  types across both. A send written as a TEMPORARY passed straight into a call
  (`SendToClient(server::NotifyX{...})`) would be MISSED, and the message would be falsely
  reported as never sent. If that style ever appears, widen `sends()` - do not exempt the
  message, which would hide a real bug behind a tool limitation.
- It does not scan redscript for handlers. No message is currently handled there, so this has
  not bitten — but if a redscript handler is ever added, this will report a false positive.
  Fix it by extending `collect()`, not by exempting the message.

## Exemptions

`EXEMPT` in `check.mjs` is for a message that is deliberately one-ended, **with the reason
written next to it**. It is not a way to quiet the gate: the audit still records the true
verdict, so an exemption never makes the report lie about what is wired.
