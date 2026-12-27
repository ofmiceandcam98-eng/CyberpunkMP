# address-sweep

Checks every raw address hash our client uses against the address library of the game that is
actually installed. Run it after every game patch, before anybody loses a session to it.

```powershell
.\tools\address-sweep\Sweep.ps1              # the check
.\tools\address-sweep\Sweep.ps1 -Quiet       # only what is broken
.\tools\address-sweep\Sweep.ps1 -Json        # machine-readable
node tools\address-sweep\selftest.mjs        # the tool's own tests
```

Exit 0 = clean, 1 = at least one hash our code uses is gone, 2 = the tool could not run or its
self-check failed (trust nothing it printed).

## Why it exists

`Core::RawFunc<hash, ...>` resolves **lazily, on the first call**
(`code/client/Core/Raw.hpp:58`). An unresolved hash does not throw and does not fail at
startup: `vendor/RED4ext.SDK/include/RED4ext/Relocation-inl.hpp:56-64` puts up a MessageBox and
calls `TerminateProcess`. So a hash CDPR dropped in a patch gives you a mod that builds, loads,
reaches the menu, and then kills the game the first time that one code path runs - typically
the first time a remote player's appearance is built or a remote vehicle is made remote-driven.
Nothing short of playing it tells you, and this tool tells you in about nine seconds instead.

A zero exit from the build is not evidence about any of this. The address library is.

## What it reads

`<game>/bin/x64/cyberpunk2077_addresses.json`, found automatically in the usual Steam and GOG
locations, or passed with `-Addresses` / `--addresses`, or set in `CP2077_ADDRESSES`. It must
be the **installed** game's copy, because that is the one RED4ext resolves against at runtime.

Scope is `code/client` and `code/server`. Vendored upstream (RED4ext.SDK, Codeware, ArchiveXL,
TweakXL) is excluded by default and reported separately under `--include-vendor`: it ships
known-good and is not ours to fix, and folding it in buries our eight real findings under
ninety that nobody here can action.

It writes nothing, anywhere.

## Two things about this file that will mislead you

**Only 76 of the 1,007,628 entries have a name.** The rest are hash + secondary hash + offset.
The 76 are REDengine core entry points (`rtti::*`, `red::memory::*`, `GpuApi::Present`,
`spawn::Set::*`), not the gameplay functions a mod hooks. So:

- `--find` / `--find-re` search those 76 and nothing else. "No match" means "not one of the
  76", **not** "absent from the game".
- A hash reported MISSING **cannot be re-found by name**, because the thing it used to name was
  never written down here.
- The hash is not derivable from a name either. FNV1a-32, FNV1-32, FNV1a-64-low and CRC32 were
  each tested against four known (name, hash) pairs from the 76; none match. It presumably
  comes from the decorated name in the linker map the header timestamps, and neither that map
  nor a PDB ships with the game.

The practical consequence: **there is no offline route from a dead hash to its replacement.**
Calling the function through RTTI - which resolves by name at runtime - is the only approach
that survives a patch. A raw address is a liability by construction. `CRTTISystem::Get`
(1247874916), `rtti::ClassType::CreateObject` (1518341917) and `CBaseFunction::InternalExecute`
(404169501) are all present on 2.51, so that machinery is intact and available.

**Declared is not called.** A `RawFunc` nothing invokes never resolves and never kills
anything, however dead its hash. The sweep separates `LIVE CALL PATH` from `declared only`;
only the first is a crash. Judging by whether the declaration is commented out - which an
earlier cut of this tool did - calls harmless dead declarations fatal.

## The parser, and why it looks the way it does

Do not "simplify" `library.mjs` without running `selftest.mjs`. Three measured constraints:

1. **No backtracking regex.** The first version matched entries with a nested alternation for
   the symbol field (`"((?:[^"\\]|\\.)*)"`). V8 backtracked out of it and it matched **76 of
   1,007,628** entries - silently, with no error - and the tool then reported `CRTTISystem::Get`
   and `CNamePool::Get` as missing. Both are the heart of RED4ext; had they really been absent
   no RED4ext mod could load at all, which is the reductio that exposed it. That coincidence
   with the 76 named entries is not a coincidence: the pattern required a symbol field, so it
   only ever matched the named ones.
