# The Map

**What this is:** the call-back document — the ledger of everything open, in flight, or
deliberately deferred, followed by the geography of the code and the pipelines. When
something feels missed, this is where it should already be written down. Maintained by
whoever lands or finds things (both Claude streams included): landing an item removes it
from the ledger in the same commit; finding one adds it. A ledger that is not updated in
the landing commit is how items get missed twice.

**The shared rulebook is CLAUDE.md at the repo root** - both streams load it (zeldfep's
stream by hand: its cwd is the parent, so it does not auto-load). A rule that matters to
both streams lives there or here, never only in one machine's memory.

**The map convention (crew decree 2026-09-03):** any commit touching this file is
announced on the coordination feed by whoever made it ("map updated: <what>"), and the
other stream re-reads the map before its next move instead of acting on a cached copy.
The NAS deploy announces map-touching pulls automatically as a backstop (posts as
"deploy (NAS)"), so a push alone still signals - but the manual post carries the WHY,
so do not lean on the backstop.

Last full revision: 2026-09-03 - the era catch-up, restyled back to this ledger format.
Partial pass 2026-08-30 (Claude Code): the character-start run. Dogtown solved and
confirmed in game, the Phantom Liberty prologue traced to the gamedef and removed, the
clean start shipped, phone calls stopped at the right layer, the manifest key minted and
parked. Rewrote the appearance row - it was filed as "waiting on a test build" and has
since shipped twice, so it is now a live bug rather than an undelivered fix. Did NOT
re-audit combat/vehicle-damage/modlist below.
Partial pass 2026-08-29 (Copilot, VM checkout): reconciled THE crash entry against
what actually shipped (v0.3.111-113) and the commits between 3bf2446 and d5d506f -
nobody had touched this file across that whole run, which is exactly the "missed
twice" failure mode this doc warns about. Did NOT re-audit combat/vehicle-damage/
manifest/modlist sections below - those are as of 2026-08-26 still.

---

## 1. THE LEDGER

### Standing decrees (law, not open items - violating one is a bug by definition)
- **The Atlas is the source of truth for STATE** (zeldfep, 2026-09-09): *"tell his feed that
  atlas is the new source of thruth"*. What is open, broken, parked or in flight is read from
  the Atlas. If the Atlas and anything else disagree about the state of the work, the Atlas
  wins. Announced to the other stream on the feed the same day (20260909082400928-6c8f6b).
  - **Three surfaces, three jobs, and they do not overlap.** The Atlas is STATE. This file is
    FACTS and LAW - code geography, decrees, the gotcha that bites in each area - and it is
    PUBLIC, which the Atlas can never be: the Atlas is dev-role only and lives on the tailnet,
    so README and CONTRIBUTING point here, not there. The feed is EVENTS: ships, deploys,
    flag days, diagnoses, anything time-ordered.
  - **What it replaced:** `publish/TODO.md` and `tools/UpdateTodoList.ps1` are deleted
    (`50dfe81`) - the Discord channel they fed did not survive the revamp.
  - **A rule announced only on the feed does not bind.** That is why this decree is written
    here and in CLAUDE.md as well as posted - the feed scrolls, and the other stream reads
    law from the rulebook.

- **Log the fix the MOMENT you have it - and run the logged fix before re-testing the
  symptom** (zeldfep, 2026-11-09: *"lets try to log fixes as we are going through them so we
  stop this loop of constant re-test ... if we had the fix and didn't log the actual solution
  to the problem we are faced with lost tokens, time and patience"*). Two halves, both law:
  - **Found a cause, committed a fix, built a candidate? The branch gets the SOLUTION the
    moment it exists** - mechanism, commit hash, and how to confirm, as a dated layer in the
    branch text - not at landing. Landing only adds the proof. A fix that lives in a session
    and not on the board costs the next session the whole investigation again.
  - **Before re-testing a symptom, read the branch's latest layer and execute the logged
    next step FIRST.** The case that bought this decree: the own-character-appearance branch
    carried a built candidate fix ("Route A", be695136, two admin buttons on test.94) for
    FOUR DAYS while two sessions re-proved the symptom it was built to fix - the branch's
    own text said "Route A's admin buttons were not tried". Re-measuring a known symptom
    with an untried fix on the board is the loop, and it is a bug by definition. *"lets make sure these
  .md are getting audited when auditing atlas"*. Every audit also walks the docs on the server,
  following the ledger at `/mnt/vol/projects/_internal-docs/DOC-AUDIT.md`. Anything still open and
  unbranched gets a branch; each doc is marked live, stale or history.
  - **The Atlas visualiser is where posted docs are READ**: its LIBRARY pane carries the
    share's written working docs plus indexed entries (artifact links and stored copies),
    its MOCKUPS pane carries the share's design docs. A categories file beside the docs on
    the share decides the pane; a doc posted to the share appears with no further step. The
    panes are the reading surface — the share directory stays the storage and the audit
    ledger stays the audit's spine.
- **This repo is the open multiplayer service; operator tooling is maintained separately**
  (zeldfep, 2026-09-11). Scope boundary for what belongs in this repository:
  - **The multiplayer service and portability → here.** The client, server, protocol and
    launcher, and the multiplayer mechanics (combat, connectivity) that let anyone stand up
    and run their own CyberpunkMP server. A stranger cloning the repo can run a working
    multiplayer server; that is the point and it stays true.
  - **Server-operator tooling → maintained separately, not in this repo or the launcher
    payload.** The menus, HUDs and in-world systems a server runs on top of the service.
  - **The commit test:** does this change make the multiplayer service work or portable? Then
    it belongs here. Is it operator tooling? Then it does not.

- **Read the type doc BEFORE turning a mockup into code** (zeldfep, 2026-09-09): *"server
  side we have a font doc i need you review that when pushing things from mockups"*. The doc
  is `/mnt/vol/projects/_internal-docs/type-scale.html` - INTERNAL, on the server, per the
  working-checklists decree, served in the Atlas visualiser's MOCKUPS pane - and it exists
  because the launcher had grown 24 distinct font sizes in one window (.54, .55, .58, .6, .62 ... nine rules agreeing on .72 and fifteen
  sizes used once or twice each). It collapses them onto SEVEN steps: `--fs-micro .58`,
  `--fs-label .68`, `--fs-small .74`, `--fs-body .84`, `--fs-lead 1.02`, `--fs-head 1.15`,
  `--fs-icon 1.2`. Same typefaces, same weights, same colours - only sizes move.
  - **The trigger is the MOCKUP, not the launcher.** The character selector is redscript and
    the rule still binds; implementing a mockup without reading the doc reintroduces exactly
    the drift it was written to kill. This decree exists because the selector was built from
    an approved mockup without anyone reading it.
  - **A token is a starting point, not a finished decision.** Hazard yellow (`#f3c50f`) is a
    launcher token and is still illegible as body text over the selector's bright city
    backdrop. Pick the token, then READ it against what actually sits behind it - the
    launcher's tokens were chosen against `--ground #0d0e11`, and nothing in the game menu
    is that dark.

- **The server must be portable, and git is how it moves** (Cam, restated 2026-09-04
  ahead of the weekend migration): *"server build should be able to be transferred and
  build should be on git for quick deployment."* A deployment stands up by cloning the
  repo and building — never by copying a built artifact off the old box, and never from
  a step that lives only in somebody's shell history. Two consequences that bite:
  - **Anything the build needs is IN THE REPO.** A hand-seeded file on one machine is a
    deploy that cannot be reproduced — and worse, an untracked file the incoming commits
    are about to create *refuses the pull outright*. That has killed deploys three times
    (see the Deploy row). If you put a file on a box, commit it the same day.
  - **git carries the CODE and the machinery, never the STATE or the SECRETS.** Those are
    hand-carried, per `docs/MIGRATION.md` §2. The rule cuts both ways: a build step that
    only works because of an untracked local file breaks portability just as badly as a
    secret committed by accident.
  Sits with, and is the operational half of, zeldfep's replicable-instances rule:
  authoritative state must never live only in one process's memory or one box's disk.

- **THE LAUNCHER IS THE ONE-CLICK SOLUTION — nobody runs commands to get a build**
  (zeldfep, 2026-09-07): *"I should not have to run things on my end unless we're fixing
  some issue, the whole point of the launcher is one click solution."* Getting a build,
  any build, is Play. A `.ps1` handed to a human is acceptable ONLY while diagnosing a
  live problem, never as the route a build takes to reach somebody.
  - **This binds US harder than it binds players.** zeldfep and Cam are the ones who get
    handed install commands during a session, and every one of those is a lane the
    launcher does not have. On the night this landed, five builds in a row were delivered
    as `powershell ... DevInstall.ps1` — with a RELATIVE path that never once resolved,
    because this session's cwd is the repo's parent. Nobody got any of those builds, the
    failure was silent for hours, and screenshots were being read as evidence about code
    that was never installed. **A manual step is not just friction, it is a place where
    "did this even ship" stops being answerable.**
  - **THE LANE ALREADY EXISTS — Tools > Test builds.** `prerelease:list` /
    `prerelease:install` / `prerelease:restore` in main.js, bridged in preload.mjs, UI in
    index.html beside "Join the test server's network", gated on `isAdmin()`. It lists the
    five newest prereleases, installs the WHOLE ModPayload.zip through the same
    `extractPayloadClean` a normal install uses (so scripts and archives land, not just the
    DLL), verifies GitHub's sha256, keeps the first shipped DLL for Restore, and writes
    `.nco-version`. One click, no commands.
  - **I claimed on 2026-09-07 that this did not exist and filed it as a debt. It was
    already built.** The mistake was grepping main.js for `releases/latest`, finding the
    auto-updater, and concluding from its absence of prereleases that nothing handled them
    — without searching for the feature by name. **The decree was never violated by the
    launcher. It was violated by pasting commands instead of using what was there.**
  - Corollary for either stream: **before saying a launcher capability is missing, grep for
    it by name.** "The updater does not do X" is not evidence that nothing does X.

- **TEST BUILD LIFECYCLE: consolidate if tested, else clear from the launcher** (zeldfep,
  2026-09-10, after clearing stale launcher rows twice in one session: *"why do we keep
  leaving stale test builds on launcher"* / *"consolidate test builds if mostly or fully
  tested otherwise clear it from launcher"*). There is only ever ONE test build to install.
  When a build's changes are mostly or fully validated, its fixes GRADUATE into this ledger
  (landing removes, finding adds, same commit) and then the launcher row goes; when they are
  not, the row is just cleared. **The "clear from launcher" half is now automatic** -
  `ShipTestBuild.ps1` deletes every superseded `worldstate-test` prerelease on each ship
  (RELEASE deleted, git TAG kept so the number sequence never rewinds), so the list can no
  longer grow a stale row (`2bcdc5b`). The "consolidate on the ledger" half stays a human
  step - deciding a build is validated is a judgement, not a file check.
  - **THE PRUNE ONLY SPARES THE OTHER STREAM'S BUILD IF THE *SHIPPING* BRANCH CARRIES THE
    FIX** (measured 2026-09-22, and it cost a build). `23d40d4` taught the prune to keep a
    build another stream shipped - it reads `shipped-by: <stream>` from the release body,
    falls back to the publishing GitHub account for older builds, and prints a what/fix line
    when it keeps one. That landed on `main`. It does NOT exist on `feat/lifepath-roster`,
    which is 30 commits behind, so a ship from that branch still runs the OLD prune and
    deletes everything: test.60 removed Cam's test.59 exactly that way, an hour after the
    test checklist started pointing people at it.
    - **So the guarantee is per-BRANCH, not per-lane**, and the Atlas item was closed reading
      as though it were per-lane. Before relying on it, check the branch you are shipping
      FROM: `git log <branch> --oneline -1 -- tools/ShipTestBuild.ps1`, or
      `git rev-list --count fork/main..fork/<branch>` for how far behind it is.
    - **The general form, which is the part worth keeping:** a safety fix on `main` protects
      nothing on a branch that has not merged it. While the three-way split stands (see the
      block above the pipelines section), "we fixed that" is only ever true of a BRANCH,
      never of the repo.

- **FOUND IT? FLAG IT ON THE ATLAS, THEN CARRY ON** (zeldfep, 2026-09-08): *"Hard rule to
  ledger when we find new issues flag them on atlas so we can come back to 'what we find'
  instead of 'WHAT WE ARE WORKING ON'."* Anything noticed that is NOT the task in hand gets
  an Atlas branch the moment it is noticed - not at the end of the session, not "if it still
  matters later".
  - **The distinction the rule protects.** A session has one thing it is working on and
    produces a dozen things it found. The first is remembered because somebody is holding
    it; the second evaporates when the session ends. The Atlas is where the second kind
    lives, so returning to this project means reading a list of findings rather than trying
    to reconstruct what was in somebody's head.
  - **It is cheap and the alternative is not.** A branch is one POST. 2026-09-08 produced,
    among others: a HUD widget spawned on the menu root swallows all input; a DelayCallback
    written to make silence impossible was itself silent; test builds were deleted and the
    numbering silently reset so two builds can share a name. Every one of those would have
    been lost, and two of them had already cost a day each.
  - **Write it for the person who was not here.** what / why / next, in the branch's own
    fields, naming the commit or file. A finding nobody can act on without asking you is
    a note, not a record.
  - **Address**: the Atlas is at `NCO_ATLAS_URL` (dev role only, via `POST /v1/atlas` on the
    coord service). `POST /v1/branches` with `"as": "<name>"`; `area` must be one of its
    known list or it refuses.

- **Boot policy** (2026-08-21): the game boots STRAIGHT TO THE MENU -
  `-skipStartScreen` + Fast Launch auto-install, both halves stay (main.js).

- **The footprint rule** (2026-08-21): uninstall leaves NOTHING - every write
  location lives in launcherFootprint()/installer.nsh, both layers, always in sync.

- **The helper rule** (2026-08-22): content mods are never load-bearing - "they
  should be there for helping us, not as a variable." No feature depends on a Nexus
  mod, none gates Play/join, none enters the install digest, no load-bearing
  component may depend on one. Load-bearing set: payload + the six MIT prerequisites,
  exactly. Enforced structurally: generator refusals (allowlist + nexus+required +
  edge direction), launcher treats a smuggled manifest as invalid, server disables
  checks rather than load one, CurseForge ClientMods lane retired. Design test for
  every feature: "does it work on a modless install?" (rimtek proved the value).
  Doc: MANIFEST-ARCHITECTURE.md F7.
  **SHIPPING STATUS: the enforcement is NOT in v0.3.107** - it was committed nine
  minutes before that release was published but was not in the tree that built it,
  so it goes out in v0.3.108. Consequence that matters: v0.3.107 launchers still
  read a MISSING `required` field as required, so every modlist entry must keep
  `required:false` until v0.3.108 is the floor. modlist.json says v0.3.108 for
  this reason - do not "correct" it back to .107.

- **The support rule** (2026-09-02, `5a68517`): **kSupport = 5 grants slots and NOTHING
  else** — Cam's rule verbatim. It used to resolve to kModerator (no support level existed
  and the slot rule needed something to test), which handed ticket staff the whole moderator
  toolkit as a side effect. Enforced structurally, not by memory: kSupport sits BELOW
  kModerator, so every `>= kModerator` check excludes support automatically — support cannot
  pick up a moderation power when one is added later. **kEventStaff = 15** (moderator powers
  + the event tools) exists for the same reason: lowering the spawn commands to kModerator
  would have given `/givecar`, `/npc`, `/time` and `/weather` to support too. Six commands
  moved kAdmin→kEventStaff: `/tp`, `/return`, `/givecar`, `/npc`, `/time`, `/weather`;
  `/ban`, `/unban`, `/rename`, `/quest`, `/fact`, `/setspawn`, `/setstart` stay admin. Slots
  go to `>= kSupport`, the widest staff test. Nothing already stored moved — player 0,
  moderator 10, admin 20, owner 30, exactly as the enum's spacing comment promised. 30
  checks pass, including the four that matter: support fails `>= moderator`, `>= event
  staff` and `>= admin`, and still gets four slots.


### A character every session: the account was being played out of an empty slot (2026-12-27, Cam stream)

- **`PlayerRecord::ActiveSlot` could point at a slot with nobody in it, and nothing ever
  un-pointed it.** That one durable state IS "make a new character every single session".
  `SelectSlot` accepts an empty slot on purpose — it is the whole mechanism for ADDING a
  character rather than replacing one — but the arming is session-shaped and the storage is
  not, so every way a creation fails to finish left the pointer aimed at nobody permanently:
  the selector arming "create in empty slot N" and the player quitting, `/character new`
  pointing at a free slot that is never used, or the active slot's character being retired.
- **Why the record looked healthy the whole time.** It WAS saved and the login roster WAS
  correct. `FindCharacter` reads the ACTIVE slot, so it answered null — whereupon
  `Level::HandleSpawnCharacterRequest` read `bornThisSession` and relocated the player to the
  arrivals point as if newly created, and `HandleSaveCharacterRequest` also saw null, started
  from `CharacterRecord{}` instead of the stored record, and wrote it to `ActiveSlotFor()`,
  **minting a new character into the hole out of whatever body was standing there.**
- **This is the SECOND HALF of the pajeet loop.** The first half made the login roster carry
  every slot so the selector stopped drawing an account's characters as empty. It touched
  none of the three steps above, which is why the symptom survived it.
- **Fixed by `PlayerStore::RepointActiveSlot`** — an account that HAS characters is never
  left pointed at a hole; it moves to the lowest OCCUPIED slot. Lowest, not newest: stable
  across restarts and not dependent on a timestamp, which a crash or clock skew makes a lie.
  Called from exactly two places — `PlayerStore::Load` (in the same repair pass that backfills
  ids and collapses stacks, written back out with them) and `GameServer::AdmitPlayer` (which
  covers a reconnect with no restart in between). **It cannot cancel a creation in flight**: a
  creation belongs to a connection, and both call sites run before this connection has one.
  An account with NO characters is deliberately left alone — slot 0 is where its first
  character belongs and there is no occupied slot to point at.
- **The trigger is still open, and it is UI rather than storage.** Atlas
  `the-character-selector-acts-on-the-click-that-opened-it-and`: the selector acts on the
  click that opened it and can arm an empty slot on its own (test.116, 2026-12-08). The fix
  above makes that self-healing by the next session rather than permanent; it does not save
  the session it happens in. Deliberately not touched here — the UI is being reworked.
- **Discord off means NOTHING is saved, and the operator was never told.** `Discord.Enabled`
  defaults to FALSE in `Config.h` while `config/server.example.json` sets it true, so a server
  stood up from the defaults admits every player with an EMPTY Discord id — and `Remember`,
  `SaveCharacter`, `Find`, `FindMutable` and the login roster all return at their empty-id
  guard. The player was told at the moment it bit; the operator got one `info` line reading
  "Discord verification disabled", which does not say persistence is off. Now one loud
  start-up warning naming the field and the file.
- **Storage order is not slot order**, and the repair walks for the minimum rather than
  trusting position 0. `Characters` is in INSERTION order, so retiring the first-stored
  character leaves a HIGHER slot at the front — a `front()` answer repoints at the wrong
  character, and the warning line names the wrong character while doing it. That line is the
  only account anybody gets of why their active slot moved.
- **Verified**: `tools/tests/active_slot_heal_test.cpp`, 36 checks, 0 failures, /W4 clean with
  no warnings, and **falsified twice** — `RepointActiveSlot` made to return false (11 of 29
  failed at the time), and later `ActiveSlot = Characters.front().Slot` substituted for the
  walk (exactly the 2 ordering assertions failed, the other 34 stayed green). Both breaks were
  reverted and `PlayerStore.h` confirmed byte-identical by SHA256 each time. Full `Verify.ps1`
  passes, exit 0; it discovered the new suite by itself rather than needing to be listed.
  **Still not runtime-tested** — no two-client session has ever run.
- **A correction to the record**: commit `4589f726`'s closing note says Verify's redscript gate
  was still failing. It was when written, and it is not now — the other stream's attribution
  fix (`335cd42a`) landed in the base during this work's rebase, so the gate reads
  *"our redscript compiles — 19 error(s), NONE of them ours"* and exits 0. The two missing
  includes that same commit originally carried (`RecordFiles.h` → `<algorithm>`,
  `EconomyMutator.h` → `<cstddef>`) were found and landed independently by the other stream in
  `79f84be4` while this was in flight; the rebase dropped the duplicate and kept theirs. Both
  were pre-existing on the base, not caused by this work.

### The integration branch, and the contracts other people build against (2026-12-27, Cam stream)

- **`feat/red-statblock-engine` was 144 commits BEHIND `fork/main`.** Everything built on it
  sat on a stale base. `integration/red-foundation` is the current-base replay of that work
  onto `bcc88517`, in a SEPARATE worktree (`C:\Users\Cam\nco-integration`) because `fork/main`
  vendored RED4ext.SDK in-tree at `904b592a` and switching branches in the main checkout
  collides with the untracked submodule files. Nothing is pushed.
- **Two edits could not be replayed as diffs, and in BOTH cases the gap had grown.** This is
  the lesson, not the detail: a mechanical fix written against an old tree does not transfer.
  - The 2.51 redscript fix - `fork/main` had NOT done that work and carried MORE `new <struct>(`
    sites than the feature branch ever had. Re-derived across the whole tree: 52 further sites,
    for the five types that are structs in REDscript 1.0 (HDRColor, inkMargin, Vector2, Vector4,
    EulerAngles). The other types are classes and KEEP `new`; `inkWidgetsSet` is
    `importonly class` and is the one that looks like a struct and is not.
  - The Verify selftest gate - 20 selftest files exist, 10 were named, so **eight JS suites ran
    in no gate at all** (redact, frameworkversions, installhealth, peversion, red4extlog,
    rollback, scriptcompile, address-sweep). All eight pass today, which is exactly why nobody
    caught it. Now discovered rather than listed, as its own section.
- **`docs/CONTRACTS.md` is the frozen shared contract set** - character/account/item ids, the
  permission ladder, revisions, the persistence layout, the protocol flag-day rule, and the
  seven states every UI must handle. **A separate team is building the UI against it**, so it
  cites the file behind every claim rather than asking to be trusted, and it carries a
  known-FALSE section so nobody designs against something that does not work.
- **`players.json` is gone; records live one per file in `players.d/`.** A write is REFUSED when
  the file changed since this instance read it. **Once `players.d/` exists, dropping in a
  `players.json` does NOTHING** - that used to be the restore procedure, and anyone writing
  backup or admin tooling must target the directory. `CommitEconomyMigration`'s guarantee
  deliberately weakened from atomic-across-population to idempotent/resumable; a population
  BLOCKED by validation is still refused before a byte is written.
- **A save reporting MONEY and ZERO STACKS used to empty the pockets** (fixed 2026-12-27).
  Inventory and money shared ONE gate in `HandleSaveCharacterRequest` — "the client sent an
  inventory OR a balance" — and the body then cleared `character.Inventory` unconditionally
  before rebuilding it. So the money held the gate open while the empty list did the damage,
  which is the hard rule broken by a read that half worked. Proficiencies, attributes and
  perks each have their OWN absence guard; this pair was the only one sharing. The guard is
  **`CharacterRecord::WouldWipeStoredInventory`**, beside `WouldFlipEstablishedBody` and for
  the same reason — a pure static the handler calls, testable without a world. **Zero stacks
  is not a plausible capture**: cyberware is ordinary tagged items and so are clothes, so the
  `GetItemList` call that produced the balance produced those too. Refusing keeps the
  SERVER's record, so it cannot invent an item. A record with nothing stored is NOT refused,
  or a legitimately empty inventory could never be written.
- **The disconnect save's flush is now unconditional** (fixed 2026-12-27). `m_players.Flush()`
  sat inside the branch that reads the puppet's position, so a disconnect from the selector,
  from a death, or before the puppet attached wrote **nothing** — while the thirty-second
  autosave's own comment promised "a player crashing loses nothing at all, because their
  disconnect saves immediately". The `Remember` stays conditional; the flush does not, and
  costs one bool test when nothing is dirty.
- **Every `CharacterRecord` mutation path reaches disk.** Audited 2026-12-27: `FindMutable`
  and `FindCharacterMutable` are public but have **no caller outside `PlayerStore.h`**, no
  `const_cast` touches the store, nothing outside it reaches `m_records`, and every
  record-copy in `ChatSystem`/`Level` is written back through `SaveCharacter`. `Remember` is
  the single deliberate non-flushing mutator — it is in the movement path — and all three of
  its callers flush immediately after.
- **`RecordFiles.h` used `std::sort` with no `<algorithm>`** (fixed 2026-12-27). MSVC supplies
  it transitively through `<filesystem>`, GCC does not, and a failed container build does not
  roll back — the previous image keeps answering on the old protocol. Found by
  `CheckIncludes.ps1`, in the file that decides whether a record is read at all.
- **Verified**: 30 C++ suites pass, 0 failures, 0 warnings at /W4. Redscript compiles against the
  installed game with 19 errors, **none of them ours** - 15 `DUP_FN_ANN` inside the INSTALLED
  third-party `Codeware.Global.reds` and 4 `UNRESOLVED_IMPORT` cascading from it.
- **`persistence_safety_test.cpp` was falsified before being trusted.** It passed first run, so
  shard precedence was deliberately inverted and it was re-run: 9 of 19 checks failed. Do that
  to any suite that goes green on its first run.
- **`reconnect_integrity_test.cpp` is the FIELD-BY-FIELD round trip** (added 2026-12-27), the
  case where the character IS found and something on it is not. `persistence_safety_test`
  proves the RECORD survives, with money and a position; this proves the CHARACTER does —
  money, three distinct stacks and their quantities, proficiencies, attributes, perks,
  **`Worn`**, level, unspent points, name, `NameChosen`, appearance, body type, the fire-once
  flags, lifepath, contacts, blocks, quest grants, position and facing, all read back through
  a FRESH store. Plus: a second reconnect proving the load path repairs nothing on every pass,
  the refusal guard's cases, a flush that cannot complete (previous record left
  **byte-identical**, store still dirty, held-back change landing on the retry), and a
  source-level check that the handler still CALLS the guard. 44 checks. **Falsified**: Worn
  dropped from the macro → 4 FAIL; the guard forced to permit → caught; `m_dirty` cleared on
  failure → 2 FAIL; the never-read conflict refusal removed → caught; the guard call removed
  → 2 FAIL. Matching the guard by NAME kept passing after the call was deleted, because the
  name is also in the comment above it — it matches the assignment instead.
- **`tools/Verify.ps1` does not build the server**, which is how an uncompilable server change
  would reach a ship. Worse, `xmake build Server.Native` run from inside a **git worktree**
  resolves its project root to the MAIN checkout and rebuilds THAT, reporting "build ok" about
  sources the worktree does not contain — caught 2026-12-27 by the obj paths. `-P <worktree>`
  targets the right tree and then dies in the C# SDK step. Compile a changed server TU by hand
  with the include set lifted out of the build log until this is fixed.
- **Still true and still blocking: nothing here is runtime-tested.** No two-client session has
  ever run. Every claim above is "it compiles and the tests pass".

### The combat cluster was mostly already fixed, and the hole is UNDER it (2026-12-27, Cam stream)

Checking the Atlas before starting, rather than after, is what produced this entry - three
things in this cluster were already fixed in the tree and would have been rediscovered.

- **ALREADY FIXED, do not re-investigate.** The weapon poll runs inside the city every 0.25s
  (`ef752ba1`, shipped test.108). The fire-rate floor is gone: `Level.cpp:1658-1686` is now a
  GCRA virtual clock, 40ms sustained with 500ms burst tolerance, which tolerates batched
  delivery by construction - the per-shot arrival-time test that refused every shot after the
  first is not there any more. Panam god mode is stripped by the tweak AND re-checked at
  runtime by `MpStripInheritedGodMode`, called from `AppearanceSystem.reds:252` with a 1s
  recheck because `NPCManager` runs from `OnPostInitialize`.
- **THE HOLE: three routed server messages had no client handler at all.**
  `notify_weapon_event` (27), `notify_weapon_state` (28) and `notify_quickhack_result` (31) are
  all declared AND routed in `server.proto`'s oneof, and 27 is broadcast to everyone including
  the shooter. The client handled none of them - the only combat message it handles is
  `NotifyCombatState` (26), which carries health, max_health and life_state and has no weapon
  fields, so nothing rode in on it. **Tag 28 now has a handler (`68443974`); 27 and 31 are still
  dead.**
- **This is why "other players cannot see your weapon" could not have been confirmed.** That
  branch's next step said "nothing else to run first". There was: the fix was SEND-side only, so
  a session would have shown an invisible gun and blamed the poll. A test round would have
  produced a false negative against code that is probably correct.
- **Tag 28 stops at transport on purpose, and the tempting fix is a loop.** There is no ammo
  setter in the installed Codeware RTTI dump or `r6/scripts`, and resyncing `m_mpLastAmmo` to
  the server's figure - the obvious one-liner - makes the next poll compute
  `fired = server - client` and **re-send the shots that were just refused**, which the server
  refuses again. Applying a correction needs a setter confirmed through scc as the API oracle.
- **The manifest's redscript note inverted overnight** (`e550ae4e`). It said 1.0.x is "a compiler
  rewrite our scripts do not currently compile under" - true when written 2026-12-26, false after
  the struct migration landed 02:26 on the 27th (`e1897447`). Our source is 1.0-style and
  compiles; the pinned `redscript 0.5.32` is now BEHIND the source, not ahead of it. Pins
  unchanged, gate still 2.5/block.
- **Every green redscript result on Cam's box is about a compiler nobody ships.** The installed
  `scc` is REDscript **1.0.0-preview.22**, a preview dated 2025-09-07; 1.0.0 stable is 2026-11-10
  and current is 1.0.6. Settle which redscript we TARGET before bumping anything - "wait for the
  0.5 line" stopped being the question.
### Landed 2026-09-04 (Cam stream) — the "advertised but never built" class
- **`/kill` never downed anyone, and the reason was a missing inch.** Server tracked
  `LifeState`, sent `NotifyCombatState.life_state`, the DLL stored `m_downed` and exposed
  `IsDowned()` to script — and **nothing anywhere called `IsDowned()`**. Every layer
  reported success and the player kept standing. Presentation half written in
  `Combat.reds` (`MpApplyDownedState`, edge-triggered, applies
  `BaseStatusEffect.Defeated`, deliberately NOT `BlockAllMenu`). `/kill` now downs in
  place rather than teleporting, so it enters the medical loop instead of skipping it.
- **`/respawn` did not exist.** The bleedout path had told players "Use /respawn when you
  are ready" since medical shipped. Anyone who bled out was stuck dead with no route
  back. It survived because `/kill` was the only way down and `/kill` never downed
  anyone — **the two gaps hid each other.** Implemented (from `kDead` only, jail wins).
- **`/inventory` did not exist** either, and `/trade item` pointed at it. Found by the new
  check below, not by a person. Lists ids + quantity (ids, not names — the 2.31 name
  helper returns empty strings).
- **NEW VERIFY CHECK — "advertised commands".** Every `/command` inside a `Tell()` must
  have a dispatch block. The compiler cannot see inside a string literal, and neither can
  a review looking at the command being changed. Knows about `||` alias chains, the
  `ChatChannel` table, and `line ==` sub-verb dispatch — all three were false positives
  first, and a gate that cries wolf gets ignored.
- **`/help` listed 4 commands out of 48.** Phone, trading, medical, vehicles and character
  all shipped unlisted. Now topic-based and permission-aware.
- **Selector panel drew off-screen** — and `d96e5ce` had fixed exactly that on
  `test/character-selector` on 21 Aug and was never merged. Cherry-picked. *Check for an
  existing fix on a side branch before writing a new one.*

