# Acceptance matrix — Night City Online on Cyberpunk 2077 patch 2.51

**Owner:** workstream 6 (QA, security, acceptance). **Written:** 2026-12-26.
**Status of the document itself:** live. Rows are updated in place as evidence arrives;
nothing in here is retired until the evidence named in its own row has been produced.

---

## 0. The rule this document exists to enforce

> **A unit test is never a completed gameplay test, and this document must make confusing
> the two impossible.**

Automated checks and in-game checks are in **two separate tables** (§2 and §3) with
**different status vocabularies** and **different evidence columns**. They are never summed,
never averaged, and a green §2 is not partial credit towards §3. The only sentence that may
be written about §3 today is the one in §1.

The reason this rule is written down at all: every automated check in §2 runs on a developer
machine with no game, no client and no second player. A passing economy test proves the
arithmetic in `PlayerStore::ApplyTrade`. It proves nothing about whether two people standing
in Night City can trade, because nobody has started a client on 2.51.

### Status vocabulary

| Table | Value | Means |
|---|---|---|
| §2 automated | `PASS` | Compiled and run, by a named person, on a named date. The run's output is the evidence. |
| §2 automated | `NOT RUN` | The check exists but nobody has executed it in this cycle. Not a pass. |
| §2 automated | `NO CHECK` | Nothing automated covers this. Not a pass, and not a gap in the game — a gap here. |
| §3 in-game | `NOT TESTED` | No human has performed this on 2.51. **The default, and currently the value of every row.** |
| §3 in-game | `BLOCKED` | `NOT TESTED` **and currently unexecutable on this machine** — see §1. Strictly worse than `NOT TESTED`; it means scheduling it is not enough. |
| §3 in-game | `PASS` / `FAIL` | A human performed the procedure, captured the named evidence, and signed the row with their name and the date. Nothing else may put a `PASS` here. |

Nobody may set a §3 row to `PASS` without filling the **Evidence captured** column with the
actual log path, line, or screenshot. A row whose evidence column is empty is `NOT TESTED`
whatever the status column says.

---

## 1. Where this stands, in one paragraph

The game on this machine is on 2.51 and RED4ext initialises against it. Our REDscript
compiles clean. **NCO itself cannot load on this install**, because the only 2.51 install on
this machine belongs to a rival multiplayer mod (OPEN//77) whose installer has written our
plugins into RED4ext's ignore list, and there is no disk for a second install (75.2 GB free,
~80 GB needed). **Every row in §3 is therefore `BLOCKED`, not merely unscheduled.** No part
of the in-game surface of NCO has been exercised on 2.51 by anybody. Treat every gameplay
claim about 2.51 as unverified until a row in §3 carries evidence and a signature.

### What is confirmed, and by whom

Recorded here because it was measured, not inferred. Attribution matters: a row's value is
only as good as the person who ran it.

| Fact | Evidence | Confirmed by |
|---|---|---|
| Game is on 2.51 | RED4ext log: `Product version: 2.51`, file version `3.0.88.65183`, `913949 game addresses loaded`, `RED4ext has been successfully initialized`, on RED4ext 1.30.0 | swarm lead, 2026-12-26 |
| Our REDscript compiles | `scc` completes in ~4s (it used to hang on a modal dialog indefinitely); **0 errors in our 51 files** | swarm lead, 2026-12-26 |
| The 19 remaining script errors are **not ours** | 14 × `DUP_FN_ANN` in the *installed* `Codeware\Scripts\Codeware.Global.reds` for methods that exist natively on 2.51, plus 4 cascading `import Codeware.*` failures | swarm lead, 2026-12-26 |
| Prerequisite loading is **PARTIAL** | RED4ext log loads only 3 plugins — ArchiveXL 1.28.6, Open77 0.0.1, TweakXL 1.12.0 | swarm lead, 2026-12-26 |
| NCO native loading is **BLOCKED** | `red4ext/config.ini` carries `ignored = ["Codeware", "CyberpunkMP", "input_loader", "zzzCyberpunkMP"]`, written by OPEN//77's installer. Two of those are ours; two are prerequisites we require. | swarm lead, 2026-12-26 |
| Launcher rollback has a **real gap** | A known-good snapshot is captured after every proven-good install, but the only route to restore it (`prerelease:restore`) is dev-role gated — a player gets the protection with no way to reach it. The snapshot is also taken *after* the post-install audit, so the first update after this ships has no fallback; the second onward does. | swarm lead, 2026-12-26 |
| Two server-authority holes are open | `tools/tests/authority_test.cpp`, 16 checks, run 2026-12-26 — see §4 | workstream 6, 2026-12-26 |

### Which machine could execute §3

None of the in-game rows can be executed here while the 2.51 install is owned by OPEN//77.
To clear `BLOCKED` on any §3 row, **one** of the following has to be true first, and the row
should record which:

1. **A second Cyberpunk install on this machine** — needs ~80 GB free; there is 75.2 GB.
   Blocked on disk, not on effort.
2. **This install reclaimed** — `red4ext/config.ini`'s `ignored` list is removed or trimmed
   so `Codeware`, `CyberpunkMP`, `input_loader` and `zzzCyberpunkMP` load. This is a
   destructive change to somebody else's working install and **is a human decision, not
   ours** — whoever makes it should expect OPEN//77 to stop working.
3. **zeldfep's machine** — a separate install on 2.51, reached as a test build through
   **Tools > Test builds** in the launcher (one click, admin-gated, installs the whole
   payload). This is the lane the launcher decree exists for and it is the **recommended
   route** for every two-client row, because the two-client rows need a second machine
   regardless.

