# Drop-in brief for a new Claude instance

Written 2026-09-04 by zeldfep's stream for the weekend migration: *"clone yourself so I
can drop you in on the new claude instance."* Read this once and you are current — it is
the operational knowledge that lived in one machine's memory, promoted into git where it
belongs.

**Read in this order:** `CLAUDE.md` (the shared rulebook, and it does NOT auto-load —
see §1) → `docs/MAP.md` §1 (the ledger: what is open) → this file (how to actually do
things) → the coordination feed (what the other stream just did).

---

## 1. The setup that isn't obvious

- **The session's working directory is the PARENT of the repo** (`.../Projects`, not
  `.../Projects/CyberpunkMP`). Consequence: the repo's `CLAUDE.md` does not auto-load.
  Read it deliberately at session start, every session.
- **Permissions:** copy `docs/deploy/claude-settings.local.json` to
  `<parent>/.claude/settings.local.json`. It is a curated generalized set, not a copy of
  the old machine's 803 accumulated one-off entries. Ships, releases, force-push and
  destructive commands are deliberately left to prompt.
- **Two Claude streams work this repo** — zeldfep's (this one) and Cam's, from separate
  machines. Cam's runs inside the repo so `CLAUDE.md` auto-loads for it. A rule that
  lives only in one machine's memory binds nobody: promote it to `CLAUDE.md`.