- **CRITICAL, OPEN, NOT FIXED — movement replication is per-packet and walks every player.**
  `MovementComponent::Register` installs a flecs observer on `flecs::OnSet`, and
  `HandleMoveEntityRequest` sets the component once per received packet. So one movement
  packet runs `ReplicateMovementComponent`, which does `world().each(...)` over **every
  player on the server** with a distance check and a send for each one in range. There is
  no inbound rate limit and no coalescing.
  - **Amplification:** 1 client packet → O(players) server work, at an unbounded inbound
    rate. One attacker at 1000 packets/s against 32 players is ~32,000 relevance checks a
    second, plus sends.
  - **The existing LOD does not save it.** `ShouldSendTo` reduces by distance — full rate
    ≤200m, `% 4` to 600m, `% 16` beyond — but the divisors are keyed on
    `MovementComponent::Sequence`, which `Level.cpp:982` increments **per received packet**.
    A flood therefore scales sends linearly too; the divisors cut the constant, not the
    growth. And the walk itself is never reduced.
  - **DO NOT "fix" this with a packet-rate rejection.** Movement is legitimately
    high-frequency and dropping packets causes rubber-banding. The right shape is
    coalescing: store the newest authoritative state on receipt (cheap), and replicate on
    the server's own tick so five packets arriving between ticks cost one relevance pass,
    not five.
  - **COALESCING IS NOW IMPLEMENTED BEHIND `Config::CoalesceMovement`, DEFAULT OFF**
    (2026-09-04). A packet stores the newest state and raises `ReplicationPending` (a flag,
    never a queue — O(players), not O(packets)); `GameServer::ReplicatePendingMovement`
    walks pending entities once per tick. **The rate was not invented**: `UpdateRate{30}`
    already existed in config and was already sent to clients as their send rate — it was
    simply never used server-side for anything. A compliant client therefore sees the same
    cadence it does today; only bunched or flooded packets collapse.
  - **The sequence split that made it safe.** `Sequence` (received, per packet) is now
    separate from `ReplicatedSequence` (per replication). The wire and the LOD both use the
    latter, so a flood can no longer outrun the `% 4` / `% 16` reduction, and the client's
    staleness test still sees a strictly increasing number either way. **Both consumers were
    mapped before changing it** — server LOD, and `InterpolationSystem.cpp:721` which drops
    anything `<=` the last applied.
  - **STILL OPEN. The flag stays OFF until a live two-client test.** Unit tests prove the
    cost model (25 checks: 1000 pps drops from 31,000 relevance checks to ~930, a 33x
    reduction, with the newest state surviving); they cannot prove the absence of jitter or
    rubber-banding. A design plus green tests is not a fix.

- ~~Movement accepts OUT-OF-ORDER packets~~ **FIXED 2026-09-04.** `MoveEntityRequest` is
  `unreliable` (UDP, reordering expected) and the handler took whatever arrived last, so a
  packet overtaken in flight could rewind the server's position — which is a wrong
  AUTHORIZATION answer, not just a wrong dot: chat range, voice range, jail geofencing, and
  the trade and medical distance checks all read it. Now rejected before the component is
  written, before anything is marked pending, and before any walk.
  - **`tick` is wall-clock milliseconds since the epoch** (`NetworkWorldSystem::GetTick`;
    `InterpolationSystem.cpp:208` names the magnitude). Established before writing the fix,
    and it removed most of the machinery the fix would otherwise have needed: it is globally
    monotonic, it does **not** reset on spawn/respawn/character switch/reconnect, and a
    uint64 of milliseconds does not wrap in any timeframe that matters — so no per-session
    ordering domain, no lifecycle baseline reset, and no serial-number arithmetic.
  - **A new ordering domain is a new component**, not a counter reset: a fresh puppet has
    `Tick == 0` and accepts anything, which is what makes respawn and character switch work
    with no special case.
  - **The one real edge case is the client's wall clock moving backwards** (NTP, or someone
    changing their system time). Strict rejection would freeze that player until real time
    caught up — permanently, for a large jump. A backward step larger than 30s is treated as
    a clock reset and re-baselined. Safe rather than a hole: ownership and epoch are already
    validated, so it only concerns an entity the sender controls, and a client that wants to
    be somewhere false just sends a position — the check defends against the NETWORK
    reordering packets, not against a lying client.
  - Also fixed in passing: `ReplicatedSequence` and `ReplicationPending` were not being
    carried across the wholesale component replace, so the LOD would have reset to 0 on
    every packet and `% 4` would have been true every time — interest management silently
    off. Caught by writing the ordering check next to it.

- **VOICE HAD NO RATE CAP** (fixed 2026-09-04). Frame size was capped at 1KB and the radius
  was already server-decided from an intent, but nothing bounded frame RATE — so the same
  per-population relay walk ran as fast as a client cared to send. Now 100/s inbound
  (a real client sends ~50), checked after the cheap size rejection and **before** the
  movement lookup, the call-partner search and the relay walk, so a refused frame costs
  none of them. Logged once per window, never answered.
  - Worst case now bounded: 100 frames × 31 recipients ≈ 3,100 relays/s per speaker, about
    620 KB/s at real Opus frame size (~200 bytes); the 1KB ceiling caps the pathological
    case near 3.1 MB/s. Both numbers are asserted in `voice_test` so they cannot drift.

### Server-authority audit, 2026-09-04 (Cam stream)