Rows marked **2 clients** cannot be done on one machine at all, however the install
question is resolved.

---

## 2. Automated checks — what a developer machine can prove

**These are not gameplay results.** Every row here runs with no game, no client and no
second player.

`tools/Verify.ps1` is the gate that runs the C++ tests in `tools/tests/`. It was **not run
for this document**: it invokes `tools/CheckScripts.ps1`, which drives `scc` against the live
game install, and the user is playing on this machine right now. Rows below are therefore
marked `NOT RUN` unless somebody named actually executed them.

| # | Check | How it runs | Evidence | Status | Who / when |
|---|---|---|---|---|---|
| A1 | Economy primitives — debit/credit ceilings, stack merge, uint32 wrap, revision policy | `tools/tests/economymutator_test.cpp` | stdout: every line `ok`, exit 0 | `NOT RUN` | — |
| A2 | Trade conservation, many permutations | `tools/tests/trade_test.cpp` | `TOTAL MONEY IS UNCHANGED`, `TOTAL AMMO IS UNCHANGED`, exit 0 | `NOT RUN` | — |
| A3 | Trade conservation through the **real** `PlayerStore` incl. persistence to disk | `tools/tests/trade_real_test.cpp` | `DISK: the payer's balance persisted`, exit 0 | `NOT RUN` | — |
| A4 | Trade abuse matrix — self-trade, ghost character, unowned item, over-quantity, over-balance, half-trade both orderings, replay | `tools/tests/trade_abuse_test.cpp` | `all trade-abuse checks passed`, exit 0 | `NOT RUN` | — |
| A5 | **Server-authority witnesses** — duplicate-stack ledger gap, two-instance file clobber | `tools/tests/authority_test.cpp` | **16 checks, all `ok`, exit 0, clean at `/W4`** | **`PASS`** | workstream 6, 2026-12-26 |
| A6 | Request idempotency — TTL, per-owner cap, global cap, oldest-first eviction | `tools/tests/requestledger_test.cpp` | exit 0 | `NOT RUN` | — |
| A7 | Chat flood control — a human talking is never refused, a flood is refused and told once | `tools/tests/ratelimit_test.cpp` | exit 0 | `NOT RUN` | — |
| A8 | Permission ladder — support excluded from every `>= kModerator` check | `tools/tests/perm_test.cpp` | exit 0 | `NOT RUN` | — |
| A9 | Atomic file replacement — never truncated, never half-written | `tools/tests/atomicwrite_test.cpp` | exit 0 | `NOT RUN` | — |
| A10 | Character lifecycle / slots / body-type guard / economy migration / revisions | `characterlifecycle_test`, `characterslots_test`, `character_body_test`, `economymigration_test`, `economyfields_test`, `legacymetadata_test`, `playerstore_migration_test`, `revision_test` | exit 0 each | `NOT RUN` | — |
| A11 | Movement, seats, voice, calls, contacts | `movement_test`, `seats_test`, `voice_test`, `call_test`, `contact_test` | exit 0 each | `NOT RUN` | — |
| A12 | RED statblock / armour / cyberware / progression (workstreams 5 & 6 of the RED work) | `statblock_test`, `armour_test`, `cyberware_test`, `progression_test` | exit 0 each | `NOT RUN` | — |
| A13 | Launcher — framework version detection | `code/launcher-lite/` `frameworkversions`, **62 checks** | test output | `PASS` | swarm lead, 2026-12-26 |
| A14 | Launcher — script compile detection | `scriptcompile`, **81 checks** | test output | `PASS` | swarm lead, 2026-12-26 |
| A15 | Launcher — rollback | `rollback`, **73 checks** | test output | `PASS` | swarm lead, 2026-12-26 |
| A16 | Launcher — RED4ext log parsing | `red4extlog`, **55 checks** | test output | `PASS` | swarm lead, 2026-12-26 |
| A17 | Launcher — PE version reading | `peversion`, **38 checks** | test output | `PASS` | swarm lead, 2026-12-26 |
| A18 | **Two-client anything** | — | — | **`NO CHECK`** — and there can never be one here. See §3. | — |

**A5 is the only C++ row in this table that was executed for this document**, and it is a
defect witness: it passes because the holes it describes are still open. Read §4 before
reading A5 as good news.

---

## 3. In-game acceptance — the rows that decide whether NCO works

**Every row below is `NOT TESTED`. Every row below is additionally `BLOCKED` (§1).**
No row here has been attempted on 2.51 by anybody.

Columns: **C** = how many clients the row needs. **Evidence captured** is filled in by
whoever runs it; an empty cell means the row is untested regardless of what the status says.