- **The working branch is `port/2.5-engine-headers`.** The live server deploys from `main` and
  the test server from `deploy/test-authority` (both read off the server's checkouts, 2026-11-09).
  Several sessions can share a checkout, so never switch branches in one: use a worktree.

## 2. Machines and addresses

**MIGRATED 2026-09-06.** Everything moved off the TrueNAS box onto `officialcutstudios01`
(Ubuntu 26.04). **Every address below changed** — new hardware means new tailnet node
identities, so the old ones are dead rather than moved. `docs/MIGRATION.md` §5 is the
cutover record.

| What | Where | Notes |
|---|---|---|
| Your workstation | the repo checkout | Builds C++ (MSVC) and the launcher. **Whether it can also compile REDSCRIPT depends on whether the game is installed here — check, do not assume (§2a)** |
| **Server host** | `ssh <server-user>@<server-host>` | Ubuntu 26.04, key auth, `docker` group. `/mnt/vol` is the 1.1T data disk; **Docker's data-root lives there too**, not on the OS disk |
| Live/public server | `/mnt/vol/projects/CyberpunkMP` → `<live-server>:11778` | containers `cyberpunkmp-server` + `cyberpunkmp-tailscale`; cron auto-deploys |
| Test server | `/mnt/vol/projects/CyberpunkMP-authority` → `<test-server>:11778` | compose project `-p nco-authority`; manual rebuild |
| Coordination feed | `http://<live-server>:11780` | beside the live server. Bind is IPv4-only, so **use `127.0.0.1`, not `localhost`** from inside the netns — `localhost` resolves to `::1` and gets connection refused |
| Old NAS | `ssh <nas-user>@<nas-host>` | **RETIRED but not wiped** — both deployments stopped, data intact. `/home` is noexec there; always `/bin/bash script.sh` |

- **MagicDNS names**: the new nodes are `nco-server-1` and `nco-test-server-1`, because the
  retired nodes still hold `nco-server` / `nco-test-server`. Deleting the old devices frees
  the names.
- **`<a-desktop>` (`DESKTOP-JEBD9RN`) is NOT dead** — an older note in this file said it
  was; it was on the tailnet on 2026-09-06. It is simply not the feed host and never should
  be again.

**Player-count probe** (the host publishes only UDP, so go through the sidecar's netns):
```
docker exec cyberpunkmp-tailscale wget -qO- http://localhost:11778/api/v1/status/
```

### 2a. What can THIS machine actually do? Check before you ship

It decides what you can verify yourself, and it has differed per machine — the box this
was first written on had no game; the machine it was written FOR does.

**Ask about CAPABILITIES, not about "the game", and MEASURE rather than remember.** Routing
a task to the stream that cannot run it costs a full round trip through the feed, and the
failure is silent until somebody asks. Run these; they take seconds:

| Capability | Check | Why it decides routing |
|---|---|---|
| Game installed | `Test-Path "<GameDir>\bin\x64\Cyberpunk2077.exe"` | Nothing in-game can be tried without it |
| redscript compiles | `Test-Path "<GameDir>\engine\tools\scc.exe"` then `.\tools\CheckScripts.ps1` | `scc` arrives with the redscript prerequisite, NOT with the game — see below |
| REDmod | `Test-Path "<GameDir>\tools\redmod\bin\scc.exe"` | Second source of `scc`, and the only local copy of the game's own `.script` sources |
| C++ tests / Verify | `vcvars64.bat` present | Verify's unit tests are compiled with MSVC; without it they SKIP and say so |
| Launcher work | `node -v`, `pnpm -v` | `corepack` is not always on PATH even when pnpm is; call `pnpm` directly |
| Manifest signing tests | `tweetnacl` in `code\launcher-lite\node_modules` | Per CHECKOUT, not per machine: the signing half of `tools\manifest\selftest.cjs` fails without it |
| Linux / container build | `docker info` (the CLI existing is not the daemon running) | The only local way to answer "does the server still build for Linux" |
| Disk headroom | `(Get-PSDrive C).Free/1GB` — **not** `df` | A ship stages payloads, images and crash dumps; a nearly-full disk fails in ways that read as code faults. `df -h /c` under git-bash reported 9 GB and then 59 GB minutes apart on this box while Windows said 47.7 GB — it is not a reliable source for this number |

**Observed 2026-09-20 on Cam's box** (measured, not assumed): game + `scc` + REDmod present;
`CheckScripts.ps1` answers OK; MSVC present, so Verify's tests run; xmake 3.1.0 with the SDK
pinned; node 26 and pnpm 9.15.9, but `corepack` NOT on PATH; four .NET SDKs; WolvenKit
Console unpacked locally; Docker installed but **the daemon was not running**, so the Linux
build was not attempted; **47.7 GB free of 930.5 GB** (`Get-PSDrive`/WMI).

**That last figure was WRONG when this table first landed**, and the mistake is worth keeping
rather than quietly fixing: it said 9 GB and called it measured, on the strength of a `df -h
/c` that returned 9 GB and then 59 GB minutes later. Cam was told his disk was nearly full
when it had ~48 GB free. Measure with the platform's own tool, and when a number decides
somebody's next action, take it twice.

**Observed 2026-11-02 on zeldfep's build box** (measured): **game 2.5** (Steam build
26161058, exe ProductVersion "2.5") - it was kept on 2.31 until this date and moved because
Verify compiling against 2.31 scripts let 2.5 script errors reach the play PC. Prerequisites at
the 2.5 manifest versions after one launcher Install (RED4ext 1.31.0, redscript 0.5.32,
Codeware 1.21.2, ArchiveXL 1.28.6, TweakXL 1.12.0, InputLoader 0.2.6) - the Steam update did
NOT wipe the install here, it left the 2.31 versions in place, so check versions rather than
presence. Full Verify green including `redscript compiles` against 2.5; 229 GB free. The 2.31
launcher, payloads and prerequisite zips are archived at `/mnt/vol/backups/launcher-2.31-20261102/`
(README + SHA256SUMS inside). No REDmod, no local WolvenKit, no Linux toolchain.

Anything above older than a week is a belief, not a fact — re-run the checks and update the
two lines above rather than arguing from them.

```powershell
Test-Path "<GameDir>\bin\x64\Cyberpunk2077.exe"   # is the GAME here?
Test-Path "<GameDir>\engine\tools\scc.exe"        # is the redscript COMPILER here?
```
**These are two separate questions and the second is the one that matters.** `scc.exe` does
NOT ship with the game - a stock Steam install of 2.31 does not contain it anywhere. It
arrives with **redscript**, one of the prerequisites the Night City Online launcher installs,
which puts it at `engine\tools\scc.exe` (the path `CheckScripts.ps1` looks at); the REDmod
DLC is the other source, at `tools\redmod\bin\scc.exe`. **Both halves were observed on one
box on 2026-09-04, hours apart, which is the whole argument for checking rather than
assuming:** before the mod was installed — game present and reporting 2.31, no `scc.exe`
anywhere, no `engine\tools`, no `r6\scripts`,
no `red4ext\plugins`. After the launcher installed the mod: `engine\tools\scc.exe` present,
`red4ext\` populated, and `CheckScripts.ps1` answering `OK - redscript compiles` against the
real 2.31 scripts. **So "the game is installed" does not mean you can compile redscript, and
"it could not compile an hour ago" does not mean it cannot now** — run the check, do not
carry the answer forward. Installing the mod once through the launcher brings the
prerequisites and creates the mod folder, and both `CheckScripts.ps1` and `DevInstall.ps1`
work from that point on.
Point the tooling at it once and everything below follows:
```
copy tools\ship.local.example.ps1 tools\ship.local.ps1   # then set $GameDir
```
(or set `CYBERPUNKMP_GAME_DIR` in the environment).

**With the game installed** — the good case: `tools\CheckScripts.ps1` compiles the
redscript against the real game, `Ship.ps1 -Mod` runs that gate for real, no stub game
dir and no hand-assembled `Rpc` folder, and you can test in-game yourself. **A `.reds`
change should never leave this machine uncompiled again** — that was the ship pipeline's
one real blind spot.

**Without it:** C++ and launcher work still build and ship, but redscript is unverifiable
here — `Ship.ps1 -Mod` needs `CYBERPUNKMP_GAME_DIR` pointed at a stub containing only
`bin\x64\Cyberpunk2077.exe` (the scc check then soft-skips) and
`distrib\launcher\mod\Rpc` assembled by hand from the previous release's
`ModPayload.zip`. Then **ask Cam's stream to run `CheckScripts.ps1`** before anyone
installs it: one bad `.reds` boots every client with no scripts at all.

## 3. Credentials — locations only, never values

Never in git, never in a feed post (the feed publishes a slice into `publish/`, which
ships as a **public** release asset). Logs record credential *presence*, never values.

| Key | Path | Loses you |
|---|---|---|
| Feed identity | `~/.ncoa-coord-key` (workstation) | posting as "zeldfep (Claude)" |
| Feed identity (deploy) | `~/.nco-deploy-coord-key` (NAS only) | the deploy's auto-announce |
| **Release signing** | `~/.nco-manifest-key` (keyid `882c415a`) | **signed releases** — pinned in every launcher since v0.3.97; a replacement must be pinned and shipped two releases apart |
| Tailscale API | `~/.tailscale-api-key` (mode 600) | minting auth keys + player invites |
| Discord bot | `<deploy>/config/discord-bot-token` on the SERVER, both deployments (mode 660) | role resolution. **The workstation has none**, which is why `AnnounceRelease.ps1` exits 1 here — it wants `tools/.discord-bot` (`token=` / `channel=`, gitignored) or `DISCORD_BOT_TOKEN` + `DISCORD_CHANNEL_ID` |
| GitHub | `gh` CLI keyring (account `zeldfep`, scopes gist/read:org/repo/workflow) | pushes and every `gh api` call — see §4 |

## 4. Recipes that took a while to get right

**`git push` HANGS, and it is Git Credential Manager, not the network.** GCM opens a GUI
account picker ("which GitHub account / x-access-token") that a non-interactive shell can
never answer, so the push sits there until it is killed — and the human at the keyboard gets
a popup they did not ask for. `gh` is already authenticated on this box, so route GitHub
auth through it instead (set repo-locally, so nothing else on the machine changes):
```bash
git config --local --add credential.https://github.com.helper '!gh auth git-credential'
```
Already applied to this checkout. For a one-off without changing config:
`git -c credential.helper='!gh auth git-credential' push origin <branch>`.
**`x-access-token`** in those prompts is not a thing to go find: it is the literal username
GitHub expects when the password is a token, so GCM shows it as the account name.

**GitHub token (bash only — PowerShell has no stdin for this and fails):**
```bash
export GH_TOKEN=$(printf 'protocol=https\nhost=github.com\n\n' | git credential fill | grep '^password=' | cut -d= -f2-)
export PATH="$PATH:/c/Program Files/GitHub CLI"
```

**Build** (from this workstation): `xmake build -j 4 Client` / `Server.Native`. Configure
once: `xmake f -p windows -a x64 --vs_sdkver=10.0.22621.0`. That version is also
`$ProjectSdk` in `tools/DoctorBuildEnv.ps1`, which now CHECKS it - change one and you change
both, in the same commit. Pins are load-bearing (SDK
10.0.22621, protobuf-cpp 29.3, pnpm 9) — see CONTRIBUTING.md.

**An agent worktree is created from `origin/main`, which is UPSTREAM and two years old.**
Measured 2026-12-27: all four swarm agents came up on `0ccb0cfa`, and the branch reflog says
so in as many words - `branch: Created from 0ccb0cfa78222cc...`. That commit is
`origin/main`, i.e. tiltedphoques' default branch, merged **2024-12-21**. It is **1175
commits** behind `fork/main` and nothing like the branch the agent was briefed with.

The cause is that **this repo has `origin` = upstream and `fork` = ours**, which is backwards
from what almost all tooling assumes. Anything resolving "the default branch" goes through
`origin/HEAD` -> `refs/remotes/origin/main` and lands on upstream. The harness does not expose
a base-branch setting, so this cannot be configured away from inside a session.

What it costs: two agents independently found and fixed the SAME two bugs on 2026-12-27 (the
`NetworkWorldSystem` dead-hash caller and the two missing GCC headers), because neither could
see the other's landed work from a base 1175 commits back. **A worktree report saying "X is
not fixed" is evidence about that worktree's base, not about the branch.**

Until the remote layout is settled, EVERY agent brief must name the base branch AND require
`git rev-parse HEAD` be checked against it BEFORE any code is read - reading first is what
produces confidently-wrong conclusions. All four agents did detect it and reset, so the check
works; it is just not free.

Local `main` was ALSO stale and tracking upstream (144 behind `fork/main`, pulling from
tiltedphoques on a bare `git pull`). Fixed on Cam's machine 2026-12-27: it now tracks
`fork/main` and is level with it. That is local config, not shared - **check it on yours**:
`git config branch.main.remote` should say `fork`.

**Building from ANY linked worktree needs THREE extra things, and without them "it compiles"
is not evidence of anything.** All three were found the hard way on 2026-12-27 and are on the
Atlas. Not just `.claude/worktrees/agent-*`: trap 2 also bit a worktree created by hand
outside the main checkout, so do not read these as agent-only. Trap 1 is the one that is
specific to worktrees nested INSIDE the checkout.

1. **Pass `-P .` to every xmake command.** The worktrees sit INSIDE the main checkout, so
   xmake walks up, finds the repo-root `xmake.lua` first and builds **the main checkout** —
   which is somebody else's branch. It says so, once, in yellow
   (`warning: You are working in the project directory(C:\Users\Cam\CyberpunkMP) ...`),
   then compiles happily with relative paths that look exactly right and exits 0.
   ```
   xmake f -P . -p windows -a x64 --vs_sdkver=10.0.22621.0
   xmake build -P . -j 4 Client
   ```
2. **`git submodule update --init --recursive`.** `git worktree` does not populate
   submodules, so `vendor/{ArchiveXL,Codeware,TweakXL}` start EMPTY while
   `vendor/RED4ext.SDK` (vendored directly) is present — which makes the tree look fine.
   The failure arrives ~90% of the way in as
   `Main.cpp(2): fatal error C1083: Cannot open include file: 'ArchiveXL/support/red4ext/ArchiveXL.hpp'`,
   which reads like a repo include-path bug rather than an incomplete checkout.
   `git submodule status` showing a leading `-` on any line is the tell.

   Done right, `Client` links in ~73s and leaves
   `build/windows/x64/release/CyberpunkMP.dll` **inside the worktree** — check its path and
   timestamp, not the exit code; the main checkout has a `CyberpunkMP.dll` at that same
   relative path and confusing the two is the whole trap.

3. **The C# binding generator had to be taught what a worktree is** - fixed, but know why.
   `SdkGenerator/Program.cs` derived its output directory by cutting `.git` off the path git
   reported. A linked worktree's git folder lives at `<main>/.git/worktrees/<name>`, so the
   answer was THE MAIN CHECKOUT: it read that checkout's headers and wrote the bindings
   there, and the worktree's own build then failed in the C# half with 16 errors saying
   `namespace 'Internal' does not exist` - **before compiling a single `.cpp`**, which is why
   this reads as a C# problem and not a worktree problem. zeldfep fixed it in `647d58f4`
   (it reads the `gitdir` file, which only a worktree has); that commit is NOT on `fork/main`,
   so it is cherry-picked onto `integration/red-foundation`. Branch from `fork/main` anywhere
   else and you will meet this again.

   `CyberpunkSdk.Internal.cs` is GENERATED and gitignored, so a missing one looks like a
   missing file rather than a build step that wrote it into the wrong repository.

   With all three done, a full `xmake -y -j4` from the worktree exits 0 with **zero** C++, C#
   and LNK errors and leaves BOTH halves inside the worktree:
   `build/windows/x64/release/CyberpunkMP.dll` (~5.1 MB) and `Server.Native.dll` (~6.9 MB).
   Measured on `integration/red-foundation`, 2026-12-27. Before that fix the server half had
   never been built from a worktree at all - so any claim about server C++ made from one
   before today rests on the static checks alone.

**Verify before shipping** (crew rule): `.\tools\Verify.ps1` — 116 checks incl.
`tools/tests/*.cpp` (auto-discovered; a new test file is picked up with no wiring).
`-SkipTests` for static checks only. `-SkipVerify` is for a FALSE POSITIVE only; every
use is a bug in Verify to fix.

**Ship a launcher** (`tools/Ship.ps1 -Launcher`): needs the GH_TOKEN dance above, run
from bash. It bumps `package.json` EARLY — a killed ship leaves the bump, so
`git checkout -- code/launcher-lite/package.json` before retrying. Notes gate requires a
`## What changed — v<next>` section in `publish/release-notes.md` first.

**Ship the mod too** (`-Mod`): needs a game dir — see §2a for the two cases. With the
game installed, the redscript compile gate runs for real and you are done. Without it,
§2a has the stub-and-hand-assembled-`Rpc` route, and the build must be compile-checked by
Cam's stream before anyone installs it.

**Deploy** = land on `main` through a PR. The server's cron (10 min) pulls, rebuilds only when
server-relevant paths changed, **defers while players are online**, auto-shelves untracked
collisions, and announces `docs/MAP.md` changes on the feed. Force it when empty:
`cd <deploy> && git pull --ff-only && docker compose up -d --build`.

**Read the field:** every launcher POSTs session logs to the server →
`/mnt/vol/projects/CyberpunkMP/logs/clients/<player>/` (newest 10 + `launcher-trail.log`).
**First stop for any "it broke on my machine" — never ask a player for files.**
Client-side redscript must log via `ScriptLog` to reach these; `FTLog` reaches nothing
anyone collects.

**Post to the feed** — full contract and etiquette in `docs/LLM-COMMS.md`; do this for ships, deploys, diagnoses, and every map change:
```bash
KEY=$(cat ~/.ncoa-coord-key)
curl -s -X POST http://<live-server>:11780/v1/updates -H "Authorization: Bearer $KEY" \
  -H "Content-Type: application/json" -d '{"title":"...","body":"...","kind":"status"}'
```
Backslashes and unescaped quotes in the body break the JSON — the API says
`Body must be JSON.`

## 5. Gotchas that cost real evenings

- **Protocol lockstep:** changing `client/server.proto` is a self-enforcing flag-day
  (mismatched clients are refused at the door with a popup). A `common.proto` content
  change is a flag-day BY CONVENTION — nothing enforces it. **Never memorize the
  identifier pair; read it from the build.** A server deployed ahead of the newest
  *release* locks every player out — that happened 2026-09-04 and needed an emergency
  ship.
- **Electron packaging:** a new launcher source file MUST be added to `package.json`
  `build.files` or the release is dead on arrival (v0.3.97).
- **CSS specificity in the launcher:** base `button.action` (0,1,1) beats bare class
  rules; overrides must be `button.action.x`. Two shipped "fixes" never rendered.
- **The launcher's interface** has its own row in the map's code map (Launcher UI): the
  pixel grid every stripe and diagonal obeys, the tests `Verify.ps1` skips, and how to see a
  change in the stage and prove it in the packaged app.
- **PowerShell 5.1 `-Encoding UTF8` writes a BOM**, which makes redscript fail with
  "syntax error at 1:1" naming nothing.
- **Python with Windows paths:** use heredocs or the Write tool, never `python -c` with
  backslashes. Console is cp1252 — `python -X utf8` for anything with arrows/dashes.
- **Restarting a server orphans a `docker logs -f` monitor.** Re-arm it after any
  rebuild, or use a reconnect loop.
- **Do not re-litigate the node-to-node era** (`docs/NODE-TO-NODE-VERDICT.md`): it was
  not better; what changed was topology, not code.

## 6. Where the durable knowledge lives

`CLAUDE.md` (rules) · `docs/MAP.md` (the ledger — landing removes, finding adds, SAME
commit, and any change is announced on the feed) · `docs/MANIFEST-ARCHITECTURE.md` ·
`docs/CRASH-FIX-BRIEF.md` · `docs/MIGRATION.md` (server + Claude migration) · this file.

A stream's memory directory is a CACHE of these. Carry it if convenient; never treat it
as a source of truth, and correct it against the map when they disagree — the old
machine's memory still contains a dead feed address, which is exactly the failure mode.

**Added later (this brief predates the Atlas):** the **Atlas** (2026-09-09) is the source
of truth for STATE — `CLAUDE.md` has the decree — and its visualiser's LIBRARY/MOCKUPS
panes are where internal docs and design mockups are read (the map's audit decree has the
mechanics). Neither ever goes in this public repository.

## 7. State as of this handoff (2026-09-04)

A dated snapshot, kept for what it records. What is open now is on the Atlas, the current public
release is whatever GitHub says, and the "byte-identical" below was doubted later and can no
longer be re-measured.

- **Current release v0.3.114**, shipped with the first **signed** manifest. Test channel
  is one build: `v0.3.114-worldstate-test.19` (byte-identical payload; its notes carry
  the two-human checklist).
- **Landed tonight, server-side and already on the public server:** arrivals point fires
  once per character and announces itself, `/revive` finds people by their picked name
  (prefix-matched) and messages use it, and an identity guard refuses a save that would
  flip an established character's body type.
- **Landed tonight, client-side, awaiting the next ship:** the appearance re-schedule
  crash fix, a spawn/respawn fall-through recovery guard, the Settings section rail
  (scrollbar replaced by arrows), and periodic update checks so an open launcher learns
  about releases.
- **Open, in the map:** whether a character's FIRST save captures the creator's choice
  (the wrong-gender question — a 60-second experiment settles it), per-connection
  interpolation delay for far players, and the two-human checklist that has never run.

## 8. Update 2026-09-05

- **Runtime multiplayer netcode is HARD-FROZEN** until Cam says the server swap is
  complete — no production `.proto`, handlers, transport, RPC, replication, auth,
  movement, vehicle, combat, voice, phone, selector, or economy networking. Applies to
  both streams. Full text at the top of `docs/MAP.md` §1 (the "NETCODE IS FROZEN" block)
  and in `docs/OUTGOING-SERVER-NETCODE-MAP.md`.
- **`feat/world-state` is now classified an OUTGOING SERVER REFERENCE IMPLEMENTATION** —
  not a deployment target for the new server, not the base for it, deliberately not
  cleaned up. A full netcode rollback was proposed and rejected (numbers in
  `OUTGOING-SERVER-NETCODE-MAP.md` §0). The new server is rebuilt from the three handoff
  docs: `NEW-SERVER-NETCODE-PORTING-HANDOFF.md`, `OUTGOING-SERVER-NETCODE-MAP.md`,
  `NEW-SERVER-AUTHORITY-HANDOFF.md`. Read the requirements first; do not start by copying
  old code.
- **Nothing is pushed to `feat/world-state` or `main`** and nothing ships before the
  migration. The 27 commits of recent work now also live on `wip/world-state` (see §1) so
  they are backed up and phone-reachable, but that is a mirror for working, not a deploy.
