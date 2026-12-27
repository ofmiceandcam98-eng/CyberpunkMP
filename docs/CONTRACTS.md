# NCO shared contracts — frozen 2026-12-27

Every UI, every tool and every gameplay stream reads these from here. They are **derived from
the code on `integration/red-foundation`**, not designed on paper: each one cites the file it
comes from so it can be re-checked rather than trusted.

> **The one rule that makes the rest matter.** A client never decides a balance, an item's
> ownership, damage, eligibility, a reward or whether a trade executed. It *displays* what a
> validated server snapshot told it. Any UI that computes one of those locally is wrong even
> if the number it shows happens to be right.

---

## 1. Identity

### 1.1 Character ID — `CharacterRecord.h:573-628`

A character is identified by `CharacterId`, a **string**, never by name, slot index or
position in an array.

```
format    XXX-XXXC        e.g.  "4KM-739H"
alphabet  34679ACDEFGHJKMNPRTWXYZ      (23 symbols, prime)
payload   6 symbols, then 1 check symbol appended
```

The alphabet deliberately omits `0/O`, `1/I/L`, `2/Z`-confusables, `5/S`, `8/B`, `U/V` — it is
read aloud over voice and written on paper by admins, so the characters that get misheard are
simply not in it. **The 7th symbol is a checksum**, so a mistyped id is rejected rather than
resolving to somebody else's character.

- **Never generate one client-side.** `GenerateCharacterId()` is server-only.
- **Never parse meaning out of it.** It is opaque; the hyphen is presentation.
- **Validate before lookup**, so a typo fails as "no such character" and not as a wrong hit.
- A character that predates ids is given one **on load**, not on next save — see
  `PlayerStore::Load`. Do not assume absent means new.

### 1.2 Account ID

`DiscordId`, a string. One account holds `Characters[]` and `RetiredCharacters[]`. A retired
character still exists, keeps its id, and **can be restored** — never treat retirement as
deletion, and never reuse its id or its name.

### 1.3 Item ID — `CharacterRecord.h:244` + `Inventory.reds:97-105`

```cpp
struct ItemStack { uint64_t Id{0}; uint32_t Quantity{1}; };
```

`Id` is `TDBID.ToNumber(ItemID.GetTDBID(...))` — the game's own TweakDBID as a 64-bit number.

- **DO NOT INVENT ITEM IDs.** They come from the game's TweakDB or an operator catalogue.
- **There is no per-instance item identity.** Two identical weapons are one stack of 2, not two
  distinguishable objects. A UI that needs to show "this specific sword with this mod" is
  asking for a model that does not exist yet — say so rather than faking it.
- **One stack per `Id` is now GUARANTEED** server-side (`Economy::NormaliseInventory`, called on load at
  `PlayerStore.h:256` and on save at `ChatSystem.cpp:638`). A UI may rely on that: `Held(id)` is the true total. It was not true before
  2026-12-27, and the gap was an item-duplication exploit.
- **A save can have its inventory half REFUSED while its money half is applied**
  (`CharacterRecord::WouldWipeStoredInventory`, added 2026-12-27). A save that reports a
  balance and **zero stacks**, for a character the server knows owns some, is treated as a
  failed inventory read: the stored items are kept. So **a UI must never assume its last save
  was applied in full** — redraw from the server's snapshot, not from what it sent. This is
  also why zero stacks is not a state a client should report casually: a live character always
  holds cyberware and clothes, which are ordinary items.

---

## 2. Permissions — `PermissionLevel.h:17-58`

```
kPlayer      0
kSupport     5
kModerator  10
kEventStaff 15
kAdmin      20
kOwner      30
```

**Numeric and ordered on purpose**: a gate is `level >= kModerator`, never a set-membership
test, so a level inserted later lands in the right place without revisiting every check.

- Gaps are deliberate — insert new levels in the gaps rather than renumbering.
- **Never gate UI on the level alone.** The server re-checks. A hidden button is courtesy; the
  refusal is the security boundary.