### 3.1 Boot and load

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G1 | Clean vanilla launch | 1 | With every mod removed or disabled, launch `Cyberpunk2077.exe` and reach the main menu. | A screenshot of the main menu showing the build string, **and** `REDEngine\ReportQueue` containing no new crash folder with a timestamp inside the attempt window. | Menu reached; no new minidump; game version reads 2.51. | `NOT TESTED` / `BLOCKED` | |
| G2 | Prerequisite loading | 1 | Launch with the full prerequisite set installed. Read `red4ext/logs/red4ext.log` from the top. | The log's plugin list. Each of **RED4ext 1.30.0, Codeware, ArchiveXL, TweakXL, Input Loader** must appear with a version, and `red4ext/config.ini` must **not** name any of them in `ignored`. | Every required prerequisite loads with a version line. **Currently fails:** only 3 of them load (§1). | `NOT TESTED` / `BLOCKED` — **known PARTIAL** | RED4ext log, 2026-12-26: ArchiveXL 1.28.6, Open77 0.0.1, TweakXL 1.12.0 only |
| G3 | NCO native loading | 1 | Launch with NCO installed. Grep the RED4ext log for `CyberpunkMP`. | The log line naming the plugin and its version, **and** the absence of any `failed to load` for it. | `CyberpunkMP` loads with a version. **Currently impossible:** it is in `ignored` (§1). | `NOT TESTED` / `BLOCKED` — **known BLOCKED** | `red4ext/config.ini`: `ignored = [... "CyberpunkMP" ... "zzzCyberpunkMP"]` |
| G4 | REDscript compilation | 1 | Launch and read `r6/cache/redscript.log` (or run `scc` by hand against the install — **not while somebody is playing**). | The error count and the file each error is in. | **Zero errors attributable to files under `code/assets/redscript/`.** Errors in third-party scripts are recorded, attributed, and do **not** fail this row — but they must be named. | `NOT TESTED` in game. **Our half: `PASS` on the compiler** | scc, 2026-12-26: 0 errors in our 51 files; 19 errors all in installed `Codeware.Global.reds` (14 × `DUP_FN_ANN`) + 4 cascading `import Codeware.*` |

> **G4 is the row most likely to be misread.** "Our REDscript compiles" is a *compiler*
> result, confirmed. It is not "the scripts run in game" — nothing has run in game. The row
> stays `NOT TESTED` until a client reaches the menu with our scripts loaded.

### 3.2 Identity and embodiment

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G5 | Character creation | 1 | From the main menu, enter MULTIPLAYER, create a character: pick a lifepath, set an appearance, choose a name. | Server log: `[StarterKit] <user> - character '<name>', lifepath <path>, <n> eddies` followed by `starterKitGranted=true`; **and** the character's entry in `players.json` with a non-empty `CharacterId`, `Appearance` over 1024 bytes, and `StarterKitGranted: true`. | A record exists, the kit was granted exactly once, and `Money` is 20000. | `NOT TESTED` / `BLOCKED` | |
| G6 | Character selection | 1 | Disconnect and rejoin. Select the existing character rather than creating one. | Server log showing the character loaded by `CharacterId`; **and** the client rendering that character, not Veronica. | The same `CharacterId` comes back with the same name, money and inventory. **Seeing the template character means the character load failed** — that is a `FAIL`, not a cosmetic issue. | `NOT TESTED` / `BLOCKED` | |
| G7 | Appearance and spawning | **2** | Both clients join. Each looks at the other. | A screenshot **from each client** of the other player, plus the server's stored `IsMale` for both. | Each client sees the other's chosen body type and face — not a default, not the template, not their own appearance. Body type matches the stored `IsMale` on both. | `NOT TESTED` / `BLOCKED` | |
| G8 | Spawn stability | **2** | Both clients join within 60 s of each other and stay embodied for 5 minutes. | `REDEngine\ReportQueue` on both machines; read `stacktrace.txt` first in any new folder. | No new minidump on either machine. **A crash on the joining client and a crash on the already-present client are different bugs — record which.** | `NOT TESTED` / `BLOCKED` | |

### 3.3 The world

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G9 | Movement and animations | **2** | Client A walks, sprints, crouches, jumps and falls within sight of client B. Repeat with B moving and A watching. | A screen recording from the **observing** client, plus the server's `[MOVEMENT]` trace for the same window. | B sees A's position track A's own view within roughly a body-width, and sees the matching animation state (walk vs sprint vs crouch). A frozen T-pose, a sliding figure, or a position that lags by seconds is a `FAIL`. | `NOT TESTED` / `BLOCKED` | |
| G10 | Combat | **2** | A shoots B once with a ranged weapon at close range; then once at ~200 m; then from over 250 m. B shoots back. Then A shoots B until B is downed. | The server's `[COMBAT]` line for every event: `claimed`, `allowed`, `health x -> y`, and `DOWNED` on the transition. | Health falls on the server and on both clients by the same amount. The over-250 m shot is **refused** (`Refused a combat event ... target is Nm away`). Lethal damage produces `DOWNED`, never dead. A second hit on a downed player does **not** restart their bleedout. | `NOT TESTED` / `BLOCKED` | |
| G11 | Medical | **2** | With B downed: A runs `/assess`, `/stabilize`, waits 8 s, `/revive`, waits 12 s. Then repeat and let a bleedout run to 180 s with nobody treating. | Server log `[MEDICAL]` lines: `began stabilising`, `stabilised`, `began reviving`, `revived at 15%`, and in the second run `bled out after 180s`. | B comes back at 15% health and both clients agree they are standing. An untreated B reaches `kDead` at 180 s, not before and not never. **Also check:** start a treatment then walk out of range — see §4 gap 9. | `NOT TESTED` / `BLOCKED` | |
| G12 | Vehicles | **2** | A enters a vehicle as driver; B enters the same vehicle as a passenger; A drives 500 m; both exit. Then B tries to take the driver's seat while A is in it. | `/vehseats` output from the server before, during and after; plus a recording from the passenger. | B sees the vehicle move with A in it, from inside it. Seat identity is stable — B does not end up driving, and the second claim on an occupied seat is refused. **The remote-vehicle-mount crash is a known separate signature — match the stack before blaming spawn.** | `NOT TESTED` / `BLOCKED` | |