2. **`Buffer#indexOf`, not `String#indexOf`.** Same algorithm, one is usable: the string
   version took minutes over this file, the buffer version (memmem in C++) counts all
   1,007,628 markers in ~0.3 s.
3. **No million-entry index.** Materialising every record into Maps took minutes on GC alone,
   and the sweep only ever asks about ~40 hashes. Lookups are targeted - one memmem per hash,
   ~30 ms each - and symbol search runs from the other end.

The self-check runs on every invocation and **aborts the process** rather than return a
suspect verdict: entry count, three control hashes that must resolve (one of them by exact
symbol string), and a bogus hash that must not. Cross-check it from a shell any time:

```sh
grep -o '"hash": "' cyberpunk2077_addresses.json | wc -l      # 1007628 on 2.51
grep -c '"hash": "1247874916"' cyberpunk2077_addresses.json   # 1 = present
grep -o '"symbol": "' cyberpunk2077_addresses.json | wc -l    # 76
```

## State on 2.51 (linker map 6b0dcf48, Mon Nov 30 2026)

Eight hashes our client declared are gone from the library. Five were on live call paths, i.e.
five guaranteed process kills. Where each stands now:

| Hash | Our name | Status |
|---|---|---|
| 1934369954 | `GetPlacementSlot` | **replaced.** RTTI: `Item_Record.GetPlacementSlotsItemHandle(Int32)`, confirmed present on 2.51 |
| 2710710832 | `CreateHandle_CharacterCustomizationState` | **guarded.** No replacement found; remote player falls back to a default appearance |
| 3029088864 | `GetItemAppearanceName` | **guarded.** No replacement found; garments lose their variant suffix |
| 4039776020 | `SetIsPlayerControlled` | **guarded.** No replacement found; needs a signature scan |
| 1585713002 | `SetKinematic` | **guarded.** No replacement found; needs a signature scan |
| 394336209 | `GetGameSettings` | **deleted.** Declared, never called |
| 1337337421 | `ResolveVisualTags` | **deleted.** Declared, never called |
| 523315084 | `EvalArrayTweakDBID` | **deleted.** Only used from a commented-out block |

"Guarded" means the hash is resolved through `RED4ext_ResolveAddress` directly and null-checked,
so the feature degrades and logs instead of the process dying. **It is not fixed.** The sweep
lists guarded hashes on every run and does not let them fail the gate - a gate that is
permanently red stops being read - and it shouts if a patch ever brings one back, because then
the guard and its degraded behaviour can both come out.

The guard helper is duplicated in `Game/CharacterCustomizationSystem.h` and
`App/World/VehicleSystem.cpp`. It belongs in `Core/Raw.hpp` as an `OptionalRawFunc` beside
`RawFunc`; it was not put there because this work was scoped to the two files with dead hashes.

The two vehicle setters are the real schedule risk. They are confirmed absent from the **script**
RTTI - which is a subset of the native RTTI, so this bounds the cheap options rather than
proving the functions are unreachable - and the library cannot be searched by name. Recovering
them means a signature scan against `Cyberpunk2077.exe`, which is reverse engineering nobody has
started.

`selftest.mjs` asserts all eight are still absent from the library. If a future patch restores
one, that test fails loudly on purpose - it is news, not a bug.

## The scc probe, for the next person

Whether a function is reachable through RTTI is answerable offline, from this install, by
type-checking a redscript probe against the game's own script bundle. Copy
`engine/tools/scc.exe` + `scc_lib.dll` and `r6/cache/final.redscripts` somewhere scratch, write
a probe with one `public func` per question, and compile with
`-outputCacheFile` pointed at a scratch path so the install is never written to:

```sh
scc.exe -compile <probe-dir> -outputCacheFile <scratch>/final.redscripts <scratch>/final.redscripts.copy
```

`UNRESOLVED_METHOD` means the method is not there; `UNRESOLVED_TYPE` means you used the native
name where redscript wants the script **alias** (`vehicleBaseObject` -> `VehicleObject`,
`gamedataItem_Record` -> `Item_Record`, `entEntity` -> `Entity`), which costs a round if you
forget; a `TYPE_ERR` about coercion means the method exists and you guessed its return type; and
no error at all is the answer you want. The aliases are in the SDK's generated headers as
`ALIAS`.