- **`kSupport` IS a real, enforced role** - corrected 2026-12-27, an earlier note here claimed
  it was unwired and that moderator stood in, and that was wrong. The Discord role name
  `support` maps to it (`Config.h:91`), and it gates staff character slots as "the LOWEST
  staff rung, so this is the widest staff test there is" (`PlayerStore.h:876-879`). What it
  does NOT have is a feature set of its own: it is used as a FLOOR (`>= kSupport` means "any
  staff at all"), not as a distinct capability. Build support-aware surfaces on that floor,
  and check the specific gate before assuming a given action is open to it.

---

## 3. Revisions — `CharacterRecord.h:449`, `EconomyMigration.h:73-76`

`MoneyRevision` (`uint64_t`) advances **once per thing that happened**, not once per field
touched. A trade of 2,000 eddies and three items is **one** revision per participant.

- **An item-only trade MUST NOT advance it.** Advancing there tells a client its balance moved
  when nothing touched it. This is deliberate and tested.
- Only the trade/commit boundary advances it. The arithmetic primitives deliberately do not, so
  there is exactly one place it can move.
- `MoneyMigratedAt` + `MoneyRevision` are a **pair**. Valid states:
  `(0, 0)` unmigrated · `(>0, >=1)` migrated. Either one set alone is **corruption** and is
  reported, not repaired.

**For UI:** treat a revision as a staleness token. If you hold revision *N* and a snapshot
arrives at *N*, your view is current; at `> N`, redraw; at `< N`, discard it — it is a late
packet, not news.

---

## 4. Persistence — `RecordFiles.h`, `PlayerStore.h` (changed 2026-12-27)

One file per account: `players.d/<DiscordId>.json`. **`players.json` is gone**, retired as
`players.json.pre-split` on first start.

- A write is **refused** if the file changed since this instance read it. Conflicts are logged
  and retried; nothing is overwritten.
- **Once `players.d/` exists, dropping in a `players.json` does nothing.** That used to be the
  restore procedure. Anyone writing admin or backup tooling must target the directory.
- This layer **detects** a concurrent writer; it does **not** arbitrate ownership. Deciding
  which instance owns a player does not exist yet.

---

## 5. Protocol — `code/protocol/`

42 messages are DECLARED in `server.proto` and 26 in `client.proto`, but only **33 and 21 are
ROUTED** by a `oneof content` block. The difference matters: a declared-but-unrouted type is
NESTED inside another message (an `Attribute` inside a `CharacterSummary`) and is never sent
on its own, so it has no sender or handler of its own to look for. The routed count is the one
to reason about.

- **Changing `server.proto` or `client.proto` is a self-enforcing FLAG DAY.** Both halves ship
  together. A `common.proto` content change is a flag day by convention.
- Field numbers are permanent. Add; never renumber, never reuse.
- **A message must have both ends.** Two currently do not: `NotifyQuestSkip` is sent and handled
  by nobody; `NotifyInteraction` is handled and sent by nobody. Nothing detects this shape, so
  check both trees before assuming a message works.

---

## 6. States every UI must handle

Not optional, and not decoration — each has produced a real bug:

| state | why it exists |
|---|---|
| loading | a snapshot has been asked for and has not arrived |
| empty | zero items is not an error and must not read as one |
| disabled | the action exists but not for you right now |
| error | the server refused and said why — **show its words** |
| permission denied | distinct from error; the refusal is the boundary |
| stale | your revision is behind; the view is not current |
| disconnected | nothing on screen is authoritative any more |

**Refusal text comes from the server.** `DeepDive::Describe` returns `"Deep Dive Port not
installed"`, `"Incompatible OS"`, `"Chair occupied"` precisely so the UI shows them verbatim. A
refusal translated at the UI boundary becomes two strings that drift apart.

---

## 7. Server-authoritative systems that already exist — build on these, do not re-implement

| system | file | tests |
|---|---|---|
| statistics (HP, attributes, humanity) | `StatBlock.h` | 130 checks |
| armour | `Armour.h` | 142 |
| cyberware install/humanity cost | `Cyberware.h` | 145 |
| progression | `Progression.h` | 178 |
| Deep Dive entitlement | `DeepDive.h` | 41 |
| economy mutation | `EconomyMutator.h` | — |
| persistence | `RecordFiles.h` + `PlayerStore.h` | 28 suites total |

**Deep Dive, specifically:** a chair requires a Deep Dive Port **installed as cyberware**.
Owning the item is not installation, and that is enforced by the type signature — every
function reads a `Cyberware::Loadout`, and no parameter exists through which an inventory could
be passed. **Ordinary access points need no port and no chair**, and that is a separate
function on purpose.

---

## 8. Known-false things, so nobody designs against them

- **Nothing here is runtime-tested.** No two-client session has ever run. Every claim is "it
  compiles and the tests pass".
- **Four address hashes are dead-but-guarded on 2.51**, so four client features silently
  degrade: remote player appearance, garment variants, network vehicle rigid bodies, vehicle
  drivability.
- **Worn equipment IS persisted** - `Worn` (`std::vector<uint64_t>`) is in the serialisation
  macro and is filled from the puppet's AppearanceComponent on save (`ChatSystem.cpp:1051`).
  An earlier audit claimed it was not; that was wrong and is corrected here. What it holds is
  equipment ids, with the same no-per-instance-identity caveat as inventory.
- There is no support-ONLY capability; `kSupport` is a floor, not a feature set (see §2).