### 3.4 Possessions

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G13 | Inventory persistence | 1 | Pick up or be granted an item. Note it. Disconnect. Reconnect. | The item in `players.json` **before** the reconnect and the same item in the client's inventory **after**. | **What a player picks up never vanishes.** The item is in both. | `NOT TESTED` / `BLOCKED` | |
| G14 | Currency, server-side | **2** | A runs `/pay <B> 500`. Then A runs `/pay <B>` for more than A holds. Then A and B complete a `/trade` of items and money both ways. | The audit ledger (`money.change` and `trade.completed` lines) **and** `players.json` before and after each step. | Totals are conserved: A+B's money after equals A+B's money before, every time. The over-balance payment is refused and moves nothing. **Both clients' displayed balance matches the server's** after each step. | `NOT TESTED` / `BLOCKED` | |
| G15 | Duplication, by hand | **2** | The §4 gap list, exercised live: replay a trade confirm; disconnect mid-trade; disconnect mid-commit; trade then immediately disconnect before autosave; `/character new confirm` then re-make and trade the new kit away. | `players.json` and the audit ledger at every step, plus the server log. | **No step increases the total of anything.** Any step that does is a release blocker, not a bug report. | `NOT TESTED` / `BLOCKED` | |

### 3.5 Communication

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G16 | Text | **2** | A types in local chat within range of B, then walks out of range and types again. Both send 30 lines in 5 s to trip the flood limit. | Both clients' chat panes (screenshots) and the server's chat log. | In range: B sees it. Out of range: B does not. The flood is refused and the flooder is told **once**, not once per message. | `NOT TESTED` / `BLOCKED` | |
| G17 | Voice | **2** | A talks for 10 s near B; then from across the district. | A recording with audio from B's machine, plus the server's voice-frame counters. | B hears A nearby and does not hear A far away. No stuck-open microphone after A stops — silence is the absence of frames, so a gap must actually be silent. | `NOT TESTED` / `BLOCKED` | |

### 3.6 Session lifecycle

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G18 | Reconnect | **2** | A disconnects by closing the game while B stays connected. A rejoins. Repeat with A killing the process rather than quitting cleanly. | Server log `OnDisconnection` and the rejoin; B's client before, during and after; `players.json` position and inventory across the gap. | A comes back as the same character, at or near where they left, with the same possessions. **B's client removes A's puppet on disconnect and re-adds it on rejoin — not two puppets, not a frozen one.** | `NOT TESTED` / `BLOCKED` | |
| G19 | Shutdown | **2** | With both clients connected, stop the server cleanly. Then restart it and have both rejoin. | `players.json` immediately after the shutdown; both clients' behaviour at the moment the server goes. | Nothing is lost and nothing is duplicated across the restart. Both clients notice the server has gone rather than hanging. In-flight trades are simply gone (sessions are in memory by design) — **a trade that was mid-commit must not reappear**. | `NOT TESTED` / `BLOCKED` | |
| G20 | Crash recovery | 1 | Kill the server process (not a clean stop) immediately after a trade commits. Restart. | `players.json` and the audit ledger. | The committed trade is on disk, or it is not — but **never half of it**. The ledger lets whichever it was be reconstructed. | `NOT TESTED` / `BLOCKED` | |

### 3.7 Launcher

| # | Row | C | Procedure | Evidence required | Pass criterion | Status | Evidence captured |
|---|---|---|---|---|---|---|---|
| G21 | Launcher health — install detection | 1 | On a machine with the game installed, open the launcher and read its detection panel. | The detection output naming the install path, game version, and each framework's version. | All six detections report, with evidence, and the versions match what the RED4ext log says. **The automated half is `PASS` (A13–A17); this row is whether a human sees the right answer on a real install.** | `NOT TESTED` | |
| G22 | Launcher health — one-click build | 1 | Press **Play**. Then **Tools > Test builds** as an admin-gated user. | What appears on disk afterwards, file by file — **not the exit code**. The release/tag, the files, the endpoint's answer. | A build arrives with no command typed by anybody. A zero exit code with no files is a `FAIL`. | `NOT TESTED` | |
| G23 | Launcher rollback | 1 | Install a known-bad build over a known-good one and attempt to get back. | The snapshot on disk, and the exact route a **player** takes to restore it. | A player can reach the restore. **Currently `FAIL` by inspection:** the snapshot exists but `prerelease:restore` is dev-role gated, so a player has the protection and no way to use it. Also the snapshot is taken *after* the post-install audit, so the **first** update after this ships has no fallback. | `NOT TESTED` — **known gap, see §1** | `prerelease:restore` is dev-role gated |
| G24 | Uninstall footprint | 1 | Install, then uninstall. Walk every write location in the footprint, both layers. | A directory listing of each location, after. | **Nothing is left.** One stray file is a `FAIL` — that is what the footprint rule means. | `NOT TESTED` | |

---

## 4. Server authority and duplication — the audit

Pure code reading, done 2026-12-26 against `code/server/native/`. Two of the findings are
backed by a test that was **compiled and run** (`tools/tests/authority_test.cpp`, 16 checks,
all passing, exit 0, clean at `/W4`). The rest are reasoned from the source and are marked
as such.

### What is already solid — so nobody re-derives it

Read this before filing anything: these are guarded **and** tested, and the guards are
load-bearing.

- **`EconomyMutator.h` is all-or-nothing and does not clamp.** A debit larger than the
  balance *fails* rather than zeroing; a credit past the ceiling *fails* rather than
  saturating (`EconomyMutator.h:84`, `:105`). `Transfer` checks the recipient's headroom
  **before** the payer is touched and unwinds the debit if the credit still fails
  (`:128–156`). One ceiling (`kMaxPlausibleMoney`) is shared by the save path, the migration
  and trade, so a balance cannot be legal in one place and impossible in another.