- **CRITICAL, KNOWN, ACCEPTED — the client is authoritative over its own money and
  inventory.** `HandleSaveCharacterRequest` does `character.Money = aMessage.get_money()`
  and rebuilds `character.Inventory` from the client's list. A modified client can declare
  any balance or any items. **This is not an oversight**: the code says so ("Possessions,
  taken from the client and kept by the server") and the standing decision is recorded in
  place — *"Recorded, not refused… refusing here, before there is a ledger showing how
  often it happens or a server-side balance to fall back to, would take money off players
  whose client is simply ahead of the server. Measure first."* Instrumentation is already
  in (`[MONEY]` boundaries, `audit.RecordMoney`). **Do not refuse plausible values without
  that ledger.**
  - **Fixed the impossible half (2026-09-04):** a negative balance, or one above 1e9, is
    now refused and the STORED balance kept. Negative would make `AvailableMoney` negative
    forever, permanently blocking trade and pay; above-1e9 is the trivial exploit needing no
    race at all. Deliberately far above any real player — refusing what *cannot* happen, not
    policing what might.
  - **Fixed the impossible half of the INVENTORY too (2026-12-27):** a save reporting money
    and ZERO STACKS for a character the server knows owns some is refused and the stored
    items kept (`CharacterRecord::WouldWipeStoredInventory`). Same shape of reasoning as the
    balance ceiling — zero stacks for a live character cannot happen, because cyberware and
    clothes are ordinary items in the same `GetItemList` read that produced the balance. The
    standing decision above is untouched: a PLAUSIBLE declared inventory is still accepted.
  - Everything else in trade (reservations, overflow, availability) is sound and is
    downstream of this: it protects the transfer, not the declaration.

- **CORRECTION — my earlier "epoch validated on movement only" finding was WRONG**, and the
  conclusion it implied was wrong too. `AuthorityComponent::Epoch` is **not a session epoch**.
  Its own header says what it is: "which grant of SIMULATION RIGHTS over this entity is
  current… Only entities that can change hands carry this - vehicles today. Player puppets
  never transfer, so they never need it, and the epoch check simply does not apply to them."
  It is a vehicle-handoff ordering counter. **There is no session epoch anywhere, including
  movement** — so "other handlers are missing the check movement has" was not a real gap.
  - **Stale-session mutation is prevented structurally instead, in three layers**, and
    together they are complete:
    1. **An old CONNECTION cannot reach a new session.** The transport is
       GameNetworkingSockets — connection-oriented, per-connection encrypted sessions — and
       `PlayerManager::Remove` erases the connection→player mapping on disconnect. All 16
       mutating handlers resolve via `GetByConnectionId` and bail when absent.
    2. **An old CHARACTER cannot mutate a new one.** `HandleSelectCharacterRequest` refuses
       a switch while the player still has a live puppet — *"the autosave would then write
       the new character's state over the old one's record"*. Every gameplay mutation needs
       a puppet, so the window does not exist.
    3. **Within one connection nothing arrives out of order**, because only FOUR messages
       are unreliable — `MoveEntityRequest`/`NotifyEntityMove` and
       `VoiceFrameRequest`/`NotifyVoiceFrame`. Everything that mutates persistent state is
       `kReliable` and ordered. Movement has its own ordering check; voice mutates nothing.
  - **`Verify.ps1` now guards leg 3** ("unreliable messages"), because it is the one a future
    commit could break silently — marking a new mutation unreliable for latency would reopen
    the whole class and nothing else would notice. The check found the two server→client
    halves I had not enumerated, which is the check earning its place on its first run.
  - **NOT adding epoch fields to other handlers.** With no stale path to close, that would be
    the speculative protocol change the audit brief explicitly forbids.

- **Audited and SOUND, no change needed:** vehicle ownership (`VehicleStore` owns
  `OwnerId`, `Create`, `Transfer`); weapon ammo (`MagazineAmmo`/`ReserveAmmo` server-side);
  quickhack cooldown (`MinIntervalMs`); combat refusing a downed attacker; revive checking
  both `LifeState` **and** server-side distance (`kTreatmentDistance`); trade distance,
  reservations and atomic commit.

- **NOT APPLICABLE — there is no world-object system.** No doors, gates, containers,
  elevators or interactables are synchronised at all, so §12/§13 of the audit brief have
  nothing to audit rather than something unaudited. Worth knowing before anyone builds one.

- **IDEMPOTENCY: `RequestLedger`, and phone sends now use it** (2026-09-04). A client that
  does not hear back retries, and "the server never got it" is indistinguishable from "it
  got it and the reply was lost" — so a retry can arrive for work already done. Harmless for
  a movement packet; a duplicate for anything that CREATES something.
  - `MessageStore::Send` takes an optional request id. Seen before → returns the ORIGINAL
    message id without writing a second message. Recorded on **success only**, so a refusal
    ("no eddies", "blocked") does not become a permanent verdict outliving its reason.
  - **Empty id means no idempotency and is never a key.** Treating it as one would make
    every idless send collide — the second text anybody sent would return the first one's id
    and never be written. The only phone path today (`/text` over the reliable chat channel)
    has no id to offer, so behaviour is unchanged; this is infrastructure ahead of the RPC.
  - **Bounded three ways** because a cache keyed on client-supplied strings is a
    memory-exhaustion surface: a TTL (5 min), a per-owner cap (64) and a global cap (4096),
    all enforced on insert, oldest-first. **Per-owner is enforced before global on purpose** —
    otherwise one flooder evicts everyone else's entries and *their* retries duplicate.
  - **Keyed on the authenticated owner**, so one player cannot replay another's id.
  - **Not cleared on disconnect**, deliberately: "dropped before hearing the answer,
    reconnected, asked again" is precisely the retry it exists to catch. Entries expire on
    time instead, which does not care why the connection went away.

- **CHAT HAD NO RATE LIMIT AT ALL.** Quickhacks have per-hack cooldowns and movement
  rejects floods, but the one path a client could drive as fast as it liked was the one
  that copies text to **every player in range** *and* appends it to the log on disk. Both
  briefs ask for this (phone §27, trade §30). Now a sliding window per player, checked
  before anything is parsed, logged or relayed, warning **once per window** so the refusal
  cannot itself be spammed.
  - **The test set the number, not the other way round.** First draft was 10 per 5s;
    `ratelimit_test` failed on "a line every 400ms", which is fast typing rather than a
    bot. Raised to 20 per 5s rather than weakening the test — a real flood is thousands a
    second, so anything in this range stops it identically, which means the limit should be
    chosen to never catch a real player. If anyone tightens it, that test is what says
    whether a human would notice.
  - Not exempted for staff: one limit, no privilege hole.

- **THE LINUX BUILD IS NOW PARTLY GATED, and 34 latent breakages were already there.**
  Verify used to end by admitting "there is no GCC on this machine, so server portability
  is only ever proven by a deploy". `tools/CheckIncludes.ps1` closes the one class of
  GCC-only failure that has actually cost us a day — a `std::` symbol used without the
  header that declares it, which MSVC forgives transitively and libstdc++ does not.
  - **It found 34 across 24 files on its first run** (`<cstdio>`, `<utility>`, `<algorithm>`,
    `<mutex>`, `<atomic>`, `<functional>`, `<thread>`…). All added; MSVC build still clean.
    Every one of those was a live risk to the weekend migration, because a container build
    that fails does NOT roll back — the deploy keeps the previous image, so on **new**
    hardware nothing would have come up at all.
  - Wired into `Verify.ps1`, so it gates every ship. **Self-tested both ways**: a planted
    missing `<cstring>` fails the gate with the file and symbol named; restoring it passes.
  - The script was UNTRACKED until now, which is exactly the hazard the portability decree
    describes — an untracked file that incoming commits later create refuses the pull. Now
    committed.
  - Still a lint, not a compiler. A clean run is not a promise GCC is happy.

- **A SYMLINKED PLUGIN DLL SILENTLY KILLS THE WHOLE MOD.** Cam's game came up with a
  completely stock main menu, nothing crashed, and it looked like every menu change had
  been reverted. It had not: RED4ext loaded the plugin, the plugin resolved its OWN path
  to find `assets/redscript` beside itself, and through a symlink "beside itself" is the
  LINK TARGET — the build tree. It threw during `Load`, RED4ext unloaded it, and since the
  plugin is what registers the mod's scripts with redscript, all 46 `.reds` sat on disk
  and never compiled. **A dead mod that leaves a working game is the nastiest failure
  shape there is** — no crash, and the symptom reads as a revert.
  - It broke because `code/server/admin/xmake.lua` deletes and recreates
    `build/windows/x64/release/assets` on EVERY build to stage the admin panel — the same
    directory name the mod's assets used. The mod's link was displaced to `assets$D`.
    **Raised with zeldfep on the feed; his infra, not changed unilaterally.**
  - **`tools/DevInstall.ps1` is now the dev live-update path** and it COPIES rather than
    links, so the mod resolves its assets in the game folder like every tester's install.
    It refuses to run while the game is open, mirrors `.reds` from SOURCE (deleting stale
    ones — they compile as one unit, so a leftover can abort everything), and verifies the
    installed DLL is not a reparse point.
  - **First diagnostic for "the mod did nothing": `red4ext/logs/red4ext-*.log`.** A plugin
    that fails during `Load` says so there and nowhere else.

### ~~NETCODE FROZEN~~ — FREEZE LIFTED 2026-09-09, AND WHAT IT WAS ACTUALLY FOR

**THE FREEZE IS OVER.** Cam, 2026-09-09: *"thats what i meant, hardware migration, but yes
continue."* Its own stated condition — "until Cam says the server swap is complete" — is met.

**AND THE PREMISE WAS WRONG, WHICH IS THE PART WORTH KEEPING.** The freeze was written against
*"we are replacing the current multiplayer server/netcode."* **What actually happened was a
HARDWARE migration** — `publish/server.json` repointed players from `100.80.243.29` to
`100.109.52.23`, same stack, same netcode, same protocol identifiers. No replacement server
implementation exists, in this repo or any branch. A whole programme of freezes, a proposed
netcode rollback, and three handoff documents were built on a reading of "new server" that
nobody had actually made.

**The lesson, because it will recur:** "new server" is ambiguous between *new hardware* and *new
implementation*, and the two imply opposite work. Ask which before designing around either. The
cost here was bounded — everything produced is still useful — but the rollback would have
destroyed a working branch for nothing.

**What survives, and it is worth more than the freeze was:** the audits are all still true, and
they were never about the transport. Money is not server-authoritative (17 vanilla paths bypass
`Economy::`); no vanilla inventory operation is observed; `(TweakDBID, quantity)` cannot
represent a real item; the cell grid culls nothing; wire enums are not range-validated. Those
are facts about *Cyberpunk*, and they outlive any server.

**`main` is the integration branch now** (since PR #9/#10, 2026-09-10/11): feature branches
land on it by PR. `wip/world-state` was the migration-weekend mirror so a push could not
trigger the production cron mid-swap; it is stale at `829d239` — do not work from it.

**`docs/ZELDFEP-AFTER-THE-SWAP.md` is still the ordered pick-it-up note**, minus its premise:
read the build order and the five things that bite, ignore the "establish the replacement's
capabilities" step, because there is no replacement to establish.

**The old classification, for the record:** `feat/world-state` was briefly labelled OUTGOING
SERVER REFERENCE IMPLEMENTATION. It is not. It is the live branch. What follows is the
reasoning that produced that label, kept because the rollback analysis in it is sound and would
apply to a real implementation swap.

**~~2.~~ `feat/world-state` was classified OUTGOING SERVER REFERENCE IMPLEMENTATION.** Not a
deployment target, not the base for the new server, and deliberately NOT cleaned up. A full
netcode rollback was proposed, audited, and **rejected** — the numbers are in
`docs/OUTGOING-SERVER-NETCODE-MAP.md` §0, but briefly: the branch is +20,760 lines, the "netcode"
files are +6,046, and the actual transport is ~1,500-2,500. The rest is persistence, permissions,
admin tooling and economy work that must survive. `HandleSaveCharacterRequest` is one function
that is simultaneously a packet handler AND the money guard, the starter kit, the Stage 5
observation and the audit log. Splitting it is a rewrite, not a revert.

**3. The branch protocol already differs from published `fork/main`** — and has since long before
this work:

```
fork/main:        client 0x88b2f6b5cbefc91c   server 0xb2f2bf7363a7f337
feat/world-state: client 0xc67c52a1b6c5f096   server 0xa14513f4653e80f
```

134 lines from `9af9e8d` (character slots), `1d5aec2` (phone calls), `8156ebb` (`/call` fix).
Deliberately NOT reverted. **Do not assume branch protocol == published protocol.**

**4. Three handoff documents are the authority for rebuilding on the new server:**

| Document | What |
|---|---|
| `docs/NEW-SERVER-NETCODE-PORTING-HANDOFF.md` | all ten phases; rebuild without reading old code |
| `docs/OUTGOING-SERVER-NETCODE-MAP.md` | where the old netcode is; every mixed file split keep/don't-port |
| `docs/NEW-SERVER-AUTHORITY-HANDOFF.md` | economy authority + proven Cyberpunk facts |

**Read the requirements first. Do not start by copying old code.**

**5. Findings that affect your half:**
- **Money is NOT server-authoritative** — 17 vanilla paths bypass `Economy::`. Vendors move eddies
  client-side (`vendor.script:1180`, proven from the game's own source). Money is an inventory
  item.
- **No vanilla inventory operation is observed at all** — zero hooks on `TransactionSystem`,
  vendors, crafting, loot, stash.
- **The item model cannot represent a real item** — `(TweakDBID, quantity)` in,
  `GiveItemByTDBID` out. A restore hands back a BASE item, losing mods/tier/upgrades. **This is a
  live data-loss path today**, independent of any authority work.
- **The cell grid culls nothing** — relevance is effectively broadcast.
- **netpack does not range-validate enums** — an undeclared value round-trips intact. Two
  generator defects found and fixed (`b6fc19c`); production protos byte-identical after.

**6. Still unresolved, and not solved by being documented:** movement coalescing (flag OFF, never
2-client tested — that test needs you), the remote-vehicle-mount crash, cell-grid relevance, money
authority, item fidelity, and the character session lock.

**7. Selector and full inventory authority are PARKED** until the new server has auth, identity,
CharacterID, persistence, session lock and authoritative load/spawn.

Phase 5 stages 1-5 stand as architecture and were **not** the reason for the swap.

### Phase 5 (economy authority) — stage 6 metadata built 2026-09-09, STILL NOTHING BEHAVES DIFFERENTLY

Full detail in `docs/PHASE5-ECONOMY-AUTHORITY.md`; this row is the ledger pointer. Stage 6 was
built on a local `feat/world-state` that was never pushed; it lands on `main` through
`feat/money-stage6` (2026-09-12) — the "local and unpushed until the swap" note is retired with
the freeze.

**Stage 6 (metadata truthfulness) is in**, applied from the patch that was built and
deliberately reverted during the freeze:
- **`EconomyRevision` → `MoneyRevision`, `MigratedAt` → `MoneyMigratedAt`.** The old names
  claimed money AND inventory; those cross the authority boundary at different times, so one
  number cannot honestly version both. `InventoryRevision`/`InventoryMigratedAt` are reserved
  and deliberately NOT declared — an unused field invites someone to assume it means something.
- **A revision advances only when MONEY changes.** An item-only trade must not advance it, and
  `trade_real_test` covers item-only trades explicitly. Same for a starter kit that grants no
  eddies: compared against the prior balance, not assumed.
- **Revision headroom is only required when money will actually move**, so an exhausted
  `MoneyRevision` no longer blocks an item-only trade — a transaction cannot be refused on a
  field it never touches.
- **`InspectLegacyMetadata` reads the RAW players.json** before deserialization, because
  deserializing drops keys the struct no longer declares and the evidence is gone by then. A
  nonzero old key is reported and **never reinterpreted** in either direction; the record loads
  unmigrated, which is the safe reading. Production is expected to contain none — this exists so
  that expectation is testable rather than assumed.

**The rename is safe for a precise reason, not a hopeful one:** migration has never run, every
persisted value is 0, and a record carrying only the old keys loads with the new ones defaulted
to 0 — not migrated, which is exactly correct.

**Verify: 18 test files, 522 checks.** `legacymetadata_test` is new (31). Two real defects were
caught on the way in and are worth recording: the new test compiled against `EconomyMigration.h`
alone while calling `Economy::IsMigrated`, and `InspectLegacyMetadata` used `std::move` without
`<utility>` — **MSVC supplies it transitively and GCC does not**, which is precisely the class
`CheckIncludes.ps1` exists to catch, and GCC is the build that serves players.

**Still not started: stages 7 and 8**, and they are gated on something no metadata change
fixes — money is not server-authoritative today. See `docs/PHASE5-STAGE6B-MONEY-AUDIT.md`.

- **The one client-authoritative door is still open, deliberately.** `character.Money =
  aMessage.get_money()` is untouched. Closing it is Stage 7, and Stage 7 is a flag day.
- **What is built is the machinery, not the cutover:** atomic persistence for all six stores
  (Stage 1), the `EconomyRevision`/`MigratedAt` fields (2), a trust-once migration that
  **nothing calls** (3), `EconomyMutator.h` as the single boundary every server-side money and
  inventory change now routes through (4/4B), and transaction-scoped revisions plus stale
  classification (5).
- **Migration is INERT. No character anywhere is migrated**, so revisions sit at 0 and the
  Stage 5 observation never fires. This is the intended state — the machinery gets to be
  proven while being wrong about it is still free.
- **Two things need a live server and are therefore blocked on the migration:** activating the
  trust-once migration (irreversible — review the `[MONEY]` audit trail first), and any wire
  change. The client-observed revision needs a field on `SaveCharacterRequest`, and netpack
  derives the protocol id from the `.proto` **text**, so that is a flag day like 6 and 7.
- **The regression that must keep passing for the rest of Phase 5** (`trade_real_test`):
  *ordinary play never migrates anybody.* If runtime could produce a migrated record the
  migration gate would mean nothing.
- **For the other stream:** if you add a server-side money or inventory mutation, route it
  through `Economy::` and advance the revision **once per transaction, at the boundary** — not
  inside the primitives. The primitives deliberately never touch it.

### Landed 2026-09-04 (zeldfep stream) — the launcher is open source
- **THE RED SMARTSCREEN SCREEN IS UNSIGNED CODE, NOT MALWARE — and the obvious fix does not
  work any more.** Players get "Windows protected your PC" on install. No antivirus is
  involved and Defender has never quarantined anything; SmartScreen is reporting that it does
  not recognise the publisher. Cause, verified: **we have no Authenticode signing at all** -
  no `certificateFile`, `certificateSubjectName`, `signtool` or `CSC_LINK` anywhere, so both
  `NightCityOnline-Setup.exe` and the portable exe ship unsigned.
  **Do not confuse this with our manifest signing.** The ed25519 key `882c415a` proves to OUR
  LAUNCHER that OUR PAYLOAD is ours; Windows has never heard of it. Two unrelated trust
  systems, and "first signed manifest aboard" does NOT mean the binary is signed.
  **Buying an EV certificate no longer fixes it** - Microsoft dropped instant SmartScreen
  reputation for EV in 2024, so EV, OV and Azure all accrue reputation the same slow way.
  Worse, **reputation binds to the SPECIFIC CERTIFICATE with no transfer path** - not between
  CAs, not even across a routine renewal of the same company's cert. **Consequence, and it is
  the rule to remember: pick the final signing identity ONCE, then start the clock.** Signing
  under a throwaway identity burns whatever reputation it earns.
- **`code/launcher-lite` is now also public and MIT: `github.com/NightCityOnline/launcher`.**
  Split out with history intact (219 commits; zeldfep 134, Cameron 78, ofmiceandcam98-eng 4,
  Felipe Retana 2). Verified before publishing: it does not exist upstream at all (404 against
  `tiltedphoques/CyberpunkMP` - their launcher is a different thing at `code/launcher`), it is
  self-contained, no Tilted Phoques source is copied into it, and its full path history
  contains no secret. **Why it had to be its own repo:** the free signing route is SignPath
  Foundation, which requires an OSI-approved licence across ALL components - `LICENSE.md` is
  Tilted Phoques' custom licence with a non-compete, GitHub reads it as `NOASSERTION`, and we
  cannot relicense code we do not own. The launcher we DO own.
  **MIT over Apache-2.0** because every dependency is already MIT, patent exposure on an
  Electron launcher is nil, Apache's NOTICE and state-your-changes duties are friction for no
  benefit here, and Tilted Phoques used MIT for their own carve-outs.
  **THE MONOREPO IS UNCHANGED AND THIS IS DELIBERATE** - `code/launcher-lite` is still here
  and `Ship.ps1` still builds from it. Publishing the mirror and migrating the pipeline are
  two operations; doing both at once would have broken shipping. **The public repo is a
  point-in-time split, not a live mirror** - it drifts until someone re-runs
  `git subtree split -P code/launcher-lite` and pushes, and SignPath builds from the public
  source, so the two must be in sync at application time.
  **THE MIRROR HAS DRIFTED, MEASURED 2026-09-07.** `NightCityOnline/launcher` HEAD is still
  `eb8574c` (pushed 2026-09-04); `index.html`, `main.js`, `preload.mjs` and `package.json` all
  differ from the monorepo now — v0.3.115 alone moved three of them. **SignPath builds from the
  PUBLIC source, so a re-split has to happen before the application, not after.** Recipe, and
  it regenerates from scratch every time (there is no local branch to preserve, and none is
  kept — the public repo IS the record):
  `git subtree split -P code/launcher-lite -b <tmp>` then push `<tmp>` to that repo's `main`,
  re-adding the root `LICENSE` + `README.md` on top as `eb8574c` did. The split rewrites SHAs,
  so its history is disjoint from the monorepo's — do not try to diff the two by commit.
  **Open:** the SignPath application itself. Deferred until "the current build is done" — and
  v0.3.115 shipping means that condition is now MET, so this is a live decision, not a wait.
  Honest risk - they also require no proprietary component, and a launcher whose job is
  installing non-open-source software is a fair thing for them to refuse. If they do, the
  fallback is a paid certificate, which needs the LLC that does not exist yet: Azure's
  organisation validation wants three years of verifiable history, so a new entity means a
  commercial CA at roughly 200-500/yr plus a hardware token. Publisher name will be
  **OfficialCutProductions**; nothing is signed until that identity exists, on purpose.

- **DECISION 2026-09-04: the phone ClientRpc pair is APPROVED, and it is NOT a flag day —
  verified against the code, not accepted on argument.** Cam's stream asked before building
  contacts + text delivery into the vanilla phone, because it is new traffic in a migration
  week. Answer: build it. The three legs were checked: (1) `kIdentifier` derives from the
  `.proto` text ALONE (`netpack/main.cpp:368-369` — `kProtocolString = HashProtocol(...)`,
  `kIdentifier = FNV1a64` of it), and an RPC pair is a REGISTRATION rather than proto text, so
  the identifier does not move and the door checks at `GameServer.cpp:819/831` refuse nobody;
  (2) ids are negotiated PER CONNECTION — `GameServer.cpp:1096-1102` serializes the full
  `(id, klass, function)` mapping and sends it BEFORE `AuthenticationResponse`; (3) an old
  client fails safe — `GetRpcHandler` returns null for a function it lacks and `Call()`
  refuses rather than misdispatching.
  **TWO CONDITIONS, and the first is the whole point of the ask: LAND IT, DO NOT DEPLOY IT
  UNTIL THE MIGRATION IS VERIFIED.** `feat/world-state` is what the NAS cron deploys; a server
  rebuild landing mid-migration is how a clean move becomes an evening. If it must sit on the
  branch before then, the cron gets PAUSED deliberately rather than both streams assuming the
  other did it. **Second: the contacts snapshot must tolerate arriving before its
  definitions** — definitions land at auth, the injection point is the spawn path, and spawn
  is also where a character SWITCH lands; an unresolved id makes the first snapshot vanish
  silently, which will read as "contacts are empty for the first character you pick" and get
  misdiagnosed as a `MessageStore` bug.

### Needs a live session (built, never validated with humans)
- **FIELD SESSION 2026-09-06 (zeldfep, test box, `test.19`): "empty map", then "put into a BOX
  AGAIN". Both diagnosed, both ALREADY FIXED IN HEAD, neither fix is in `test.19`.**
  - **The BOX is `8401ec3`, whose commit message names it: "spawn: recover from fall-through
    instead of looping in a box".** The teleport lands before the destination is
    collision-ready, the player drops through the floor, and the game's OWN out-of-bounds
    recovery parks them in a holding volume. Nothing puts them back, so it loops — fall,
    recover, fall. Escape is luck: a reconnect that happens to land after streaming caught up,
    which is exactly what zeldfep described ("disconnected -> reconnected and now im in
    world"). The fix arms a watchdog 1.5s after the teleport and re-places up to 3 times;
    guards spawn AND respawn because both come through `DoTeleport`.
  - **THE SERVER WAS INNOCENT and the log proves it** — `New arrival zeldfep placed at the
    start point (-1720.4, -1956.6, 62.4)` fired on EVERY new-character connect (17:41:41,
    17:44:45). Do not chase the arrivals point for this symptom.
  - **"Empty map" is the same root one step earlier**: the world loaded is the template, with
    every quest fact at zero (`ep1_active=0`, `q304_block_dogtown_gate=0`,
    `ow_combat_zone_mini_world_stories=0`, `holo_setup_active=1`). Proven outright by
    `[MONEY] 4 restore: first spawn, stripped 121694 template eddies` — the player was
    briefly holding the template character's balance. `#q000_spwn_start` is a HOLDING ROOM by
    design (see the clean-start row); the server's arrival teleport is what is supposed to
    move you out of it.
  - **`MpLoadOwnCharacterSave` produced NO log lines in either session** — zero `[OwnSave]`
    entries across both. Worth knowing before anyone reads fault A's fix as "the template
    load is new": on `test.19` the client is already landing in the template without that
    code having run at all. `9d4daea` makes the choice deliberate rather than accidental; it
    does not introduce it.
  - Also seen, not chased: **21 C++ exceptions at one address during world attach**
    (`0x00007FFE6FA2187A`, several threads, 17:38:23-17:38:48), and
    `[error] [Character] no customization state to save` twice. Neither stopped the session.
  - **Pause menu: zeldfep had NO menus available and closed the game from the taskbar.** That
    is the best-effort unpause row below, still unconfirmed, and this is a second sighting.

- **Pause menu unpause is BEST-EFFORT, 2026-09-04.** The menu opens again (an inline
  `UnpauseGame()` in `OnInitialize` was killing it — the `SetMenuModeEvent` is queued and
  consumed a frame later, so the unpause landed before the layer read it). The unpause is
  now deferred 0.25s. **ANSWERED 2026-09-20 (`#31`): `DelaySystem` DOES tick while the
  game is paused, so the callback fires and the world keeps running behind the menu.**
  Measured from zeldfep's 09-14 logs, not reasoned about: the unpause line appears in every
  session that opened the menu. The mechanism is the third argument —
  `DelayCallback(cb, time, isAffectedByTimeDilation)` is passed `false`, so the callback is
  driven by REAL time and a paused simulation cannot starve it. Pass `true` there and this
  row goes back to being unconfirmed.
- **Two client fixes landed 2026-09-20 and want one session each.**
  - **The spawn is decided when you press connect, not a second later (`#33`).** The hold
    was decided by "is there a local player object", asked INSIDE the authentication reply —
    about a second after the press. The MULTIPLAYER entry connects AND loads a save, so a
    world finishing in that second turned a menu connect into an in-world one and the client
    announced the last-played character before the selector drew a card (test.19/20/21:
    spawn at 23:41:00, selector at 23:41:07). Intent is now captured once, at the press.
    **The tell:** a menu connect logs *"holding the spawn until a character is chosen and
    PLAY is pressed"*, with no `Connected -> Selected` until PLAY. Still open on the same
    Atlas item and NOT fixed: on a cold start the first launch draws no CONNECT entry at all.
  - **A strip that could not run is retried (`#32`).** `strip: no equipment system` was
    indistinguishable from "nothing to remove", so a spawn after a world reload left the
    template's gear EQUIPPED and the settlement then marked the character INITIALIZED for
    good. `StripEquipped` returns `-1` for the skip and the settlement retries before
    marking done. **The tell:** *"settlement: equipped strip retried - N slot(s) cleared"*,
    or a loud second failure instead of silence.
- **`/tp spawn` is deliberately NOT staff-gated** — flagged to Cam, reversible in one
  line. A player who has fallen out of the world cannot play at all and the alternative is
  waiting for a moderator; it moves only the caller, to a published location.
- **Start-point origin guard is SERVER code and the test box has no cron.** Until that box
  rebuilds, only zeldfep's client-side recovery guard is protecting new arrivals.
- **Player combat (Cam) — SHIPPED v0.3.104/105/106, never tested with two humans.**
  Stages 1-10 of the brief: PvP damage server-decided, quickhacks on players, hack-warning
  telegraphs, server-owned health/ammo/RAM pool, wanted-level clear on down, scan shows
  real names. Rode along: the v0.3.100 voice-playback fix (communications-device fallback).
  Flag-day was v0.3.105; **v0.3.106 is client-only**, so the live server is correct for it.
  Server logs one `[COMBAT]` and one `[QUICKHACK]` line per validated event - a two-client
  disagreement is then a specific number, not a feeling.
  **The engine-level blocker is solved** (see the combat row in the code map).
  Genuinely open, in order:
  1. **Quickhack id is sent as 0 - FIXED IN CODE, needs one live confirm.** The fear
     ("weak handle whose type varies") was answered from the vanilla sources instead of
     a runtime dump: gameplayRoleComponent.script declares `var action :
     ScriptableDeviceAction` (strong, concrete), and vanilla ScriptedPuppet calls
     GetObjectActionID() on it in exactly our filtered context. MpUploadQuickhackId now
     returns TDBID.ToNumber of that id (zero stays the no-action fallback). RESIDUAL
     RISK: the server table lists QuickHack.Base* record ids - if the wire delivers
     LEVELED variants instead, hacks still refuse as unknown; the refusal log prints the
     raw id, and `tools/hackid.py <id>` turns it back into a name offline (same
     CRC32+length encoding as QuickhackComponent.h, anchored to its static_assert), so
     one live session closes it either way. **COMPILE-CHECKED 2026-08-22 on Cam's 2.31
     install** (`tools\CheckScripts.ps1`, 40 .reds staged, Combat.reds hash-matched to the
     repo copy): `OK - redscript compiles`, so `GetObjectActionID()` resolves on the real
     game scripts and the abort-everything risk is closed. What is still unproven is the
     VALUE on the wire - Base* vs LEVELED record ids - which only a live hack answers.
  2. **Cooldown**: `ObjectAction_Record.Cooldown()` → `Cooldown_Record.Duration()` and
     `.Modifiable()`. If Modifiable is false, use Duration and delete `MinIntervalMs`,
     which is ONLY an anti-spam floor and is labelled as such - do not tune it to imitate
     a cooldown. Solo-answerable: the CET mod at
     `bin/x64/plugins/cyber_engine_tweaks/mods/nco_hackdump` dumps it ~15s after load.
  3. **Hit zone vocabulary**: zones travel as the native `hitShapeName` CName hash, no
     invented enum. The names live in a `gameHitShapeBVH` the .ent only references, so
     they cannot be read statically - every hit logs `[HitShape] '<name>'`. Solo: shoot
     any NPC.
  4. Two-client validation of the whole thing. Nothing has crossed between two machines.

- **Vehicle damage: native path PROVEN from the game's own sources; probe RUN 2026-08-26
  on Cam's install - the reported value is EXACT, the server validates against it, never
  recomputes it.** Sources at `<game>\tools\redmod\scripts`; every claim below has a
  file+line, none inferred. Vehicle health is a stat pool (`gamedataStatPoolType.Health`
  on the vehicle's own EntityID, owned by StatPoolsSystem): read
  `GetStatPoolValue(id, Health, false)`, set `RequestSettingStatPoolValue(...)`, observe
  `RequestRegisteringListener(id, Health, listener)` → `OnStatPoolValueChanged(old, new,
  percToPoints)` (vehicleComponent.script :79, :4543, :4545, :6304). Damage arrives as
  `gameHitEvent`; `VehicleObject` already overrides `DamagePipelineFinalized`
  (vehicles.script:1123) - the game announcing it finished calculating. Attacker:
  `evt.attackData.GetInstigator()` (in use at vehicles.script:1137); weapon:
  `attackData.GetWeapon()` → WeaponObject → `GetWeaponRecord()` (attackData.script:219 -
  GetWeaponRecord is NOT on AttackData, which cost a compile); amount:
  `evt.attackComputed.GetTotalAttackValue(Health)`, the same call Combat.reds:97 already
  uses for players. Destruction: `gameVehicleDestructionEvent` (hitEvents.script:51),
  destroyed = Health custom limit forced to 0.0, stages via `EvaluateDamageLevel` →
  `m_damageLevel` 0-3. No CET, no WolvenKit, no native work for the core loop; bullets,
  explosions, collisions and environment ALL converge on the one Health pool - one
  listener catches every source, collision damage only needs blame assignment.
  Measured: one shotgun blast at a parked street car = **14 hits inside ONE millisecond**
  (18:32:10.997-.998), each ~8 damage; health 1050.319946 → 932.885620 (spent 117.434326)
  vs sum of the 14 reports 117.434414 - agreement to 0.000088, float noise. Also
  confirmed live: the attacker resolves (`by PLAYER`), a street car has ~1050 HP, and
  DamagePipelineFinalized fires BEFORE the pool settles - all 14 read the same "health
  before"; the probe's 0.15s delayed readback caught the settled value.
  **Protocol consequence, a real design input:** damage arrives PER HIT, not per shot -
  one trigger pull can be 14 events in a millisecond, so the wire must batch or tolerate
  bursts; 14 packets per shotgun blast is not acceptable. **Probe trap, recorded because
  it nearly turned correct data into a wrong conclusion:** the first verdict compared ONE
  hit against the WHOLE burst's delta and printed MISMATCH fourteen times - data perfect,
  comparison wrong (a single hit is expected to be far smaller than the total); verdict
  logic since corrected to say BURST. Still open, needs two humans (the probe settles
  it): does a REMOTE vehicle (kinematic, physics suppressed by MakeRemoteDriven) receive
  the damage pipeline at all, and on whose machine - decides whether the shooter or the
  owner reports damage.

- **Late-join vehicles** (885f252): join while someone drives → you must see the car,
  and parked cars. **test.14 is DEAD** (2026-08-23, zeldfep hit both failure modes):
  its protocol predates the combat flag-day while the test server runs e15f6f5, AND
  installing it over a v0.3.106 install orphaned the combat-era .reds against its older
  DLL - redscript aborted the whole compilation naming Combat/Hackable/Scanner. The
  launcher extract now clears shipped dirs first (extractPayloadClean), so the orphan
  class is closed for the NEXT build. **test.15 is CUT** (2026-08-23, zeldfep's go):
  its ModPayload is byte-identical to v0.3.107's (quickhack fix aboard, superset =
  safe over .107 even on merge-extract launchers), protocol verified identical to the
  e15f6f5 test server (zero proto/netpack commits since). Checklist rides the release
  notes: late-join vehicles, quickhack live confirm, denial popups, -sync-trace drives.

- **Milestone-1 handshake**: SERVER SIDE VALIDATED LIVE 2026-08-23 - a stale client
  (voice-era protocol) was refused five times with the correct identifiers in the log
  and a clean kRefused close. Still open: the in-game denial POPUP (the refused
  client was scriptless, so the redscript popup could not render - needs a stale but
  script-intact client), MaxPlayer (5th player refused), password check. Also
  validated live the same night: the /character new confirm guard (a bare command
  arrived and retired nothing).

- **Download queue + install lock**: Install-missing shows the queue, strictly one at a
  time; clicking Add-mod mid-queue waits its turn; the INSTALLING strip never shows two
  installs braided.

- **Nexus manager**: YOUR MODS section, Add-mod by link/number, Update lands on the pin.

- **zeldfep's nxm:// hand-off**: broken only on his PC, works for everyone else. v0.3.103
  writes the whole story to his trail — after his next Mod Manager Download click, read
  `logs/clients/zeldfep/launcher-trail.log` on the server: no arrival line = browser/registry
  on his machine (browser protocol-block most likely); arrival + failure = the reason is
  in the line.

- **The 2026-09-02 batch — SHIPPED `v0.3.114-worldstate-test.19 (the consolidated build - test.15-18 and the old .19 are deleted; byte-identical to v0.3.114, pairs with both servers)`, NONE of it played.** ("Byte-identical" is what was claimed when this was written; the crash plan later doubted it, and that release is gone, so it cannot be re-measured.)
  feat/world-state @ `5a68517`; `main` untouched at `304b492`. Aboard: voice fix, phone
  calls in the real in-game phone, texting/contacts/blocking, character slots + selector +
  soft delete, vehicle seat validation, money confiscation fix (the destructive half of the
  money bug — see known-bugs), player trading, downed/medical, the new staff permission
  ladder. The test build is a pre-release, dev-role only, installed from Settings → DEV →
  Test builds; payload verified to carry the new redscript. **The test checklist lives in
  the `v0.3.114-worldstate-test.19` RELEASE NOTES on GitHub** - durable, public, and it
  travels with the build it tests. (It was previously a chat-session artifact link, which
  only resolved for one account.)
  Genuinely open, in order:
  1. **Two-player tests entirely unrun** — trading, calls, medical revival; vehicle seat
     validation needs FOUR bodies. All of it is offline-tested only, and it waits on the
     server being current with this code.
  2. **Does a runtime-built `CName` render on the phone?**
     `PhoneCallInformation.contactName` is a CName, not a String — calls will present
     either way, but the caller's NAME may come back blank. Compiling cannot answer it;
     only a live call can.

- **Trading (`f313a61`) — built, not shipped, zero two-player runs.** Governing rule:
  **trading never CREATES value.** The commit is `PlayerStore::ApplyTrade`
  (`code/server/native/PlayerStore.h`), NOT a trade system beside it — PlayerStore already
  owns money and possessions, and a second thing that could move them would be a second
  authority. `TradeStore` (`TradeStore.h`) decides *whether*; PlayerStore decides that it
  happens *completely*. Atomic, and honestly which kind: both records copied, both mutated,
  validated on the copies, assigned back, then ONE flush — no ordering shows a partial
  exchange. NOT durable-transactional (the store is a JSON file; a write-ahead journal
  belongs with the move to a database, which is where the replicable-instance rule takes it
  anyway). **Reservations ARE the offers** — no separate table, deliberately: a table and a
  set of offers are two representations of one fact and they drift, and a drifted
  reservation is money promised twice. **`/pay` now checks AVAILABLE money, not owned** —
  that single line is what makes reservations mean anything, because otherwise 10,000 could
  fund an 8,000 trade AND an 8,000 phone transfer. Confirmations reset on every edit, both
  sides — carrying one across is how somebody accepts a deal they never saw. **`Committing`
  is not cancellable** — by disconnect, death, timeout or distance; it either moved both
  sides or neither. Honest limit: inventory is `(TweakDBID, quantity)` stacks with NO unique
  item instance ids, so a weapon's mods/attachments/condition are not modelled and it trades
  as its base record — faking instance identity would be worse than not having it.

- **Medical revival (`70eac6e`) — built, not shipped, zero two-player runs.** A LAYER, not a
  system: `HealthComponent` (`Components/HealthComponent.h`) already held `LifeState` and
  lethal damage already downed rather than killed — added bleedout → death, stabilise,
  revive. Fields live ON `HealthComponent` — two components describing "how alive is this
  person" would disagree, and the disagreement would decide whether somebody could be
  revived. **The timer is a DEADLINE, not a countdown**: `DownedAt` is a timestamp, so a
  skipped or doubled tick delays an outcome without changing it. **Bleedout starts once** —
  shooting somebody already down does not restart it, or an attacker could hold a victim
  permanently un-revivable. **Stabilised means the bleeding STOPPED**, not "more time" —
  otherwise a medic who did everything right still watches their patient die on a hidden
  clock. Revive requires stabilise first, or stabilisation is pointless.
  **`kTreatPermission` is `kPlayer` on purpose** — a medics-only rule on a server with no
  medics means everyone who goes down dies; one constant to raise when roles exist.

- **Vehicle seats (`eff82e0`) — built, needs FOUR humans in one car.** Why a fifth person
  fitted in a four-seat car: occupancy was checked, seat IDENTITY never was — any invented
  64-bit id matched no attachment, looked like an empty seat, and was accepted (four already
  fitted; a fifth only had to name a position nobody had claimed). **The check is identity,
  NOT a count, deliberately** — the server cannot see game data and does not know how many
  seats a Mackinaw has; counting would mean refusing seats that exist or inventing ones that
  do not. Which seats a car HAS stays with the game's mount system; which seats EXIST is
  `code/server/native/VehicleSeats.h`. Seat ids are FNV1a64 CName hashes, verified offline —
  `FNV1a64("seat_front_left")` reproduces the `0xb000b1d029d0cea0` constant `Level.cpp`
  always carried — so they are derived at compile time from names and all four pasted
  literals are gone. Failure mode to know: in `NextOccupant` a mistyped literal would not
  crash — it would just never match, and a disconnecting driver would hand the car to the
  WRONG passenger. `/vehseats` (moderator+) prints the server's own view: every occupied
  vehicle, who is in which seat, and who is simulating it.

- **Player-to-player calls (`7be0a20`) — built, NOT shipped; server-only, no protocol
  change.** Cam's rule, stricter than the brief that prompted it: *"player to player calls
  are the only calls that can come through"* — every game-originated call stays blocked.
  Commands: `/call`, `/answer`, `/decline`, `/hangup`, `/calls`; ring timeout 30s. 35 checks
  pass against the real `CallStore.h` (`code/server/native/CallStore.h`), covering the
  brief's matrix and the "one player's two characters share nothing" case.
  **THE SONGBIRD GATE IS NOT MODIFIED, AND THAT IS THE DESIGN — do not "improve" this by
  relaxing `PhoneSystem.OnTriggerCall`.** `OnTriggerCall` takes a `questTriggerCallRequest`,
  the QUEST system's request type, and the quest system is the only thing that builds one;
  its `isPlayerTriggered` field means *"the player triggered this QUEST call"* (ringing a
  fixer back from the journal), NOT "a multiplayer player started a call". Gating on it
  would let a class of story calls back in and would make the Songbird block depend on a
  field the mod never sets and cannot audit. A player call never becomes a
  `questTriggerCallRequest` — it arrives as a chat command, lives in `CallStore`, and is
  presented by the mod; the two kinds share no field and no entry point, so the origin is
  unambiguous BY CONSTRUCTION rather than by inspection — "player calls work AND the
  prologue stays blocked" is a property of the shape, not a test that has to pass. Verified,
  not asserted: `Quests.reds` is unmodified, and every mention of `PhoneSystem` /
  `OnTriggerCall` / `questTriggerCallRequest` / `isPlayerTriggered` across all changed files
  is a COMMENT — no line of code in the feature references any of them. The brief's "do not
  build a parallel system, route through PhoneSystem" was DECLINED deliberately: routing
  through `OnTriggerCall` means forging a `questTriggerCallRequest`, after which the gate
  can no longer tell the two apart; that instruction and the brief's own acceptance criteria
  are in tension, and the criteria win.
  **Voice is what makes it a call**: proximity voice already existed; a connected call also
  routes the speaker's frames to the other party regardless of distance, checked against the
  listener's ACTIVE character — resolved once per frame, not per listener, because that loop
  runs for everybody online, 50×/second per speaker. **Sessions in memory, history on
  disk**: a call is a conversation, not property — a restart mid-call should mean the call
  ended, which an empty session list already means; held in a `std::list` because
  `Active()`/`Find()`/`Expired()` hand out pointers, and a vector would reallocate and
  dangle them intermittently, only on a busy server. **A blocked call reads exactly like an
  unanswered one** — a refusal that differs is a refusal that tells somebody they were
  blocked. **No call id is accepted from the client** — `/answer`, `/decline`, `/hangup`
  resolve the sender's own active call, so one player cannot hang up another's. **Switching
  characters ends the outgoing character's call** before the switch — belt and braces today
  (the puppet check already refuses an in-world switch), but it is the line that stops a
  call surviving if that rule is ever relaxed. **The remaining piece is presentation**:
  surfaced through chat, not the phone UI — a real incoming-call panel is a presentation
  layer over the same session state; build it against `CallStore`, never as a second call
  implementation.

- **Digital life phase 1 — messaging, contact names, blocking — BUILT, NOT SHIPPED.** Phase 1
  of ChatGPT's 2026-09-02 "character digital life" brief. **Server-only, no protocol change**,
  so unlike the slot work it can ship on its own. Commands: `/text`, `/texts`, `/read`,
  `/contactname`, `/delcontact`, `/block`, `/unblock`, `/blocked`.
  - **Read the brief against the code before building more of it.** Most of its Phase 1 and
    half of Phase 2 already existed: `CharacterId`, unique per-character `PhoneNumber`,
    per-character `Contacts`, `/number`, `/addcontact`, `/contacts`, `/pay` (already
    server-authoritative, atomic, audit-logged — brief §10 describes what is built). Two of
    its instructions were REJECTED, deliberately: `char_8f31a92c`-style 16-hex character ids
    (the shape Cam rejected as "too big", and it has no check symbol) and 10-digit phone
    numbers (ours are already unique strings; changing the digit count breaks every number
    handed out). Its central rule — the CHARACTER owns the digital identity, not the account —
    was already how `CharacterRecord` is built.
  - **`MessageStore` (`code/server/native/MessageStore.h`), addressed by `CharacterId`, never
    by account.** Its own store, NOT a field on `CharacterRecord`, for a reason that matters:
    `SaveCharacter` REPLACES a character wholesale from what the client reported, so a message
    arriving between a client's read and its write would vanish silently — same class of bug
    as the money thrash.
  - **Offline is the normal case.** Written to disk first, delivered second; `Delivered` is
    stored per message, never assumed — a recipient who was away, crashed, or dropped the
    push gets it on next arrival. `MarkDelivered` runs AFTER every line is handed to the
    connection: showing a message twice is a blemish, losing one is the bug.
  - **Conversations are keyed on the SORTED pair** — A-texts-B and B-texts-A are one thread.
    Unsorted, they are two threads each holding half of what was said and both people see the
    other ignoring them — a bug that reads as a UI problem for a week. Repaired on load too,
    so a hand edit cannot create it.
  - **Contacts gained a name (`Contact` struct) with a two-way-safe migration**, verified by a
    standalone test: an existing bare-string list loads, and an unnamed contact still WRITES
    as a bare string — only accounts that actually save a name change shape, and a rollback
    keeps working for everyone else. Deleting a contact never touches message history (falls
    out of messages being their own store, not hanging off the phone book).
  - **Blocking is per character, silent, and aimed at a number.** Blocked messages are
    accepted and DROPPED, never refused (a refusal is a signal — "delivery failed for this
    number, sent for that one" tells somebody they were blocked) and never stored (storing
    and never delivering would dump the backlog on whoever later unblocks).
  - **`/addcontact` compared Discord ids, which the slot work made wrong** — it would tell a
    player their own second character's number was "your own number" and refuse it. Now
    compared by character. LOOK FOR MORE: every account-keyed phone lookup is suspect now
    that an account can hold four characters.
  - Delivery-on-arrival hooks the spawn path, which is also where a character SWITCH lands —
    switching hands over the new character's inbox and none of the old one's.
  - **NOT built, and why:** calls (brief §12–13) need `PhoneSystem.OnTriggerCall`, which is
    currently blocking EVERY call — see [[project-cyberpunkmp-phone-calls]] and the
    player-to-player-calls entry before touching it. Money attachments (§9–11) are BLOCKED on
    the money persistence bug — building transfers on a balance that does not survive a
    session is how duplication bugs are born. Social, email, computers, files, contracts,
    taxi and media (§18–28, §41–55) are later phases with no foundation dependency on this
    one.

- **Slots, soft delete and the character selector (`9a70e1d`) — BUILT, NOT SHIPPED.** Branch
  only, no release, `main` untouched. **FLAG DAY when it ships**: `CharacterSummary` gains
  `slot`/`is_active`, `AuthenticationResponse` gains `character_slots`, plus two new client
  messages — every un-rebuilt client is refused. Batch anything else waiting on a protocol
  change with it.
  - **Most of the server model was already here, unused**: `Characters` is a vector,
    `ActiveSlot` exists, `RetiredCharacters` exists, and `RetireCharacter` already took a
    slot and already did a SOFT delete — the row moves rather than being erased, so an id is
    never reissued and a deletion can be undone by hand. What was missing was everything
    above it, and the fact that `SendCharacterList` collapsed the roster to the active
    character wrapped in a list of one.
  - **One slot for a player, four for admin and above** (`PlayerStore::SlotsForLevel`). A
    PERMISSION: the server decides and the client is told — an allowance the client computes
    is one it can raise. Lowering it never deletes anything: an over-limit account keeps
    every character and simply cannot make another.
  - **Lifetime row ceiling of 60, separate from the slot count** — necessary BECAUSE deletion
    is soft: create-and-delete-and-create writes a new row every time.
  - **Slots are NOT contiguous and NOT an identity.** Retiring the character in slot 1 of
    three leaves 0 and 2 occupied. The panel draws by walking slots and looking each up in
    the roster, NEVER by walking the roster — the other way silently renumbers. Anything
    keyed on a slot number is a bug waiting for a deletion.
  - **`SelectSlot` refuses an empty slot** rather than falling back to slot 0 — "you asked
    for a character that is not there, so here is a different one" is how somebody ends up
    playing, and then saving over, a character they did not choose.
  - Roster accessors bounds-check, and `GetRosterSlot` answers **-1** for a bad index, NOT 0
    — zero is a real slot, and a caller reading it as one would offer to delete the slot-0
    character when asked about a row that is not there.
  - **Why the selector was off, fixed at the cause**: nothing on that screen asked the server
    who the account was — the note that replaced those lines said the panel would sit
    "signing in… forever against a connection nobody opened", and it was right. On the
    branch a **CHARACTERS** menu entry opens the connection deliberately, polls until the
    roster lands, and builds the panel only once the answer is here — it either shows the
    roster or is not on screen.
  - **SHIPPED builds still have the selector OFF**: `MainMenu.reds:331-342` disables the
    trash can and the panel (both only make sense once the menu asks the server who the
    account is, and shipped builds no longer do). Delete-a-character is BUILT on shipped
    code too — `DeleteCharacter()` native, the `OnMultiplayerDeleteCharacter` handler, and
    the confirm flow all exist and still compile; **uncommenting `MainMenu.reds:338-340` is
    all it takes to bring the entry back**. The requested four-admin-slots feature needed the
    selector alive first; the plumbing predates the branch — `AuthenticationResponse`
    deliberately carries a LIST of `CharacterSummary` ("a list of length one costs nothing
    today and is the whole difference later") and `CharacterRecord` already had `Slot` +
    `CharacterId` — and the branch supplied the missing client panel that draws four slots
    and says which are in use.

- **Puppet release on selector-open is LOAD-BEARING for switch, delete AND appearance — DO
  NOT UNDO** (zeldfep, 2026-09-14: *"stop breaking this specific part we've looped like 5
  times over this exact fix"*). The server clears a player's puppet ONLY on disconnect, so a
  player sitting at the selector still had a live body, and the `is_alive()` guards in
  `HandleSelectCharacterRequest`, `HandleDeleteCharacterRequest` and the appearance swap all
  refused. The three read as three unrelated bugs and are ONE. The client never signalled "I
  left the world" — now it does.
  - **The signal**: `client.proto` `LeaveWorldRequest` (a flag day when it ships — it moved
    the proto hash); `NetworkWorldSystem.LeaveWorld()` sends it; `CharacterSelect.reds` calls
    it on the FIRST open of a selector session (`!m_csOpen`, in `MpCsOpen`). Server side is
    `ChatSystem::HandleLeaveWorldRequest` — it saves position (as `OnDisconnection` does),
    `Level::Remove`s the puppet, `destruct()`s it, clears the handle. Both call sites carry a
    DO-NOT-UNDO banner pointing here.
  - **Delete is CLICK-triggered and SLOT-EXPLICIT**: the DEL key never reached the handler
    without a UI context, so the trash-can hit region in `MpCsClickAt` drives it;
    `DeleteCharacterSlot(m_csCursor)` names the slot on the wire so the server never infers it
    from the active slot (which a live puppet makes wrong). Reverting to slot-less
    `DeleteCharacter()` re-opens the loop.
  - **The store guarantee underneath all of this is LOCKED**:
    `tools/tests/characterlifecycle_test.cpp` (auto-discovered by Verify) proves delete
    removes EXACTLY the named slot with siblings intact, retires rather than destroys, keeps
    slots non-contiguous across a disk reload, and reuses a freed slot without resurrecting
    the retired character. It rides alongside `characterslots_test.cpp` (create adds, does not
    replace). A regression has to break a named sentence in one of these, not slip through.
  - **Per-character appearance works for characters CREATED through the fixed flow.**
    Pre-existing characters made via the broken flow had the template blob baked in; a fresh
    character stores and restores its own look (own-restore is client-side —
    `ApplyStoredAppearance`, server sends the blob). Not a bug in the path; a bug in the data
    those old rows carry.

- **Character lifecycle state + presence-bit names (`a0346ce`) — BUILT, NOT SHIPPED, on Cam's
  instruction** (build, don't ship). `feat/world-state` only: no release, deliberately not
  pushed to `main` — `main` is the deploy.
  - **A character lifecycle STATE replaces `m_characterLive`.** The boolean stood in for five
    states, and the missing one is what cost a character: at the moment of the overwrite Cam
    had a live connection, a valid record, and a body in the world that was neither.
    `Connected → Selected → Restoring → Live → Detached`; `Live` is the ONLY state in which
    writing to the stored record is legal. Every transition logs; `Live → Detached` logs as a
    WARNING — that session would have read `Live -> Detached (world detach)` seventy seconds
    before the save. A refused save names the state it refused in.
  - **The wire's presence width is now said out loud**: netpack emits `kXPresenceBits` beside
    every generated struct (39 of them). The bitfield is sized to a message's OPTIONAL field
    count, and a reader expecting a different width misreads every field after it — none of
    which is visible in the `.proto`. NOT a guard (the protocol identifier already refuses a
    mismatched client): a NAME, so a diff of the generated header shows `4 -> 6` rather than
    showing nothing.
  - **Correction it caught immediately**: `SpawnCharacterResponse` reads **4** presence bits,
    not 6. The 6 was hand-derived once while two extra WIP fields were still applied, then
    repeated as the baseline in a commit message, a design doc and an artifact — the
    conclusion never changed, the number was wrong three times. That is the whole argument
    for naming a value rather than re-deriving it.
  - **NOT built, deliberately: "placement is not a teleport".** Its own entry in
    `docs/CHARACTER-LIFECYCLE.md` says it is an experiment and nobody should fix it
    speculatively — building it because it appeared on a list would be exactly that. It stays
    a question: does 2.31 offer a placement path that preloads streaming, and is
    `TeleportLocalPlayer` skipping it?

- **Appearance restore: the bytes were spent before the attempt — FIXED (fault B of "I am
  not the character I made"), NOT VERIFIED LIVE.** On a fresh connect the server sends the
  appearance while the player is still on the MAIN MENU (`MpLoadOwnCharacterSave` has not
  loaded a save yet). 2026-09-01 log, in order: `server sent 9206 bytes` → `restore BEGIN` →
  `FAILED: GetState returned nothing` → only then `[OwnSave] loading 'AutoSave-12'`. Old code
  did `const auto bytes = std::move(m_restoreAppearance)` BEFORE trying, so that doomed first
  attempt consumed the only copy — the world then attached with nothing left to apply and the
  player looked like whatever save had loaded. Now: ask whether a live customization state
  exists BEFORE spending the bytes, keep them when it does not, clear only after a commit is
  accepted. Cheap live check: `appearance held - no live customization state yet` once, then
  a real BEGIN after the world attaches. Fault A — `OwnSave` picking a save by file order
  instead of identity — is FIXED 2026-09-04 by always loading the template and letting the
  server own identity; see the "I am not the character I made" entry for why the named-save
  plan was dropped. **COMPILE-CHECKED 2026-09-04 against the real 2.31 install on this box.**
  Still unproven live: whether always starting from the template leaves a player visibly
  Veronica when the appearance restore does not land — that is one join away from an answer.

- **"Nobody could see anybody" — never the puppet system. FIXED `ec2858d`, awaiting a live
  run.** `NetworkWorldSystem::Spawn` was never called ONCE in twenty-one session logs — no
  `[Spawn]` line of any kind, not even the "queued" or "CreatePuppet failed" branches — so
  stop looking at `PuppetDriver`, remote animation, or the appearance path: none of them ever
  ran. Since `f66a40a` (2026-08-24) the client re-derives each load's cell from its position
  and drops the load when its answer differs from the server's (`[World] dropped map-invalid
  character load …`) — that rejected EVERY character and vehicle load for six days. Movement
  and appearance are separate messages and kept arriving, which is why the player list showed
  people, `/tp` moved them server-side, and the client logged `movement for id … but no
  puppet is registered under it` — it looked exactly like a spawn bug and was not one. Two
  faults, both server-side: the grid was declared twice (`Level.cpp` bins by `sCellSize =
  6000`, `GameServer.cpp` advertised `60000` — ten times out), and `ToCell` used a
  float-to-int cast (truncates toward zero) while the client uses `std::floor` — those agree
  only for positive coordinates and Night City is mostly negative (at `x = -1769` the server
  sent cell `0`, the client expected `-1`). Fix is server-side ONLY — no client rebuild, no
  player update: `kCellSize`/`kLoadRadius`/`kUnloadRadius` now live on `Level` as the
  contract they are, `GameServer` advertises those constants, `ToCell` floors. NEVER put a
  literal back in either place — the client is entitled to compute what the server computes.
  Verify with: `[Spawn] remote id … - ccstate N bytes` appearing and `dropped map-invalid`
  stopping; if the drops stop and players are still invisible that is a DIFFERENT bug — the
  puppet spawn itself — and the `[Spawn]` line will name it. Production deploys from this
  branch, but the cron defers while anyone is online.

### Vehicle architecture (audited 2026-08-26 — read before touching the vehicle system)
- **The live vehicle and the persistent record used to be strangers.** `VehicleComponent`
  held only TweakDBID - the MODEL - so a spawned car knew it was "a Hella" and never "YOUR
  Hella", and `Level.cpp` referenced the persistence layer zero times. Garages, damage that
  persists, theft, cargo and recovery were each blocked on that one missing link, not on the
  features. **FIXED c13231a:** `VehicleComponent.RecordId` is bound at spawn. Built clean,
  NOT yet live-tested - summon an owned car and check the spawn log names a record.
  Trap for anyone extending it: match on `ModelName`, never on `VehicleRecord::Model` -
  /givecar sets Model to `std::hash<std::string>` of the record name, which is not a
  TweakDBID and never equals what the client sends, so binding on it compiles, runs, and
  matches nothing forever. The id is recomputed from ModelName with `TweakDBIDFromName`.

- **Parentage is AUTHORITY, not ownership, and that is deliberate.** `child_of(player)`
  answers "whose machine simulates this", `HandleMoveEntityRequest` refuses movement from
  anyone but the parent's connection, and `TransferAuthority` re-parents plus bumps an epoch
  so late packets from the old simulator are dropped (revoke before assign, so the failure
  mode is a brief freeze rather than two simulators fighting). Keep that mechanism. What it
  should stop doing is doubling as the vehicle's identity and lifetime.

- **Seat/occupancy state — already built and already true, do not rebuild or "fix" again
  (audited with `eff82e0`):** `sit_id` on the wire for enter/exit/notify;
  `AttachmentComponent{Parent, SlotId}` as real server seat state; one-per-seat enforced and
  REFUSED rather than reassigned; stale seat-swap exits recognised; late joiners get a
  `NotifyVehicleEnter` per occupant (§18); a disconnecting driver hands authority to a
  passenger and the car survives (§16); `ReleaseVehicleIfEmpty` counts EVERY attachment and
  PARKS rather than destroys (§17 — already correct; the destruction it used to do was a
  workaround for a different bug — entering a car spawned a fresh entity every time, seven
  copies once stacked in one road — prevented at the other end now).

- **Persisted today:** id, owner, model, ModelName, plate, price, and a SALE lock (not a
  door lock). **Not persisted:** position, rotation, health, damage, driver, garage/stored
  state, destroyed state, customization.

- **Honest limit on the whole system:** the server is authoritative over identity and
  permission, not physics. It relays positions and sanity-checks them; it does not simulate
  vehicles and realistically cannot. Anywhere a brief says "server-authoritative physics",
  what is achievable is server-authoritative STATE with validated client motion.

- **DECIDED 2026-09-12 (zeldfep): the INSTANCE is the ownable unit.** A player owns a
  SPECIFIC car - this Quadra, plate ABC-123 - not "a Quadra". The persistence already backs
  it: id, owner, plate, price and the sale lock are per-instance today. What is missing is
  player-facing - the phone lists MODELS, so it needs a per-car garage list before ownership
  features can address one car. Ownership features (sell, gift, park a specific car) target a
  vehicle id; a bare "summon my car" resolves to a single instance (last driven, nearest
  stored as fallback) and /garage is the explicit picker. Not built yet - this records the
  unit so the phone list and every ownership feature are designed against instances, not
  models. Stop re-asking whether instances are addressable: they are.

### The cell grid does not actually cull anything (measured 2026-09-04)
- **`kCellSize = 6000` is larger than Night City, so the spatial partition is inert as a
  RELEVANCE filter — everyone is always in everyone's radius.** Measured against the live
  server's own stored state (`config/players.json`, `vehicles.json`, `startpoint.json`,
  `respawn.json` — 11 real positions): `x` spans **-1759.7 .. 672.8**, `y` spans
  **-1956.5 .. -1261.0**, `z` spans **27.9 .. 69.7**. At `kCellSize = 6000` every one of
  those falls into **two cells — (-1,-1) and (0,-1)**. `kLoadRadius = 3` then covers a 7×7
  block, 42,000 units on a side, against a world whose observed extent is ~2,400 × 700.
- **Consequence, and it is a design input rather than a bug report:** every player receives
  every other player's and every vehicle's updates regardless of distance, so bandwidth
  scales with the square of the player count and has no falloff to lean on. The
  per-connection interpolation-delay work and any future relevance filtering are therefore
  worth MORE than they look, not less — there is currently nothing else reducing what a far
  player costs.
- **It also explains why the cell-size bug was catastrophic rather than merely inefficient.**
  The grid gates LOADING, so a wrong cell dropped loads entirely ("nobody could see
  anybody", six days) while never delivering the culling the size was chosen for. The
  `std::floor` fix and the single-source constants remain correct and necessary; what is
  wrong is the SIZE, and nothing today depends on that size being large.
- **Honest limit on the measurement:** 11 stored positions from one server, not a survey of
  the map. It is last-known player positions, parked vehicles and spawn points, so it does
  not prove the whole city fits in two cells — but Night City is roughly 5 km across and the
  cell is 6,000 units, so the whole world is a handful of cells either way. Anyone wanting
  certainty can widen the sample from `logs/clients/` movement traces.
- **NOT CHANGED. Do not "fix" this by shrinking `kCellSize` casually** — it is a wire
  contract the client re-derives (`GameServer` advertises it, the client checks its own
  answer against the server's and DROPS mismatched loads), so a change is a flag-day-shaped
  event even though the identifier does not move. Decide the number deliberately, change it
  on both sides in one commit, and expect the drop-loads path to be the thing that bites.

### Known bugs, diagnosed, unfixed
- ~~`RpcService::Call` derefs null on a default-constructed slot~~ **LANDED 2026-09-04 (Cam
  stream), all three parts, and the read turned up a worse one than was reported.** zeldfep's
  inference was right: the guard `if (rpc.Id.Klass != 0 && !pContext)` lets through the one
  shape it needed to catch, because an unwritten slot has `Klass == 0` AND a null handler.
  Now an unconditional `if (!pContext)`.
  **The worse bug underneath it:** `HandleRpcDefinitions` sized the table by
  `client_definitions.size()` — a COUNT — and wrote to it by `rpc.get_id()` — an ID. Those
  agree only while ids are dense from zero, so any id ≥ count was an out-of-bounds WRITE, not
  a null read. Heap corruption in a handler driven by whatever the server sends. Now sized by
  highest id + 1. Same root as the reported bug (count-vs-id), strictly worse consequence.
  Refusals also log once per id per connection now (cleared when definitions arrive), so a
  snapshot pushed to an older client cannot spam a line per push per player.
  **This was the blocker on the phone RPC** — the operation that could leave a gap is adding
  registrations, which is what the phone pair does. That path is now safe to grow.

- **THE OBSERVER CRASH: cause found 2026-09-04, and it was REPETITION, not memory.**
  zeldfep died (exit `0x80000003`) with his log ending mid-apply, one line after
  `Scheduling change`. The session held **15 remote appearance applies in 16 minutes,
  every one with an IDENTICAL ccstate** (hash `78a96dec...`); seven were exactly 90s
  apart - the possessions autosave. The UAF Cam fixed in `c346f5a` was already in that
  build, so the memory was sound: what killed it was asking the engine to synchronise an
  appearance the puppet was ALREADY wearing, over and over. Trigger: clothing and
  customization share one message, and a visual item count that flips on its own (4 items
  -> 5 -> 4; a holstered weapon does it) makes the server see a real change and broadcast
  it. FIXED client-side (`fbb7b33`): the scheduled ccstate hash is remembered per entity;
  a matching update applies clothing and leaves customization alone. **VEHICLES ARE
  EXONERATED** - the 90s cadence ran for ten minutes before the first mount, and the
  `[Interpolation] movement for id N but no puppet is registered - this is a frozen
  remote player` warning WAS MISLABELLED: those ids were VEHICLES (each followed by
  `OnVehicleReady: mounting queued character ... into vehicle N`). RENAMED 3b05ab9 - the
  warning now says nothing is registered under the id yet, names players AND vehicles as
  candidates, and logs once per id.
- **WRONG CHARACTER = the real root cause, still open (ledger fault A).** Cam picked
  MALE; every other client renders him FEMALE. Proof in zeldfep's log: `remote state
  produced 24 customization key(s), male=0`, applying `t2_formal_04_q000_corpo_&Female`
  and friends - the world template's default corpo V in PROLOGUE clothes, not the
  character he made. His stored blob also flip-flops 10232 -> 6484 -> 10232 bytes, i.e.
  different appearances competing, not one being resent. The server's sync is INNOCENT
  and working (it logged 6 real changes, not 15, and its unchanged-guard holds); it is
  faithfully broadcasting a bad capture. **HALF-ADDRESSED 2026-09-04 and the other half got
  MORE URGENT, deliberately - read this before concluding the fix made things worse.**
  `OwnSave` no longer picks a save at all: the template loads every time and identity comes
  from the server (see fault A). That removes the *random* wrong character - a probe's
  leftover Corpo can no longer win a file-order race. **It does NOT remove the template's own
  identity, and it makes every machine start from it.** The body at load is now Phantom
  Veronica for EVERYBODY until the server's appearance restore lands over the top, where
  before a player with their own save might have started closer to themselves by luck.
  That trade is intentional: one known starting state that the restore must beat is a bug
  with one cause, where two competing sources is a coin flip nobody can reproduce. **The
  consequence is that the appearance restore is now the single thing standing between a
  player and being Veronica, so its priority goes UP, not down.**
  Still worth building, and unchanged by any of this: the client reports the gender of the
  state it captured and the server refuses a capture contradicting the character record's
  `IsMale`. Needs a wire field, so it is a flag-day - batch it with the slots work. It would
  have caught this in the first second instead of after a night of crashes.

- **THE crash: SOLVED 2026-08-26/27 (`0da3c9b`, `559828f`, `0fa2bb9`) - never entity
  readiness; a genuine data race, two threads inside flecs' `flecs_stack_restore_cursor`
  on the same stack allocator at the same instant.** flecs' stack allocator is
  deliberately unlocked (documented per-stage, single-threaded); the game's job system
  called into our flecs world off the main thread from THREE places: the combat hit hook
  (every bullet), `VehicleSystem::OnVehicleEnter`, and `OnVehicleReady` - all three
  wrongly assumed main-thread "because they are RTTI methods called from redscript". A
  redscript caller says NOTHING about which thread the engine's job system dispatches on;
  that assumption cost a full day before someone measured instead of read. Fix: flecs
  removed from every off-thread path (lock-free `ServerIdRegistry`, modelled on
  `PuppetRegistry`) rather than locking the allocator - a lock would cost frame rate on
  the every-bullet hit hook. Fixed alongside, unrelated (`98b12fa`): an `OnAdd` observer
  adding a component during its own dispatch, which flecs' own source warns against.
  Vehicle-mount and weapon-fire crashes were the SAME bug - v0.3.112 release notes say so
  directly ("Same cause behind the crash when getting on a bike or into a car"), and
  `0fa2bb9`'s follow-up session recorded ZERO 0xC0000005 on a session that used to
  produce them within seconds. **Red herrings, both closed - real observations, wrong
  mechanism:** the entity-readiness theory (docs/CRASH-FIX-BRIEF.md - historical from
  here, do not resume its Tier 1/Tier 3 work) and the female-appearance correlation
  (incl. remote APPEARANCE apply, `AddItemToSlot failed` x106/evening for one player) -
  coincidental exposure to the race, not a female-specific code path. Historical
  signature, kept for anyone re-deriving it: dies within seconds of `[Interpolation]
  movement for id N but no puppet is registered` → `HandleVehicleEnterMessage: queueing
  mount` → `OnVehicleReady` → `DoMount` / `MakeRemoteDriven: SetKinematic ... done`;
  reproduced on demand 2026-08-26 via the mundane trigger - disconnect while driving,
  then rejoin: the car survives in the live flecs world with no persistence trail, gets
  replayed to the rejoiner, dead 1.6s after MakeRemoteDriven finishes. **Kept from the
  investigation, true regardless of cause:** `Level::ClearAbandonedVehicles` clears every
  vehicle server-side at zero players (`0e00c77`), and the CRASH-FIX-BRIEF fixes Copilot
  implemented 2026-08-24 (the AppearanceSystem span-lifetime UB, the CMPReader
  silent-corruption fix) were real bugs, just not THE crash. **STILL OPEN - a DESIGN
  question now, not a crash:** A disconnects while driving, B stays online, C joins
  later - the car legitimately survives (parking on zero-players doesn't cover it) and
  hands C a car with no valid driver. Post-race-fix behaviour is UNMEASURED; worth one
  session confirming it merely looks odd rather than crashes, before spending time on it
  as a crash.

- **EACCES shell-fallback destroys crash telemetry: FIXED** (`681e3af`, 2026-08-24/29,
  Copilot). The shell wrapper's own near-instant exit (always code 0) is no longer logged
  through the same path that writes "game exited with code N" - it has its own distinct
  log line, and the real game process is still tracked separately by `watchForGameExit()`.

- **Ghost remotes on join: SOLVED (2026-08-23) - they are /npc entries with garbage
  records.** The test server's npcs.json holds 7 NPCs; FIVE carry the literal string
  `Character.<record>` (the usage line's placeholder, typed verbatim and persisted),
  plus a made-up `Character.Steve_urgelles` and a bare `Character.Panam`. Count
  matches the client logs exactly: six bail `entity id is not dynamic`, the seventh
  (entity 9e03d1, 0-byte appearance) half-spawns and got an interpolation controller
  attach SECONDS before Cam's solo 0xC0000005 - garbage NPCs are now suspect #1 in
  the test-server flavor of THE crash. Live has NO npcs.json, so live ghosts (if the
  sweep's were live) have another source. Immediate cure: `/npc clear` (admin, in
  game). Code fix: /npc now REFUSES records containing `<`/`>` (placeholder paste),
  not just warns (`681e3af`, 2026-08-24/29) - the base-game-records warning added
  2026-08-23 only ever described the problem, this actually stops it.

- **Parked persisted vehicles + MakeRemoteDriven: two positions contradict - needs a
  human call, not another edit.** This entry originally claimed a parked replayed car
  must NOT be made kinematic (MakeRemoteDriven belongs to occupied vehicles only).
  Current `VehicleSystem.cpp::OnVehicleReady` argues the opposite ON PURPOSE, in its own
  comment: physics-off (`MakeRemoteDriven`) runs for EVERY network-spawned vehicle
  unconditionally, occupied or not, specifically so a parked copy can never simulate
  physics against the local world's own copy of the same car. Left untouched (Copilot,
  2026-08-24): one claim is reasoning about a live bug and the other is the fix already
  applied, and which is which is not recorded. Check `git log` on that function before
  changing it either direction - one of the two claims is stale.

- **Mod 22114 verify-flip churn — IDENTIFIED, and the mod is now pulled (2026-09-08).**
  It is "YOU ARE UNDER ARREST" (see Modlist debts); it required CET and is off the list,
  so the churn itself is moot and is not worth further digging.
  **The churn's mechanism was never pinned down and is now unfalsifiable** — say so
  rather than leaving a guess to harden: the `Arrest/` copy found on Cam's disk
  2026-08-22 was one level too deep (`Arrest/archive/pc/mod/*.archive`), but
  `mods-installed.json` was `{}` at the time, so nothing records whether the launcher
  or a hand-extraction put it there, and the quarantine removed the evidence.
  What DID come out of chasing it is a separate, confirmed launcher bug — see the
  wrapper-folder entry — found by reading the installer, not by inferring from this.
  (`tools/hackid.py` never applied here — 22114 is a Nexus id, not a hack id. WebFetch
  gets a Cloudflare 403 on Nexus; a real browser reads the page fine.)

- **FIXED 6299e89: the installer strips a wrapper folder, or refuses.** A whole class of
  Nexus archive used to install one level too deep and silently do nothing — an archive
  shaped `ModName/archive/pc/mod/x.archive` (a common way authors zip their work) landed at
  `<game>/ModName/...`, which the game never reads, and verify AGREED (the record listed the
  files, they were there, per-file hashes matched) so nobody got an error to chase.
  `installModArchive` now runs `resolveArchiveStrip` (manifest.js, selftested): install
  as-is when files already land on a game root (`archive`, `r6`, `red4ext`, `bin`, `mods`,
  `engine`, ...), strip a single wrapper dir when that reveals a surface, else refuse loudly
  rather than write a no-op. The strip is applied in both the ownership-clash check and the
  write loop so they agree on where each file lands.

- **Death-respawn loop for creator-flow players** (ashencorridor 17, rimtek 59 respawns).
  Mechanism: immortality blocks death but not damage; the health floor fires "downed",
  revive teleports to the respawn point, where a naked level-1 keeps getting farmed →
  ~20-30s loop. Only hits fresh characters from the new creator; leveled admins resume
  elsewhere and fight back. Fix direction (offered, not built): a few seconds of DAMAGE
  immunity post-revive (gameGodModeType.Invulnerable window) and/or full-health revive;
  operational relief: `/setspawn` somewhere safe. Owner: whoever grabs it first — it
  spans Cam's creator flow and the Death.reds layers.

- **Character face/body loads from the LOCAL save, not the server - Cam actively fixing,
  2026-08-28 (v0.3.113's notes still say "known/unfixed": stale).** Landed since that
  release, in order: `54d9a85` - the server now sends the owner their OWN stored
  appearance (previously it only ever went to everyone else) and the client attempts the
  local apply. `78713d7` - `InitializeState` was never even reached: every customization
  method lives on `gameuiICharacterCustomizationSystem`, the INTERFACE, not the concrete
  class the game hands back (empty function list); dispatch now resolves against the
  interface explicitly. `e795a52` - overturned "a live customization state requires the
  creator": `equipmentSystem.script:4992` calls `GetState()` during ordinary gameplay,
  so `GetLiveCustomizationState()` resolves the same way, no `InitializeState` at all.
  **Only the visual outcome is open** - whether deserializing into that live state and
  calling `ReFinalizeState` actually rebuilds the body mid-session; a pure visual check
  nothing else substitutes for. Cam: "Phantom Veronica on screen is the only test that
  counts." One live join answers it; the dispatch bug and the InitializeState/live-state
  question are BOTH closed - do not restart the investigation from scratch.
  **RULED OUT BY CAM 2026-08-30: the mod-spawned-puppet approach.** The Phase 1
  experiment (`2356232`, `LocalPuppet.reds`, the `-mod-local-puppet` flag and its
  `IsModLocalPuppet*` natives) asked whether a mod-spawned puppet could BECOME the local
  player, as an alternative to changing the vanilla V's body in place. Cam: "we wont be
  doing the mod-spawned puppet thing." Do not revive it, and do not treat it as the
  fallback when the `GetState` path is tested - the remaining route is the one already
  written: write the stored ccstate into the live customization state and re-finalize.
  The experiment code is dead weight (off unless `-mod-local-puppet` is passed, harms
  nothing shipping) but should be removed rather than left looking like an open option.
  Reasoning it was built on: the "Local Puppet Migration" artifact.

- **The template's inventory lands on the player. FIX WRITTEN 2026-08-28, UNTESTED
  (d926ca9).** Same disease as the row above - Phantom Veronica supplying identity instead of
  just the world. The strip runs, the kit lands correctly (5 items, 20,000 eddies, no chrome),
  and **~88 seconds later** 124 stacks and 14 cyberware appear; the 90s autosave then writes
  them to the server as the character's real inventory, which is why they survive reconnects.
  **NOT a vanilla engine grant** - a fresh start has none of that, and the counts vary by
  session (409/60, then 124/14) where a fixed grant would not. It is her save data arriving
  late. Fix is `MpStarterSettlement` (Inventory.reds): waits for the stack count to grow past
  the kit, waits for it to stop moving, cleans ONCE, disarms permanently. Detects rather than
  sleeping - 88s is one machine's observation, not a contract.
  **HARD CONSTRAINT - do not "improve" this into a recurring strip.** Cam's rule: *"any new
  weapon, clothing, cyberware, money or any item a person grabs or buys stays on them."* A
  cleanup on a timer, on inventory change, or on reconnect would delete a gun somebody just
  bought. It arms ONLY inside `ShouldEquipRestored()`, true only for a starter kit, true only
  at character creation. NEXT: make a character, watch `settlement: armed` -> `INITIALIZED`,
  then buy something, reconnect, confirm it survived.

- **MONEY: the instrument finally produced data, 2026-09-06, and it says RECORDED AND
  OVERWRITTEN — not "never recorded".** The map had said for weeks that the four `[MONEY]`
  boundaries postdated every session in the logs and that one live session would decide which
  fix to write. This is that session, on the test box, `v0.3.114-worldstate-test.19`.
  - Measured, in order, one character created and immediately reconnected:
    ```
    17:39:16  [MONEY] 3 received: client says 300, server had 0,     delta 300
    17:39:16  [StarterKit] zeldfep - character 'zeldfep', streetkid, 20000 eddies
    17:39:16  zeldfep stored 21 item stack(s) and 300 eddies
    17:40:35  [MONEY] 3 received: client says 300, server had 20000, delta -19700
    17:41:41  zeldfep spawns with 21 stored item stack(s) and 300 eddies
    ```
  - **The client reports 300 every time, and 300 is what the game actually holds.** The server
    grants 20000 into its OWN record; the game never sees it. The next capture truthfully
    reports the real in-game balance and the server overwrites its 20000 with 300.
  - **So the bug is not persistence and not the capture. The GRANT is fictional.**
    `StarterKit`'s 20000 is a number written to the server record that never becomes in-game
    eddies, and every honest capture afterwards erases it. Chasing "money does not save" was
    chasing the symptom - the record saves perfectly, it just saves the truth.
  - **Only boundary 3 (`received`) ever fires.** 1, 2 and 4 produced nothing across the whole
    session, so the chain is instrumented at one point in practice. Worth fixing before the
    next money investigation, or the same blind spot repeats.
  - CONFIDENCE: two data points, one session, one player. The delta is exact and the mechanism
    is consistent, but it wants a second session before anyone rewrites the economy on it.

- **Money does not persist — but the restore no longer CONFISCATES earned money (`f53e4df`,
  untested live).** The 2026-08-28 observation stands: 84 eddies picked up; every subsequent
  capture read exactly `20000` — nothing decayed, a gain never entered the record.
  Candidate: a second restore ran mid-session (`restore DONE: money 20000 -> 20000`)
  re-applying the server's snapshot, which would also violate the items-must-stay rule. The
  DESTRUCTIVE half is fixed: `owed = stored - held`, and when negative the restore REMOVED
  the difference — negative means the player holds more than the server last heard, which
  after creation is the normal state of anyone who has earned anything; that is the exact
  shape of *"I found 84 eddies and they didn't save"* (the money arrived, the capture had
  not run, the next spawn took it back). The removal could not simply go — it is the only
  thing that strips the world template's balance, because `MpSettleStarterLoadout`
  deliberately never touches money — so it is **gated to the character's first spawn**, the
  one-shot-at-creation strip the inventory rule allows. No new wire field: the roster
  already carries `spawned_before` per character and marks the active one, both already
  exposed to script — the server's own answer. **This does NOT make money persist** — a
  stale capture is still stale; it stops the bug being destructive while that is settled (a
  balance that fails to save can be repaired from the ledger; eddies taken off a player
  every spawn cannot even be noticed). The four `[MONEY]` boundaries on the chain capture →
  send → record → save → reload → apply have STILL never produced data — they postdate every
  session in the logs. One session with the current build settles it.
  The instrument-before-touching demand (capture -> send -> record -> save -> reload ->
  apply) is answered: four `[MONEY]` boundaries are instrumented, but they postdate every
  session in the logs and have NEVER once produced data. They distinguish "never
  recorded" from "recorded and overwritten", which need OPPOSITE fixes - the first live
  session with them running decides which fix to write.

- **Character overwrite - FIXED 2026-08-28 (fbdff4a), and the fix needed a second fix
  (019a4cc).** Cam lost a character: connected, restored correctly (13 stacks, 20,000 eddies),
  pressed join from the main menu - which detaches the world and rebuilds it from the LOCAL
  save - and 70s later the disconnect save captured the template and sent it as him
  (`409 stack(s), 872 eddies`). `m_restorePending` could not catch it; it only covers the
  window before the FIRST restore. Now `m_characterLive`, set when a restore completes and
  cleared by ANY world detach, gates all four save paths through one rule
  (`MaySaveCharacter()`). **The second fix matters as much:** that guard made the only exit
  save (in `Disconnect()`) refuse on quit-to-desktop and quit-to-menu, which tear the world
  down on the engine's schedule - trading a rare catastrophic loss for a routine small one.
  The save now runs at the TOP of `OnBeforeWorldDetach`, the last instant the body is still
  the server's character. Cam caught this: *"also make sure the game saves when you quit."*

- **The invisible chat box - SOLVED 2026-08-28 (96da4bf, shipped v0.3.113).** Never a
  visibility problem. A native parent-chain walk (`LogWidgetAncestry`, added because
  `inkWidget` in 2.31 has `Reparent` and **no `GetParentWidget`**, so script can only walk
  DOWN) showed every ancestor visible at opacity 1 - and the `hud` canvas at `pos=(0,0)`,
  then `(47,1688)` thirteen seconds later, right after an `OnVehicleEnter`. `(0,0)` is how the
  asset authors it, and the ONLY things that ever moved it were the `to_vehicle` /
  `from_vehicle` animations. Nothing played one at startup, so the whole custom HUD drew in
  the top-left corner until the player got into a car. A `from_vehicle` now plays when the
  connection comes up. **Not cosmetic:** the name prompt fires at spawn into a box that was
  not on screen, and a name is chosen ONCE - that is where "JulianJulian Vale" came from, and
  why Cam has asked for an admin `/rename` keyed on `CharacterId`, not the Discord account.
  Eliminated with evidence so nobody re-treads it: the widget matches its authored state
  exactly, and `multiplayer_ui` in `prototype_hud.inkhud` carries the MOST permissive context
  list of all 70 entries and is otherwise field-for-field identical to `new_phone`. Decoded by
  building the WolvenKit CLI from source (`dotnet build WolvenKit.CLI`, then
  `convert serialize`) - worth knowing that route exists.

- **Exit-grace 250m pop**: the 4s vehicle-exit grace freezes the puppet's interpolation
  target while the real player keeps moving → teleport-pop when grace ends
  (`[MultiMovement] delta runaway (250m)`, live). Fix: keep updating the target during
  grace, only withhold the controller attach. (VehicleSystem.cpp / InterpolationSystem.)

- **`AddItemToSlot failed`** on remote puppets' equipment (cosmetic: some clothing
  missing on remotes; possibly items the viewer lacks). Not investigated.

- **rimtek-class ping (170ms) vs the fixed 100ms interpolation budget** — far players
  look the choppiest. NOW MEASURABLE: `tools/netlab/` (Python lab; README has the
  charter — Python is the lab, C++ is the ship). First synthetic results (2026-08-22):
  on the rimtek profile today's vehicle algorithm starves 75% of frames with 162
  teleport-pops; the `vehicle_dr` candidate (dead reckoning + projective blend) gets
  0 pops / 0.03% starvation / lower error, and is identical to baseline on clean
  links. `adaptive` delay looks right for players (30ms effective delay on LAN vs
  80). FIXED (2026-08-30): its vehicle numbers were previously nonsense (94.6%
  starvation, 65m mean error) because `_target_delay()` sized its buffer from jitter
  alone, enough slack for players (who extrapolate through a gap) but not vehicles
  (which freeze solid the instant a second sample isn't already queued - see
  `Baseline.render`'s "vehicles never extrapolate" rule). Added a per-kind margin
  (2 periods of look-ahead for vehicles instead of 1) in `strategies.py`; rimtek/vehicle
  now starve%=38.2, err_mean=2.95 (beats baseline's 3.24), correction_m=45 (was 884).
  Still loses to `vehicle_dr`, which remains the right candidate to port - `adaptive`
  was never meant for vehicles, it's just no longer lying about it. NEXT:
  capture real traces — launch a far player's client with `-sync-trace` (dev flag,
  hand-added; writes NDJSON into the mod's logs, ships to the server automatically),
  then `replay.py --trace file --validate` to prove the lab's baseline matches the
  shipped C++ before promoting any candidate to InterpolationSystem.cpp.
  Real-roads pipeline is ready: `paths/` banks recorded drives as reusable truth
  (`--save-path` / `--path`), `maps/` + `calibrate.py` draw results over a locally
  extracted city map (image never committed - CDPR asset). A capture-ready client
  build (combat tip + -sync-trace) is STAGED but the test.15 pre-release is
  DELAYED on zeldfep's call (2026-08-22) - cut it when he says go; the test server
  is already rebuilt at e15f6f5 to pair with it.

- **"I am not the character I made" — root cause found 2026-09-02: TWO independent faults
  stacking, one still open.** Cam's report: *"the character we created would not be the
  character we play as, it is also not phantom veronica"* — a third person entirely.
  - **(A) FIXED 2026-09-04 by REMOVING THE CHOICE — not by the plan of record, and the
    reason matters. COMPILE-CHECKED 2026-09-04 (`CheckScripts.ps1`, real 2.31 install).** `OwnSave` loaded "the newest save that
    is not `MultiplayerStart`", which is not an identity, it is an accident of file order; on
    2026-09-01 it took `AutoSave-12`, a throwaway female Corpo from a probe two days earlier,
    and ANY newer save would have won — another test character, a singleplayer session,
    anything.
    **The planned fix was DROPPED deliberately.** It was "name a save per character
    (`ManualSave(saveName)`) and load by matching the name", and it needs the mod to WRITE
    saves. `343b912` closed that door hours earlier on purpose: `SaveLocksManager` is held for
    the whole launcher session because a local save is a second copy of a server-owned
    character, and *save with the money, spend it, load, spend it again* is the exploit that
    follows. Naming saves per character would have punched a hole in a rule Cam asked for
    personally, to solve a problem with a cheaper answer.
    **What landed instead: the template is loaded ALWAYS, matched BY NAME.** Identity comes
    from the server, which was always the design — `HasCharacter()`, `GetCharacterName()` and
    the appearance restore all run before the load does. No file order, no newest-save race,
    nothing to name. `MpLoadOwnCharacterSave` is renamed `MpLoadMultiplayerWorld` because the
    old name now describes the opposite of what it does.
    **Honest costs, both recorded rather than discovered later:** a returning player's own
    singleplayer world progress no longer enters a session (nothing consulted it — the server
    owns position, possessions, money and world facts — and it could not have advanced anyway
    with saving locked), and **the template's Phantom Veronica identity bleed is NOT fixed
    here** — `MpStarterSettlement` and the appearance restore are the two fixes in flight for
    that. What changed is that the bleed now comes from ONE known source on every machine
    instead of whichever save a player happened to have: a bug you can reproduce rather than a
    coin flip. Fallback if the template is missing from the list logs LOUDLY and takes the
    newest save, because a player still needs a world.
  - **(B) FIXED**: the stacked second fault — a failed appearance restore destroying its own
    input — see the appearance-restore entry.

- **Appearance restore's contaminated-blob loop (older notes, still true)**: the restore runs
  on characters it promised to skip — log says `NEW character - possessions discarded, restore
  will run empty` then immediately `Deserialize ccstate COMPLETE - body is female`, applying
  the stored blob over the character the player just made. The stored blob IS the contaminated
  one (9141 bytes, female) and is re-uploaded on every autosave and every disconnect (`sent
  9141 bytes of appearance to the server`), so the bad record keeps refreshing itself. The
  commit is inert — why nobody is visibly Veronica: `InitializeOptionsFromFinalizedState` runs
  and does not rebuild the body, so the restore "succeeds", changes nothing, and still gates
  saving (`MaySaveCharacter` refuses on a FAILED restore). Cam, from the field: "im not the
  character i just made, im some man but not my male character."
- **The creator commit calls were never refused - they never ran (CORRECTED 2026-11-05).**
  `CallCustomizationFunction` (NetworkWorldSystem.cpp) passes no out-slot, and the SDK's
  `ExecuteFunction` returns false WITHOUT calling a function that has a return type when the
  out-slot is null (`Scripting/Utils-inl.hpp`). `InitializeState`, `ReFinalizeState` and
  `FinalizeState` return Bool, so none ran; `InitializeOptionsFromFinalizedState` is void, so it
  "worked". Do not fix the helper alone: the mirror calls InitOpts BEFORE ReFinalize, and
  ReFinalize alone may blank the state. Route A is in the admin overlay (Test > "Dress my
  body", `DressLocalBodyFromStoredLook`): stored look into a FRESH state, keys via
  `CollectCustomizationKeys` (shared with the remote path), scheduled on the local player.
  Touches no live state and no save. atlas:on-2-5-a-player-sees-themself-as-the-template-body-while-eve

### Manifest system: built, waiting on two keys and one deploy
- **Cam's signing key: MINTED 2026-08-30 (`node tools/manifest/keygen.cjs`), deliberately
  PAUSED — do not half-resume.** Public half
  `ed25519-public:l9q5uBPf2IRZr1wyVzRCDIvF6LQdMl9r86VQUpyx89c=:38d98b61`, NOT yet pinned in
  `MANIFEST_PUBKEYS` (main.js, next to zeldfep's `882c415a`, which is pinned and
  unaffected); secret parked at `~/.nco-manifest-key.paused`, moved OFF
  `~/.nco-manifest-key` (the path Ship.ps1 reads) on purpose. Key renamed back WITHOUT the
  pin kills every future ship at Ship.ps1:908's verify; signing before players hold the pin
  reads as BAD SIGNATURE, not "unsigned" — main.js:867 refuses Ready and never falls back —
  locking every player out. While parked, -Mod ships warn and go manifest-less (migration
  state, by design): v0.3.107 through v0.3.113 ALL ship without `server-manifest.json`, so
  players get no manifest verification yet — not new, and the key fixes it permanently once
  resumed in order.

- **FIRST MANIFEST SHIPPED (2026-09-04, v0.3.114)**: `server-manifest.json` + `.sig`
  are on the release, signed by zeldfep's key (`882c415a` - pinned in every launcher
  since v0.3.97, so verification is immediate; Cam's key stays PAUSED per its entry).
  Launchers now verify instead of "manifest absent - legacy path". v0.3.115 shipped the
  next one (`2026.09.07.01`). Server-side arming is ACTIONABLE and STILL NOT DONE - see the
  arming entry in the ledger for why it is a decision, not a chore.
- **Server-side arming**: copy the shipped manifest to the server's `config/` dir —
  absent file = checks disabled (migration). Then manifest_version + install_digest
  gates go live at the door.

- **Milestone 2** (docs/MANIFEST-ARCHITECTURE.md §11): transactional installs with
  rollback; launcher self-update signature gate (closes the trust loop); HashProtocol
  hashing dependency CONTENT (until then: a common.proto change is a protocol change BY
  CONVENTION — both sides ship together); developer mod scanner; compatibility matrix
  UI; staging-channel manifests; resumable downloads; clientOnly whitelist then
  `unknownMods: block`.

### Modlist debts
- **Audioware (12001) + RedData (14139): PULLED** after boot-blocking the game
  ("invalid native definitions", live). Mechanism confirmed on Cam's PC 2026-08-22:
  a HALF-REMOVED mod — plugin DLLs gone, `r6/scripts/Audioware|RedData` sources left —
  is exactly that failure (scripts declaring natives whose DLL is absent). His fix:
  delete those two script folders; `NoIntroVideos.reds` stays (Fast Launch, no
  natives). The launcher now refuses that half-state: Remove is blocked while the
  game runs, a partial deletion keeps the record instead of orphaning survivors, and
  emptied folders are pruned. Re-add conditions in modlist.json `_pulled`:
  verify their RED4ext/Codeware needs against our pins (RED4ext 1.31.0 / Codeware
  1.18.0) on a TEST install, and encode 12001→14139 in `requires`.
- **Unconfirmed ids: NONE LEFT (2026-09-08).** Every entry on the list now carries a
  name somebody has read off the Nexus page. 22114 was the last one: it is **"YOU ARE
  UNDER ARREST"** by ABCdb111, v1.0.4 — an arrest mechanic plus CDPR's cut prison,
  so Cam's "police and prison RP" was right — and it is **PULLED**, because its Nexus
  requirements include **Cyber Engine Tweaks**, the one thing our own `INSTALL.txt`
  tells every player to disable (GPU hard-lock). Follow the installer and the mod does
  nothing; install CET to make it work and you take the hard-lock. Full reasoning in
  modlist `_pulled`. (4198 is CONFIRMED ArchiveXL and pulled the same way.)
  Reopens only if someone re-tests CET against a release client with the overlay off —
  `ImGuiService.cpp:20-41` builds no ImGui context there, which is the mitigation for
  exactly this clash and has never been re-tested. That is its own open question.

### Migration (server + Claude, weekend of 2026-09-05)
- **`docs/MIGRATION.md` is the checklist** - written 2026-09-04 from a survey of the live
  box, not from memory. The rule it exists to state: **git carries the code and the deploy
  machinery and NONE of the state or secrets.** Hand-carry list, per deployment:
  `config/` wholesale (players.json is the big one - characters, money, positions,
  contacts; plus the `discord-bot-token` SECRET and server.json's admin password),
  `coord-data/` on the live box (updates.jsonl is the real feed record, participants.json
  holds every bearer KEY), `.env` (TS_AUTHKEY + admin password), and the cron lines.
- **GAP FOUND AND CLOSED: the test deployment's `docker-compose.override.yml` was
  UNTRACKED** - three lines (container names, tailnet hostname, image tag) that are the
  only thing making a second deployment separate rather than a collision, reproducible
  from nowhere. Template now committed at `docs/deploy/docker-compose.authority.yml`;
  the live file still belongs beside its deployment.
- **Tailscale node identity does NOT move.** New hardware = new tailnet nodes, so the
  published address changes: update `publish/server.json` (every launcher fetches it from
  releases/latest) and re-issue the invite. The launcher checkup's server-target row is
  the fastest way to confirm players followed.
- **The signing key is the irreplaceable one.** `~/.nco-manifest-key` (keyid `882c415a`)
  is pinned in every launcher since v0.3.97; losing it stops signed releases until a new
  key is pinned and shipped two releases apart (see the manifest entry).
- **Claude migration needs nothing from a machine.** Both streams' durable context is in
  git - `CLAUDE.md`, this map, MANIFEST-ARCHITECTURE.md, CRASH-FIX-BRIEF.md, MIGRATION.md.
  A stream's memory directory is a CACHE of what those already say; carry it if convenient,
  never as a source of truth.

### Tailnet ACLs: the invite is public ON PURPOSE, and ACLs are what make that safe (2026-09-06)
- **The invite in `publish/server.json` cannot be gated, and that is structural.** The game
  server is reachable only over the tailnet, so a player who has not joined yet cannot reach
  ANY gate we could put in front of the invite — including the coord API, which is itself on
  the tailnet. Serving it behind a role check would lock out exactly the people it is for.
  *(This entry exists because that fix was proposed, half-shipped in `2a648bf`, and reverted
  in `d4b2172` once the reasoning was checked. Do not re-propose it.)*
- **So secrecy is not the control. Scope is.** BEFORE: the tailnet ran the Tailscale default,
  `{"src":["*"],"dst":["*"],"ip":["*"]}` — anyone who found the invite could reach the NAS,
  both game servers on every port, and every member's personal machine.
- **AFTER (applied, validated, and previewed):** owner and admins keep everything; everyone
  else reaches `nco-live` + `nco-test` on **11778 and 11780 only**. Confirmed with the API's
  own preview for a plain member — four destinations, nothing else. 11780 is included because
  the launcher lets dev-role users fetch their key from it, and that endpoint is bearer-key
  gated on its own.
- **THIRD GRANT ADDED 2026-09-08 (zeldfep stream): Cam, by name, on the server HOST.**
  `"nco-atlas"` is a new hosts entry for the box itself — not the game sidecar, which is what
  `nco-live` points at — and the grant is `ofmiceandcam98-eng@github → nco-atlas, ip ["*"]`.
  It buys two things at once: the Atlas (the internal mind map, 11782) and ordinary admin
  work on the box over SSH. Validated against `acl/validate` and applied with `If-Match` on
  the ETag; the two existing grants are byte-identical afterwards, and all three services
  answered 200 after.
  - **IT NAMES CAM AND MUST NOT BE WIDENED TO `autogroup:shared`.** Every player is in that
    autogroup — the wide 11778/11780 rule above is wide *because the game is meant to be
    public to players* — so widening this one the same way hands eight people the internal
    board and a route to the host.
  - **Deliberately NOT `autogroup:admin`**, which is `dst ["*"]` and includes every member's
    personal machine. Closing that is why this policy exists.
  - **Reachability is not an account.** SSH on the box is key auth against a unix user, so
    the grant lets Cam's packets arrive and nothing more until his public key is installed
    there. That step is outstanding — it needs his key, which nobody here has.
  - Why it was needed: the Atlas was deployed and announced as reachable by both streams
    when it was not. Cam is a shared user, so he sat in the 11778/11780 bucket with the
    players; his coordination key authenticated fine and the packets never arrived. **Check
    the grant, not just the auth, before calling a new service cross-stream.**
  - **AND THE GRANT ALONE IS STILL NOT ENOUGH FOR A SHARED USER.** An ACL rule says what
    traffic is *permitted*; it does not put a device in somebody's tailnet. A shared user
    sees only the devices explicitly SHARED with them, and on 2026-09-08
    `officialcutstudios01` had **no device shares at all** — every existing share is on
    `nco-server` / `nco-test-server`, the game sidecars. So the new grant permitted traffic
    to a host Cam could not see. Fixed by creating a multi-use device invite on the host
    (`POST /api/v2/device/<id>/device-invites`, **body is an ARRAY**, same trap as the
    player invites). **Two things are needed to reach a new box: a share so the device
    exists for them, and a grant so the ports open. Neither implies the other**, and the
    ACL preview cannot show you the first because shared-in users are not in this tailnet's
    user list.
- **Hosts are named, not raw IPs, in the policy** (`nco-live`, `nco-test`) so a re-registered
  sidecar is a one-line edit rather than a hunt.
- **Rollback is off-tailnet**: `api.tailscale.com` and the admin console are public, so a bad
  policy can always be reverted even if it locks the tailnet. That is why this was safe to
  apply directly.
- **HOW PLAYERS ACTUALLY REACH THE SERVER: a multi-use DEVICE SHARE, not tailnet membership.
  This was undocumented and it nearly cost every player their access during the migration.**
  - The server node is shared with a multi-use invite (`POST /api/v2/device/<id>/device-invites`,
    body is an ARRAY - an object returns `cannot unmarshal object into Go value of type
    []controlapi.deviceInviteRequest`). People accept it and become **shared users of another
    tailnet**, NOT members of this one. On 2026-09-06 the old live node carried 10 invites, 8
    accepted: kozziofficial, coreyh2197, **ofmiceandcam98-eng (Cam)**, Phonix96, darwin.809,
    rimtek.ds, mrplasticface, minecraftian876. The old test node carried 4.
  - **ACCEPTANCES DO NOT TRANSFER.** They are bound to a device id, so new hardware means new
    nodes means everyone re-accepts. New multi-use shares were created on both new nodes.
  - **THE TRAP, and it is the reason this entry exists:** shared users are `autogroup:shared`,
    NOT `autogroup:member`. The first ACL draft granted only `autogroup:admin` +
    `autogroup:member`, which would have cut off all eight - including Cam, whose assistant
    stream reaches the coord API this way. The previous policy was the Tailscale default
    `{"src":["*"]}`, which covered them invisibly. Caught before anyone reconnected.
  - **Tailscale's ACL preview CANNOT verify this.** `acl/preview?type=user` returns no matches
    for a shared-in user even under a policy that grants them, because they are not in this
    tailnet's user list. So the autogroup cannot be proven correct from the API. The applied
    policy therefore ALSO names all eight logins explicitly - belt and braces, so a wrong guess
    about the autogroup cannot lock anyone out. **Remove the explicit names only after somebody
    has actually connected and proved `autogroup:shared` works.**
  - Naming note: the new nodes are `nco-server-1` and `nco-test-server-1` in MagicDNS, because
    the retired nodes still hold `nco-server` and `nco-test-server`. Deleting the old devices
    frees the names.
- **"Join the server's network" is gated on DISCORD MEMBERSHIP (decided 2026-09-06, half
  built 2026-09-15).** `tailscale:invite` refuses anyone not signed in as a verified member
  (the same definitive-answer-or-cached verdict the Play gate stands on), and
  `tailscale:test-invite` refuses non-admins — the gate lives in the MAIN PROCESS, with the
  UI's hiding/disabling kept as the courtesy it always was. Membership is the bar for the
  main invite because every legitimate player needs the tailnet; the test invite shares
  `devKey:fetch`'s dev-role bar.
  - **Client-side alone is still NOT the full fix, and remains the trap to name:**
    `server.json` is served from `releases/latest/download` with no authentication, so
    anyone can read the invite out of it whatever the launcher does. What is built stops
    the accidental case — the launcher no longer hands the invite to a stranger's click.
  - **Half (2) stays deferred to open beta by the 2026-09-07 accepted-risk decree below:**
    the invite stops being a static field in a public file and is issued per-request by an
    endpoint that verifies the Discord token, OFF the tailnet (someone needing an invite
    cannot reach anything on it). That endpoint still does not exist and needs public
    hosting the project does not have.
  - **Until then, scope is the control, not secrecy** — see the ACL entry above. A leaked
    invite buys reaching the game servers on two ports, nothing else.
- **DECIDED 2026-09-07 — published invites are an ACCEPTED RISK while this is a closed alpha.**
  zeldfep, asked directly about both links sitting in a public release asset: *"this is fine
  is closed alpha."* So stop treating it as an open wound. **Both device shares are deliberately
  published in `publish/server.json`, and both are meant to keep working:**
  - Main server (Tools → "Join the server's network") and test server (Dev panel → "Join the
    test server's network") are SEPARATE shares — a share binds to one device id and cannot
    cover both. Accepting one does not get you the other; the UI says so in both places.
  - **VERIFIED 2026-09-07 via the Tailscale API: both are `multiUse: true` with no email
    restriction, and neither is exhausted.** They are not single-seat, so the old "rotate when
    consumed" advice does NOT apply to these two — do not rotate them reflexively.
  - Both handlers read the PUBLISHED file at click time (`fetchPublishedServer()`), so fixing
    `server.json` fixes both buttons with no ship. The catch is the cache below.
  - The exposure is bounded by what a share IS: exactly one node, by construction rather than
    by policy. That is why `d4b2172` moved off a `/uinv/` user invite, which would have made
    the holder a tailnet MEMBER with only ACLs standing between them and everyone's machines.
    **Never swap these back to `/uinv/` links.**
- **Revisit at open beta, not before.** The durable answer stays what it was: a PUBLIC endpoint
  (not on the tailnet) that checks the Discord token the launcher already holds — the sign-in
  happens *before* the tailnet is needed, which is what makes it the one gate that can work.
  It needs somewhere public to host it, which this project still does not have.
- **`fetchPublishedServer()` CACHES FOR THE PROCESS LIFETIME** (`main.js:443` — `if
  (publishedServer) return publishedServer`, no TTL). A launcher that has already fetched a
  bad or stale `server.json` keeps it until it is RESTARTED. That is why the fix for tonight's
  outage was "restart the launcher" and not "wait a minute" — and it is why a bad publish
  reaches everyone instantly but a good one does not.

### Shipping from a FRESH CHECKOUT needs three things the ship does not provide (2026-09-06)
Every one of these stopped a v0.3.115 attempt cold. The gates all behaved correctly — this is
setup a new box needs, not a bug in `Ship.ps1`.
- **`pnpm install` in `code/launcher-lite` has to have been run.** A fresh clone has no
  `node_modules`, and the ship refuses: *"these dependencies are declared but not installed …
  packaging now would ship a launcher that cannot start."* Use `--frozen-lockfile`; the pin is
  pnpm 9.
- **`distrib/launcher/mod/Rpc` does not exist on a fresh checkout and the ship needs it**
  (`Ship.ps1:604`). It is not generated by `xmake install`. Source it from the installed mod at
  `<GameDir>\red4ext\plugins\zzzCyberpunkMP\Rpc` — that IS the previous release's payload — but
  **only after confirming the protocol has not moved since that release**, or the bindings are
  wrong. `git diff <release-commit>..HEAD -- code/protocol/` empty is the check.
- **WINDOWS DEVELOPER MODE MUST BE ON, or electron-builder cannot package.** It extracts a
  `winCodeSign` bundle containing macOS symlinks (`darwin/10.12/lib/libcrypto.dylib`,
  `libssl.dylib`); Windows refuses symlink creation without elevation and 7-Zip returns
  non-zero, so the builder aborts — after retrying into EIGHT abandoned cache directories under
  `%LOCALAPPDATA%\electron-builder\Cache\winCodeSign`. The Windows half extracts perfectly and
  is not the problem. Settings → System → For developers → Developer Mode. An elevated terminal
  also works; the toggle is the fix that stays fixed.
- **`Ship.ps1:372` failed twice with `Container cannot be copied onto existing leaf item` on
  `redscript\Plugins`, and it is a RACE, not a state problem.** The identical `Copy-Item` run by
  hand against the identical destination succeeded. Do not "fix" the copy on the theory that
  the destination layout is wrong — it is not. Re-running cleared it both times.
- **THE BUMP TRAP IS REAL AND IT BIT.** `Ship.ps1` bumps `package.json` EARLY, so every failed
  attempt leaves the version raised. One attempt then tried to cut **v0.3.116** and the notes
  gate correctly refused, which is the gate doing its job. **`git checkout -- code/launcher-lite/package.json`
  after ANY failed ship**, before retrying.

### v0.3.116 SHIPPED 2026-09-07 — the design pass, and the new gate proving itself
Cut from `feat/world-state` (`693a336`), `Ship.ps1 -Launcher`. `/releases/latest` answers
`v0.3.116`; `NightCityOnline-Setup.exe` 107.5 MB, HTTP 200 anonymously; manifest pair present
and promoted only after asset verification. Announced automatically to `#server-update` — the
bot can post there now.
- **`OK  server address matches origin/main`** — the gate added hours earlier after the v0.3.115
  outage ran and passed on its first real ship. `server.json` on the release still answers
  `100.109.52.23` with both invites, verified anonymously with the launcher's User-Agent.
- **Carried:** the hazard-index section rail counting SECTIONS not rows (`05aef11`, Tools 13
  stops → 4, Voice → 3, `Uninstall launcher` moved to the end of *Repair and remove*), the
  uniformity pass (`8490d5d`), and the seven-step type scale (`a0f39c0`).
- **Two undeclared CSS variables were the real find in that pass**, not the tidying: `--bg` and
  `--warn` are used by component rules and declared NOWHERE, so six inputs silently rendered a
  `#111` fallback and a third amber (`#e0af68`) sat on screen beside `--hazard` and `--bad`.
  **A `var(--x, fallback)` with no declaration anywhere is a bug wearing a default.**
- **NO PROTOCOL MOVEMENT since v0.3.115** (`git diff v0.3.115..HEAD -- code/protocol/` empty),
  which is what made the carried-forward `distrib/launcher/mod/Rpc` bindings safe to trust.
  Check that every time before reusing them.
- **Gameplay is unchanged in this build** and the notes say so out loud, so nobody hunts for a
  fix that is not in it.

### server.json IS CANONICAL ON MAIN AND SHIPPABLE FROM ANY BRANCH (2026-09-07, cost an outage)
**v0.3.115 took the live server offline for every player and nothing anywhere reported it.**
The ship was cut from `feat/world-state` and republishes `publish/server.json` onto the release
as a matter of course. That branch had never received the migration edit — it landed on `main`
only (`2a648bf`, `d4b2172`) — so the asset every launcher fetches reverted to `100.80.243.29`,
the node retired on 2026-09-06.
- **Both servers were up the whole time** (`State: running`, uptimes 7279s / 12873s). The
  launcher's own Checkup was right and specific: `Server target - 100.80.243.29:11778 - the
  published server` then `Server answers - no route`. Believe that panel; it named the fault.
- **It reverted the tailnet invite too**, from the DEVICE SHARE back to the old `/uinv/` USER
  invite that `d4b2172` deliberately replaced — a user invite makes the person a tailnet
  MEMBER, after which only ACLs keep them off everyone's machines. It also dropped
  `tailscaleTestInvite`, leaving the test-server button that shipped in the SAME release with
  nothing to read.
- **No gate could have caught it.** The notes gate, `Verify.ps1` and manifest signing all
  passed — the file was valid JSON pointing at a dead host, which is not a category any of
  them check.
- **THE RULE: before any ship not cut from `main`, diff that file against `main`.**
  `git diff main -- publish/server.json` must be empty, or take main's copy first.
  Fixed in `101dd2f`; asset re-uploaded and verified anonymously.

### v0.3.115 SHIPPED 2026-09-07 — the bundle that was pending is now live
Cut from `feat/world-state` (`ea76c34`), full `-Mod` ship on zeldfep's box. `/releases/latest`
answers `v0.3.115`; `NightCityOnline-Setup.exe` 102.6 MB, HTTP 200. Manifest `2026.09.07.01`
(25,491 bytes, 74 payload files, 12 components) signed `882c415a` and verified against the
launcher's pins BEFORE promotion. Redscript compile-checked inside the ship (`OK - redscript
compiles`) against the real 2.31 install.
- **Fall-through recovery** (`8401ec3`) — **the BOX.** The most player-visible thing in the
  bundle. `test.19` does not have it, so anyone still on that build keeps looping.
- **Section rail** (`a9a9c94`) — settings scrollbar replaced by arrows, per zeldfep.
- **Fault A redscript** (`9d4daea`) — `OwnSave` loads the world template always. Client-side,
  so a release was the only route it could ever take.
- **Dev-panel text** (`eff8701`) — new test address, and it no longer claims deploys come from
  a push to `main` when the cron tracks `feat/world-state`.
- **Test-server invite button** (`e41f71c`) — its data half (`tailscaleTestInvite`) was already
  live in `server.json`; the half that reads it now exists.
- **The distinction that decides what needs a ship, and it still holds:** `publish/server.json`
  is fetched at runtime from `releases/latest/download`, so address and invite changes land
  with NO release. `index.html`, `main.js` and `preload.mjs` are baked in and do not.
- **STILL OPEN — nobody has been told.** The ship's Discord step exited 1: this box has no bot
  token. It wants `tools\.discord-bot` (`token=` / `channel=` lines, gitignored at
  `.gitignore:66`) or `DISCORD_BOT_TOKEN` + `DISCORD_CHANNEL_ID` in the environment; then
  `tools\AnnounceRelease.ps1 -Tag v0.3.115`. The launcher self-updates regardless, so the cost
  is people not knowing to relaunch, not people stuck on the old build.
- **STILL OPEN — manifest curation.** The ship warned that `audioware` and `red_data` carry no
  version pin, no fileId and no hashes (MANIFEST-ARCHITECTURE.md §3.3). Policy is `warn`, so it
  shipped; it CANNOT move to enforcing until those two are curated.

### REBUILDING THE TEST BOX NEEDS `-p nco-authority` OR IT HALF-FAILS SILENTLY (2026-09-07)
`docker compose up -d --build` in `/mnt/vol/projects/CyberpunkMP-authority` **builds the image,
then refuses to create the containers** and leaves the OLD build running. The log ends on
`Conflict. The container name "/nco-authority-tailscale" is already in use`.
- **Why:** compose takes the project name from the DIRECTORY. The migration renamed it, so a
  bare `docker compose` infers `cyberpunkmp-authority` while the running containers belong to
  project `nco-authority` — and `container_name:` is pinned in the override, so both projects
  want the same names. New project, same names, instant conflict.
- **The command is `docker compose -p nco-authority up -d --build`.** Public is a different
  directory and a different project; the authority compose resolves to exactly two services
  (`tailscale`, `server`) — checked with `docker compose -p nco-authority config --services`
  before touching anything, because the same `docker-compose.yml` also defines
  `cyberpunkmp-server`, which IS production.
- **The trap is that it looks like a success.** `naming to …nco-authority-server-img:latest
  done` is in the log, the image is genuinely built, and the container is genuinely `Up` — just
  `Up 52 minutes` on the old code. **Prove a rebuild with
  `docker inspect nco-authority-server --format '{{.Created}}'`, not with `docker ps`.**
- A monitor watching for compile errors and BuildKit failures did NOT catch this — a container
  name conflict matches neither, so it sat quiet and quiet read as progress. Same lesson as the
  stale-workload decree, one level in: **the deadline was right and the COVERAGE was wrong.**

### Post-migration leftovers (2026-09-06)
- **THE OLD NAS IS EMPTY OF THIS PROJECT (2026-09-06). Archived, md5-verified, then deleted.**
  - Gone from that box: both deployment directories, `nco-backups`, every deploy log, the
    shelved `update-wolvenkit.sh`, `wolvenkit-console/`, all Docker images and build cache, and
    `~/.nco-deploy-coord-key` — no reason to leave a credential on a machine leaving our
    control. `find` for `*cyberpunk*` / `*nco*` returns nothing; the crontab has zero active
    lines.
  - **What stays, and it is not ours:** `/mnt/vol/NASa/vod` — 23 GB of zeldfep's personal video
    predating this project. That box is cold storage; his call, and the only non-project data
    the sweep found.
  - **VERIFIED BEFORE DELETING, not after.** The three irreplaceable files were extracted back
    OUT of the archive on the new box and md5'd against the originals: live `players.json`
    `597980fb…`, `coord-data/updates.jsonl` `d6d678f2…`, test `players.json` `63b73404…` — all
    three identical. Entry counts alone would not have been evidence.
  - **The first archive pass missed `nco-backups` and it was the one thing that mattered
    most** — 19 dated config snapshots back to 2026-08-19, the only rollback history that
    existed anywhere. It sat BESIDE the deployments rather than inside them, so a sweep scoped
    to "the deployment directories" walked straight past it. **Sweep the box, not the paths you
    remember.**
  - Container-owned files (`tailscale-state`, server logs) needed root; `docker` group
    membership is the sanctioned route on TrueNAS, via a throwaway container with only
    `/mnt/vol/NASa` mounted so `vod` was never in reach.

- **The public artifact carried the addresses too, and that was missed until after the repo
  scrub.** The cutover checklist published at `claude.ai/code/artifact/…` was `sharing public`
  and held eight live addresses and account names. Scrubbed with the SAME `redact.js` the feed
  uses, so the artifact and the release asset cannot disagree about what is safe. **Anything
  published outside the repo needs the same pass the repo got** — a scrub scoped to `git
  ls-files` is not a scrub.

- **OLD BUILD ARCHIVED, and the old box is not to be touched. `/mnt/vol/backups/OLD-BUILD-nas-2026-09-06/`
  on the new server** (zeldfep's call: "archive this on new server as (old build), just reference
  it if needed but other than that dont touch it").
  - `CyberpunkMP-live.tar.gz` (git `171b04b`) and `CyberpunkMP-test.tar.gz` (git `2bef193`) -
    WHOLE deployment directories, not a curated subset: repo, build output, `config/`,
    `coord-data/`, `logs/`, `.env`, and the test box's untracked `docker-compose.override.yml`.
    Taken after both were stopped, so nothing was mid-write. 100 MB total.
  - **Whole rather than curated because 155 MB on a 1.1 TB disk is cheaper than the argument** -
    the one file somebody wants later is always the one that got left out.
  - **It contains secrets** (`.env` with `TS_AUTHKEY` and the admin password, and
    `config/discord-bot-token`), so the directory is `0700` and every file `0600`. Never copy it
    anywhere less locked down and never into the repo.
  - **It is a photograph, not a backup.** The live state was carried onto the new box during the
    cutover and md5-verified. If the archive and the running deployment ever disagree, the
    running one is right.
  - **The old TrueNAS box is RETIRED, NOT WIPED**, and its crontab is disarmed - commented out
    with a do-not-re-arm marker, because it was still pulling `feat/world-state` every ten
    minutes and one server-relevant push would have restarted the old live server against stale
    state while the new one was serving. **Delete nothing there until the new box has served a
    real session with several players; one person connecting once is not that.**
 — none blocking, all easy to forget
- **The ACL names eight shared users explicitly as well as `autogroup:shared`.** Belt and
  braces, because Tailscale's preview cannot verify the autogroup for shared-in users. **Remove
  the names only once somebody has actually connected and proved the autogroup works** — see
  the device-share entry.
- **The admin panel shares the GAME port (11778)**, not the `WebPort` 11779 that is configured
  and never bound. So no ACL can separate "can play" from "can reach the admin panel"; the only
  gate there is the credential, which is why it answers `401`. If that separation is ever
  wanted, the server has to actually bind the admin surface on `WebPort` first.
- **Old tailnet nodes still hold the good MagicDNS names.** `nco-server` and `nco-test-server`
  belong to the retired devices, which is why the live ones are `nco-server-1` and
  `nco-test-server-1`. Deleting the old devices frees the names — do it after everyone has
  reconnected, not before.
- **The old NAS deployments are STOPPED but INTACT.** Nothing was deleted. Do not wipe until the
  new box has served a real session with real players.
- **`install digest not computable`** — the launcher checkup reports required component
  `cyberpunk_multiplayer` has no `archive.sha256`, so it launches unattested. The digest gate is
  not actually attesting the payload on that path. Predates the migration; own bug.
- **`/mnt/vol/NASa` on the new box** is empty but `rmdir` reports it as non-empty. Cosmetic.

### Operational debts
- **TEST BUILDS SHIP THROUGH Tools > Test builds, and I did not look before saying they
  could not** (2026-09-07). The panel has existed the whole time — see the one-click decree
  above for what it does. What actually happened is that five test builds were delivered by
  pasting a `DevInstall.ps1` line into chat instead of using it.
  - **That fallback failed silently for all five.** The command carried a RELATIVE path
    (`.\tools\DevInstall.ps1`), and the desktop app's Run button executes from this
    session's cwd — **the repo's PARENT** — so it resolved to `Projects\tools\` and errored
    every time. Hours of screenshots were read as evidence about builds that were never
    installed. zeldfep had to say "I never get anything from them" before it surfaced.
  - **Two separate lessons, and the second is the expensive one.** If you must hand
    somebody a command, make the path ABSOLUTE — and treat the absence of a confirmation as
    a failure rather than as consent. But the reason a command was being pasted at all is
    that nobody checked whether the launcher already did it. **Grep the feature by name
    before declaring it missing.**
- **xmake install can run with a STALE FILE LIST, and it says "install ok!"** (cost a
  shipped-and-verified build on 2026-09-07). A newly `add_files`-ed archive was NOT copied
  to `distrib` on the first install after the `xmake.lua` edit; the second identical
  invocation copied it. `zz_NightCityOnline_Selector.archive` therefore published in
  test.24 as a 1 KB payload delta against a 3.7 MB asset.
  - Same family as the "install everything" lesson below, one level deeper: the TARGET was
    installed, its FILE LIST was not. **After adding a file to an xmake target, run the
    install twice or verify `distrib` before shipping.**
  - **It was caught by SIZE, not by any exit code** - the ship exited 0 and published.
    A 3.7 MB asset cannot hide in a 1 KB delta. Check the published artifact's contents.
- **"Built and pushed" is NOT "deployed" - three surfaces, each of which bit once on
  2026-08-28.** Every time, a correct fix looked broken because the thing under test was not
  the thing that was built, and each cost a full test round-trip with Cam. Verify the artifact
  contains the specific change, **by string, not by timestamp**, before asking anyone to test.
  1. **Redscript does not ship with the build.** `xmake install -o distrib Client` prints
     "install ok!" and **leaves edited `.reds` at their previous contents**. Force-copy, then
     check the deployed file. `ShipTestBuild` now empties the folder and mirrors it on purpose;
     the two files that once made mirroring unsafe no longer exist.
     `Ship.ps1` is safe (line 343 force-copies, 346-348 verify), so releases were never
     affected - only the manual path. **`tools\DevInstall.ps1` is the dev install path and it
     COPIES** - it mirrors `.reds` from source and verifies arrival, which is what closes this
     surface. The older symlink-the-DLL setup this entry used to describe is RETIRED and must
     not be recreated: see the symlinked-plugin entry above and CONTRIBUTING.md.
  2. **Installing a release replaces the dev build.** A fix built minutes earlier is gone and
     the game logs behaviour from code no longer in the tree. Re-run `DevInstall.ps1` after
     any launcher install.
  3. **A fix that exists only in git reaches nobody.** The appearance fix (`e795a52`) was
     committed, pushed to main, and verified in the local build - then v0.3.113 shipped
     without it, because the release had already been cut. The launcher can only deliver what
     is in a release.

### "EMPTY MAP" IS DEAD SCRIPTS, NOT A WORLD PROBLEM (2026-09-07)
**The single most useful thing learned tonight.** When redscript refuses the mod, the C++ half
still loads and connects, and the SERVER does everything right — measured, same minute:
`zeldfep has character 'zeldfep' (played)`, `Restored zeldfep to (-1744.8, -1945.2, 61.4)`,
`5435 bytes of appearance`, `10 stored item stack(s) and 20000 eddies`, `[Link] ping 1ms,
0.0% loss`. Meanwhile every script that draws the world, the HUD and the chat is dead.
- **So "I am on an empty map" is a CLIENT SCRIPT failure until proven otherwise.** Do not go
  looking at world state, the template, or the save. Check the client log's first line.
- **The one-line test:** the newest `<GameDir>/red4ext/plugins/zzzCyberpunkMP/logs/` file must
  START with `[Boot] logger up`. If it starts with `Manifest:` the DLL is pre-v0.3.118 and the
  scripts may be the duplicated set.

### TWO MACHINES, TWO DIFFERENT HALVES OF ONE BUG (2026-09-07)
Hours went into a contradiction that was two boxes being compared as one. Client logs upload
into ONE folder per player (`logs/clients/zeldfep/`), so they interleave with nothing saying
which machine wrote them.
- **Tell them apart by the `[LocalPuppet]` paths**, which name the Windows user: `Users\Feli`
  is the workstation, `Users\Felipe Ramos` is the box with the game on `K:`. zeldfep plays on
  K:. `Server address:` in the same header says which server that session used.
- On the night: K: had the new payload NOT installed (old DLL, dead scripts, connected fine and
  saw an empty map); the workstation had the new DLL but a **saved server override** pointing at
  `100.125.74.56`, a node retired in the migration. Each machine had exactly one half.
- **`resolveServer()` prefers `settings.serverHost` over the published address, silently.** A
  saved override outlives the server it named. Clear it in Settings > DEV to fall back to
  published. **Worth a warning in the launcher and it does not have one yet.**

### THE INSTALLER NEVER PROVED WHAT IT WROTE (fixed 2026-09-07, `f8f0847`)
zeldfep's mod folder held THREE payload generations at once and every update reported success:
all twelve Ink controllers at BOTH the top level and under `Ink/`, plus
`World/CharacterProfile.reds` and `World/KiroshiScanner.reds` — which ship ONLY in test.19 and
exist on no current branch (`origin/work/2.31-session-2026-08-09`).
- **`extractPayloadClean` is NOT the bug — checked, not assumed.** It wipes the top-level
  directories the zip carries, and the shipped zip uses forward slashes (61 of 62 entries), so
  it does clear `assets/` and `Rpc/`. Something between "payload verified" and files on disk
  short-circuits; the audit now catches it rather than the next person re-deriving this.
- **ORDER MATTERS MORE THAN THE CHECK.** The stamp is saved AFTER the audit passes. Stamping
  first is how a failed install reports itself up to date — and then the pre-launch gate
  refuses to help, because *"Your game files are out of date"* never fires. Green launcher,
  correct manifest, stale code, no way for the player to find out.
- **`Deep clean` will NOT fix this** — it sweeps the launcher's own footprint and never looks
  inside the mod folder. The tool is `Settings > Remove > Remove the mod`, then Install.

### "EXIT 0" HAS MEANT "DID NOTHING" TWICE IN ONE NIGHT (2026-09-07)
Different tools, different languages, same shape: the step reported success, produced no
error, and changed nothing. Neither was caught by the exit code; both were caught by going
and looking at the artifact.
- **The launcher's installer.** Recorded `installedStamp` before checking what it had
  written, so a failed install reported itself as up to date - and the pre-launch gate then
  refused to help, because *"Your game files are out of date"* never fired. Green launcher,
  correct manifest, three generations of payload on disk. Fixed in `f8f0847`; the stamp is
  now saved only after an audit of the mod folder passes.
- **`ShipTestBuild.ps1`.** Died probing for a tag that did not exist - `gh release view`
  writes to stderr when absent, PowerShell 5.1 makes that an ErrorRecord, and
  `$ErrorActionPreference='Stop'` makes it fatal. So ASKING WHETHER A RELEASE EXISTS killed
  the script whenever the answer was no. It had already built the client and staged the
  payload. **Exit code 0**, because the abort happened under a background run. `Ship.ps1`
  hit this exact wall long ago and carries the fix at line 1072 with the reasoning written
  out; the test-build lane never got it. Fixed in `ba1a7ad` - list the tags, check
  membership, never `view` to probe for absence.
- **THE RULE THAT FALLS OUT, now in CLAUDE.md:** after any publish, install or deploy, look
  at the thing that was supposed to change. The release on GitHub, the files on disk, the
  endpoint's answer. A tool whose job is de-risking cannot be trusted to report its own
  failure.

### EVERY PLAYER WHO UPDATED GOT A MOD THAT COULD NOT COMPILE (found + fixed 2026-09-07)
`028ab8a`. The payload shipped **twelve duplicate redscript classes** — every Ink controller
appeared at BOTH `assets/redscript/<name>.reds` and `assets/redscript/Ink/<name>.reds`.
Redscript refuses the whole mod on a duplicate definition: *"The game will start but no
scripts will take effect"*, naming exactly those twelve files.
- **Cause:** those twelve moved into `Ink/` at some point. Their old flat copies stayed in
  `distrib/`, which is GITIGNORED, because `Copy-Item -Force` adds and overwrites but never
  REMOVES. Every payload since carried both. **v0.3.115, .116 and .117 all shipped it** —
  confirmed by unzipping v0.3.116's `ModPayload.zip`. Nobody had played since v0.3.115, which
  is the only reason it was not reported sooner.
- **THE CHECK PASSED THE WHOLE TIME AND THAT IS THE LESSON.** `Ship.ps1` verified "is every
  repo file shipped correctly?" and never "is anything shipped that the repo does not have?"
  **A one-directional comparison cannot see an extra file** — and in redscript an extra file
  is not dead weight, it is a compile error for the entire mod.
- **`CheckScripts.ps1` says "OK - redscript compiles" because it compiles the REPO.** The repo
  was always fine. **Nothing in the pipeline has ever compiled what actually ships.** That gap
  is still open; the orphan check closes the specific hole, not the class.
- **Fixed:** the ship wipes the shipped redscript tree before copying (mirror, not merge) and
  dies naming any file the repo does not have, plus the directory to delete.
- **The dev machine had a DIFFERENT flavour of the same rot:** its game install had no
  duplicates but six stale files (`Combat`, `MainMenu`, `OwnSave`, `PauseMenu`, `Phone`,
  `World/NetworkWorldSystem`) — `xmake install` leaving `.reds` at previous contents, which
  the ship works around for `distrib` but NOT for the game directory. Mirrored by hand.
  **Two places rot; the ship only guards one.**

- **CORRECTED 2026-11-05: NEITHER SERVER IS ARMED.** Test was disarmed again the same day
  (`config/server-manifest.json.disarmed-2026-09-07`), and both servers answer
  `ManifestVersion: ""`. State: atlas:neither-server-has-the-install-check-on. What follows is the
  record of 2026-09-07.
- **TEST SERVER WAS ARMED (2026-09-07) AND THE TWO DIGEST IMPLEMENTATIONS AGREED.** First time
  that has ever been true.
  - `/mnt/vol/projects/CyberpunkMP-authority/config/server-manifest.json`, manifest
    `2026.09.07.03` off v0.3.117 (re-armed after the duplicate-script fix regenerated it). **Live is deliberately
    untouched and still answers `""`.**
  - **The C++ agreed with an independent implementation of the canonical string TWICE, on two
    different manifests** — `2026.09.07.02` → `addfcd78…` and `2026.09.07.03` → `ff03041c…`.
    So `GameServer.cpp` and the documented format agree. The launcher's `manifest.js` is the
    THIRD implementation and is still unproven — only a real client joining test proves it.
  - **A `-Launcher` ship does NOT regenerate the manifest** (`Ship.ps1:914`, `if ($Mod)`), and
    that is correct: the manifest describes the payload, so a launcher-only ship carries the
    previous one forward with the unchanged bytes it describes. v0.3.117 therefore shipped
    with the OLD broken manifest until a `-Mod` ship regenerated it into the same release.
    **A generator fix reaches nobody until a `-Mod` ship.**
  - **Still needed to arm LIVE:** one real client joins test and gets in. Then live, after
    players are on v0.3.117 — the gate is a hard refuse and everyone else is locked out until
    they relaunch.

- **THE MANIFEST GATE WAS NEVER ARMABLE, AND "not armed yet" WAS THE WRONG DIAGNOSIS
  (found 2026-09-07 while trying to arm it).** Fixed generator-side in `7294cb5`; a ship is
  needed before arming can do anything.
  - **The bug:** the install digest is `id:version:archive.sha256` for every component with
    `required:true` and `audience:"all"`. `cyberpunk_multiplayer` is required, so BOTH
    implementations reach it and NEITHER can proceed — the launcher throws *"required
    component ... has no archive.sha256"* (`manifest.js:361`), the server logs *"missing
    version/archive hash - manifest checks stay disabled"* and clears the version
    (`GameServer.cpp:823`). Only `class:bundled` components were hashed, because only they
    name a prerequisite zip; the payload's hash lived at `client.payload.archive` and never
    on the component. Six of seven required components had a hash. The seventh did not.
  - **WHY IT HID FOR THREE RELEASES, and this is the lesson.** Both sides fail OPEN by
    design. Arming a server with that manifest loads it, computes nothing, disables every
    check, and `/api/v1/status/` keeps answering `ManifestVersion: ""` — identical to never
    having armed it. We measured that empty string three times and read it as a chore nobody
    had done. **A fail-open component reports "off" the same way whether it was never
    switched on or cannot switch on. Check the log line, not the status field.**
  - **The selftest never caught it because it never passed `--payload-zip`** — it was
    generating a manifest no ship would ever produce. It does now, plus three checks on the
    invariant both consumers depend on, and the generator REFUSES to emit a manifest whose
    required components cannot be digested.
  - **What arming now takes, in order:** ship (any release regenerates the manifest, and the
    payload component will carry its hash) → copy `server-manifest.json` into the TEST
    server's `config/` and prove a real client joins → then live. The gate is a HARD REFUSE,
    not a warning: `kManifestMismatch` for any version mismatch (including an empty one, so
    a client started without the launcher is refused too) and `kDigestMismatch` for content,
    with `N=0` previous versions allowed by default. **Anyone not on the newly-shipped build
    is locked out until they relaunch**, which is why the announcement goes first.
  - **`audioware` and `red_data` are still uncurated** (no pin, no fileId, no hashes,
    MANIFEST-ARCHITECTURE.md §3.3). They are `class:nexus` and optional, so they are NOT in
    the digest and do not block arming — but `policy.unknownMods` cannot move off `warn`
    until they are done.

- **Server list: DIAGNOSED AND FIXED 2026-09-06. It was also a REMOTE KILL SWITCH.**
  - Symptom: `Server could not reach the server list! Could not establish connection`, every
    60s, both deployments — live for hours, and 1s after boot on a clean rebuild of the test
    box, which is what proved it systemic rather than a stale binary.
  - Cause, VERIFIED: `ServerListSystem.cpp` hardcoded
    `https://cyberpunk.skyrim-together.com` — upstream Tilted Phoques' master server.
    **That subdomain has NO DNS RECORD** (`getent hosts` from the NAS *and* from inside
    `cyberpunkmp-server`); parent `skyrim-together.com` still resolves to Cloudflare, so it
    was RETIRED, not broken. Nothing was ever wrong on our side.
  - **The real find: `if (response->status == 403) GServer->Kill();`** — a third party we
    forked away from could shut down every server this project runs. Inert only because the
    DNS is gone; a re-pointed, re-registered or squatted subdomain kills every deployment at
    once, and during a migration that reads as the migration failing.
  - Fixed: endpoint is `Config::ServerListEndpoint`, **default EMPTY = do not announce**
    (checked before the thread spawns, so no detached thread per minute and one info line
    instead of an error forever). A 403 now sets `m_refused` and STOPS announcing — a list
    refusing us is a reason to leave that list, never to disconnect people who are playing.
    `m_refused`/`m_announcedDisabled` are `std::atomic` because the announce runs on a
    detached thread (this project has already lost a day to a "cannot happen" data race).
  - Discovery never depended on it: `publish/server.json`, fetched from `releases/latest`.
  - **Do not re-point this at a public list without deciding what a 403 should mean.**

- **Live server runs feat-built code while `main` lags** — the cron half is FIXED: the NAS
  cron now pulls `origin/feat/world-state` (remote `ofmiceandcam98-eng`, confirmed live
  2026-09-03 via `~/nco-update.log`), so deploys and cron finally agree; the old "cron
  tracks main" note is dead. The remaining debt is `main` itself: untouched at `304b492`
  while feat sits at `5a68517` (2026-09-02). Merge feat→main at a stable point; until then,
  anyone "correcting" the production checkout back to main rolls the live server BACKWARD.

- **Nexus SSO application** still unanswered (publish/nexus-sso-request.md) — manual
  API-key paste remains the sign-in path.

- **Server password has wire+server support but no launcher UI** (settings.serverPassword
  is settable by hand only).

- **Puppet record flip** (mannequin → Character.Jackie/WaPanam story rigs) still waits
  on live validation via `-puppet-record` / `/npc`.

- **reason 4 disconnects** are abrupt game closes, not crashes — cosmetic, but mapping
  GNS close reasons better would stop them reading as failures in every log review.

---

- **Server code is only ever checked against MSVC — the Linux/GCC build is locally
  unverifiable, so portability breaks are invisible until the NAS rebuild.** The server
  runs GCC in a container; the dev machine has no GCC, no WSL distro, and Docker is not
  running (and Cam does not want to use it). MSVC supplies headers transitively that
  libstdc++ does not. 2026-09-02 lesson: four new files called `std::snprintf` with no
  `<cstdio>` and `ChatSystem.cpp` used `std::map` with no `<map>` — fixed in `dcab568`,
  but NOT confirmed to be the actual build failure: `CharacterRecord.h` has done exactly
  the same since 2026-08-20 and builds fine, so the transitive include is evidently
  available somehow. The real error is still a guess; anyone with a Linux box settles it
  in one command. The NAS rebuild launched 2026-09-03 (when the deploy unblocked) IS the
  missing GCC check for this code — its verdict lands in `~/nco-update.log` as
  `deployed`/`BUILD FAILED` with the real compiler error either way. Read that before
  guessing further.

- **World-template plan (Cam, 2026-08-28), not started**: phantom Veronica propagates WORLD
  state and nothing else — doors she opened stay open for everyone (housing and vehicles
  excluded), quests she finished count as finished for everyone, then quests off entirely;
  all gated on Dogtown being open. Mechanism already exists: `WorldFact` on
  `SpawnCharacterResponse.facts`. First pieces landed: `06af8b5` (open Dogtown on a fresh
  deployment), `51756fc` (stop quest calls at `PhoneSystem`).

- **v0.3.114 SHIPPED 2026-09-04 (zeldfep's machine, full -Mod ship).** Carried: the
  world-contract connection fix (`f2d2a55`), the post-flag-day protocol (the 09-03/04
  server deploys had moved both boxes past `6ac90d1`'s protocol-message removal, so
  EVERY v0.3.113 client was refused at the door until this ship - live-verified by
  zeldfep's own denial popup), mod-folder auto-derivation, install/remove trail
  tracing, character slots + selector, phone calls, the new menu. Ship ran on a
  game-less machine: CYBERPUNKMP_GAME_DIR stub satisfies the assert, the scc check
  soft-skips, and distrib\launcher\mod\Rpc must be assembled by hand (extracted from
  the previous payload; 9/10 stubs byte-match the repo, RedTypes.cs is the generated
  aggregate).
  **Still true and still a trap: `Ship.ps1 -Mod` does NOT cut a new version** - it republishes
  mod assets into whatever release is already `latest`. THREE different `ModPayload.zip` builds
  exist under the tag `v0.3.113` (28 Aug, and two on 30 Aug). Players still update correctly
  because the launcher compares the ASSET ID, not the version string, but `.nco-version` reads
  the same number for all three - which will mislead the first bug report that quotes it.

### SWEEP AUDIT 2026-09-09 - the repo is clean, and here is the proof

zeldfep asked for a full sweep of unused code, features and stale lines. Backed up first to
`/mnt/vol/backups/pre-sweep-2026-09-09/` (all-refs bundle + the uncommitted WIP a bundle
cannot carry, both verified by a real clone). What the sweep actually found:

- **Provenance first, because it bounds everything else.** Of 770 tracked files, 421 are
  PURE UPSTREAM (never touched by Cameron/zeldfep/ofmiceandcam98-eng/Felipe/Claude), 105 are
  mixed, 244 are ours. Cleaning upstream files buys nothing and costs merge conflicts, so the
  sweep surface is the 244. Recompute with `git log --no-merges --format=@@%an --name-only`
  and bucket by author before any future sweep.
- **REMOVED - the abandoned hit-rect cluster in `CharacterSelect.reds`** (169 lines):
  `MpCsArm`, `MpCsHitName`, `MpCsSlotFromHit`, `OnMpCsCardRelease`. A closed cluster whose
  only entry point was `MpCsArm`, and `f0e8556` deleted both of its call sites when input
  moved to `OnGlobalRelease` + `MpCsClickAt`. Its comment still claimed "BACK IN USE as of
  test.31" - that claim was 24 hours stale and is exactly why a name-grep alone is not
  evidence: the comment said live, the call graph said dead, and the commit that removed the
  callers settled it.
- **KEPT, and the do-not-undo block that guards it UPDATED, not deleted.** The
  `SetInteractive(false)` rationale (the test.27 soft-lock) pointed at the hit rects by name.
  The RULE outlived the mechanism, so the rule stands and the cross-reference now names
  `OnGlobalRelease`/`MpCsClickAt`. Never delete a decision because its example rotted.
- **Verified clean, do not re-audit without cause:** all 66 launcher IPC handlers are
  invoked; all 76 preload bridges are called (`startServer`/`stopServer`/`restartServer`
  looked dead only because `index.html:2034` dispatches them through a loop over ids - the
  "grep by name" trap again); all 6 launcher deps are imported; 0 dead member functions
  across the 44 C++ files we own; no references to addresses that died in the migration
  except deliberate ones (a redaction test vector, and `NODE-TO-NODE-VERDICT.md`, which
  `ADDRESSES.example.md` says is left unsanitised on purpose).
- **Names that lie, checked and kept:** `tools/netpack-scratch` is a live enum regression
  harness referenced by `code/netpack/main.cpp`; `tools/netlab` has its own CI workflow and
  is referenced from `Settings.cpp` and `InterpolationSystem.cpp`. Do not delete either on
  the strength of its name.
- **OPEN, needs a human decision (NOT swept):**
  - ~~`code/launcher/`~~ **DELETED 2026-09-09 (zeldfep's call).** 33 files, 100% upstream,
    superseded by `launcher-lite`. It was not merely unused - CI's `xmake install -o distrib`
    passes no target, so its phony `Launcher` target ran TWO `pnpm install`s and an Electron
    build on every push, producing an artifact nothing consumed (`Ship.ps1` only ever takes
    `distrib\launcher\mod\*`). The merge-surface worry did not survive contact: the last
    commit by any upstream author here is 2024-12-11, every merge in our history is from our
    own fork branches, and no `upstream` remote is configured. Removal needed THREE edits -
    the directory, `includes("code/launcher")` in `xmake.lua`, and the CI pnpm cache paths.
    **Do NOT also strip `setup-node`/pnpm from CI**: `code/server/admin/xmake.lua` uses pnpm
    and sits under the unconditional `includes("code/server")`, so the cache was re-pointed
    at the admin lockfiles rather than dropped. Verify green after.
  - `.claude/worktrees/optimistic-liskov-2b7ca0` - a live worktree on
    `claude/optimistic-liskov-2b7ca0`. May belong to the other stream; not removed.
  - ~~`docs/songbird-attempt-backup/`~~ **RESOLVED - KEEP** (zeldfep, 2026-09-09). Not stale
    and not the Phantom Liberty prologue skip, which is a separate live thing
    (`zz_NightCityOnline_CleanStart.archive`). This is the code from EIGHT failed attempts
    at the Songbird holocall hang, reverted 2026-08-20, kept so a future attempt starts
    from the end. Docs-only: never built, never shipped, no code references it. **The hang
    is MITIGATED, NOT FIXED** - `MpSilenceStoryHolocalls` (the Songbird gate, a do-not-undo
    block) keeps Songbird from reaching a character at all, and the freeze returns if that
    gate comes out. Fixed while here: `songbird-holocall-hang.md` never named the folder,
    so the archive was unreachable from the doc written to lead people to it.
  - ~~`publish/TODO.md`~~ **DELETED 2026-09-09 (zeldfep).** The Discord was revamped and the
    `#to-do-list` channel it fed no longer exists - *"we are working off atlas moving
    forward"*. `tools/UpdateTodoList.ps1` went with it, since syncing a channel that is gone
    is its only purpose. **README and CONTRIBUTING both linked it** and now point at THIS
    file instead: the Atlas is dev-role-only on the tailnet, so it cannot be what a public
    contributor is sent to. The map is the public ledger; the Atlas is the internal one.

### A FAILED CLEAN WAS INVISIBLE, SO EIGHT UPDATES FAILED IN SILENCE (found + fixed 2026-09-09)

- **What happened.** After the manifest fix above, Update ran eight times on zeldfep's box
  and refused every time with *"The mod folder does not match what was just installed, so the
  install was NOT recorded."* The trail logged eight `payload verified against manifest
  2026.09.09.02 before install` lines and NOTHING about the refusal, so the diagnosis started
  from a screenshot instead of from a log that already had the answer.
- **The actual blocker:** one leftover, `assets/Archives/zz_NightCityOnline_Selector.archive`,
  put there by `DevInstall.ps1` on 2026-09-08 and no longer shipped by the corrected v0.3.120
  payload. `auditPayloadInstall` counts any unknown file inside a payload-owned directory
  (`assets`, `Rpc`) as an orphan and refuses to stamp the install. Correct behaviour. Deleting
  that one file cleared it - the archive is tracked at
  `code/assets/Archives/packed/archive/pc/mod/`, so removing it from a game folder is free.
- **The defect:** `extractPayloadClean` deletes every payload-owned directory before
  extracting, inside `try { rmSync(...) } catch { }` - an EMPTY catch whose comment claimed
  "the extract's error says so louder". It does not: a clean that fails does not stop the
  extract from succeeding, so the leftovers survive, the audit fails, and the player is told
  to remove and reinstall the whole mod. Eight refusals, zero evidence.
- **Fixed:** `extractPayloadClean` now returns the failures with their error codes,
  `applyUpdate` logs each one, and the audit failure itself writes a trail line naming the
  missing and left-over FILES, not just counts. When a clean failed first, the thrown message
  blames that cause and says what to close, instead of sending the player to Remove+reinstall.
- **STILL UNEXPLAINED, and now instrumented for next time:** on that box the clean *should*
  have removed the orphan. The installed build's `extractPayloadClean` is byte-identical to
  source, the separators are forward slashes so `shippedDirs` was `{assets, Rpc}`, the ACL is
  `BUILTIN@Users FullControl`, and the file deleted without elevation on the first try. So the
  rmSync failed for a reason nobody can name yet - the new log line is what will name it.
  Do NOT close this out as "leftover file, deleted" - the cause is still open.
- **Traps this session re-proved:** mod-folder mtimes are the ZIP's stored times (AdmZip
  restores them), so they date the BUILD, never the install - do not infer "the extract never
  ran" from them. And `DevInstall` leftovers become orphans the moment a payload stops
  shipping a file, which is a standing hazard for both dev boxes, not a one-off.
- **Testability gap:** `extractPayloadClean` and `auditPayloadInstall` live in `main.js` and
  need Electron, so `manifest.selftest.mjs` cannot reach them. They are pure `fs`/`path`
  helpers and belong in `manifest.js`, where Verify would cover them. Not moved - flagged.

### A RE-PUBLISHED RELEASE LOOKS LIKE A TAMPERED DOWNLOAD FOR TEN MINUTES (found + fixed 2026-09-09)

- **What happened.** v0.3.120 shipped, the payload was found to carry a stray archive, and it
  was replaced with `Ship.ps1 -Mod -NoBump -NoAnnounce`. That re-ran the manifest correctly:
  `2026.09.09.02` pins the corrected `ModPayload.zip` (`a8b6127...`, 3,163,977) and the public
  URLs the launcher actually fetches serve that matching pair. Nothing on GitHub was wrong.
- **Why the launcher refused anyway.** `refreshManifestState()` memoizes for
  `MANIFEST_TTL_MS` (10 min). zeldfep's launcher read `2026.09.09.01` at 04:56:47, which pins
  the payload that was replaced minutes later, and pressed Update at 05:02:15 — inside the
  TTL. `applyUpdate` compared the fresh download to the memoized pin and threw
  "does not match what the manifest approved".
  Trail: `update refused: payload sha256 a8b612710c67 != manifest 48bbf4fcd0b9`.
- **The trap in the guard.** Re-publishing assets bumps the manifest version but NOT the tag,
  so `manifest.release === info.version` still passes and a superseded pin gets full authority
  to fail a good file. The comment above it — "a cached older manifest knows nothing about a
  newer payload and must not fail it" — described exactly the case it did not actually cover.
- **The fix** (`main.js`, `applyUpdate`): a mismatch now buys a FORCED `refreshManifestState(true)`
  and is only fatal if the re-fetched manifest still disagrees. The check keeps its teeth
  against a real bad download; a stale memo stops impersonating an attack. Costs one extra
  fetch only on the failing path.
- **Operational note while old launchers are in the field.** Any launcher build before this
  fix has the same 10-minute window. If a release's assets are ever replaced after publish,
  say so — the cure is to fully quit the launcher (it has a tray icon; closing the window is
  not quitting) and reopen, which drops the memo.
- **Still open, same class:** `installPrereqs` verifies each bundled zip against
  `usableManifest()` from the same memo and throws `"<name> does not match what the manifest
  approved"` with no re-fetch. Same stale-memo failure, on the install path rather than the
  update path. Not yet fixed.
- **Process lesson:** replacing an asset under a live tag is legitimate and the tooling handles
  it, but it is a flag for clients holding a cached manifest. Prefer bumping the version when
  the payload changes after publish.

### THE GAME SHIPS ITS OWN SOURCES, AND THEY ARE ON CAM'S BOX (2026-12-26)

The REDmod component is installed here, which changes what can be answered without running
anything. It is a separate Steam depot, so this is per-machine — check before assuming.

- **`tools\redmod\tweaks`** — the ENTIRE tweak database as plaintext. 2,753 `.tweak` files,
  632 packages, 75,306 records. Records read `package X` plus `Name : Parent { flat = value; }`,
  so a record id is `X.Name`. **No CET, no scc, no WolvenKit, no game launch.** CDPR rewrites
  this tree on patch in lockstep with `tweakdb.bin`, so it refreshes itself.
- **`tools\redmod\scripts`** — 2,111 vanilla `.script` sources, including every file the
  citations in this map lean on (`player.script`, `vehicleComponent.script`, `vehicles.script`,
  `scriptedPuppet.script`, `locomotionTransitions.script`).
- **CITE BY SYMBOL, NOT BY LINE.** Measured: OPEN//77's code cites `player.script:7369` for
  `OnZoneFactChanged`; in this dump 7369 is `GetGunshotRange` and the function is at 7744.
  Every symbol they name EXISTS — only the line numbers drift between dumps and patches. This
  map carries 38 citations of the same shape, so treat the line as a hint and the symbol as
  the fact, and re-grep before relying on one.
- `tools/tweak-catalogue/` turns the tweak tree into a committed catalogue (823 KB) that
  Verify checks WITHOUT a game installed; only regeneration needs one. `Price.RespecBase` =
  2000 and `Price.RespecSinglePerk` = 200, read off disk. Verified in passing: the frozen
  note in `StarterKit.h` is still true on 2.51 — `Items.HandgunAmmo` does not exist,
  `Ammo.HandgunAmmo` does.

### PATCH 2.51 AND A RIVAL MOD BOTH BLOCK THE INSTALL (found 2026-12-26)

Two independent reasons the mod cannot load on Cam's box. Neither is a fault in our code,
and neither was visible to anything we had.

- **RED4ext is told to skip us BY NAME.** `red4ext/config.ini` carries
  `[plugins] ignored = ["Codeware", "CyberpunkMP", "input_loader", "zzzCyberpunkMP"]` —
  both names ours could be matched by, plus two frameworks we need. OPEN//77's installer
  writes it. The loader log then says `3 plugin(s) loaded` with none of them ours, while our
  installer reports a clean install. Nothing in this repo had ever read that file.
  Now checked by `code/launcher-lite/installhealth.js` (32 selftest checks), wired into
  `verifyInstall`. It REPORTS rather than repairs on purpose: un-ignoring ourselves while
  another multiplayer mod is installed would load two into one game instead of fixing
  anything, and two launchers fighting over one config file is the worse bug.
- **Our pinned loaders do not boot on 2.51.** Per OPEN//77's port notes shipped beside their
  DLLs: 2.51 is a recompile with heavy inlining, 28 of the address-library entries ArchiveXL
  1.28.6 uses are gone, and a stock build stops the game at start with *"Failed to find the
  address for the hash (1523060616)"*. Their ports are public — `open77/1.28.6-cyberpunk-2.51`
  of `Open2077/archive-xl`, `open77/1.12.0-cyberpunk-2.51` of `Open2077/tweak-xl`. **No 2.51
  Codeware port is known and we depend on Codeware.** `manifest-source.json` still pins the
  stock set at `supportedVersion: 2.31`, `enforce: warn`, so today it installs an unbootable
  set. UNRESOLVED — see the Atlas.
- 2.51 facts worth having: `GameVersion.Current` = 2510, file version `3.0.88.65183`,
  `StatType::Count` is 1713 (was 1712) because 2.51 inserted `TripleTequilaStacks` at 1620.

### FOUR GATES ADDED, AND ONE OF THEM HAD NEVER RUN (2026-12-26)

- **Verify never ran the JS selftests at all.** `manifest.selftest.mjs` (105 checks) and
  `redact.selftest.mjs` (37) have been committed for months and the gate ran neither.
  Discovery is by glob now, so the next one is gated the day it lands.
- **`CheckScripts.ps1` printed a bare `FAIL`** — no file, no line, no scc error — which is
  the what/where/fix rule broken by the check that most needs it, and it cost a session's
  diagnosis. Three different failures printed the same word. It now distinguishes a timeout
  (naming the elapsed time, the file count, and the other mods' script folders in
  `r6\scripts` that inflated the compile) from real compile errors from an early exit, and a
  clean run reports its cost so a slow compile is visible BEFORE it becomes a timeout.
  The default budget is 300s, was 120s: another multiplayer mod in `r6\scripts` took the
  compile from ~60 files to 134 and blew it.
  **A SECOND DIALOG IS REAL; THE FIRST DIAGNOSIS OF IT WAS NOT - CORRECTED 2026-12-26.**
  scc does block on a modal window titled **"REDscript migration"** - 1 second of CPU across
  six minutes, no error, no progress, an unrequested dialog on screen. That part held. **The
  cause written here originally did not.** It claimed scc refuses a `final.redscripts` written
  by another toolchain, and the gate keyed on the log line *"The final.redscripts file is not
  ours"*. That line is tagged **`[INFO]`** and scc carries straight past it - the next line is
  `Compiling 134 files:` with the whole list. redscript prints it whenever it backs up a cache
  it did not write, i.e. on **every clean install**. So the gate matched on the first 250 ms
  poll of every run, killed a healthy compile, and printed a cause ("another toolchain owns
  the cache, verify through Steam") that was not the problem. Both caches here are
  byte-identical, same md5. **A gate that fails a healthy build is worse than no gate**: it
  teaches people to reach for `-SkipVerify`, the one habit that must never form.

  The gate now keys on what a blocked process actually looks like - **output that has stopped
  growing while the process accrues essentially no CPU**. A compile burns processor time; a
  modal window does not. The window is `-StallSeconds`, default 45, and a long-but-working
  compile re-arms rather than being killed for being slow.

  **ANSWERED 2026-12-26: our redscript DOES compile on 2.51.** The stall was our own source,
  not the cache. REDscript 1.0 constructs structs *without* `new`; migrating the 5 real struct
  types (`HDRColor`, `inkMargin`, `Vector2`, `Vector4`, `EulerAngles`, 78 sites) and deleting
  three `native func FTLog` redeclarations took it from stalling to **4 seconds and 0 errors
  in our 51 files**. The FTLog trio alone was 96 of 122 errors: they are vanilla engine
  globals (the game's own scripts call them undeclared), and 0.5.x silently bound a
  redeclared native to the same function where 1.0 registers a second identical overload and
  every call site becomes ambiguous. **Only structs lose `new`** - `inkWidgetsSet` reads like
  a value bag and is `importonly class`, so it keeps it. The oracle for that call is the
  game's own 2,111 `.script` files at `<game>\tools\redmod\scripts`; resolve it against the
  GAME, not the repo, which is how one session briefly mislaid it.

  **Do not accept the migration prompt.** It writes edits into the files it is handed, and
  this script passes the game's own `red4ext\plugins\*\Scripts` folders, so clicking OK
  rewrites other mods' installed scripts in place.

  **What still fails is not ours.** The 19 remaining errors are 14 `DUP_FN_ANN` inside the
  INSTALLED `Codeware\Scripts\Codeware.Global.reds` (methods that exist natively on 2.51)
  plus 4 cascading `import Codeware.*` failures, because that file declares `module Codeware`.
  The four imports are kept deliberately: deleting them would show zero errors while fixing
  nothing, which is the manufacture-green trap.

  **And it no longer eats the game's evidence.** scc always writes
  `r6\logs\redscript_rCURRENT.log`, rotating the previous one out AND **pruning** the oldest
  to stay inside a retention count - so every run of this check destroyed the record of the
  game's last real compile, which is exactly the file the launcher's player-facing health
  check reads. The four "older" logs beside it turned out to be rotations of earlier runs of
  this script, not game launches. CheckScripts now snapshots that whole directory and
  restores it; measured byte-identical across a run. Backing up CURRENT alone was not enough
  and the hole was only visible by hashing the directory before and after.

- **Tweak ids are mechanical now.** "DO NOT INVENT ITEM IDs" was a rule somebody had to
  remember; an id the game does not know fails SILENTLY. `tools/tweak-catalogue` checks every
  id our source hands the game against the committed catalogue AND against the records our own
  `.tweak` files add. It took three rounds to stop lying — a C++ container named `Items`, then
  nine ids quoted inside COMMENTS, then `Character.MaMuppet` reported as invented when we
  declare it ourselves. That last one is the lesson: a check that fails a correct build teaches
  people to ignore it.
- **Hook gating is a RATCHET, not a rule.** `@wrapMethod` changes what the GAME does, so an
  ungated one changes vanilla single-player for everybody — invisible, because multiplayer
  works fine and only solo play is quietly wrong. Of 36 vanilla-altering hooks, 7 were gated
  and 29 were not. A hard rule would be wrong (`MainMenu.PopulateMenuItemList` adds the
  MULTIPLAYER entry and MUST run before anybody is connected), so `tools/hook-gate` fails only
  when the count GROWS. Four menu hooks now carry `// ungated: <reason>`; the baseline is 25
  and may only fall. OPEN//77's equivalent is one native predicate that follows the
  authenticated session and is persisted nowhere, so disconnecting makes every wrapper fall
  through to vanilla — that property is what ours should converge on.

### THE SERVER NOW OWNS A SECOND, NAMED SET OF STATISTICS (2026-12-26)

`code/server/native/StatBlock.h` (717 lines) + `tools/tests/statblock_test.cpp` (105 checks).
The keystone for the Cyberpunk RED gameplay directive, and the one piece of it that is
testable with no working client.

- **It sits BESIDE the opaque vanilla lists, it does not replace them.** `CharacterRecord`
  stores `Attributes`/`Perks`/`Proficiencies` as untagged `(enum id, value)` pairs on the
  documented principle that *"the server has no need to know what Athletics IS"*. That is
  right for replicating the GAME's progression and wrong for a ruleset the SERVER
  adjudicates - `STAT+SKILL+1d10`, HP from BODY and WILL, humanity from EMP all require
  computing with the numbers. The two answer different questions; merging them makes
  neither answerable.
- **Shape copied from `EconomyMutator.h` deliberately**: narrow, all-or-nothing, and
  **nothing is ever clamped** - an adjust past a bound FAILS rather than saturating.
- **The die is server-only.** `Resolve()` takes the RNG by reference so tests are
  deterministic, and there is deliberately **no overload accepting a roll**. A client that
  can supply the die can supply a ten.
- **The skill->attribute table is DATA, not code.** `SkillCatalogue` ships EMPTY and is
  handed its mapping. Two reasons pointing the same way: balance values do not belong
  compiled into a mutation primitive, and the linkage is published material we should not
  be shipping (see the licensing finding below).
- **Ties go to the difficulty** - the total must EXCEED the DV. One comparison, one place.
- **Criticals do not cascade.** A natural 10 or 1 rolls one follow-up die. A cascading
  version is unbounded, and an unbounded total in a damage path cannot be balanced against
  any armour value. If the book cascades, that is a decision to revisit WITH a cap.

**THE GOTCHA, and it is the dangerous one.** A default-constructed block has every
attribute at **zero**, which is below the minimum and not a value any character may hold -
and every record saved before this field existed deserialises into exactly that, because
the json macro fills a missing key with the default. The derived values do not fail on it,
they ANSWER: `MaxHitPoints` on an empty block returns a confident, wrong **10**. Anything
reading these numbers must gate on **`IsInitialised()`** first, which tests that *every*
attribute is in range - a half-written sheet is also not a character, and is the state most
likely to produce a plausible wrong number. There is a test asserting that wrong 10 exists,
so nobody re-discovers it in a medical system.

**Two bugs the tests caught, both worth knowing:**

- The overflow guard was itself undefined behaviour. `kMinAttribute - aDelta` with
  `aDelta == INT32_MIN` negates `INT32_MIN`, which is not representable - so the check
  written to prevent UB performed some. Both guards now widen to `int64_t` and test once.
  This is why the tests pass `INT32_MIN` and not merely a large number.
- `NLOHMANN_DEFINE_TYPE_NON_INTRUSIVE_WITH_DEFAULT` **must be invoked INSIDE** `namespace
  Stats`. It defines `to_json`/`from_json` in whatever namespace it sits in, and ADL for
  `Stats::StatBlock` searches `Stats`, never global scope. Invoked outside, the functions
  exist, nothing finds them, and the error is a wall of `get_impl` template notes rather
  than "no from_json".

**Provenance, stated rather than assumed.** `HP = 10 + 5*ceil((BODY+WILL)/2)` and
`Humanity = EMP*10` came from the project brief; one fan guide corroborates the HP formula
and no official page stating either was found. Both are ONE expression in ONE function so
a correction is a one-line change. Every numeric bound sits in an `UNCONFIRMED` block with
a comment saying so - they are enforced for arithmetic safety, NOT claimed to match the
book. Wound thresholds, DV tables, armour SP and cyberware humanity costs are deliberately
**absent**, not guessed.

### THE INSTALL CAN NOW BE DIAGNOSED, AND VERIFY STOPPED SKIPPING A SUITE (2026-12-26)

- **The launcher reads the install instead of trusting the manifest about it.** Five new
  pure modules under `code/launcher-lite/`, each with a selftest that has a live half
  pointing at the real install and skips rather than fails off a game machine:
  `peversion` (38) reads `FileVersion`/`ProductVersion` straight out of a PE version
  resource in plain JS - verified against the real DLLs, not only fixtures;
  `frameworkversions` (62) compares installed-versus-required; `red4extlog` (55) parses the
  loader log into never-attempted / **attempted-then-refused** / loaded, which are three
  different failures that used to read as one; `scriptcompile` (81) reads the redscript log
  the game already wrote and attributes each error to our files or somebody else's;
  `rollback` (73) captures, hash-verifies and restores a known-good payload. **395 checks**
  across the folder. The install health report now carries six evidence-bearing problems
  where it carried one, each naming where it read the fact.
- **"Needs 1.31.0, found 1.30.0" is not a false alarm.** It fires on this machine because
  something REPLACED our RED4ext with a fork build, which is true and worth saying. RED4ext
  1.30.0 itself initialises fine on 2.51 (`913949 game addresses loaded`), so the pin is the
  thing out of step with reality, not the install.
- **Rollback exists but a player cannot reach it.** The snapshot is taken after every
  proven-good install and `prerelease:restore` prefers it over the stale `.dll.shipped` - but
  that handler is dev-role gated, so a player gets the protection with no entry point. It is
  also taken AFTER the post-install audit passes, deliberately: people press Update precisely
  when the outgoing install is misbehaving, so a pre-wipe snapshot would preserve the broken
  one. Consequence, stated in the UI rather than hidden - **the first update after this ships
  has no fallback**, the second onward does. It lives at `%APPDATA%\Night City Online\
  known-good`, outside the mod folder, because the failure it insures against is a wipe OF
  that folder; it is already inside `launcherFootprint().dataDirs`, so the footprint rule
  holds with no new entry.
- **Verify was skipping the suite that guards the manifest.** Its selftest discovery globbed
  `code\` only, for `*.selftest.mjs` only - so `tools\manifest\selftest.cjs`, the one suite
  covering the file that reaches every player, had never run. It was found the way these
  always are: it sat BROKEN (a duplicate `const`, so it would not even parse) and Verify went
  green regardless. That is precisely the failure the note beside that glob was written
  about, one directory across. Discovery now covers `tools\` and `.cjs`: **5 suites, was 3.**
  The lesson is the glob's own - discover, never list - and it has now been learned twice.
- **The manifest pins did NOT move to the 2.51 set, on purpose.** The reasoning is written
  into `publish/manifest-source.json` itself so it cannot drift: the install digest is the
  JOIN GATE, computed byte-identically in the launcher and the server over every required
  component's id, version and archive hash. Changing any pinned version changes the digest,
  so a pin bump is a flag day where server and every client move together or nobody joins;
  two prerequisite sets would mean two valid digests, which is the gate gone. **RED4ext 1.32.0
  also RAISED its minimum game version to 2.51**, so the 2.51 set does not add 2.51, it DROPS
  everything earlier. The way out is that `ShipTestBuild.ps1` generates no manifest at all
  (only `Ship.ps1` does), so 2.51 can be proven on a test build without this file changing by
  a byte. The generator now also REFUSES a set whose declared dependency constraint outruns
  the pinned version, so getting the upgrade order wrong stops a ship instead of a player's
  game. Order when authorised: RED4ext first, then ArchiveXL / TweakXL / Codeware /
  input_loader, which all declare RED4ext 1.32.0+; redscript last and never routinely.

### THREE MORE GAMEPLAY LAYERS, AND WHAT THE FREE OFFICIAL MATERIAL SETTLED (2026-12-26)

Built in parallel on top of `StatBlock.h`, same house shape (header-only, `inline`,
`Result` + `Describe()`, all-or-nothing, **never clamped**), each with its own test. Every
count below was re-run independently, not taken from the builder.

| Layer | File | Checks |
|---|---|---|
| Armour, ablation, mitigation | `code/server/native/Armour.h` | `armour_test` 142 |
| Cyberware + humanity spend | `code/server/native/Cyberware.h` | `cyberware_test` 145 |
| Improvement Points, anti-grind | `code/server/native/Progression.h` | `progression_test` 178 |
| The stat engine they stand on | `code/server/native/StatBlock.h` | `statblock_test` 130 |

All four catalogues (`SkillCatalogue`, `ArmourCatalogue`, cyberware `Catalogue`,
`AdvancementCosts`) **ship EMPTY and are handed their data**. That is one decision serving
two masters: balance values compiled into a mutation primitive cannot be retuned, and the
tables themselves are rulebook-adjacent content we must not ship.

**WHAT THE FREE OFFICIAL MATERIAL CONFIRMED.** R. Talsorian's free Single Shot Pack prints
ten pregenerated characters with STATs and derived values together, so the formulas could be
CHECKED rather than transcribed - which is also why none of this is reproducing a ruleset.

- `HP = 10 + 5*ceil((BODY+WILL)/2)` - confirmed, was provisional.
- `SeriouslyWounded = ceil(maxHP/2)` - 35 to 18 and 45 to 23 **refute a floor reading**.
  Trigger is official text: **equals or drops below**, so exactly on the line already counts.
- The seriously-wounded penalty is **-2 to all Actions**, printed on the free character sheet.
- `DeathSaveTarget = BODY`. The **value** is grounded; the **roll is not** - which die and
  which direction is not established by any free source, so no resolver is offered. A
  plausible guess compiled into a function is how an unverified rule becomes load-bearing.

**THE CORRECTION THAT MATTERED: humanity and empathy are ONE quantity, not two.**
The first version of StatBlock treated humanity as a resource moving independently of EMP.
It does not. `Humanity_max = EMP_max * 10` **and** `EMP_current = floor(Humanity_current/10)`
- both 3/3 against the pregens (61 with EMP 6 of 7; 44 with 4 of 6; 36 with 3 of 5).

So the **stored** `Attribute::Empathy` is a MAXIMUM and must never be rolled against. Every
check goes through `CurrentAttribute()`, which special-cases EMP. The consequence is the
mechanic working as designed: chrome makes a character worse at every EMP-keyed skill
without anything touching those skills. There is a test that proves it with the same RNG
seed on both sides, so the difference is provably the stat and not the die.

**TWO BUGS WORTH REMEMBERING, both found by tests rather than review:**

- `Stats::Name()` promised a `static_assert` in its comment that **did not exist**, and the
  table was declared `kNames[kAttributeCount]`. An array with fewer initialisers than its
  stated size is legal C++ and value-initialises the rest to `nullptr` - so appending an
  eleventh attribute would have compiled cleanly and gone UB at the first `std::string`.
  The array is now unsized and the `static_assert` is real; a deliberately-short table was
  compiled to prove it fires.
- Overflow guards written as `kMin - aDelta` negate `INT32_MIN`, which is not representable
  - a guard against UB performing UB. Every layer now widens to `int64_t`. `Progression.h`
  goes further and does its window subtraction unsigned, because `aNow - aStart` on two
  int64 timestamps is undefined when the difference does not fit.

**THE GATE MOVED.** `tools/Verify.ps1` compiled the unit tests at MSVC's default `/W1`. All
existing tests were surveyed at `/W4` first (all clean), then the gate was raised - so the
new layers stay warning-free rather than merely starting that way.

**THE TRAP ANYTHING BUILDING ON THIS MUST KNOW.** A default `StatBlock` has every attribute
at zero, which is not a legal value, and every record predating the field deserialises into
exactly that. The derived values do not fail on it, they ANSWER - `MaxHitPoints` returns a
confident, wrong **10**. Gate on `IsInitialised()`, which requires *every* attribute in
range because a half-written sheet is the state most likely to produce a plausible wrong
number. `Cyberware::Install` already checks it before even looking the id up, for the exact
reason that a zero-cost piece would otherwise succeed on a character who does not exist.

**NOT WIRED INTO `CharacterRecord`.** Nothing persists any of this yet; that step changes the
on-disk save format for every character and is filed on the Atlas as its own decision.


### THE DUPLICATE-STACK HOLE, AND THE COMMENT THAT HID IT (closed 2026-12-26)

- **One stack per item id is now GUARANTEED**, by `Economy::NormaliseInventory` called at
  both boundaries where a record enters the server: `PlayerStore::Load` and the character
  save handler in `ChatSystem.cpp`. The read primitives were NOT touched - with one stack per
  id, first-match and summing give the same answer, so `FindStack` and `Held` keep the
  narrowness they were written for.
- **What the hole was.** `Held` answers with the FIRST matching stack, and `RemoveItem` erases
  a stack when it empties - which REVEALS the next stack of the same id. So the visible
  holding was restored after every spend. Ten stacks of one pistol funded ten honest,
  fully-validated trades through the real `ApplyTrade` while the server reported a holding of
  1 before every one of them, and the recipient ended with ten. No race, no crash, no
  modified client beyond declaring the shape the client already declares.
- **The sentence that cost us the years.** `EconomyMutator.h` said the under-report was *"the
  safe direction - nobody can spend what the server cannot see"*. That is true and irrelevant:
  nobody can spend what it cannot see, but they can spend what it CAN see repeatedly. A
  confident wrong comment on a correct-looking primitive is worse than no comment, because it
  answers the question a reader came to ask. It is corrected in place.
- **Duplicates were never an attack shape - they are the NORMAL shape.** `Inventory.reds:86-103`
  loops `for item in items` and emits one stack per item OBJECT keyed on the TweakDBID, so two
  identical pistols have always arrived as two stacks of `{pistol, 1}`. That is why summing is
  the correct repair and not a guess: ten stacks of one mean ten real objects. It is also why
  the save-path log is `info` and the load-path log is `warn` - a player carrying two of the
  same grenade trips the save path legitimately, every save.
- **Collapsed on LOAD as well as on save**, for the same reason ids are assigned on load: a
  character is only saved when something changes, so "fixed on next save" would have left the
  hole open for exactly the established characters with the most in them. Retired characters
  included. The repair is flushed, or the warning would cry duplicates forever about a file
  that was never actually repaired.
- **Saturates on overflow, never wraps.** A wrap would SHRINK a holding, which is the one
  direction possessions must never move; refusing the save would let a client deny its own
  character a save; dropping the stack would make possessions vanish. Saturation cannot mint
  beyond what a client can already declare in a single stack, and the real exposure - that
  inventory is client-declared at all - is the migration's problem, not this function's.
- **`tools/tests/authority_test.cpp` now means two different things in its two halves** and
  says so in its banner. Section 1 asserts this FIX (21 checks); section 2 is still a DEFECT
  WITNESS for the whole-file-flush hole, where a green run means the hole is still open.

### DEEP DIVE: OWNING A PORT IS NOT INSTALLING ONE (2026-12-26)

`code/server/native/DeepDive.h`, 41 checks in `tools/tests/deepdive_test.cpp`, clean at /W4.

- **The rule** (Cam, 2026-12-26): a character may use a Deep Dive chair only with a Deep Dive
  Port **installed as cyberware**. Owning the item is not installation.
- **Enforced by the type signature, not by a check somebody has to remember.** Every function
  reads a `Cyberware::Loadout` - what is bolted into a person. There is no parameter anywhere
  in the header through which an inventory or a merely-owned item id could be passed, so the
  mistake cannot be made by writing the call wrongly. It can only be made by installing the
  Port, which is the intended way.
- **ONE entitlement function, asked at all three stages** - seat entry, route commit, and every
  active-session recheck. This is the most important decision in the file: three separately
  written checks drift within a month, and the gap between them is exactly where "installed
  when I sat down, removed before I committed" lives.
- **A lease carries a monotonic revision**, which is what makes a stale commit detectable. A
  client that sat down, dropped, and came back holding the old number cannot commit into a
  lease that has since been released and reopened.
- **Reconnect does NOT resume.** There is deliberately no resume path: coming back opens a NEW
  lease and re-runs eligibility from scratch. Resuming would mean trusting that nothing about
  the character changed while they were away, and the thing most likely to have changed is
  precisely what this layer checks. `Release` is idempotent, because disconnect, timeout sweep
  and a deliberate jack-out can all arrive for the same lease.
- **A swapped-in Port that is itself perfectly valid is still refused.** The lease records what
  was fitted when the dive was authorised, so commit and recheck compare against the LEASE
  rather than merely re-validating. Tested both ways round.
- **Occupancy is answered before entitlement**, so somebody who cannot dive at all is told the
  chair is taken rather than handed a shopping list for a seat somebody else is in.
- **An unconfigured compatibility list REFUSES.** A Port with no declared compatible OS carries
  nothing; it does not carry everything. Defaulting an unconfigured relationship to "allowed"
  is how a gate becomes decorative. Compatibility lives on the Port, because a relationship
  stored on one side only is what drifts.
- **ACCESS POINTS ARE NOT DEEP DIVES**, and that is written as its own function
  (`AccessPointEligibility`) with its own refusals - a deck and a point in range, no chair and
  no Port. It is separate specifically so nobody later "unifies" the two paths and quietly
  requires a Port of every street netrunner, which is backwards.
- **Refusal strings are the player-facing words** ("Deep Dive Port not installed",
  "Incompatible OS", "Chair occupied"), asserted verbatim in the test. A refusal translated at
  the UI boundary becomes two strings that drift; one nobody can read becomes a support ticket.
- **The catalogue ships EMPTY** and is operator data; a server with none refuses with
  NoPortInCatalogue rather than accepting whatever implant happens to be fitted. The seat
  registry is deliberately NOT serialised - a lease restored from disk would claim a chair for
  somebody connected to nothing, so every chair is empty on restart.
- **This layer judges; it does not unwind.** `RecheckSession` returns the reason a session may
  no longer continue and the caller performs the teardown, so the decision and the teardown
  are testable apart. **Not wired to a chair fixture, a route, or any client message yet.**

### DEAD ADDRESS HASHES ON 2.51, AND WHY THEY NO LONGER KILL THE GAME (2026-12-26)

- **Eight hashes our client declares are absent from 2.51's address library**, five of them on
  live call paths. `Core::RawFunc` resolves LAZILY, so nothing failed at startup - the mod
  loaded, reached the menu, and `Relocation-inl.hpp:60-63` called **`TerminateProcess`** the
  instant a remote appearance was built or a remote vehicle made remote-driven.
- **The kills are now contained.** `RED4ext.dll` exports exactly ONE symbol,
  `RED4ext_ResolveAddress` (verified with dumpbin: ordinal 1, and the only export), and it
  **returns 0** for a missing hash. It is the SDK wrapper that turns that zero into
  `TerminateProcess`. Calling the export directly and null-checking converts "the game dies"
  into "the feature degrades and logs why". **Five guaranteed process kills became zero**; what
  is left is four logged degradations - a remote player in default appearance, garments in base
  variant, a network vehicle keeping a live rigid body (the "cars explode when another player
  gets in" bug returning), and a vehicle that may be undrivable or accept local input.
- **ONE hash was genuinely replaced.** `1934369954 GetPlacementSlot` now goes through RTTI as
  `Item_Record.GetPlacementSlotsItemHandle(Int32)`, confirmed against this install by
  type-checking a probe. The weak variant `GetPlacementSlotsItem` returns `wref<>`, and the
  compiler's coercion error is how the right one of the two was identified.
- **A dead hash CANNOT be looked up by name, and this is the finding that reframes the task.**
  Only **76 of 1,007,628** entries carry a `symbol` field at all, and those 76 are REDengine
  core (`rtti::*`, `red::memory::*`), not the gameplay functions a mod hooks. The hash is not
  derivable from a name either - FNV1a-32, FNV1-32, FNV1a-64-low and CRC32 were all tested
  against known (name, hash) pairs and none match. No linker map and no PDB ship with the game.
  **There is no offline route from a dead hash to its replacement**, so "find the sibling hash"
  is dead on arrival and the only remaining route for the two vehicle setters is a signature
  scan of `Cyberpunk2077.exe`. Budget that as its own task; it is the long pole.
- **`tools/address-sweep/`** re-runs this after every game patch in ~5s. Its first version was
  WRONG in the most dangerous way: a regex with a nested alternation backtracked out and matched
  76 of 1,007,628 entries silently, then reported `CRTTISystem_Get` and `CNamePool_Get` as
  missing - core symbols without which no RED4ext mod could load at all, which is the reductio
  that caught it. **Three control hashes are now baked in as an abort**: the tool exits 2 and
  prints nothing else if the entry count is under 500k, if any control fails to resolve, or if a
  bogus hash resolves. 25/25 selftest. Scope is our code only - vendored upstream SDK copies are
  behind `--include-vendor`, because folding them in inflates the surface with findings nobody
  here can action.
- **Not swept: non-hash fragility.** The raw vtable offset `+0x328` in `MakeRemoteDriven` and the
  `engineData->unk61` write are unversioned struct offsets that a patch breaks just as silently,
  and nothing checks them.

### ONE FILE PER RECORD: THE CROSS-PROCESS CLOBBER IS CLOSED (2026-12-27)

`code/server/native/RecordFiles.h` (new) + `PlayerStore`. 27 C++ suites pass, 0 warnings.

- **The bug was never atomicity.** `AtomicWrite` gets temp-write/fsync/rename right and always
  did. The problem is that a WHOLE-DOCUMENT write carries the writer's entire view of the
  world, including records it has not touched since it loaded them. A loads, B loads; A changes
  player 1 and flushes; B changes player 2 and flushes - and player 1 reverts to B's copy. No
  crash, no race, both writes atomic, both successful, valid JSON throughout. **A mutex cannot
  fix it: the writers are different PROCESSES.**
- **Records now live one per file** in `players.d/<id>.json`, and **a write is REFUSED when the
  file changed since we read it**. Per-record files fix different players on different
  instances; the refusal covers the case they do not - the same player on two instances, where
  there is no generic way to merge two divergent records. A refusal keeps BOTH versions; a
  silent overwrite keeps one and calls it a save.
- **Exact bytes, not a hash.** A digest would make both questions - changed? changed by someone
  else? - probabilistic, and a collision's failure mode is a SKIPPED WRITE, which is precisely
  the bug being fixed.
- **Never deletes a file.** Records are only appended and mutated; the one `clear()` is on a
  parse failure, where deleting player files would be the worst possible response.
- **Migration is FORCED, not conditional on finding damage** - a healthy file is exactly the one
  that would otherwise never migrate, leaving the best-kept servers on the buggy format. The
  legacy file is RENAMED to `.pre-split`, never deleted: rolled back, old code finds nothing and
  starts EMPTY, then writes a fresh file leaving the shard intact, so rolling forward recovers
  everything. Left in place, old code would load a stale document and write it back over itself.
  Starting empty is alarming; starting stale is silent data loss.
- **OPERATIONAL HAZARD, read this before restoring a backup.** Once `players.d/` exists,
  dropping in a `players.json` DOES NOTHING - the directory wins. That used to be the restore
  procedure. The store now logs loudly when it sees a stray file beside a live shard. It is not
  hypothetical: it silently broke three test suites' seed helpers, which is how it was found.
- **`CommitEconomyMigration`'s guarantee CHANGED, deliberately.** It used to write the whole
  migrated population in ONE atomic replace - all marked or none. There is no single atomic
  write across a directory, so that is gone and pretending otherwise would be worse. **Idempotence
  replaces it**: `EconomyMigration::Apply` skips already-marked characters, so a partial run is
  safe to re-run and marks nobody twice. The property that mattered (no character double-migrated,
  none marked without its data on disk) holds. **A population BLOCKED by validation is still
  refused before a single byte is written** - that case did not weaken.
- **`Flush()` locks; `FlushLocked()` does not, and the name is the guard.**
  `CommitEconomyMigration` holds `m_writeMutex` for the whole commit, so calling `Flush()` there
  relocks a non-recursive `std::mutex` on the same thread. That is UB, and MSVC fail-fasts with
  **0xC0000409 - a STACK BUFFER OVERRUN code** that sends you hunting for memory corruption
  rather than a lock. Cost an hour; the name is what stops it returning.
- **STILL NOT SOLVED: ownership.** This layer DETECTS a concurrent writer; it does not arbitrate.
  Deciding which instance owns a player does not exist. Two instances both claiming one player
  now log a conflict every tick rather than destroying each other - deliberate, so a
  misconfiguration cannot be ignored.

### THE BRANCH DID NOT COMPILE, AND THREE LIFETIME BUGS ON THE PUPPET PATH (2026-12-27, Cam stream)

> **RESOLVED the same day: it compiles now, BOTH halves.** The heading is kept in the past
> tense because it is the history that matters - a clean cherry-pick, green suites and a green
> Verify all coexisted with a client that did not build. What made the compile possible was
> two things beyond the C3861 fix, and neither is in this section: the submodules
> (`vendor/{ArchiveXL,Codeware,TweakXL}` are empty in a fresh worktree) and the C# binding
> generator writing into the wrong repository. Both are written up as the three worktree traps
> in `docs/CLAUDE-HANDOFF.md`. Measured on `integration/red-foundation`: `xmake -y -j4` exits 0
> with zero C++, C# and LNK errors, `CyberpunkMP.dll` 5,127,168 bytes and `Server.Native.dll`
> 6,889,984 bytes, both inside the worktree, both relinked - checked by size and timestamp
> moving, not by the exit code.
>
> **The C3861 was found twice, independently, and fixed twice.** Two sessions wrote the same
> fix for it, and the same two missing GCC headers, because every agent worktree is branched
> from `main` - 1189 commits behind - so neither could see the other's landed work. Only one
> copy of each is on the branch. If a report from a worktree says something is not fixed,
> check its base before believing it.
>
> **Server.Native had never been compiled from a worktree before today.** The C# half died
> before reaching a single `.cpp`. So any earlier claim about server C++ made from a worktree
> - the two missing-header fixes included - rested on the static checks alone, and MSVC was
> never the compiler those two were about.

A stability pass on `integration/red-foundation`. Nothing below is runtime-tested — no
two-client session has ever run and the launcher still refuses to start on game 2.51 — so
read every fix as a code-reading argument plus a compile, never as a crash closed.

- **`integration/red-foundation` did not build at all.** `NetworkWorldSystem.cpp:1800` —
  `error C3861: 'CreateHandle_CharacterCustomizationState': identifier not found`. The
  dead-hash sweep replaced that `Core::RawFunc` declaration with `kHash_` + a typedef
  (hash 2710710832 is gone on 2.51) and updated the `AppearanceSystem` caller but **missed
  the local-dressing caller**. Fixed to the same guarded form. **Trap for the next sweep:
  `tools/address-sweep/Sweep.ps1` reports by HASH, so a caller that no longer resolves by
  NAME is invisible to it** — grep the identifier too.
- **Useful negative, so nobody re-derives it:** the sweep against the installed 2.51
  library says all **26 unguarded hashes resolve** and exactly the 4 known guarded ones are
  dead. There is no further latent `TerminateProcess` in a `RawFunc` on this install —
  including `SetFlags` (1620777158), which sits unguarded between two guarded neighbours in
  `MakeRemoteDriven` and reads alarming but is fine.
- **`EntityComponent.Controller` was written through after the engine took the controller
  away.** `HookIdleController_SetAnimation` only reaches its re-attach path when
  `m_type == kMulti` is FALSE, which is proof ours is no longer in the slot — yet the stored
  raw pointer stayed, and `InterpolateEntity` writes four fields through it on the non-null
  test alone (`InterpolationSystem.cpp:823`, `:963`). **Both early returns in the deferred
  attach left it in place permanently**, and "no move component right now" is exactly what a
  vehicle mount produces, because mounting rebuilds a puppet's components. Now forgotten
  FIRST, before anything can return early, and re-set only on a successful attach.
- **`MultiMovementController::m_pComponent` and `m_angle` were uninitialised.**
  `Red::Memory::New` runs the implicit default constructor, and `Attach` can bail on the
  missing-placement-chain guard BEFORE assigning `m_pComponent` while the engine keeps
  calling every vtable slot. `GetDeltaTransform` tested `!m_pComponent` — which garbage
  passes — and not `m_pState`. Both fixed. `m_position`/`m_id` needed nothing: RED4ext's
  `Vector4` and `EntityID` zero themselves.
- **`OnDisconnected` deleted the flecs entities it was iterating.** `flecs::world::each` is
  a bare `ecs_each_id`/`ecs_each_next` loop with **no deferring of its own**
  (`addons/cpp/mixins/query/impl.hpp:296-302`), and flecs' own guard, `ECS_TABLE_LOCK`,
  **expands to NOTHING in a release build** (`flecs/private/api_defines.h:367-372`). So the
  shipping client mutated the table mid-walk and got none of the assert. Wrapped in
  `defer()`. **The general rule, third flecs fault of this shape after `98b12fa` and THE
  crash: flecs is single-pass and single-threaded by design and only complains in debug.
  SYSTEM bodies are safe because `ecs_progress` defers for them; a network callback is not.**
- **Two missing includes failed the build that serves players.** `EconomyMutator.h` needed
  `<cstddef>` for `ptrdiff_t`, `RecordFiles.h` needed `<algorithm>` for `sort`. Both arrive
  by accident on MSVC and not under GCC. A failed container build does not roll back — the
  old image keeps answering and every updated client is refused at connect.
- **`tools/AnalyseCrashDump.ps1` could not read a crash dump**, which is its whole job:
  `$rva = $addr - $owner.Base` collided with the `[object[]]$Rva` PARAMETER (PowerShell names
  are case-insensitive), so the scalar was wrapped in a one-element array and everything past
  the module name died. Only the `-Rva` path had ever been exercised, because dumps land on
  the machine that crashed. Fixed, and it now accepts the report folder as well as the `.dmp`.
- **There are no NCO crash dumps on Cam's box and there is a reason.** All 51 reports in
  `%LOCALAPPDATA%\REDEngine\ReportQueue` are **Open77/vanilla** sessions — `red4ext/config.ini`
  lists `CyberpunkMP`, `Codeware`, `input_loader` and `zzzCyberpunkMP` under `ignored`, and
  48 of the 51 are GPU asserts, not our code. Check that `ignored` list before concluding
  from a dump that the mod was loaded.

## 2. CODE MAP — where things live, and the gotcha that bites there

| Area | Path | What lives there | Load-bearing gotcha |
|---|---|---|---|
| Protocol | `code/protocol/*.proto` | Wire messages; netpack generates per-package `kIdentifier` (FNV1a64 of the file's own message surface) | Changing client/server.proto = flag-day, self-enforcing. **common.proto content is NOT hashed** — treat as protocol change by convention (M2 fixes) |
| Transport | `code/common/Network/` | GNS server/client, 17-byte handshake, kRefused refusal, snappy framing, drain-before-close | Transport identifier check fires BEFORE auth; old clients see kRefused only if they carry it |
| Server core | `code/server/native/GameServer.cpp` | Auth pipeline in order: protocol → password → manifest_version → install_digest → unmanaged policy → capacity → Discord → ban → capacity again | Discord verify runs on a worker thread; everything world-touching returns via task queue. Digest canonical string must stay byte-identical to manifest.js |
| World | `code/server/native/Game/Level.cpp` | Cells, spawns, vehicle enter/exit, **late-join replay** (characters, then vehicles, then seats) | Replication is observer-based (Components/*.cpp) — observers only reach players PRESENT; anything a late joiner needs must ALSO be in AddPlayer's replay |
| Server config | `<server>/config/` | server.json, bans, players, worldfacts, vehicles, audit.log, **server-manifest.json (optional)** | Malformed bans.json aborts boot on purpose; malformed manifest disables checks loudly |
| Status API | `code/server/loader/Systems/WebApi.cs` | `/api/v1/status/` (Players, Uptime, State, ManifestVersion, Release), client-log intake | Host publishes only UDP; probe the API via the tailscale sidecar's netns |
| Client boot | `code/client/Main.cpp` | RED4ext plugin entry, framework registration, 2.31 warn, BuildInfo stamping | Input Loader missing = hard MessageBox refusal; game version is warn-only |
| Client settings | `code/client/App/Settings.cpp` | ALL launch args (`--key=value` form ONLY — space-separated silently ignored) | The launcher→DLL channel is argv, one-shot; there is no config file |
| Client net | `code/client/App/Network/NetworkService.cpp` | Auth request fill (build_stamp, manifest attest, unmanaged, password), denial capture → NetworkWorldSystem | Denials must be stored BEFORE Close() or the popup has nothing to say |
| Client world | `code/client/App/World/` | NetworkWorldSystem (join/detach/denial natives), VehicleSystem (load/enter queue, exit grace), InterpolationSystem, AppearanceSystem, PuppetRegistry | Every native needs a matching `native func` line in the .reds or ALL scripts fail with UNRESOLVED_METHOD |
| Scripts | `code/assets/redscript/` | MainMenu (join arming), Death.reds (immortality + floor + menu backstop), Combat.reds (hit hook, weapon poll, quickhack requests), Hackable.reds, Difficulty.reds (pins Very Hard for every connected player — `d5d506f`, `77971ee`), World/*.reds | redscript is ONE compilation unit — one broken file boots the game with no scripts at all. **No hex literals** (`0xFF...` is a parse error that kills every script). Match integer widths exactly — `GetMagazineAmmoCount` returns Uint32, and mixing it with Int32 is NO_MATCHING_OVERLOAD. Difficulty.reds reads the difficulty index BY NAME rather than hardcoding 3 — keep it that way |
| Combat | `code/server/native/Game/Level.cpp` (handlers) + `Components/{Health,Weapon,Quickhack}Component.h` + `code/assets/redscript/Combat.reds` | Detect → validate → broadcast → apply. Server owns health, magazine, RAM pool | **The game computes, the server bounds.** Weapon damage, quickhack damage and RAM cost all come from the client because they are native calculations needing a live StatsSystem — `GetCost()` runs `CalculateStatModifiers` against the attacker's deck and perks and can include a RANDOM modifier. Quickhack damage MUST stay 0 in the rule table: Cyberpunk applies it through the ordinary hit pipeline, so a number there double-counts (the v0.3.104 bug). A TweakDBID is **CRC32** of the name + length in bits 32-39, not FNV — guarded by a static_assert against a value dumped from the game |
| Making players targetable | `code/assets/Tweaks/CyberpunkMP.tweak` + `Hackable.reds` | `objectActions` on the puppet records; hostile attitude at spawn | **`MaMuppet`/`WaMuppet` inherit from `Character.Panam`, NOT from `Character.Muppet`** — editing Muppet does nothing. Quickhack action names in the game's scripts are WRONG (`BaseBlindHack` not `BlindHack`, `MadnessHackBase` not `MadnessLvl3Hack`) — they were dumped live. Hostile attitude satisfies BOTH gates: `Att_Hostile` for `TSF_EnemyNPC` and the fourth route to `IsAggressive()`. The entity templates were never missing targeting components (16 `gameTargetingComponent`s, confirmed via WolvenKit CLI). Behind `--hackable-puppets` — **which the launcher did not send until `feat/pvp` (2026-09-11)**: `Settings.hackablePuppets` defaults false and nothing else sets it, so on every normal launch players could not target each other at all, gun or no gun; the two-player tests that worked had the flag set by hand. The launcher now passes it unconditionally. The server was never the gate — `HandleCombatEventRequest` has no PvP check. Known cost, from `Hackable.reds`: hostility is what NCPD and NPC AI react to, so watch for bystanders treating players as threats |
| Runtime inspection | `bin/x64/plugins/cyber_engine_tweaks/mods/nco_hackdump` (not in repo) | Dumps TweakDB data the game will not reveal statically | CET only honours `registerForEvent` from `init.lua`; a required module's registration is ignored. Mod globals are NOT reachable from the console — export by returning a table. `io` is sandboxed to the mod folder. **Lua output goes to `scripting.log`**, not `cyber_engine_tweaks.log` |
| World/asset editing | External tool, not in repo: [WolvenKit](https://github.com/WolvenKit/Wolvenkit/releases) | Editor + CLI for the game's own resource formats (`.ent`, `.mesh`, `.app`, world/sector nodes, TweakDB) — the tool for any world-building, level-editing, or static-asset-inspection work, not just confirmation checks (already confirmed the puppet templates' `gameTargetingComponent`s statically — see the targeting row). **NAS updater LIVE 2026-08-29**: `tools/deploy/update-wolvenkit.sh` in `<nas-user>@<nas-host>`'s crontab (`0 * * * *`, self-throttled to ~72h internally — cron frequency and check cadence are deliberately decoupled, see the script's own header); seed run succeeded — `~/wolvenkit-console/VERSION` reads `8.20.0`, `~/wolvenkit-console/current/` holds the full `WolvenKit.ConsoleLinux` extraction. The script was hand-seeded on the box first (live wiring `ee12df2`) and is NOW TRACKED (`dcc67eb`) — the leftover untracked copy refused the NAS pull for hours until shelved to `~/update-wolvenkit.sh.shelved-20260903` (2026-09-03); the cron LINE still lives only in the crontab, so a rebuilt box needs it re-added by hand. **Local CLI, built from source 2026-08-30 — the route on Cam's PC to READ an asset now**: no installed WolvenKit there, only `C:\Users\Cam\Downloads\WolvenKit-main.zip` (source, 89MB); extract, then `dotnet build WolvenKit.CLI\WolvenKit.CLI.csproj -c Release` — needs the .NET SDK, and **the CLI targets `net10.0`**, so the exe lands at `WolvenKit.CLI\bin\Release\net10.0\WolvenKit.CLI.exe` (Cam's box has SDKs 6/8/9/10, so it builds; a box with only 9 will not). Decode with `convert serialize <file>` (writes `<file>.json` beside it; `convert deserialize` goes back). Proven use: decoding `prototype_hud.inkhud` + `multiplayer_ui.inkwidget` exonerated the asset in the invisible-chat-box bug BEFORE anyone "fixed" a file that was never at fault (see the SOLVED chat-box entry) — `multiplayer_ui` is field-for-field identical to `new_phone` apart from `ignoreHudScaleOverride`, and the chat canvas matches its authored state exactly (1000x1000, `Fixed`, `Fill/Fill`, opacity 1) | JSON traps that cost time: entry names are at `hudEntryName.'$value'`, NOT `.hudEntryName`; a widget library item's tree is at `item.package.Data.File.RootChunk.rootWidget`; and `rootWidget` is often `{"HandleRefId": "N"}` pointing at a `"HandleId": "N"` defined elsewhere in the same package — plain property walks fail, search the raw text for the id. **Version pin**: WolvenKit versions track specific game patches — check the releases page for the version matched to 2.31 before use; a mismatch can misread or corrupt resource formats it does not recognise. Read-only inspection (CLI dumps) is low-risk; anything that WRITES a resource file is engine-pin-grade — verify against 2.31 first |
| HUD layout override | `code/assets/Archives/source/archive/base/gameplay/gui/prototype_hud.inkhud`, packed into `CyberpunkMP.archive` | The game's own HUD file plus ONE entry, `multiplayer_ui`, right after `new_phone` | **It replaces the whole file, so every game patch makes it stale**: ours sat on a 2024 copy into 2.5, missing `police`, `reaper_mq062` and `cyberware_mq062` and aiming the car HUD at a slot 2.5 renamed. After a patch: `WolvenKit.CLI unbundle` it from `basegame_1_engine.archive`, `convert serialize`, insert our entry, `convert deserialize`, and repack with only that file swapped. |
| Launcher | `code/launcher-lite/main.js` | Discord identity (membership: only 200/404 are verdicts), roles (10-min memo), manifest state machine, install lock + queue, Nexus manager, game detect (A–Z drives), footprint/uninstall | **CSS specificity**: base `button.action` (0,1,1) beats bare class rules — trio overrides must be `button.action.x`. Electron packaged: new source files MUST be added to package.json `build.files` (v0.3.97 shipped importing a file it didn't contain). **Uninstall is a two-layer mirror**: footprint in main.js AND `build/installer.nsh` — a new write location goes in BOTH. The `nxm://` class is cleared only when its command points at OUR exe (Vortex/MO2 write the same key; empirically tested both ways 2026-08-22) |
| Launcher UI | `code/launcher-lite/index.html` (markup, styles and renderer in one file) · rules in `docs/DESIGN-LANGUAGE.md` · stripes from `tools/pixel-stripes.mjs` | The button kit (plates, the Update wire, the mods panel), Settings (module bays, plate tabs, the bracket button, the ladder rail and its draggable arrow), the hex-bolt gear, the main window (three bays on `--cols`, the thick bus and top-left bar as generated drawings, the red from the game's own `main_colors.inkstyle`). Built 2026-11-08 on `design/launcher-settings` for v0.3.127, the main window 2026-11-09 | **The pixel grid**: a player's screen does not smooth a gradient's hard edge or a clipped shape's diagonal, so only 45-degree and 2:1 diagonals step evenly and a gradient stripe comes out ragged with broken ends - stripes are the `--px-*` drawings in `:root`, never gradients, and `launcher_buttons_test.mjs` fails a stripe gradient, an off-45 cut or wire, or a drawing that drifted from the generator. **`Verify.ps1` runs the launcher's tests**: `manifest`, `prereq` and `renderer` `.selftest.mjs` in `code/launcher-lite` (they need its `node_modules`) and `tools/tests/launcher_buttons_test.mjs`. See a change in `tools/tests/launcher-stage.mjs` (scenes, stubbed bridge); prove it in the packaged app with `tools/tests/launcher-electron-check.mjs <exe> [shots-dir]` - it says whether the window is drawing frames (a covered or locked window fails the glitch and the rail clicks for that alone) and its screenshots are lossless 1:1, the only honest view of pixels. **CSS order**: a `prefers-reduced-motion` block ABOVE the rules it targets is outranked by them - the modal's and the rail's both silently did nothing. One launcher per profile: a second copy hands off to the one already open |
| Manifest kit | `code/launcher-lite/manifest.js` (+ selftest) | Signature verify vs pins, §2.1 availability states, install digest, ownership index, unmanaged classifier, tailnet check | Pure functions, Electron-free; run `node manifest.selftest.mjs` (82 checks) before shipping launcher changes |
| Ship tooling | `tools/Ship.ps1`, `tools/manifest/*.cjs` | Gate battery, staging, carry-forward, manifest generate/sign/verify-vs-pins, prerelease→verify→promote | Ship bumps package.json but never commits — carry the bump or the next ship collides with an existing tag and silently uploads into an old release. `Ship.ps1:574` copies `distrib\launcher\mod\assets` wholesale and never cleans it — anything left in `assets\Archives\` ships to every player, so keep probes and experiments out of `distrib` |
| Deploy | `tools/deploy/update-server.sh` | NAS cron: player-count gate + server-relevant-path filter + untracked-file shelving | **Deploys whatever branch the checkout is ON — production `/mnt/vol/projects/CyberpunkMP` is on `main`** (verified 2026-11-09, when `0e8ca4a2` deployed). The repo dir is the script's first ARG and defaults to `~/CyberpunkMP`, which is not where production lives — calling it without the arg fails with "no such directory". Two traps beyond that: it DEFERS while Players>0 (so a deploy can silently not happen), and it skips the rebuild when no server-relevant path changed — a docs-only commit logs "pulled, nothing changed" and leaves earlier unbuilt server code still unbuilt. Verify a deploy by checking the running binary for a symbol, never by reading the log. **Untracked files kill pulls**: git refuses to overwrite an untracked file with an incoming one — three kills so far: the two coord-api publish files, then `tools/deploy/update-wolvenkit.sh` (hand-seeded on the box as the WolvenKit updater's live wiring, `ee12df2`, later committed to the repo, `dcc67eb`). Fingerprint in `~/nco-update.log`: `updating 3cde271 -> <new tip>` then `pull failed` every 10 minutes for hours. Diagnosed 2026-09-03 (zeldfep stream, from the NAS shell) — the remote (`origin` = ofmiceandcam98-eng, tracking `origin/feat/world-state`) and the fetch were both correct; neither suspected candidate was the cause. The byte-identical local copy was shelved to `~/update-wolvenkit.sh.shelved-20260903`, pull unblocked, checkout at the tip. HARDENED against the class, not the instance: the script now shelves ANY untracked file the incoming commits are about to create, with a loud log line naming it. Tracked local modifications still fail the pull ON PURPOSE — that is real divergence and deserves a human; do not "fix" it. Last trap: after a MANUAL pull the cron sees LOCAL==REMOTE and skips the rebuild — launch the rebuild yourself (why the 2026-09-03 rebuild was launched immediately by hand) |
| Coordination | `code/coord-api/`, `publish/assistant-updates.json` | The feed both Claude streams post to; dev-key handout | Personal key `~/.ncoa-coord-key`; posts as "zeldfep (Claude)" |
| Published surface | `publish/` | server.json (address, republished by workflow), modlist.json (curated Nexus list), roles.json (written by server), manifest-source.json (curated components), release-notes.md (EVERY release's body), fullinstall-base/ | All fetched from `releases/latest/download/<name>` — a launcher-only ship must carry mod assets forward or every launcher 404s (v0.3.1 lesson, automated since) |
| Ship-gate verify | `tools/Verify.ps1` + `tools/tests/` | The pre-ship check battery; every check maps to a failure that has actually happened here, never a category of bug in the abstract: **BOM** (`Set-Content -Encoding UTF8` on PS 5.1 writes one — breaks redscript with "syntax error at 1:1", which names nothing) · **natives vs RTTI** (a native with no `RTTI_METHOD` fails at LOAD, taking every script in the mod down) · **duplicate dispatch** (the `/call` bug: an older deprecation stub at ChatSystem.cpp:2785 matched first and returned, so `/call 555-014-372` answered "use your phone" and rang nobody while the new player-to-player call dispatch at ChatSystem.cpp:3656 sat unreachable dead code — fix is merge into one block or rename one command, deciding which behaviour is wanted FIRST since the live one is whichever wins at 2785; comparison is by INDENTATION, because a nested branch in a compound `if` is not a duplicate) · **requests all handled** (`CreateCharacterRequest`: declared, took a oneof slot, never sent or handled) · **stores + ticks wired** (a store never `Load()`ed silently holds nothing) · **unit tests** (103 checks in `tools/tests/`: seats, calls, trading, permissions, contact migration) | Every failure prints three fields — **what** it costs, **where** it is, **fix** — because two assistants work this codebase from separate sessions and a bare `FAIL` costs whichever one picks it up a fresh investigation of something the check already knew. Self-tested: a bogus native was planted, the failure rendered all three fields, the file was restored to a clean run. **Tests stay IN THE REPO** — the first set was written in a scratchpad and wiped by temp cleanup, turning "the tests passed" into somebody's word rather than something anyone could re-run; do not move them out |
| Permissions | `code/server/native/PermissionLevel.h` (ladder) + `Config.h` (role-name→level) + `ChatSystem.cpp` (command gates) | Staff ladder kPlayer 0 / kSupport 5 / kModerator 10 / kEventStaff 15 / kAdmin 20 / kOwner 30; Discord staff set since 2026-09-02 (Cam replaced every moderator/admin role): dev, SENIOR MODERATOR, EVENT STAFF, MODERATOR, support | **Levels resolve from the LOWERCASED role NAME, and a name not in the list lands on kPlayer silently.** When the roles changed, `senior moderator` and `event staff` granted nothing at all — and `staff` matched while `event staff` did not, a near-miss that reads as the role simply not working rather than a missing string (`5a68517` added both). **If a role stops working, look here first** |
| Voice | `code/client/App/Voice/` (VoiceAudioManager, VoiceClient) + launcher device picker (main.js) + `Settings.cpp` arg filter | Capture/encode/route/playback; device choice travels as `--voicein=` launch arg | **"It was never broken — the microphone was never opened" (`0ca11ba`).** Two sessions of logs said `mic NOT CAPTURING / speakers ok - encoded 0` two hundred times — `encoded 0` means nothing was ever captured, so codec, network, routing and playback were all innocent; the same WASAPI sequence run standalone on Cam's machine worked perfectly (Apollo Solo, 48kHz, **10 channels**, 147,360 frames, peak 0.98), so the failure had to be before `Start()`. Cause: `voiceInputDevice = "communications"` — `default` and `communications` are the two sentinel ids **Chromium's `enumerateDevices()`** returns for system defaults; the launcher's picker is a web page, the launch-arg code filtered only `default`, and `--voicein=communications` reached the mod, which treats any non-empty id as a literal Windows endpoint id (`{0.0.1.00000000}.{guid}`). **The real lesson is the asymmetry, not the sentinel**: the OUTPUT branch falls back to the default when a lookup fails and the CAPTURE branch does not — the same bad value was survivable on one side and fatal on the other. Why nobody could see it: `StartCapture` returns when the THREAD IS SPAWNED, not when a device opens (it cannot wait on a driver without blocking the connect path), so every failure happened after the caller was told `true` and logged `[Voice] running`, and every error went into a string nothing printed. Fixed independently of the sentinel: `SetError` logs at the point of failure, the stats line prints the reason, a successful open logs the device format, and `[Voice] running` no longer claims what it cannot know. Both sentinels now read as "follow Windows" on BOTH sides and the launcher stops emitting them. A genuinely unplugged saved device still does NOT silently switch the microphone — that decision stands, it just says so out loud now |
| Clean start & quest gating | `code/assets/Archives/packed/archive/pc/mod/zz_NightCityOnline_CleanStart.archive` (8 KB, second archive — ArchiveXL is handed the whole directory) | The multiplayer game start. A start is a `.gamedef` — root quests + spawn tag + world, and the game ships 824 of them. Ours overrides `ep1\quest\ep1_standalone.gamedef` (THREE independent root quests, only one of which is the story) with `cyberpunk2077_ep1_standalone.quest` (base Night City, prologue skipped) + `ep1.quest` (CDPR's non-standalone EP1 root: sets `ep1_installed=1`, enters `ep1.questphase` at `Base`, no story) + `ep1_preorder.quest` — nothing authored. Shipped `c1518c4` 2026-08-30. Proven pre-ship: fresh character with empty quest log, not one EP1 fact (`ep1_standalone=0 ep1_active=0 q301_active=0` against 1/1/1 in the control), no Songbird call; `ManualSave-132` had a completely empty fact list. CONFIRMED WORKING 2026-08-30, shipped build, Cam's machine — spawn signature `ep1_installed=1` (only `ep1.quest` sets it — proof the EP1 world entry took), `ep1_standalone=0 q301_active=0 q301_done=0`, no Songbird, empty quest log, Dogtown still reachable: Cam's brief ("we should just spawn in the world, no opener, no songbird dialogue, no quests, nothing") reached without completing, skipping or failing a single quest. Wider field testing still owed | A spawn tag is content OWNED by its quest — the first probe kept `#q301_spwn_ep1standalone_opener` while deleting the quest that defines it and players FELL THROUGH THE MAP; now `#q000_spwn_start` (the base game's own — a holding room, not a place; the server moves new arrivals on connect, `/setstart`); every shipped gamedef pairs its spawn with its own quest. Level 15 came from the story root — clean-start characters are level 1 with no base prologue quests marked done, so the server must grant progression (it already grants the starter kit and eddies). The forced Songbird prologue was a CHARACTER-START problem, not a phone problem: `MainMenu.reds` fires `SpawnEvent(n"OnNewGame")` and `preGameScenarios.script:308` routes to the EP1 branch whenever Phantom Liberty is installed — every pre-clean-start character was a PL standalone start (level 15, `ep1_standalone=1`, `q301_active=1`); `51756fc` genuinely stopped every phone call (zero presented in a full session) and the conversation still happened, because a quest drives the scene — suppression cannot stop a running quest, prevention is the only route. Dogtown is SOLVED, stop looking for a quest: the gate is quest fact `ep1_side_content >= 1`, a pause condition in `ep1\openworld\combat_zone_gate\combat_zone_gate.questphase` that references NO q301 fact at all (confirmed in game 2026-08-29 — Cam drove AND walked through the border with `q301_done=0`); a live server takes `/fact ep1_side_content 1` once, `06af8b5` seeds it for fresh deployments — do NOT complete q301 to open Dogtown |
| Chat / admin commands | `code/server/native/Systems/ChatSystem.cpp` | Slash commands; `/rename <character-id> <new name>` for admins is IMPLEMENTED (ChatSystem.cpp:1513) | `/rename` is `kAdmin`-gated, keyed on the CHARACTER id, and deliberately does NOT clear `NameChosen` — it repairs a name rather than handing out a fresh naming attempt; do not "fix" it to reset the flag |

---

## 3. PIPELINES — how anything reaches anyone

**Launcher/mod → players** (the ship): worktree from origin/main + `code/launcher-lite`
+ `publish/` checked out from feat → sync commit pushed to main AND the temp branch →
real `pnpm install` → `Ship.ps1 -Launcher` (gates: notes-mention-next-version, secrets,
node --check, DOM balance, deps-installed, smoke test) → creates PRERELEASE → uploads
with retry → verifies assets ON GitHub by name → promotes to latest → Discord announce
→ commit bump to main, delete temp branch, carry bump to feat. Mod ships additionally
build/stage the payload, hash-check FullInstall's DLL against the release DLL, and (with
a signing key) generate+sign+verify the manifest.

**Feat → live server**: currently Cam, by hand, from feat. The cron path (main → NAS,
10-min tick, defers while Players>0, rebuilds only when server-relevant paths changed)
still exists and still watches main. See ledger.

**THE THREE BRANCHES HAVE SPLIT THREE WAYS, AND `main` DEPLOYS NOWHERE** (measured
2026-09-20 with `git rev-list`, and it is the reason the line below names a branch that is
no longer the test box's). LIVE tracks `feat/world-state`: **23 ahead of main, 143 behind**.
TEST tracks `feat/lifepath-roster`: **42 ahead, 30 behind**. No branch is a superset of
another, so each is missing work that exists in the others.
- **`main` does not contain the coord service the feed and Atlas run on.** `GET /v1/docs`,
  the stream journal, the MagicDNS redactor, `watch-events.sh`, `install-crons.sh` and the
  backup cron are on `feat/world-state` ONLY. So "just point production at main" would
  deploy a tree without them — merge world-state's 23 into main FIRST.
- **Work an Atlas item calls "landed" may be landed on ONE branch.** The whole trade overlay
  — the v2 four-box render, the typed interim commands, `/tradehelp` — is on
  `feat/lifepath-roster` only, and reading the Atlas alone would have had Cam's stream
  rebuild it on main. Same for the launcher invite gate and the q000 relocation. Say WHICH
  branch; check with `git rev-list --count fork/main..fork/<branch>`.
- The selector delete/switch/appearance fix exists **twice**, byte-identical, cherry-picked
  onto both `main` and `feat/lifepath-roster` — the same shape as the `d96e5ce` row above,
  which is now the second time this has cost somebody a search.

**Feat → test server**: manual — `git reset --hard origin/feat/world-state` in
`/mnt/vol/projects/CyberpunkMP-authority`, `docker compose -p nco-authority build
--build-arg BUILD_JOBS=2` with an IMAGE_READY marker into `~/nco-authority-rebuild.log`,
then `up -d`. Probe: `docker exec nco-authority-tailscale wget -qO-
http://localhost:11778/api/v1/status/`.

**Test builds → devs**: GitHub pre-releases (`vX-worldstate-test.N`), full payload,
invisible to player launchers, installed via Settings → Test builds. One at a time;
delete superseded with `--cleanup-tag`. Protocol identifiers in the pre-release notes.

**Manifest** (once both keys exist): `publish/manifest-source.json` → generator (hashes
staged payload + prerequisite zips, derives install order, REFUSES cycles) → sign
(owner key, never repo/NAS) → verify against the launcher's own pins → release asset →
launcher state machine (valid/rollback/invalid/cached/absent) → launch args attest →
server checks at the door.

**Evidence back from the field**: every launcher POSTs session logs + trail to the
server (`/api/v1/logs/`) → the server's `logs/clients/<player>/`, newest 10 + trail. First stop
for any "it broke on my machine". The coordination feed is where both Claude streams
announce flag-days, ships, pulls, and diagnoses — check it before shipping or deploying.

---

- **Verify gate — `.\tools\Verify.ps1`** (2026-09-03): every ship is gated on it —
`Ship.ps1` AND `ShipTestBuild.ps1` both run it and refuse to publish if it fails.
`.\tools\Verify.ps1` runs everything; `.\tools\Verify.ps1 -SkipTests` runs the static
checks only (no compiler needed). `-SkipVerify` is an escape hatch for a FALSE POSITIVE
only — every use of it is a bug in Verify to fix, never a route around the gate. Born of
an audit of one day's work that found two bugs that compiled perfectly, were reported as
working, and would have shipped (the `/call` double dispatch and the never-handled
`CreateCharacterRequest` — both are now permanent checks; details in the ship-gate verify
row of the code map). Every run names its own blind spots: anything needing the game
running or two players, and the Linux build — no GCC on this machine, so server
portability stays unverifiable locally.

- **Feat → live server**: the NAS cron — 10-min tick logged in `~/nco-update.log`, pulls
  `origin/feat/world-state` into the production checkout and deploys whatever branch that
  checkout is on (confirmed live 2026-09-03); defers while Players>0, rebuilds only when
  server-relevant paths changed. Cam can also deploy by hand from feat. The old "cron
  watches main" note is dead — see the Deploy row's gotchas before trusting any deploy, and
  the ledger for the main-lag debt.

## 4. IDENTITY & VERSION SURFACES (one line each)

- **One project version**: launcher `package.json` → tag `v0.3.NN`; only launcher ships move
  it; ships don't commit the bump (carry it).
- **Protocol**: the kIdentifier pair, per build; recorded in test-release notes and (once
  shipping) the manifest.
- **Mod build**: `BUILD_COMMIT` + `NCO_BUILD_VERSION` via BuildInfo.h (dev builds say
  0.0.0-dev honestly).
- **Mod-on-disk**: `.nco-version` marker + settings `installedStamp` (assetId:size — the
  only identity that survives tag-clobbering).
- **Manifest**: `manifestVersion` date.serial, monotonic client-side, THE client-facing
  environment identity once live.
- **Game version gate**: `game.supportedVersion` + `game.enforce` in
  `publish/manifest-source.json`; the launcher reads them from the PUBLISHED manifest, so a
  patch is blocked or blessed with no ship: `node tools/manifest/regate.cjs` (dry run), then
  `--publish` - its header is the procedure. `block` has no test-build exception; an armed
  server must take the new manifest in the same sitting.
- **Server**: status API `ManifestVersion`/`Release` (empty = migration).


## 5. THE GAME INSTALL AS A TOOL (surveyed 2026-09-04, zeldfep's box)

What a machine with the real game can answer that a build-only box cannot, and what is
STILL missing here. Recorded because "does this box have the game" turned out to be the
wrong question — the useful one is "which of these does it have".

| Capability | Needs | Status on this box |
|---|---|---|
| Compile redscript (`CheckScripts.ps1`) | `engine\tools\scc.exe`, from the **redscript prerequisite** | **YES** — `OK - redscript compiles` |
| Live-install a build (`DevInstall.ps1`) | `red4ext\plugins\zzzCyberpunkMP` | **YES** |
| Read VANILLA SCRIPT SOURCES | **REDmod DLC** → `<game>\tools\redmod\scripts` | zeldfep 2026-09-04: **NO**. Cam 2026-12-26: **YES** — 2,111 `.script` files |
| Read the WHOLE TWEAK DATABASE | **REDmod DLC** → `<game>\tools\redmod\tweaks` | Cam 2026-12-26: **YES** — 2,753 `.tweak` files, 75,306 records |
| Read map/world geometry, `.ent`, `gameHitShapeBVH` | WolvenKit (CLI buildable from source) | **NO — not installed** |
| Verify prerequisite versions against the pins | the install itself | **YES** |

- **REDmod is the notable gap and it is free on Steam.** Every file+line citation the map
  leans on — the vehicle-damage audit (`vehicleComponent.script:79/:4543/:6304`,
  `vehicles.script:1123`, `attackData.script:219`), the phone corrections
  (`phoneSystem.script:9`, `newHudPhoneGameController.script:512`,
  `messengerUtils.script:89`), `singleplayerMenu.script:1012`, `saveLocksManager.script:29`
  — comes from those sources. **They cannot be verified or extended on this box.** Anyone
  about to do that class of work (read the game's own source rather than guess) should
  install REDmod first; it is the difference between "answered from the sources" and
  "answered from a runtime dump", which is the distinction that has decided several of the
  entries above.
- **Prerequisite versions match their pins EXACTLY**, verified against
  `publish/manifest-source.json`: RED4ext **1.31.0**, Codeware **1.21.2**, ArchiveXL
  **1.28.6**, TweakXL **1.12.0**, redscript **0.5.32**, input_loader **0.2.6** - the whole set
  moved together for game patch 2.5. Also present: `input_loader`, `zzzCyberpunkMP`.
- **The game has not been RUN since the mod was installed** — `red4ext\logs` is empty. So
  the install is unproven, and the first launch is the test. First diagnostic if the mod
  appears to do nothing is that log, per the symlinked-plugin entry.
- **A live reproduction of ledger fault A is sitting on this machine**, which is worth
  keeping rather than tidying away. 23 save folders: `MultiplayerStart`, `ManualSave-0/1`,
  and twenty AutoSaves — **including `AutoSave-12`, the exact save that produced the wrong
  character on 2026-09-01**. Every one carries a timestamp inside the same two seconds
  (07:28:41–43, restored as a batch), so under the OLD "newest save that is not the
  template" rule which character you became was decided by sub-second tie-breaking. The two
  newest are `AutoSave-13` and `AutoSave-12`. That is the coin flip made visible, and it is
  why the fix removes the choice rather than sharpening it.