- **`ApplyTrade` is atomic in memory**: both records copied, both copies mutated, validated
  on the copies, written back only on total success, **one** flush (`PlayerStore.h:1051`).
- **Revision headroom is validated before any mutation**, not discovered afterwards
  (`PlayerStore.h` in `ApplyTrade`; `EconomyMutator.h:316`), and a revision advances **once
  per transaction per participant whose money changed** — never per primitive call.
- **The confirmation race is closed.** Any change to either offer calls `Touch()` on **both**
  offers, clearing both confirmations (`ChatSystem.cpp:4697–4698`, `:4781–4782`), so nobody
  can agree to one deal and receive another.
- **One live trade per character** is enforced at the caller, for **both** parties
  (`ChatSystem.cpp:4952`, `:4958`).
- **Reservations are the offers themselves** — `ReservedMoney` and `ReservedItems` sum live
  offers rather than keeping a parallel table that could drift (`TradeStore.h:222`, `:239`),
  and `/pay` subtracts them (`ChatSystem.cpp:3861`), so money promised in a trade cannot also
  be sent by phone.
- **A committing trade cannot be cancelled** by a disconnect, a death or a timeout
  (`TradeStore.h:286`).
- **Trade distance is re-checked every tick**, not only at the start
  (`ChatSystem.cpp:1480–1504`).
- **Combat impersonation is unsayable** — `CombatEventRequest` carries no attacker field;
  the authenticated connection decides who is attacking (`client.proto`, `CombatEventRequest`).
  Replays are dropped by a rising per-attacker sequence, damage is clamped to 100 per hit,
  non-finite and negative damage is dropped, and attacks beyond 250 m are refused
  (`Level.cpp:1810–1880`).
- **Identity is never client-supplied** — Discord id at connect, `CharacterId` server-side;
  bans are keyed on the Discord id because it is the only identifier a player cannot change
  (`BanList.h`), and a malformed ban file **refuses to load** rather than silently unbanning
  everyone (`BanList.h:293–299`).
- **`RequestLedger` is bounded three ways** — TTL, per-owner cap, global cap, with the
  per-owner pass first so a flood costs the flooder their own history and nobody else's
  (`RequestLedger.h:181–207`).
- **The permission ladder encodes Cam's support rule structurally**: `kSupport = 5` sits
  *below* `kModerator`, so every existing `>= kModerator` check excludes support
  automatically and support cannot acquire a moderation power by somebody adding one later
  (`PermissionLevel.h:201`).

### What `trade_abuse_test.cpp` does **not** cover

Asked for explicitly. It covers self-trade, ghost character, unowned item, over-quantity,
over-balance, the half-trade in **both** orderings, and documents that `ApplyTrade` is not
idempotent. It does **not** cover:

1. **Duplicate stacks of one item id** — now covered by `authority_test.cpp` §1, and it is a
   real duplication path (gap 1 below).
2. **Anything in `TradeStore.h`.** No test in the repo includes it. `ReservedMoney`,
   `ReservedItems`, `Active`, `Begin`, `EndFor`'s committing guard, `Expired` and `Sweep` are
   all untested. In particular nothing asserts that a **committing** session still counts
   towards reservations (it does — `IsTradeOver` excludes `Committing` — but that is
   load-bearing and unasserted).
3. **Two concurrent live trades for one character.** `Begin()` enforces nothing; the
   one-at-a-time invariant lives entirely at the caller. No test holds the caller to it.
4. **Replay at the trade *caller*.** The test correctly says replay protection "belongs to
   the caller" — and then nothing tests the caller. The actual protection is the state
   machine (`Open` → `Committing` → `Completed`), not an idempotency key; see gap 5.
5. **More than two parties, or a trade across a reconnect.**
6. **Anything persisted by two processes at once** — now covered by `authority_test.cpp` §2
   (gap 2 below).
7. **`AvailableMoney` with a negative balance**, and the interaction between a refused
   absurd balance and a live reservation.

### Ranked gaps

Ranked by what a hostile or merely unlucky client can actually get, worst first.

---

**1. Duplicate item stacks let a holding be spent many times over while the server's ledger
never moves.** `EconomyMutator.h:175` (`FindStack`), `EconomyMutator.h:186` (`Held`),
`PlayerStore.h` (`HeldQuantity`), `Systems/ChatSystem.cpp:590–600` (the store loop).
**PROVEN — `authority_test.cpp` §1, run 2026-12-26.**

`FindStack`, `Held` and `HeldQuantity` all take the **first** match, and
`HandleSaveCharacterRequest` stores a client's declared inventory **verbatim**, stack by
stack, with no merge pass and no duplicate-id check (`:590–600`). So a client can declare ten
stacks of one pistol. The server reports the holding as **1**. `RemoveItem` erases an emptied
stack, which **reveals the next hidden one** — so ten separate one-pistol trades all validate
honestly against `HeldQuantity`, all commit, and the sender's reported holding reads `1`
before every one of them. The measured result: **B received ten pistols from a character the
server only ever credited with one.**

The note on `Economy::FindStack` says the under-reporting is "the safe direction — nobody can
spend what the server cannot see". **That is the part that is wrong**, and it is why this is
ranked first: what the server cannot see *can* be spent, one stack at a time, invisibly to
`/inventory`, to `Held`, and to anybody reading `players.json` casually.

**Fix shape:** normalise the declared inventory **on the way in** — merge stacks by id in
`HandleSaveCharacterRequest` before storing. Not in the mutation primitives: the comment at
`EconomyMutator.h:172` is right that changing `FindStack` would change what trade believes
people own. The boundary is the save, not the primitive.

---

**2. `PlayerStore::Flush` serialises every record and replaces the whole file, so two
instances clobber each other wholesale.** `PlayerStore.h:1320`. **PROVEN —
`authority_test.cpp` §2, run 2026-12-26.**

Measured, with no threads and no race — the writes are strictly ordered and the clobber
happens anyway. Both instances load the same `players.json`; instance 1 commits a trade and
flushes (the file is correct); instance 2 then does the most ordinary thing a server does — a
position save via `Remember()`, no economy call at all — and flushes. Instance 2's pre-trade
snapshot becomes the file. **The pistol is on the recipient in instance 1's memory and on the
sender on disk at the same time**, and the balances are back to what they were before the
trade.

`AtomicWrite` makes the write all-or-nothing against a *crash*. It does nothing about a
second *writer*, and the mutex in `Flush` is a process-local mutex — it cannot see another
process.

**This is the hard blocker against the replicable-instances constraint**, which is a standing
project rule: build for load balancing and spinning up more servers, never for one process.
Everything below inherits it.

**Fix shape:** the store stops owning the whole file. A database, or at minimum per-record
writes with a shared lock. A mutex is explicitly **not** the fix, because the writers are
different processes. `ApplyTrade`'s own banner already says the write-ahead journal belongs
with the move to a database rather than bolted onto a file — that is the same conclusion
reached from the other direction.

---

**3. `/pay` persists the debit and the credit as two separate whole-file writes.**
`Systems/ChatSystem.cpp:3932–3933`. Reasoned from source.

The *arithmetic* is atomic — `Economy::Transfer` runs on copies and unwinds itself
(`EconomyMutator.h:128`). The **persistence** is not: `store.SaveCharacter(sender)` flushes,
then `store.SaveCharacter(recipient)` flushes. A crash, a serialisation failure or a disk
error between the two leaves the debit on disk and the credit not. **Money destroyed, and the
player has no way to tell.**

Compare `ApplyTrade`, which assigns both records and flushes **once** — the correct shape, in
the same file.

**Fix shape:** route `/pay` through a two-record, one-flush path. `ApplyTrade` already *is*
that path: a transfer is a trade with an empty item list on both sides. The audit ledger
records both directions, so an occurrence is repairable rather than invisible — but it is
still an occurrence.

---

**4. The declared inventory has no bound on how many stacks arrive.**
`Systems/ChatSystem.cpp:590`. Reasoned from source.

`character.Inventory.reserve(aMessage.get_inventory().size())` and then a push per stack,
with the only filter being `id == 0 || quantity == 0`. Nothing caps the count. Note what
*is* capped next to it: the appearance blob is bounded both ways (`kMinCcstate` 1 KB,
`kMaxCcstate` 256 KB, `:437–445`), chat is rate-limited, `RequestLedger` has three caps, a
trade offer is capped at `kTradeItemLimit = 24` stacks. Inventory is the one declaration with
no ceiling — and **every record is re-serialised to JSON on every flush**, so a client
declaring a hundred thousand stacks makes every subsequent save of *every* player more
expensive, permanently, until somebody edits the file.

It is also the delivery mechanism for gap 1: the duplicate-stack exploit scales with how many
stacks a client may declare.

**Fix shape:** a stack-count cap in the same breath as the merge pass from gap 1. Refuse the
save rather than truncating it — a truncated inventory destroys possessions, and
"what a player picks up must never vanish" is a hard rule.

---

**5. `RequestLedger` protects phone texts and nothing else.** `MessageStore.h:253`, `:309`;
`RequestLedger.h:20`. Reasoned from source.

Its own header says "Every phone, trade and money mutation wants this, and they must not each
grow their own half-version." Grepped: the **only** call sites are in `MessageStore`. Neither
`/pay`, nor the trade commit, nor the starter-kit grant passes a request id.

- **Trade commit** is in practice protected by its state machine — a replayed `/trade confirm`
  finds no `Open` session. Adequate **in-process**; it is state, not identity, so it does not
  survive gap 2.
- **`/pay` has no replay protection at all.** A duplicated delivery of the command moves the
  money twice. `trade_abuse_test` is explicit that `ApplyTrade` is deliberately not
  idempotent and that replay protection "belongs to the caller" — for `/pay`, the caller does
  not have it either.

**Fix shape:** give `/pay` and the trade commit a request id through the existing ledger. The
mechanism is built, bounded and tested; it is simply not wired to the two paths that move
money.

---

**6. Every new character is granted 20,000 eddies and a kit, and retiring is unbounded.**
`Systems/ChatSystem.cpp:831` (the gate), `:5686` (`/character new confirm`),
`PlayerStore.h:906` (`RetireCharacter`), `StarterKit.h:143`. Reasoned from source.

The kit is correctly gated on `StarterKitGranted`, which is per-**character** and one-way, so
rejoining does not re-grant it. But `/character new confirm` retires the character and the
next one starts with `StarterKitGranted` false — **another 20,000 eddies and another kit**.
There is no cooldown, no lifetime cap, and no cost. Slots bound how many characters exist
*at once*; they do not bound how many may be created over time. Combined with trade, the
cycle is: create, receive 20,000, trade it to an accomplice, retire, repeat.

Today this is partly moot because money is client-declared anyway (known and filed). **It
stops being moot the moment the trust-once economy is activated** — at which point the faucet
is the one path that mints real, server-authoritative money, and it will have been there all
along.

Also noted at `:833`: **the client chooses which kit it receives** via
`aMessage.get_lifepath()`. `kStartingMoney` is a single constant across all three lifepaths,
so this is not a money lever, but it is a client-selected reward and belongs in the same
conversation.

**Fix shape:** a per-account retire cooldown, or a lifetime count of granted kits on the
`PlayerRecord`. The record already keeps `RetiredCharacters`, so the count is derivable
without a new field.

---

**7. `BanList` is loaded once at boot and saved as a whole file.** `BanList.h:316` (`Add`),
`:344` (`Save`). Reasoned from source.

Correct and careful for one process: the file is written atomically, a malformed file refuses
to load rather than silently unbanning everybody, and the key is the one identifier a player
cannot change. Across instances it has gap 2's shape with a worse consequence: a ban issued
on instance 1 is **invisible to instance 2 until it restarts**, so the banned account simply
reconnects to the other instance — and instance 2's next `Save()` **clobbers the ban off
disk entirely**. A ban that evaporates is not a ban, and the header says so itself.

**Fix shape:** same as gap 2 — shared state, not a per-process file. Until then, a ban must
be applied to every instance, and that needs to be written down somewhere an operator reads.

---

**8. `TradeOffer::Version` is written and never read.** `TradeStore.h:114`, `:118`;
`ChatSystem.cpp:4798`. Reasoned from source.

The banner says "A confirmation names the version it is confirming. If the offer has moved
on, the confirmation is stale and is refused rather than applied." No confirmation names a
version: `/trade confirm` sets `Confirmed = true` with no version argument, and nothing in the
tree reads `Version`.

The **implemented** behaviour is stricter than the documented one — `Touch()` clears *both*
confirmations on any change (gap-free; see "what is already solid") — so this is not a live
hole. It is a **dead safety mechanism with a comment that convinces a reader a guard exists
where none does**, which is how the next person "simplifies" the `Touch()` calls and
reintroduces the race the comment is about.

**Fix shape:** either carry the version through `/trade confirm` and compare it, or delete
`Version` and rewrite the banner to describe the clear-both rule, which is the real guard.

---

**9. A treatment completes whether or not the medic is still there.**
`Systems/ChatSystem.cpp:1546–1581` (`TickMedical` completion), `:4436–4444` (the distance
check). Reasoned from source.

Distance (`kTreatmentDistance`, 3 m) and the one-medic-per-patient rule are checked when
`/stabilize` or `/revive` **starts**. The completion path reads only `TreatmentEndsAt` and
fires — it never re-checks that the medic is in range, still connected, or even alive.
`TreatedBy` is recorded and then never verified. So a medic can start a revive and walk away,
or disconnect, and the patient still stands up at 15%.

The timestamp-deadline design is otherwise right, and deliberately so (`Medical.h`): the
client is told the deadline and never decides that it has passed. This is a gameplay
integrity gap, not a duplication one.

**Fix shape:** re-check distance and medic liveness in the completion branch, and abort the
treatment if either fails. The patient should learn why.

---

**10. The trade commit does not re-check distance.** `ChatSystem.cpp:4818–4840`. Reasoned
from source.

The comment above it says "Both still here, and still close enough" — the code checks that
both characters and both entities **exist** and nothing about distance. The actual distance
enforcement is the per-tick sweep (`:1480`), at `kTradeDistance * 3` (12 m). Between two
ticks, a vehicle or a teleport can put two confirmed traders far apart and the commit will
still land. Low severity — both parties must still have consented — but the comment claims a
check the code does not make, which is how it stays unnoticed.

**Fix shape:** repeat the distance test in the commit branch. It is two lines and it makes
the comment true.

---

**11. Combat events are not rate-limited.** `Level.cpp:1810–1880`. Reasoned from source.

Damage per event is clamped to 100, non-finite and negative are dropped, replays are rejected
by a rising sequence, and range is capped at 250 m — all good. What is absent is any limit on
**how many** valid events one attacker may send per second. A client sending a rising sequence
at packet rate delivers 100 damage per packet to any target within 250 m. The sequence check
stops *replays*; it does not stop *volume*, because a flood is a rising sequence.

Chat has a sliding window (`ratelimit_test.cpp`); combat does not.

**Fix shape:** a per-attacker event budget in the same shape as the chat limiter. Note that
the RED armour and statblock work now in flight will add mitigation *per hit* — that reduces
the damage of each event and does nothing about their number.

---

**12. The `held - reservedElsewhere` guard underflows.** `ChatSystem.cpp:4766`. Reasoned from
source.

```
if (quantity > held || quantity > held - reservedElsewhere)
```

Both operands are `uint32_t`. If `reservedElsewhere > held`, the subtraction wraps to roughly
4.29 billion and the second clause is always false. The first clause (`quantity > held`) still
holds, so **today this is unreachable** — with one trade per character, `reservedElsewhere` is
always zero.

It matters because of *why* the line was written. Its own comment says the check is written
against the reservation rather than the balance so that "the day a second concurrent
commitment exists, this is already right instead of being a bug nobody remembered to look
for". It would not be right: the arithmetic defeats the guard at exactly the moment it starts
mattering. The money equivalent one screen up (`:4679`) is `int64_t` and is fine.

**Fix shape:** compare without subtracting —
`quantity > held || reservedElsewhere > held || quantity > held - reservedElsewhere`, or
promote to a wider type. One line.

---

**13. Position validation covers two call sites.** `Validation.h`, used only at
`Game/Level.cpp:455` and `:1082–1084`. Reasoned from source.

Those are the right two — spawn and movement — and they are the entry points for client
positions, so every server-side distance check downstream (trade, treatment, local chat,
combat range) reads an already-validated `MovementComponent`. Recorded not as a hole but so
that **the next handler to accept a position from a client knows the check is per-call-site
and not automatic**. `Validation.h`'s own banner explains why a NaN position is worse than a
crash: it silently disables every system that uses distance, and it persists across a restart.

---

**14. Audit log: per-instance identity is an environment variable away from being useless.**
`AuditLog.cpp:54`, `:89`. Reasoned from source.

`NCO_INSTANCE_ID` names the instance; absent, a random `anon-xxxxxxxx` is generated — which is
the right call (counters would make two unnamed instances both call themselves "1"). Two
points for the replicable-instance future: two instances appending to the **same** path
interleave line writes, and `std::ofstream` in append mode gives no cross-process atomicity
guarantee on Windows even with a flush per line. And `Search` reads the file back from the
start on every query, which is linear in the life of the deployment.

**Fix shape:** one ledger path per instance (the instance id is already in every line, so
joining them is a `cat`), and a bound on how far back `Search` reads.

---

### Where the client is still trusted, in one list

Asked for directly. In priority order, with the already-filed ones named so nobody
re-derives them:

| Trusted for | Where | Filed? |
|---|---|---|
| **Money balance** | `ChatSystem.cpp:690` — `character.Money = claimed`, refusing only negative and above 1e9 | **Known and filed.** The trust-once migration is built (`EconomyMigration.h`) and deliberately not activated. |
| **Inventory contents** | `ChatSystem.cpp:590–600` — stored verbatim | **Known and filed** for *contents*. The **duplicate-stack consequence (gap 1) and the missing stack-count cap (gap 4) are new.** |
| **Damage amount** | `Level.cpp:1871` — `reported_damage`, clamped to 100 | Deliberate and documented: the server cannot recompute every weapon, mod and resistance. The clamp is the compromise. **Not** rate-limited (gap 11). |
| **Damage event rate** | `Level.cpp` — no limiter | **New — gap 11.** |
| **Starter-kit selection** | `ChatSystem.cpp:833` — `get_lifepath()` | **New — gap 6**, low severity (money is constant across kits). |
| **Position, rotation, speed** | `Level.cpp:455`, `:1082` | Validated for sanity, not for plausibility — no speed-over-time or teleport check. Deliberate: "catch garbage, not police where anyone can stand". |
| **Appearance blob** | `ChatSystem.cpp:437–445` | Bounded both ways; body-type flips on an established character are refused outright. Solid. |
| **Progression / XP** | — | Nothing yet; the RED progression work is in flight. **Flag for that workstream: do not repeat the money shape.** |

### Nothing assumes a single process — except all of the persistence

Collected, because this is the standing hard constraint and the answer is uncomfortable:

| Component | Multi-instance behaviour |
|---|---|
| `PlayerStore` | **Broken — gap 2, proven.** Whole-file replace; last writer wins. |
| `BanList` | **Broken — gap 7.** Loaded at boot, whole-file save. |
| `TradeStore` | In-memory, per-process. A character could hold one live trade **per instance**, and reservations would not see each other — the exact double-promise the one-trade rule exists to prevent. |
| `RequestLedger` | In-memory, per-process. A retry that lands on a different instance duplicates. Its header's own case — "dropped before it heard the answer, reconnected, asked again" — is the case that breaks, because a reconnect is exactly when a load balancer may move you. |
| `MessageStore` | Shares `RequestLedger`'s problem, and whatever persistence it has inherits `PlayerStore`'s. |
| `AuditLog` | Nearly fine — gap 14. The instance id is already in every line. |
| `Medical` / `HealthComponent` | Per-process ECS state, which is correct: a puppet lives on one instance. Hand-off between instances is unsolved and unscoped. |

---

## 5. What would move this document forward, in order

1. **Resolve the install question** (§1). Until then §3 cannot start. The recommended route
   is zeldfep's machine via **Tools > Test builds**, because the two-client rows need a second
   machine anyway.
2. **Fix gap 1 and gap 4 together** — one merge pass and one cap in
   `HandleSaveCharacterRequest`. Then invert `authority_test.cpp` §1 from a witness into a
   guard.
3. **Fix gap 3** — route `/pay` through a two-record, one-flush path. Small, local, and it
   stops money being destroyable by a crash.
4. **Fix gap 12 and gap 8** — two one-line corrections that make two misleading comments true.
5. **Then §3.4 (G13–G15)**, two clients, by hand, before anything else in-game: duplication is
   the one class of bug that is silent, retroactive, and laundered through the economy before
   anybody reports it.
6. **Gap 2 is the architecture item.** It does not block a two-client session on one instance,
   and it blocks every instance after the first. It needs a decision, not a patch.

---

## 6. Provenance

- §1 "confirmed" table: measured by the swarm lead on 2026-12-26 and recorded here verbatim,
  not re-derived.
- §2 rows A13–A17: run by the swarm lead, 2026-12-26.
- §2 row A5 and all of §4: workstream 6, 2026-12-26 — source read directly;
  `tools/tests/authority_test.cpp` compiled with MSVC at `/W4` and run, 16 checks, exit 0.
- §3: **nothing. No row in §3 has been executed by anybody.** Every row is `NOT TESTED` and
  `BLOCKED`, and that is the single most important sentence in this document.
- `tools/Verify.ps1` and `tools/CheckScripts.ps1` were **not** run while writing this: they
  drive `scc` against the live game install and somebody is playing on this machine.
