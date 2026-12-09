Unofficial build of [CyberpunkMP](https://github.com/tiltedphoques/CyberpunkMP) for **Cyberpunk 2077 patch 2.5**, plus the fixes needed to make it run on that patch. Upstream targets 2.2 and will not start on current game versions.

**⬇ Download:** [NightCityOnline-Setup.exe](https://github.com/ofmiceandcam98-eng/CyberpunkMP/releases/latest/download/NightCityOnline-Setup.exe) — one click, always the newest; the launcher handles the rest.

**Discord — Night City Online:** https://discord.gg/M9NSWsndC7

**Helping out?** Start with [CONTRIBUTING.md](https://github.com/ofmiceandcam98-eng/CyberpunkMP/blob/main/CONTRIBUTING.md) — the build toolchain has load-bearing version pins and a clean checkout of upstream does not compile.

## What changed — v0.3.130

**Launcher only.** The game and the server did not change, and your mod does not need updating.

- **Uninstall and Deep clean now really remove things.** Since August they removed nothing:
  Uninstall left your saved sign-in, your settings and your shortcuts behind, and Deep clean
  ended with "require is not defined". This is the first release where that cleanup actually
  runs on anyone's PC, so if either one removes something it should not have, tell us in Discord.
- **A network hiccup no longer signs you out.** If Discord did not answer when the launcher
  opened - no internet yet after a restart, a timeout, a busy minute at Discord - the launcher
  forgot your sign-in for good. Now it keeps it, tells you Discord is not answering, and signs
  you in by itself as soon as Discord does.
- **Signing in still lasts seven days.** That is how long Discord's sign-in lasts. The launcher
  can now renew it without asking you again, but Discord has to allow that for our application
  first and it does not yet. When it does, nothing new needs installing.
- **GOG installs are found properly, and so is a Steam that is not in its default folder.** The
  launcher asks Windows where they are instead of guessing folder names.
- **Remove mod no longer says "Close Cyberpunk 2077 first" when the game is closed.** A game
  that had crashed could leave it saying that until you restarted the PC.
- **Messages that send you somewhere in Settings now name the right tab.** One of them told
  everybody to paste their Nexus key into a tab only devs can see. The box is under
  Settings > Tools > Nexus Mods account.
- **Testers: the warning on a test build points at the right place.** It said Tools > Test
  builds; they are under Settings > Dev. And anybody on a test build can go back to the public
  release from Settings > Tools > Return to the public release, with or without the dev role.
- **Testers: going back to the public release says why when it fails.** It used to report a
  file it could not write as a download that had failed.
- **Devs and admins: the window grows to fit your extra controls when you sign in**, unless you
  have resized it yourself.

## What changed — v0.3.129

**Launcher only.** The game and the server did not change, and your mod does not need updating.

- **Restart to update now actually restarts.** It used to close the launcher and open an
  installer that sat waiting for someone to click through it. Now it installs quietly and the
  launcher reopens by itself. This update is the last one that arrives the old way, so you may
  see that installer one more time.
- **An old launcher tells you, and you have to update before you can jack in.** It shows your
  version and the new one, and JACK IN stays locked until you press Restart to update. It never
  closes anything you are in the middle of, and if GitHub cannot be reached nobody is locked out.
- **Closing the launcher no longer installs an update in the background.** Reopening it straight
  away could look like a crash.
- **A failed update no longer pretends you are up to date.** If a newer launcher is out and the
  update cannot run, you get the download instead of silence.
- **The mouse wheel on the Settings rail moves the same on every mouse.** On some mice one notch
  jumped straight past the numbers.
- **The blue buttons now use the game's own blue.**

## What changed — v0.3.128

**You have to update for this one.** The game and the server changed together, so older
versions can no longer connect.

- **A new character select screen.** New panels and portraits, and your character's stats
  on the right. SELECT now locks in your pick, and pressing it again releases it.
- **You should see your own character.** The world you load into decides your body, and
  every male character was being loaded into a female one, so the look had nowhere to go.
  The launcher now installs a world for each body and uses the one that matches who you
  picked. Seen working on a male character in third person; female characters use the same
  world they always did, and how they look to themselves has not been tested on 2.5.
- **What you are wearing is saved.** Get dressed once and your clothes are on you the next
  time you log in.
- **Other players get your look when they arrive late.** After your first autosave the
  server was losing your look, so anyone joining after that got nothing to draw.
- **A save can no longer shrink your character.** If the world you load into cannot hold
  all your perks, your saved perks stay as they were, and skill levels never go down.
- **The launcher copes with GitHub having a bad minute.** It retries, explains the problem
  in plain words, and falls back to the last release it already checked.
- **Uninstall now removes the multiplayer world saves too.** Your own saves are not touched.

**Still broken on 2.5 - known, and being worked on:**

- **The inventory screen shows the default body**, not yours. Third person is what to trust.
- **Level and street cred come from the world you load into**, not your character, and only
  the perks that world can pay for apply in game. The rest stay saved.
- **Changing your look at a mirror or ripperdoc is not saved yet.**
- **The game crashed once while loading into the city** during testing, out of five entries.
  If it happens to you, try again and tell us on Discord.
- **Voice chat has not been proven on 2.5.** Text chat works.
- **Two extra start-up screens** still appear before the menu. Skip them.

## What changed — v0.3.127

**Night City Online runs on Cyberpunk 2.5.** This is the first release built for the new
patch: connect, pick your character, spawn, drive. It does NOT run on 2.31 any more - the
launcher will tell you if your game is on the wrong version.

- **CONNECT works again on 2.5.** On the 2.5 main menu the game now has a world loaded
  behind it, which made the mod think you were already in the city: it spawned you, then
  the character screen opened on top and released you again, leaving you standing on an
  empty map with nothing to click. CONNECT now always shows your characters first, and
  you enter the city when you press PLAY.
- **Quitting the game while connected no longer crashes it.** This one was older than 2.5 -
  closing the game without disconnecting first ended in a crash on the way out.
- **The server you connect to is up to date again.** The public server had been left on
  older code since September, so recent launcher builds could not talk to it.
- **Your progress is saved on 2.5.** Inventory, money, attributes and perks come back when
  you rejoin.
- **Trading: the eddies offer moves by 1 per press** instead of 500.
- **Update now brings the frameworks with it.** RED4ext and the other five frameworks the
  mod runs on used to change only with a full Install everything, so an old copy could
  survive every Update and crash the game before the mod loaded. Update now checks them
  against this release and replaces any that differ. If yours already match, it leaves
  them alone.

**Still broken on 2.5 - known, and being worked on:**

- **Two parts of saving are not fully proven.** Nobody has tested a respec or level-up yet.
  If your money looks wrong after you rejoin, tell us on Discord.
- **You look like the default character to yourself.** Your saved look is applied but does
  not show on your own body yet. Your look is SAFE on the server - an early 2.5 test build
  was saving the default body over characters, and this release is built so that cannot
  happen. Until this is fixed, changing your look at a mirror or ripperdoc, and the look of
  a brand-new character, are not saved on 2.5.
- **Voice chat has not been proven on 2.5 yet.** It starts up, and the Talk / Emote /
  Disconnect hints show in the city, but nobody has tested two players talking to each
  other on this patch. Text chat works.
- **Two new start-up screens** (the CD PROJEKT RED account prompt and one more) now appear
  before the menu. Skip them; we will make the launcher skip them again.

**The launcher, redrawn** - same buttons, same places:

- **New buttons.** JACK IN, Verify and the mods panel lift when you point at them, sink when
  you press and flicker once on a click; Tab shows a clear ring.
- **Update stands in your path**, right above JACK IN, and shows each step while it works.
- **Settings, reorganised.** Tools are grouped into numbered sections, the tabs stay put, the
  keyboard stays inside until Escape or Done, and Uninstall the launcher is on the Remove tab.
- **The rail is a gauge.** Drag its striped arrow to scroll, click a number to jump, or use
  the wheel over it.
- **A new Settings gear**, and stripes and slanted edges drawn pixel by pixel, not ragged.
- **The main window, recut.** The three panels are numbered and cut like Settings' sections, the
  lines along the top and bottom are thicker and cleaner, and the red is now the game's own.
- **Smaller fixes:** patch notes keep their paragraphs whole; logging out clears the network
  invite; JACK IN's reason stops pointing at a button you cannot see; your own mods stay
  listed when there are no recommended ones.

## What changed — v0.3.126

A launcher-only release. **No gameplay change** — the mod and the server are untouched,
and the mod still targets game patch 2.31. The Cyberpunk 2.5 release comes next; it is in
testing now.

- **"Install everything" finishes on a fresh install again.** Since v0.3.101 a first-time
  install copied every file and then stopped with *FAILED - manifest is not defined*,
  before it recorded or checked the install - so a mostly-working install looked broken.
  It now runs to the end.
- **Testers: the Update button follows test builds.** On a test build it used to point at
  the public release, which cannot join the test server - so it lit up but could only
  refuse, and it never said when a newer test build was out. It now appears only when a
  newer test build exists, names it, and installs it in one click. If you are not on a
  test build, nothing changes for you.

## What changed — v0.3.125

A launcher-reliability release for the Cyberpunk 2.5 transition, now carrying the
refreshed mod payload for that transition too.

- **The dependency stack is now 2.5-ready.** (Added in the mod refresh of this release.)
  The payload moves to RED4ext 1.31.0, redscript 0.5.32, Codeware 1.21.2, ArchiveXL
  1.28.6, TweakXL 1.12.0 and Input Loader 0.2.6 — the versions built for Cyberpunk 2.5.
  On a 2.5 game the old stack crashed at launch; the new one boots cleanly. The mod's own
  multiplayer code still targets 2.31 while the port is finished, so on 2.5 you will see
  the ordinary menu without CONNECT — the launcher's dialog explains exactly that. This
  update is what makes the rest of the 2.5 port deliverable.
- **The trade overlay takes keyboard input.** Arrow keys move the selection and step the
  eddies offer, Enter activates (confirm always asks for a second press), Backspace
  closes. The typed /tr* commands still work as before. Trading data itself is still in
  development — the overlay shows sample content until that ships.
- **The launcher now tells you when the game updated past the mod.** Cyberpunk 2.5 landed
  on October 22 and every Steam install moved to it automatically — on 2.5 the mod cannot
  load yet, and the game boots to the ordinary Cyberpunk menu with no CONNECT entry. That
  looks exactly like a broken install, and it is not: **it is the game update, there is
  nothing to reinstall.** The launcher now checks your game version before launching and
  says precisely that in a dialog instead of letting you find out from a silent menu. The
  2.5 port is in progress; the launcher will let you straight through again once it ships.
- **Play can no longer be bricked by a ghost of the game.** Windows sometimes keeps an
  exited game in its process list; the launcher used to read that as "Cyberpunk is already
  running" and refuse to launch or install, forever, until a reboot. It now checks whether
  the process is actually alive.

## What changed — v0.3.124

A launcher-reliability release. **No gameplay change** — the mod itself is untouched.

- **Voice push-to-talk now defaults to Y, not V.** V is the game's vehicle-summon key, so a
  fresh install used to summon your car when you tried to talk. If you never picked a key
  yourself in Settings > Voice, you are moved from V to Y once, automatically. A key you
  chose on that page yourself is respected — V included — and is never changed again.
- **"Install everything" no longer silently replaces a test build.** Pressing it while a
  test build was installed used to quietly reinstall the public release over it — the next
  connection to a test server then failed with no hint why. It now refuses and names the
  deliberate routes instead: Tools > Test builds to move between test builds, Restore to
  return to the public release.
- **A leftover developer link can no longer fake a working install.** On developer machines,
  a stale link could leave the game running with no mod at all while the launcher reported a
  successful install. The launcher now says so in red at install time and warns again in its
  trail at launch, instead of reporting success.

## What changed — v0.3.123

Another launcher-reliability release. **No gameplay change** — the mod itself is untouched.

- **Mods zipped with an extra folder now install instead of doing nothing.** A common way
  authors package a mod is to leave a wrapper folder inside the zip (`ModName/archive/pc/
  mod/...`). The launcher used to write that verbatim, so the files landed one level too
  deep where the game never looks — it reported success and the mod did nothing, with no
  error to chase. The launcher now strips a single wrapper folder so the files land where
  the game reads them, or, if an archive contains nothing the game recognises, refuses it
  plainly instead of installing a silent no-op.
- **A good prerequisite is no longer mistaken for a tampered one.** If the release's file
  list had just changed, the launcher could reject a perfectly good bundled prerequisite as
  "not what the manifest approved." It now re-fetches the current list and only refuses if
  that fresh list still disagrees — the same fix already made for the main download.
- **Under the hood:** the checks that decide whether an install is recorded are now covered
  by tests, and a developer's own local files are kept across updates rather than deleted.

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it
**before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.122

This is a launcher-reliability release. **There is no gameplay change** — nothing in the
mod itself moved, so if something in-game has been off, this build does not change it.

- **A failed version stamp no longer disappears in silence.** When the launcher records which
  build is on disk, that write could fail without anything noticing — leaving the launcher and
  the folder disagreeing, and a clean official install reading as "built by hand". If the write
  fails now, it says so in the launcher log, names the file, and tells you it will re-stamp.
- **Installing while you are on a test build is clearer.** For anyone using the Dev test-build
  lane: Update and "install everything" no longer quietly bounce you off a test build, the test
  build shows what it is for in place, and the launcher stops treating a test build as an
  out-of-date release. Removing the test build returns you to the normal update path.
- **A batch of smaller launcher fixes** from a pre-release review — a failed cleanup now reports
  itself instead of failing quietly, a refused install is logged, and a dev-only Tools entry
  opens the coordination board without anyone typing an address.

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it
**before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.121

- **The launcher could refuse a perfectly good update.** It keeps the signed manifest in
  memory for ten minutes. If a release had its files replaced during that window — which
  happened to v0.3.120 — the launcher compared the new download against the older manifest,
  decided the two disagreed and refused to install, saying the download did not match what
  the manifest approved. The download was fine every time. A mismatch now costs a fresh
  check of the manifest before it is allowed to fail, so the safety check keeps all of its
  teeth against a genuinely bad file without crying wolf over a stale note to itself.
- **Installs that quietly did nothing now say why.** Before extracting an update the launcher
  clears out the folders the mod owns. If that clearing failed, nothing recorded it — the
  update went on to fail its own check, the install was not recorded, and you were told to
  remove and reinstall the whole mod with no way to find out what was actually wrong. The
  failure is now written to the launcher log with the reason, the refused install names the
  exact files involved, and when the clearing was the cause the message says so and tells
  you what to close.
- **Dev-role only: a test build no longer reads as an out-of-date mod.** Installing one left
  the launcher permanently insisting the mod was out of date, which greyed out JACK IN — so
  the only way into the game was to start it outside the launcher, which meant no server
  address and no sign-in and a single-player session asking you to /connect by hand. A test
  build now counts as current, the status line names the build you are on instead of a
  release you are not, and Update stays available as the way back.
- **Smaller things in Settings.** The section rail down the right-hand side now lights the
  last section when you scroll to the bottom — its number used to lead nowhere — and it
  keeps up when a tab grows past the room the rail has, showing the ends and the part you
  are in. The expand arrow on test-build rows sits centred instead of drifting.

Nothing in the game itself changed in this release. The mod is rebuilt from the same code as
v0.3.120 and behaves identically — this is a launcher-only update.
## What changed — v0.3.120

- **Test builds now say what they are for.** If you have the dev role, the Test builds list in
  Tools used to show one truncated line per build — four rows that all read the same, with no
  way to tell which was which. Each row now opens: click it and you get what the build is
  for, what to look for, and anything knowingly broken in it, with a link to the full notes.
  Nothing changes for anyone without the dev role; players never see that list.

Nothing in the game itself changed in this release. The mod is rebuilt from the same code as
v0.3.119 and behaves identically — this is a launcher-only update, and it is safe to skip if
you do not use test builds.

## What changed — v0.3.119

- **The phone stops ringing when you answer.** A call you picked up, dealt with and hung up
  kept its ringtone playing underneath everything. The call panel came down correctly, which
  is why it looked like the phone was haunted rather than broken: the ringtone is a separate
  system from the on-screen call, and only one of the two was ever being told the call had
  ended. It now goes quiet on answering, on hanging up, and on the other person giving up.
- **A failed install can no longer report itself as a success.** The launcher now checks the
  mod folder against what it just installed, and refuses to record the install if anything is
  missing or left over from an older one. This is the fix for the worst kind of night: a green
  launcher, the right version on screen, and the game quietly running files from three
  releases ago. If it ever happens again it now says so, names the files, and tells you to
  remove and reinstall.

**If your game has been behaving strangely and reinstalling fixed it**, that is what this was.
The launcher could not tell the difference between "installed" and "downloaded".

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it
**before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.118

**If the game was crashing on launch or starting with nothing working, this is the one to get.**

- **The mod can no longer take the game down over a startup setting.** Everything the
  launcher passes at launch — your voice keys, the server address, your name — has a working
  default, so none of it is essential. Reading one of them could still kill the whole process
  before the mod had written a single line of its log, which is why some crashes left nothing
  to send. Now a bad value gets logged and skipped, and you get into the game.
- **Crashes leave evidence again.** The mod writes its first log line the moment it starts, so
  an empty log file is no longer possible. If it does fall over, the last line says how far it
  got. Several crash reports this week arrived as 0-byte files, which is the same as no report.
- **The launcher stops claiming it sent a log when there was nothing to send.** If the mod
  crashed before writing anything, the message now says so instead of pointing at an empty
  file on your Desktop.
- **Two release-pipeline guards, so this class of breakage cannot reach you again.** A build
  is now refused if it contains a script the source does not have, or if any two scripts
  define the same thing. That is what broke v0.3.115 through v0.3.117: a duplicated set of
  interface scripts made the game refuse to compile ANY of the mod, so it started with nothing
  working. Fixed in the payload, and now impossible to publish.

**If you were on v0.3.115, .116 or .117, you were running a mod that could not load.** That is
what the "REDScript compilation has failed" box was, and why the game looked like the mod did
nothing. Update and it is gone.

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it
**before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.117

**Install verification starts working. Nothing you can see, and worth knowing about.**

- **The launcher can now prove your install matches what the server expects.** Every release
  ships a signed list of what a correct installation contains; the launcher checks your files
  against it and the server can check that you checked. That has been shipping since v0.3.114
  and has not actually been running — one entry in the list was missing the fingerprint the
  check needs, so both halves quietly turned themselves off rather than guessing. It is fixed,
  and this is the first release where the check can genuinely run.
- **What this buys you:** a half-finished update or a mod folder that got edited by hand stops
  being something you find out about through strange behaviour hours later. It becomes a
  message at the door telling you to press Verify.
- **It is not switched on at the servers yet.** When it is, you will need to be on the current
  build to join — so relaunch the launcher and let it update before your next session. There
  will be a heads-up in Discord before that happens.

**No gameplay or interface changes in this build.** The settings rail and the visual pass went
out in v0.3.116, and the character, world and money fixes in v0.3.115; both notes are below.

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it
**before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.116

**A settings panel you can actually cross, and a pass over everything that looked slightly off.**

- **Settings navigate by section now, not by row.** The rail on the right used to step through
  every individual setting — Tools was thirteen stops and crossing it meant thirteen presses.
  Tools is now four sections (Connection, Install, This PC, Repair and remove) and Voice is
  three (Devices, Keys and mode, Levels). Click a number to jump straight there, hover it to
  see where it goes. The arrows still step and the wheel still scrolls.
- **The rail reads as part of the game's interface.** Numbered readout with the current
  section marked in hazard yellow, and striped caps at the top and bottom that light up when
  there is nothing further in that direction — so "I am at the end" is something you can see
  rather than something you have to work out.
- **One row moved:** *Uninstall launcher* was sitting in the middle of the maintenance tools,
  between *Launcher folder* and *Verify game files*. It is now last, at the bottom of *Repair
  and remove*, where you would look for it.
- **Text sizes are consistent.** The launcher had twenty-four different font sizes in one
  window, most of them used once. There are seven now. Almost all of it you will not notice;
  what you may notice is that the gear and the close button are finally the same size, and the
  Settings title matches the app title.

**Nothing about gameplay changed in this build.** The character, world and money fixes went out
in v0.3.115 — if you have not played since then, that release note is below and still applies.

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it
**before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.115

**Three things that could make a new character unplayable are fixed.**

- **You no longer get stuck in a featureless box when you make a character.** This was the worst one. A new character was placed into the world before the ground under them finished loading, so they fell through it — and the game's own out-of-bounds recovery dropped them into a holding room with nothing in it. Nothing put them back, so it repeated: fall, recover, fall. The only escape was quitting and rejoining until the timing happened to work. The mod now checks a moment after placing you and puts you back if you have fallen, a few times over, before giving up.
- **Every session now starts in the same world.** The mod needs somewhere to stand while the server tells it who you are, and it used to pick whichever of your Cyberpunk saves was newest — which could be another character, an old test save, or a session from months ago. That is why the world sometimes looked wrong or oddly empty, and why it was different for different people. It now always loads the multiplayer world, every time.
- **The settings panel has arrows instead of a scrollbar.** Sections move one at a time with the buttons on the right; the mouse wheel still works.

**Still being worked on, so you know rather than wonder:**

- **Your face and body may still not be the character you made.** The world the mod loads brings its own character with it, and the server's copy of your appearance has to be applied over the top. When that fails you look like somebody else. Your inventory, money and equipment are unaffected — it is specifically the body.
- **Money does not stick yet, and we now know exactly why.** New characters are granted eddies that never actually reach the game, so the next save writes back what you really have and the grant vanishes. Measured this week rather than guessed at. It is not that your money fails to save — the save is honest, the grant was not. The fix belongs with work already underway.

If you hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it **before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.113

**The chat box is on screen from the moment you spawn.**

- **Chat no longer waits until you get in a car.** It was never hidden — the whole custom HUD was being drawn in the top-left corner, off where you'd never look, and the only thing that ever moved it into place was the animation that plays when you enter a vehicle. Now that positioning happens the moment you connect.
- **This is why some character names came out wrong.** The server asks you to choose your character's name right after you spawn, and a name is chosen only once. People were typing into a box that wasn't on screen — which is how one character ended up named "JulianJulian Vale". An admin command to repair names is coming.

Known and still being worked on: your character's face and body still load from your local save rather than from the server, so you may not look like the character you made. Your inventory, money and equipment are correct — it is specifically the body. Not forgotten, and not a quick fix.

## What changed — v0.3.112

**You must update to play.** The server moved ahead of v0.3.111, so older installs are turned away with "your mod is built against a different protocol". Updating is the fix.

**Two crashes are gone, and a bug that was quietly destroying characters is fixed.**

- **Crashing when you fire a weapon is fixed.** Every shot asked the game a question about what you hit, from whichever background thread the game happened to use — and two of those threads could collide inside the mod's world data at the same instant. It looked random because it *was* random: some sessions died in two seconds, some lasted six minutes. Same cause behind the crash when getting on a bike or into a car.
- **Your character can no longer be overwritten by your singleplayer save.** This is the important one. If you joined, then went back to the main menu and joined again, the game reloaded your own Cyberpunk save — and when you next disconnected, the mod saved *that* character over your real one. Everything you owned was replaced by whatever your singleplayer V was carrying. It has cost at least one character. The mod now refuses to save at all when it cannot be sure the body it is looking at is the one the server gave you: losing a few minutes is recoverable, losing your character is not.
- **You now play as your own character, not the V in your save.** The server has always known what your character looks like — that is why everyone *else* saw you correctly — but it never told your own game, so you walked around as whoever your local save happened to contain. It does now.
- **Quitting saves your character.** Your progress is now written the moment the world starts shutting down — quitting to desktop, quitting to the main menu, or disconnecting — rather than relying on one exit path that not every quit actually takes.
- **Smoother.** The instrumentation added while hunting the crash above has been taken back out, including a check that ran on every single frame.

Nothing is asked of you for any of this. If you still hit a crash, send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it **before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.111

**The join crash is fixed for anyone playing alone, and this build carries the tracing to finish the rest.**

- **Quitting while sitting in a car no longer breaks your next join.** The car stayed in the server's world with nobody driving it, and got handed to the next person who joined — killing their game about a second and a half after they loaded in. Nothing on the server or on disk showed it existed, so it looked like joining was simply broken. The fix landed on the server, so **it already protects you and does not need this update**.
- **Still possible in one narrower case:** if someone disconnects from their car while another player stays online, that car legitimately survives — and can still take out the next person who joins. That one is not fixed yet.
- **This build adds tracing for exactly that case.** If it happens to you, your log now records how far the game got before it died, which is the piece nobody has ever had. Nothing is asked of you — it records itself, no setting to turn on.
- Also fixed: a server build break, and `/character new` now asks before retiring your character (it used to retire it the moment you typed it, even mid-session, which cost a character during testing).

If you crash on joining, please send the log — `tools\CollectCrash.ps1` gathers it in one step. Run it **before** relaunching; relaunching overwrites the evidence.

## What changed — v0.3.110

Launcher only — no game or server changes.

- **Fixed the GitHub-release update path for packaged launchers.** The app now explicitly pins the GitHub release feed for electron-updater and uses the real `checkForUpdatesAndNotify()` flow, so an installed launcher instance can actually update itself from the latest GitHub release instead of only comparing version metadata.
- **Removed the machine-specific default path.** The launcher no longer assumes Cam's Windows profile when no saved install path exists; it resolves generic repo/build locations instead.
- **Added a proper release build script.** `npm run dist:release` publishes the packaged Windows installer through the GitHub update channel.

## What changed — v0.3.109

Launcher only — no game or server changes.

- **Fixed the machine-specific fallback path.** The launcher no longer assumes Cam's Windows profile when no saved install path is present. It now resolves the local repo/build layout generically, so it works on any machine and no longer silently points at the wrong server/game folder.
- **Portable startup path is now reliable.** The fallback logic checks repo/build candidates before using any default, which prevents a broken install when the launcher is opened on a second PC or a fresh checkout.

## What changed — v0.3.114

**Update required.** The protocol moved (new character and phone messages), so older
builds see "YOUR MOD IS BUILT AGAINST A DIFFERENT PROTOCOL" at the door until they take
this update — the launcher does it in one click.

- **Connecting works again.** A world-consistency check added at the end of August was
  refusing every connection ever since. If the server looked permanently unreachable
  lately, this was why — not your setup.
- **Pick who you are.** Character slots with a selector: keep several characters, choose
  at connect, retire one without losing the rest (soft delete). `/character new` still
  asks before retiring anyone.
- **Your phone makes real calls.** Player-to-player calls ring inside the game's own
  phone — `/call`, `/answer`, `/decline`, `/hangup` — and the `/call` command actually
  connects now (an old stub was eating it). Story calls stay blocked; only player calls
  come through.
- **A cleaner main menu.** CONNECT, then choose your character, then PLAY — the
  singleplayer entries are gone from the multiplayer menu, and the pause menu no longer
  pauses the world (it can't — other people are in it) or offers Save/Load.
- **Voice actually captures now** if you'd picked the "Communications" device in
  settings — that choice used to silently record nothing.
- **Money can no longer be confiscated by a respawn.** Earned eddies stopped being
  stripped on spawn; whether they *save* reliably is still being instrumented.
- **Launcher: the mod folder finds itself.** The moment your game is found, Settings
  shows exactly where the mod installs — no more "not installed" with a Browse button.
  Installs and removals are also fully logged now, so a failed install can be diagnosed
  from its own record instead of guesswork.

## What changed — v0.3.108

Launcher only — no game or server changes, nothing to re-test in a session.

- **New: the Checkup.** One automated checklist over everything between double-click and playing — launcher version, game found and writable, mod and its exact version, all six frameworks, Discord and Nexus sign-ins, the Mod Manager Download handler, **which server JACK IN will actually use**, Tailscale, whether the server answers, and whether every installed mod's files are still on disk. It runs by itself at startup and lives in Settings; every failing row says what to do about it. Born from a real evening lost to a launcher that was quietly pointed at the wrong server.
- **Installing any build now replaces the mod instead of merging over it.** Installing an older test build over a newer install used to leave the newer build's script files behind, and scripts whose native half is gone abort the game's ENTIRE script compilation — the game boots, but with no scripts and no multiplayer, blaming three innocent files in a popup. Lived through with test.14; cannot happen again. Logs, config and version markers are untouched.
- **Test-build installs now refuse while the game is running**, the same way updates always have. A locked file mid-swap used to leave a half-installed mod.
- **The mod list stopped saying REQUIRED.** Nothing on the curated list has ever blocked playing, so the badge now says what it means: RECOMMENDED. House rule, now enforced in the tooling too: content mods are helpers — no feature depends on one, and none will ever gate joining.
- **A tampered mod manifest that tries to smuggle a Nexus mod into the join check is now rejected as invalid**, even with a valid signature. Groundwork hardening — no manifest ships yet.

## What changed — v0.3.107

Mostly launcher repairs, all of them things that quietly did the wrong thing.

- **Removing a mod now actually removes it.** It deleted the mod's files but left the mod's own folder sitting in your game directory — which from the outside looks exactly like an uninstall that silently failed. Shared folders and other mods' files are untouched: a folder is only removed when it is genuinely empty.
- **Uninstalling the launcher now leaves nothing behind.** The "Mod Manager Download" handler used to survive an uninstall and keep pointing at a program that no longer existed. It is now cleared on both layers, and only ever ours — a handler another mod manager registered is left alone.
- **A mod that kept refusing to auto-install now installs.** Fast Launch's author recategorised their files, and the automatic installer gave up with "no main file listed" fourteen launches in a row while the same mod installed fine by hand. It now falls back to the full file list.
- **Mod 4198 is off the list.** It turned out to be a second copy of ArchiveXL, which you already have as a prerequisite — installing it wrote over the copy the server pins. The frameworks are now protected from being overwritten by any mod.
- **Half-removed mods can no longer happen by our hand.** Removal refuses to run while the game is open, and if any file resists deletion the mod stays on record so Verify sees it and Remove can be run again.
- **Quickhacks now tell the server which hack you used.** Groundwork for RAM actually being spent — not a change you will feel yet. Until now the server could not identify the hack and declined to charge for it rather than charge for the wrong one.

**Still untested:** player-versus-player combat has never been run with two people in the same fight. If damage, ammo counts or a quickhack look wrong, please say so in the bug channel.

## What changed — v0.3.106

- **Ammunition is now genuinely the server's.** v0.3.105 shipped the whole server side of this — magazine and reserve counts, fire-rate checks, reload validation — and the game never told it anything, so none of it ever ran. Your shots, reloads and weapon switches now actually reach it. A modified game cannot fire on an empty magazine, fire faster than a weapon allows, or refill without reloading.
- **Groundwork for RAM and quickhack cooldowns**, wired the same way. Quickhacks work exactly as they did in v0.3.105; what is new is that the server now hears about them at all. Charging RAM and enforcing cooldowns needs one more piece — identifying *which* hack was used — and until that lands the server declines to charge rather than guess and charge the wrong thing.

Nothing else changes. This is the release that connects work already shipped, so if v0.3.105 felt fine, this will too.

Still not tested with two players.

## What changed — v0.3.105

- **Quickhacks no longer hit twice.** v0.3.104 shipped a bug: Cyberpunk already applies quickhack damage through its ordinary hit pipeline, and the server was adding a second figure of its own on top. Every damaging quickhack did roughly double what it should. The server's damage table is gone — the game's own number is the only one now.
- **RAM is the server's.** Your RAM pool lives on the server and regenerates there, so a modified game cannot refill it or spend what it does not have. What a hack *costs* still comes from your own game, because Cyberpunk computes that from your cyberdeck and perks and no two players pay the same.
- **Hit locations are read from the game**, not invented. Where a shot lands now travels with it, using Cyberpunk's own body-part identity rather than a numbering scheme of our own.
- **Scanning a player shows their name** — it used to show a random NPC name, and a different one depending on who was scanning.
- **Being downed clears your wanted level**, so getting back up no longer feeds you straight back into the fight that put you down.
- **Voice chat playback fix** carried forward from v0.3.104.

**This release and this server move together.** Open the launcher and let it update.

Still not tested with two players — the combat system has never carried a real event between two machines. Expect rough edges and please report them.

## What changed — v0.3.104

**Players can shoot each other.** Until now another player was scenery: you could see them, walk into them, and nothing else. The game itself refused to accept them as a target — you could not aim at one, and a quickhack menu never appeared. That is fixed at the engine level, and combat is built on top of it.

- **You can aim at people, and hit them.** Damage is decided by the server, not by whoever pulled the trigger, so both of you end up agreeing on the result. What your game calculated — armour, resistances, the weapon you were holding — is what gets reported; the server checks it is possible and says what actually happened.
- **You can quickhack other players.** Scan someone and the hack menu is there, the same as for any NPC. Overheat, Short Circuit, Blind, Weapon Glitch, Cripple Movement, Memory Wipe, Ping and the rest.
- **Being hacked is something you can see coming.** The person being hacked gets the game's own "being hacked" warning while the upload runs, and so does anyone nearby — so there is a moment to react instead of an effect arriving out of nowhere.
- **RAM, cooldowns and ammunition are the server's.** Your magazine, your reserve, your RAM and every cooldown live on the server. A modified game cannot mint bullets, fire faster than a weapon allows, reload without reloading, or run free quickhacks.
- **Voice chat actually works now.** v0.3.100 shipped voice that could not be heard by anyone: it asked Windows for a "communications" speaker, and on systems where that is not set — which is most of them — playback stopped one millisecond after starting while everything else looked healthy. It now falls back properly, and a device you chose that is no longer plugged in falls back instead of going silent.
- **Being downed clears your wanted level.** Getting back up used to leave you at whatever heat put you down, standing where it happened, with police still inbound — so you were fed straight back into the same fight until you logged out.
- **Scanning a player shows their name.** It used to show a random NPC name, and a different one depending on who was scanning, because the name your game invented for a nameless character was never replaced by the real one.

**This release and this server move together.** Combat needed a lot of new messages between the game and the server, so older builds are refused with a reason rather than a silent disconnect. Open the launcher and let it update.

Not yet: NPCs still do not fight, and none of the combat above has been through a proper multi-player test — expect rough edges and please report them.

## What changed — v0.3.103

- **The launcher stops telling members to join the Discord they are already in.** A Discord rate limit (HTTP 429) on the membership check was being read as "not a member" — shown live to the person who owns the server. Only Discord's two definitive answers change the verdict now (in the server, or 404 not in it); a rate limit or outage stands on the last definitive answer, exactly like the role lookup has since v0.3.87. The real membership check still happens server-side on connect, where it cannot be patched out.
- **Far fewer Discord calls, so the rate limit stops happening at all.** The role lookup was being refreshed on every mods-list render; it now remembers its answer for ten minutes — the same staleness the role map itself already accepts.
- **The Restart button fix that actually renders this time.** Two shipped "fixes" for the sliced RESTART lettering were valid CSS that lost a specificity fight to the base button rule and never applied. The corrected rule wins the cascade: corner cuts on all four corners, and lettering sized so display scaling can never push it into the diagonals — verified by computed style, not by eye.

## What changed — v0.3.102

- **The Restart button stops eating its own letters.** Under Windows display scaling the server buttons shrink until RESTART crossed its corner cuts and the clip sliced the glyphs. The cut shape stays; the lettering on Start/Restart/Stop now sizes itself so it can never reach the diagonals.
- **"Mod Manager Download did nothing" is diagnosable now.** Every nxm:// hand-off is recorded in the launcher's trail (ids only — the link carries a live key), the launcher logs what Windows actually answered when it claimed the nxm handler at startup, and a failed install of a mod that is not on the server's list finally shows its reason instead of showing nothing — which read exactly like the click being ignored.

## What changed — v0.3.101

- **The launcher is a mod manager now.** A **YOUR MODS** section lists everything you installed that is not on the server's list — any "Mod Manager Download" click lands there — with the same verify, repair and per-file removal the server's mods get. And the new **Add mod** row takes any Cyberpunk mod's Nexus link (or just its number): premium keys install it directly, free accounts get the page opened and one press of Mod Manager Download finishes the job. No second mod manager, ever.
- **Updates land on the right version, not the newest one.** Every install records exactly which file it actually got. Server-listed mods offer an Update only when you are not on the server-approved version; your own mods track Nexus's current main file. One press installs exactly that target.
- **One install at a time, with a real progress bar.** Every way a mod can install — the download queue, a Nexus click, Add mod, a repair, an update — now takes a single turn, and one INSTALLING strip shows the active download: percent and megabytes when Nexus says how big the file is, a sweep while it extracts. The bar cannot show two installs braided together, because two installs can no longer run at once.
- **The Nexus mark lost its red ring.** Grey until a key is held, full colour once one is — the colour is the signal, and a red ring on the healthiest state in the header read as an alert.

## What changed — v0.3.100

**Voice chat.** Hold your talk key and the people around you hear you.

- **Proximity, three ranges.** Whisper carries about six metres, normal speech twenty-five, and yelling sixty — cycle them with your range key (F12 by default). How far each one reaches is decided by the server, not by your game, so nobody can arrange to be heard across the city.
- **Your first word actually arrives.** Everyone starts a word slightly before the key is fully down, so the moment before you press is kept and sent with it. Without that the first syllable is simply gone, which is the thing that makes push-to-talk feel broken in other games.
- **A small indicator, bottom left**, while your microphone is open — because the one moment it has to be unmissable is when you are transmitting and do not realise it.
- **Your launcher settings are used**: the microphone and output you picked, both volumes, and both keybinds. Change them before you press JACK IN.
- **Nothing is transmitted unless you press the key.** Your microphone is opened when you join, so there is no delay when you talk, but audio only leaves your machine while you are holding it.

**This release and this server move together.** Voice needed new messages between the game and the server, which changes what the two expect from each other, so older builds are refused with a reason rather than a silent disconnect. Open the launcher and let it update.

## What changed — v0.3.99

- **Cars stop multiplying.** Getting into a car spawned a second copy of it on top of the first, every time — real vehicles with their own physics, stacked in the same space. The server sends a "load this vehicle" alongside every enter, and nothing was checking whether that car already existed locally. The extra copies were orphaned as well: only the newest one was recorded, so the others could never be moved, entered or cleaned up because no message could name them.
- **Remote players no longer freeze at the point they spawned.** A player who had joined but not yet taken a step was broadcast with a timestamp of zero. Zero is not a time — the receiving game read it as a position report from fifty-seven years ago, anchored to it, and never played anything newer. The result was somebody standing perfectly still at their spawn point while, on their own screen, they were walking around and driving. This is the "I can see them but they never move" that has been reported since remote players first appeared.

Known and not fixed in this build: voice chat still does not transmit, rear seats of four-seaters, and the crash some people hit when entering a car another player is in. Those are being worked on separately.

## What changed — v0.3.98

- **Fixes v0.3.97, which would not open.** That build failed immediately with "A JavaScript error occurred in the main process — Cannot find module 'manifest.js'". The manifest code added in v0.3.97 was imported by the launcher but never included in the packaged application, so it shipped importing a file that was not inside it. **If you are stuck on that error the launcher cannot update itself** — the updater lives inside the launcher that will not start. Download and run the installer from this release manually, once; it will update normally after that.
- **Why the checks missed it.** The launcher's packaging list is an allowlist naming each file individually, and a new source file that nobody adds to it is silently left out. Every existing check passed: the code parses, every dependency is installed, and the start-up test runs against the source folder — where the file exists — rather than the packaged build that ships. Packaging now verifies that every file the launcher imports is actually inside the package.

## What changed — v0.3.97

**The launcher becomes the compatibility authority.** This release and this server move together — older builds are refused with a reason instead of a silent disconnect. Full design: docs/MANIFEST-ARCHITECTURE.md.

- **The server finally tells you WHY it said no.** A denied join used to be a bare disconnect with the reason buried in a log file — "the mod loads but does not connect" was a recurring mystery. Denials are now an on-screen message with the server's own words: wrong protocol, out-of-date installation, wrong password, server full (yes, the player cap is actually enforced now — it never was), banned, or Discord trouble. Manifest denials name the exact version to update to.
- **Every release now carries a signed manifest** — one file stating exactly which mod build, frameworks and files this environment approves, signed with keys that never leave the owners' machines. The launcher verifies your installation against it before Play, refuses a manifest whose signature fails (that's tampering evidence, not an outage), keeps the last good one for offline play, and attests what it verified when the game connects. No manifest published yet = everything behaves exactly as before.
- **Verify now actually verifies.** Installed mods are hash-checked file by file, not just "does a file with that name exist" — corrupted, half-written and game-update-overwritten files are all caught, and a Repair pass re-downloads exactly what failed through the same channel that installed it. New installs record what Nexus actually served, and no install will silently overwrite another mod's files again.
- **Downloads are checked before they touch your game.** Fresh installs and updates verify the payload against the signed manifest before extracting; a bad download is refused with your working install left alone.
- **Mods that leave the server's list get flagged for removal** — by the launcher's own per-file records, never by deleting folders, and never touching anything it didn't install.
- **Dependency order is enforced everywhere** — installing a mod before its framework is refused with the framework's name, on every install path including the browser hand-off.

## What changed — v0.3.96

- **Test your microphone before you play.** Pick your mic in Settings → Voice, press **Test**, and speak — a live meter shows whether Windows can actually hear you. It turns red and tells you to lower your gain if you're clipping, which is the usual problem on an XLR interface. It runs entirely in the launcher: no server, no game, nothing to join first. Your mic is released the moment you stop, change device, or close Settings.
- **Your voice settings are remembered properly now.** Microphone, output device, both volumes, both keybinds and your voice mode all persist. Previously the device dropdowns showed "Press Find devices" again on reopening, which looked like the launcher had forgotten your choice — it now shows what you picked by name until you rescan.
- **Voice range key is F12 by default** (whisper → local → yell), and rebindable like everything else. **Note for Steam users:** Steam's overlay uses F12 for screenshots, so change one of the two or you'll collect screenshots every time you cycle.

## What changed — v0.3.95

**Voice chat groundwork.** Nothing transmits yet — this is the part that has to be right before anything else works, and it's all in **Settings → Voice**.

- **Find your microphone and speakers.** Press Find devices and it lists what Windows actually has — every mic, headset and audio interface, by the name your sound settings use. Separate choices for your microphone and where you hear other players, so voice can go to a headset while the game stays on speakers.
- **Devices that are secretly your own system audio are marked.** Windows lists things like Stereo Mix as if they were microphones; pick one and everyone hears your game and Discord instead of you. They're flagged rather than hidden, in case you actually want one.
- **Set your push-to-talk key by pressing it.** Any key, or a mouse side button. No files to edit. Escape cancels, and left click is refused because binding voice to it makes the game unplayable.
- **Hold to talk, toggle, or open-when-I-speak**, plus microphone and voice chat volume. Volume goes to 200% because a quiet mic on a proper audio interface is normal and you shouldn't have to go change your hardware gain.

These are handed to the game when you press JACK IN, so **change them before launching** — adjusting a slider mid-session won't do anything until next time.

Under the hood this uses Windows' own audio system rather than special-casing brands, so a Focusrite, an Apollo, a USB headset and a laptop mic all work the same way — including hardware nobody's bought yet.

## What changed — v0.3.94

- **Fixes v0.3.93, which would not start.** That build opened with "A JavaScript error occurred in the main process — Cannot find package '7zip-bin'" and went no further. The archive-extraction libraries added in v0.3.91 were listed correctly but never actually installed before the build was packaged, so the launcher shipped importing code that wasn't inside it. If you're stuck on that error, this release is the fix — the updater still works, so reopening should pull it.
- **This can't ship again.** Packaging now refuses outright if any declared dependency is missing from the build machine. Every existing check passed v0.3.93 — the code parsed, every button resolved, and the "does it start?" test was fooled because Windows keeps a crashed Electron app alive behind its error dialog. A missing folder is not ambiguous, so that's what's checked now.

## What changed — v0.3.93

- **Your Nexus account shows in the header, next to Discord.** Whether Nexus is connected decides whether the mod list can install anything, and until now that was only visible if you opened Settings and read a paragraph about API keys — so "Install does nothing" was usually the first anyone heard of it. It now sits beside your Discord account as the second half of one identity row, lit when a key is held. Sign in and sign out from there; the button tries the one-press browser sign-in first and, if Nexus refuses it, opens your API key page and says so rather than failing quietly. (Nexus only allows one-press sign-in for mod managers they've approved — that's their policy, not a bug.)
- **The mod list has real names.** Every row read "Nexus mod 5186". The launcher asks Nexus for names, which needs an API key — so without one, every mod showed as its ID number. Names now come from the list itself and show for everyone, with or without a key.
- **Three mods added**: DLC Call Off, Audioware and RedData. Two entries are still listed by number because their names couldn't be confirmed — they'll get names once someone checks rather than guesses.
- **Find your microphone and speakers**, under Settings → Voice. Press Find devices and it lists what Windows actually has — every mic, headset and audio interface — with separate choices for your microphone and where you hear other players. Devices that are secretly your own system audio (Stereo Mix and friends) are marked as such, because picking one means everyone hears your game and Discord instead of you. Voice itself isn't built yet; this is the part every voice problem starts with, so it comes first.
- **The multiplayer menu is back to how it was.** v0.3.89 quietly changed what MULTIPLAYER does — it signed in and waited for the server before loading. That was groundwork for a character selector that has never actually been run in a live session, and the main menu is the worst possible place to find out something is wrong. It's been taken back out; the work is kept for a test build.

## What changed — v0.3.92

- **RAR mods install now.** v0.3.91 taught the installer .7z - and the very first mod turned out to be a .rar, the one format the bundled extractor genuinely cannot read ("7-Zip exit 2"). RAR now extracts in-memory through a proper unrar engine; same install loop, same per-file record, same uninstall sweep. Third format's the charm.

## What changed — v0.3.91

- **Mod installs read every archive Nexus ships.** The installer only understood .zip, and plenty of Nexus main files are .7z or .rar - so "Direct install" and Mod Manager Download both died with a cryptic "No END header found" (Fast Launch was the live case). A real extractor now handles all three, and a download that's secretly a Nexus sign-in or rate-limit page says so in plain words instead of pretending to be a broken archive.

## What changed — v0.3.90

- **Direct install from Nexus, next to Verify.** One button installs every mod on the server's list that's missing - straight into the game folder, the path this launcher owns end to end. Premium Nexus keys download directly through the API; free accounts get the mod page opened and one press of "Mod Manager Download" lands it here automatically (that button already routes to this launcher). Nexus doesn't allow more automation than this for free accounts - it's their policy, and honoring it is the deal that lets us integrate at all.
- **Uninstall covers these too**: every Nexus mod the launcher installed is recorded file by file, and Uninstall removes them along with everything else. The prerequisite frameworks stay - other mods may depend on them.
- **Test builds carry the whole mod, not just half of it.** Installing a test build swapped `CyberpunkMP.dll` and nothing else - fine for C++ changes, silently useless for script-side ones. It now installs the full payload (DLL, scripts and RPC together), and Restore puts back a matching set. Devs only.

## What changed — v0.3.89

- **Straight to the menu, hardcoded.** No press-any-key, no intro videos: the launcher now installs Fast Launch by itself whenever it's missing and your Nexus key allows it - quietly, never blocking Play. Double-click to MULTIPLAYER is the boot, by policy.

## What changed — v0.3.88

- **Admins stop hand-stretching the window.** The server controls make an admin's right-hand column a full card taller than a player's, and the fixed window height cut it off every session. The window now grows to fit once your role resolves - clamped to your screen, and never overriding a size you set yourself.

## What changed — v0.3.87

- **The server buttons stop vanishing.** A hiccup in the role lookup - an expired Discord token, or fetching the role map mid-release - silently demoted admins to player and hid the server panel ("what happened to my server buttons", twice, live). A failed lookup now stands on your last confirmed level instead of demoting you; only Discord actually answering "no roles" changes anything. Both project owners are also carried on the hardcoded floor now, not just one.

## What changed — v0.3.86

Four things, all needing two people to confirm. None of it has been in a live session yet.

- **You can see each other change clothes.** Appearance only ever reached other players when they spawned, and never again — so someone could change their entire outfit and every other screen kept showing what they arrived in until they rejoined. Your client now notices when your gear changes and tells the server, which passes it on to everyone nearby. Clothing only sends the item list, not your whole face, so it costs almost nothing.
- **No more faceless characters.** Same root cause, worse symptom. If your character spawned before the game had finished building your appearance, everyone else got a blank one — and the fixed version was written to the server seconds later without anyone being told. A save now corrects everyone who is already looking at you.
- **Your car stays where you left it.** Getting out of a vehicle destroyed it a couple of seconds later, and disconnecting destroyed it immediately — so a parked car could evaporate out from under the people standing next to it because its last driver timed out. Cars are now parked instead of deleted: same vehicle, same position, no simulator until somebody gets back in. Getting back in reuses the same car rather than making a second one.
- **The passenger takes the wheel.** When a driver got out of a car with someone still inside, that passenger already inherited responsibility for the vehicle — but stayed sitting in the passenger seat, unable to drive it. They now actually move into the driver's seat. The server picks who gets promoted, so two clients can never disagree and put two people at one wheel.

**Known gap:** nothing cleans up abandoned cars yet, so a long session will slowly accumulate them. That is a deliberate follow-up — the trigger for removing a car should be a real rule, not "the driver got out".
- **The Blackwall interface.** The launcher's new face, pointed by the crew: a red-burning-to-black motif on the header, footer and panel titles (solid bar, diagonal cut, echo dash, circuit trace ending on a node pad), a fading dark-grey ground with depth, notched-corner buttons, bracket-cornered panels, and a bigger NIGHT CITY ONLINE in a proper display face (Orbitron - ships with its license).
- **Settings is tabs now** - one per section (Folders / Tools / Dev / Remove / About), centered and spaced, opening with a boot-up flicker. The scroll wall is gone.
- **Loading looks like loading**: checks-in-progress spin a segmented ring, and JACK IN becomes a moving hazard-tread bar while the game starts. Status dots are square industrial LEDs with a glow when lit.
- **Errors announce themselves**: failures read as /// WARNING /// in hazard yellow followed by the message in red.
- The window is sized to its content (1180x800) and the fallback-launch font policy is fixed so the display face actually loads (the security policy previously blocked all fonts silently).

## What changed — v0.3.85

- **If your launcher grabbed the wrong v0.3.84, this gets you the right one.** Two v0.3.84 builds were published minutes apart tonight; one of them re-broke the fallback-launch fix (arguments wrapped in quotes the game ignores - the "multiplayer dials your own PC" bug). v0.3.85 exists so every launcher, whichever 84 it got, updates to a build where the fix is definitely in. Nothing else changes.

## What changed — v0.3.84

- **Remote players move.** This is the one. You could see another player's body at the spot they spawned and nothing after that, while they were walking around on their end — and every diagnostic said the connection was healthy, because it was. The client held render time in a 32-bit float. Ticks are milliseconds since the epoch, around 1,787,000,000,000, and a float that large can only count in steps of 131,072 — about two minutes. So the 100ms interpolation delay rounded away to nothing, every buffered movement sample compared as "already in the past", and the code that positions the puppet hit a guard and returned without moving anything, every frame, forever. The body stayed where it was last put: its spawn point. Ticks are now kept as whole numbers, and only the differences between them — a few milliseconds — are allowed to be fractional.

  **Please test this with someone.** It is proven on paper and it compiles, but "the arithmetic is right" is not the same as "two people watched each other walk". If remote players still freeze, the log now names which of the three known causes it was.

- **Time no longer stops or slows on the server.** Opening the pause menu froze the world for you while everyone else kept playing, so you came back seconds behind them. The weapon wheel and emote wheel did the same thing through a separate path that had been missed. All three are now inert while you are connected, and unchanged in singleplayer.
- **Quitting saves your character.** Leaving through the pause menu — EXIT GAME or EXIT TO MAIN MENU, which is how people actually leave — never triggered a save, so you could lose up to ninety seconds of shopping and looting. It saves first now. Alt-F4 still cannot be caught; that is what the ninety-second timer is for.
- **The launcher credits Tilted Phoques SRL**, who created CyberpunkMP, in the About panel with a link to the original project. The separators that showed as "Â·" are fixed too.
- **The server keeps a ledger.** Money transfers and any character save whose balance disagrees with the server's are now recorded to `config/audit.log`. Nothing changes for players — this is the groundwork for making money properly server-owned, and the first thing that can actually show where the "my eddies went back to an old number" bug happens.
- **The EACCES fallback launch delivers your connection settings.** When Windows refuses the direct game start and the launcher retries through the shell (added in v0.3.79), it was wrapping every argument in quotes the game's parser doesn't strip - so the game launched fine but ignored ALL of them, connected to your own PC, and looked exactly like "not launched from the launcher". Six sessions of one tester's night, fully explained by his new launch trail in one read. Verified with a live probe before shipping.

## What changed — v0.3.83

- **The launcher keeps a trail of its own actions** - JACK IN pressed, every launch check's verdict, what was passed to the game (credentials never written, presence only), and the game's exit code - and ships it to the server with the client logs, including when a launch is refused. "The button does nothing" is now a thing we read, not a thing we debate.

## What changed — v0.3.82

- **JACK IN refuses to launch a Steam copy while Steam is closed.** A Steam game started without Steam restarts itself and silently drops the multiplayer connection settings - the game runs, but it dials your own PC instead of the server, forever. Five identical sessions from one player tonight. Now the launcher says "Start Steam first" instead of letting it happen.

## What changed — v0.3.81

- **THE FOOTPRINT RULE: uninstall now removes everything.** The launcher program, its Windows "Apps" entry, every data folder it has ever used (settings, sign-in, keys - old versions' folders included), updater caches, shortcuts, Desktop crash-log copies, dead registry entries from older installs, and the multiplayer mod itself. A machine after uninstall takes a fresh build as if the launcher had never been there. This is now a hard rule in the code: every location the launcher writes is registered in one manifest that uninstall and Deep clean both sweep.
- **Settings gains "Deep clean".** Scans for leftovers from OLD installs - stale data folders under previous names, ghost "Apps" rows pointing at deleted uninstallers, orphaned shortcuts, crash logs piling on the Desktop - shows you the list, and removes it. Exactly what a stuck fresh install needs.
- Uninstalling from a portable copy now wipes all launcher data too, then tells you the .exe itself is the one remaining file to delete.

## What changed — v0.3.80

- **"Uninstall launcher" works on installed copies.** It looked for an uninstaller filename that never existed, so every installed launcher was told it was "the portable build" and left with no way out. It now finds the real uninstaller (and points at Windows Settings > Apps as the fallback).
- **The Blackwall look.** Red-on-black terminal palette, and the button now says JACK IN. Colors and words only - every control works exactly as before.
- **Diagnostics checkmarks render again** instead of the garbled "âœ“" an encoding slip shipped.

- **Uninstalling a test build restores the REAL current mod.** It used to bring back a backup DLL from whenever your first test build was installed — weeks old, under scripts the launcher had kept current — which is exactly the mismatch that makes RED4ext close the game at launch with "invalid native definitions". Restore now fetches the latest release's DLL, checksum-verified, and only falls back to the old backup when offline.
- **Your game is found wherever it is installed.** The launcher now asks Epic for its exact install path instead of guessing at folder names, and looks for Xbox / Microsoft Store copies too. Steam and GOG were already handled, including libraries on a second drive.
- **The autosave says so.** A brief SAVED appears when your character is stored, every ninety seconds. It was already saving - it just never told anyone, which is indistinguishable from being broken.

## What changed — v0.3.79

- **"Could not start the game: EACCES" is handled.** Windows sometimes refuses to start the game directly — usually a "Run as administrator" flag on Cyberpunk2077.exe or an antivirus interposing — even though the launcher found it fine (seen live on a Steam library on drive B:). The launcher now retries through the Windows shell, which can raise a proper UAC prompt instead of failing; if both attempts are refused, the error message finally says what to actually do about it.
- **Epic installs are found automatically.** The launcher reads Epic's own install manifests, the same way it reads GOG's registry and Steam's library file. This matters even on default installs: Epic's standard path was in nobody's guess list, so a bone-stock Epic copy showed "game not found".
- **More install layouts found on every drive A–Z**: `Games\GOG\...` and Epic's `Program Files` layout join the per-drive search. All 26 drive letters were already scanned; now more folder shapes are recognized on each.

## What changed — v0.3.78

- **Fixes the freeze in v0.3.77.** That build tried to stop Songbird's opening call by refusing to build the call's interface, which locked the game up instead. It has been taken back out - she calls again, exactly as the base game intends, and nothing freezes.
- **Everything else from v0.3.77 is still here**: Dogtown open from your first spawn, level 15 and 15 street cred for new characters, phone numbers, `/pay`, contacts, and the admin quest commands.
- **Your log is quieter.** A diagnostic dump was shipping by accident and writing hundreds of lines every time the world loaded.

**If you are on v0.3.77, update.** That build can hard-freeze when a story call arrives.

## What changed — v0.3.77

- **Dogtown is open from your first spawn.** No Songbird call, no Dog Eat Dog, no locked gate, no four missions to get in. The checkpoint works as a checkpoint - drive in, drive out, turrets leave you alone. Both male and female worlds.
- **Everyone starts at level 15 with 15 street cred.** The server sets this when a character is created, so the world you spawn into no longer decides how powerful you are.
- **Quests stay out of your way.** No quest popups, no objective markers, no quest pins cluttering the map, no incoming story calls, and the journal's quest list is gone. The world still runs on its own quest systems - doors, vendors and NPCs are untouched - you just are not the protagonist of somebody else's story.
- **The phone no longer crashes when you open it**, and your contacts list is down to Delamain instead of two dozen strangers from a story you did not play.
- **Phone numbers.** Every character gets one. `/number` shows yours, `/addcontact` saves someone else's, `/contacts` lists them. Contacts are yours alone - nobody else's phone changes because you looked someone up.
- **Send eddies with `/pay <number> <amount>`.** The server moves the money, so what you send is exactly what they receive.
- **Admin quest controls.** `/quest allow`, `/quest deny`, `/quest skip` and `/quest list`, for handing a specific story beat to a specific person.

**Testing welcome.** Most of this is new and has never been through more than one pair of hands - if something is wrong, say so in Discord.

## What changed — v0.3.75

- **The car-materialization crash is fixed for everyone.** When another player's car appeared nearby, your game could die seconds later - a use-after-free between the game's animation thread and ours. This was already fixed on the test channel; tonight's session proved the shipped mod still had it, so it ships now.
- **Reconnects are clean.** After a server restart, a rejoining game no longer identifies itself with its dead session - which made you invisible-in-motion to everyone until a full game restart.
- **GOG installs are found automatically.** The launcher now asks GOG Galaxy's registry for the exact install path, the same way it asks Steam - no more manual folder hunting for GOG players.

## What changed — v0.3.74

- **A retired test build can't strand you anymore.** Dev panel: when the test build you have installed gets superseded and removed from GitHub, it now stays in your list as "(retired)" with its Uninstall button intact — before, it silently vanished while your game kept running it, with no visible way back to the shipped mod.

## What changed — v0.3.73

- **The game boots straight to the main menu.** Launch now passes the game's own skip flag, so the "press any key" screen is gone. For the startup logo videos, the Mods panel offers **Fast Launch** as a one-click optional install — together they take you from double-click to MULTIPLAYER with zero interruptions.

## What changed — v0.3.72

- **Cars work with people in them.** Riding shotgun you now actually see the driver drive — the car used to sit parked on your screen while they sped off on theirs. Cars survive seat swaps instead of vanishing under the driver, survive the driver leaving OR disconnecting (the passenger inherits the car), and getting back into your own car no longer stacks an invisible duplicate for everyone else. Two crash paths around getting in and out of cars got guards; both test days since ran crash-free.
- Behind the scenes, every car now has exactly one machine simulating it at a time, with handoffs the server referees. This is netcode phase 1 — character movement and interaction are next.

## What changed — v0.3.71

- **Server panel reads top to bottom.** Start, Restart and Stop stay together as one row of lifecycle controls; "Open server admin" now sits on its own full-width row beneath them instead of crowding the row as a fourth verb.

## What changed — v0.3.70

- **Crash logs deliver themselves.** After every session — normal quit or crash — the launcher sends your mod log to the dev server automatically. No more finding files, no more dragging things into Discord (a copy still lands on your Desktop after a crash, in case someone asks for the file directly). The server keeps only each player's ten newest logs, so nothing piles up and nothing stale gets debugged.

## What changed — v0.3.69

- **Players who were online before you now actually appear.** Spawns that arrived while your game was still loading used to be silently thrown away — whoever joined first simply didn't exist for you. They're now held and placed the moment your world is ready.
- **No more frozen duplicate players.** A rejoin now replaces a player's old puppet instead of standing a second copy next to it.

## What changed — v0.3.68

- **Buttons that share a row share a size.** The Server panel's controls (and every other button row) are now uniform width — color still says what a button does, shape no longer says anything by accident.

## What changed — v0.3.67

- **"Test server connection" in Tools.** Checks every link between your PC and the server — internet, Tailscale, the server's network, the server itself — and names the first broken one with how to fix it. "Server offline" used to mean five different problems; now each one says its own name.
- **The network invite moved to the top of Tools**, where new players can find it — it was buried in the dev-only section. Accepting the invite AND switching Tailscale to the joined network are both needed; the connection test now catches the second half being missed.
- Fresh network invite published (the old one was used up).

## What changed — v0.3.66

- **Admins control the real server from the launcher.** The Server panel's Start, Restart and Stop now command the actual server everyone plays on — not a program on your own PC. Stop keeps it stopped (through reboots and redeploys) until an admin presses Start; Restart takes about 20 seconds. The server checks the admin login on every action; the launcher asks for it once and remembers it encrypted. Both destructive buttons confirm first, and the panel shows "stopped by an admin" as its own state instead of a generic offline.

## What changed — v0.3.65

- **Uninstalling actually uninstalls.** Removing the launcher now also clears everything it saved on your PC — signed-in Discord session, settings, keys. Updates never touch your data (only a real uninstall does), and your game folder and the mod stay untouched as before — "Remove mod" remains the explicit way to take that out first.

## What changed — v0.3.64

- **You can see each other move.** Every session on the new server had players frozen as statues: the mod was a mixed build — its network serializer came from one branch and its headers from another, off by exactly one bit, so the server read every entity ID you sent as double its real value and refused it. The build system flaw that let two branches fuse into one DLL is fixed, the mod is rebuilt from scratch, and real-time sync works. This was also the cause of seeing a copy of yourself, and of movement never saving.

## What changed — v0.3.63

- **Test builds get an Uninstall button.** The installed test build's row now offers Uninstall directly — it puts the shipped mod back (same as Restore) so builds can be checked one at a time without hunting for the way out. Dev panel only.

## What changed — v0.3.62

- **Body type moved fully in game.** The launcher's Body type toggle is gone — NEW CHARACTER runs the game's own creator, which asks, and since v0.3.61 that answer actually sticks. One place for the truth instead of two that could disagree.
- **The dev Server tool tells the truth about the servers.** Its hint still described the old world (the published server as one person's PC, the old test address). It now points at the vehicle-authority test server and describes the self-deploying main server as what it is.

## What changed — v0.3.61

- **NEW CHARACTER really means new.** Replacing your character now retires the old one properly, so the new person gets their own name prompt and starts at the arrivals point. Before this, the replacement quietly inherited the old character's name — and the once-per-character name lock along with it, so you could never name the person you'd just made. Old characters are retired, not deleted.
- Movement desync on the server now logs exactly what it rejected, so the remaining sync bug can be caught in the act.

## What changed — v0.3.60

- **The Server panel now shows the real server.** For admins, the panel used to control a server program on your own PC — a leftover from when the server was somebody's desktop. It now reports the actual game server everyone plays on (online state, player count, where it runs) and opens its web admin. The old local Start/Stop controls only appear on a machine that actually has a locally built server.

## What changed — v0.3.59

- **Multiplayer works again — sorry.** v0.3.58 shipped the wrong mod build: its release had been pre-created with test artifacts, and the launcher-only ship reused them instead of the real mod. In game that looked like multiplayer simply being gone — no chat, no other players, no map pins — and the server refusing every connection with a protocol mismatch. This build carries a mod compiled from exactly the code the server runs. The ship script now refuses to source mod files from anything but the latest full release, so this class of mistake can't repeat.

## What changed — v0.3.58

- **The server moved.** It now runs from a self-updating deployment on dedicated hardware instead of one person's PC, and it updates itself from GitHub within ten minutes of a push. Nothing to do on your side — the launcher reads the address from the release, so pressing Play lands you on the new server automatically. Character data starts fresh on the new machine.
- **`/name` is once per character.** Pick a name and it's yours until you retire that character with NEW CHARACTER — dying doesn't reset it, and renames are refused. The name prompt no longer reappears after a ripperdoc visit either: saving your look was wiping the fields that remembered you'd already named yourself (and where you'd already spawned).
- **Dev launcher: pick your server.** A Server tool in the Dev panel points Launch, the status pill and everything else at any server — the test box, localhost, or back to the published one with one click. Dev role required.
- **Dev launcher: one-click test builds.** Pre-releases from GitHub now list in the Dev panel with an Install button. The download is checksum-verified, your shipped mod DLL is backed up automatically, and Restore puts it back. Players never see any of this — their launchers only update from full releases like this one.

- **Every character now has a permanent ID of its own.** It's generated once, never reused, and stays the same through renames, ripperdoc visits and reconnects — while still filed under the Discord account that owns it. It's the identifier that will carry inventory, cyberware and RP profiles later.
- **Admin commands find people by any name they have.** `/tp`, `/kick`, `/ban` and the rest now accept a character name, a Discord name, a Discord ID, or a character ID. Character names win over account names, so the person you're standing in front of is the one you get.
- **`/whois`** — shows a player's character name, account, and character ID. Moderator and above.

## What changed — v0.3.56

- **NEW CHARACTER actually replaces your character now.** It never could. The server only saved an appearance for a player who had *no* character, so anyone who already had one went through the whole creator, connected, and was spawned as the character they had just replaced — the creation was thrown away silently. That is why hyliangenesis built a male V and stayed female. The client now tells the server that what is arriving is a replacement.
- Your character is still keyed to your Discord account, as it always has been — it follows you to any machine you sign in from.

## What changed — v0.3.55

- Diagnostic build for the "everyone looks like me" bug. Your clothes, name and position all sync correctly — only the face and body don't, and each player sees the other wearing a whole copy of their own character. This build records the one measurement that separates the two possible causes. Play for a minute with someone else and send the client log.

## What changed — v0.3.54

- **A leftover copy of the mod is moved aside automatically.** The game loads every mod folder it finds, so an old copy kept overriding the current one. The launcher now handles it on the way to launch — nothing to find, nothing to delete. The old copy is *moved*, not deleted, into `red4ext\disabled-by-launcher\`, so it can be dragged back if you wanted it. If you have deliberately pointed the launcher at your own build in Settings, that is the one it keeps.
- **You can't start the game twice.** Launch Game greys out and reads **Launching…**, then **Game running**, and only comes back once Cyberpunk has actually closed. It checks the real process list, so a game you started from Steam — or one still running from before you opened the launcher — counts too.

## What changed — v0.3.53

- **Verify files now catches a stale second copy of the mod.** The game loads *every* mod folder it finds, but the launcher only ever looked at the first — so a leftover copy kept running, its scripts overrode the current ones, and the launcher truthfully reported the copy it knew about as up to date. That is how you get an old main menu under a launcher saying v0.3.51. Verify now names every copy, and which release each came from.
- Each install stamps its version into its own folder, so the copies can be told apart.

## What changed — v0.3.52

- **The dev launcher appears for devs.** Access granted by a Discord role resolved *after* sign-in had already drawn the page, so the admin controls never showed up for anyone who was not on the hardcoded list. The page is now told when the role check finishes. Thanks to zeldfep for finding and fixing it.
- **New characters arrive where `/setstart` says.** Server-side fix, already live — it was deciding "brand-new" from the account rather than the character, so it never fired for anyone who had connected before.

## What changed — v0.3.51

- **Other players wear their clothes.** Equipping was nested inside the check for whether the puppet already *had* the item — so anything it was already carrying got skipped and left in the inventory instead of being put on. Remote players are built on an NPC record that ships with its own loadout, so that overlap was the normal case, not an edge case. Having an item and wearing it are now asked separately.

## What changed — v0.3.50

- **You are your own character again.** This was the big one. The launcher installs a starter save so new players skip Act 1 — and it was forcing that save to load on **every** launch, for everyone. Since it is one save built from one person's character, pressing MULTIPLAYER handed you *their* character, and it overwrote whatever you made through NEW CHARACTER. It is now only used until you have a character of your own, then your saves are left alone.
- **Chat appears straight away.** It was showing up late — usually once you got in a car — because the HUD finishes assembling after chat sets itself up and puts it back. Visibility is now re-asserted on every message, so the first line that arrives brings it back.

**Known and not fixed yet:** a crash when opening the weapon wheel as a passenger in a moving vehicle, and clothing that only partly applies to other players.

## What changed — v0.3.49

Most of this was already written and simply never reached your game. The build was only deploying the mod's code, not its data files — so two fixes sat finished in the repo while everyone kept hitting the bugs they fixed.

- **Players are no longer Panam.** Remote players are built on Panam's character record, and the fix that strips her identity off them was written days ago and never shipped. Nameplates and the scanner now show the player, not her name, her gang and her criminal record.
- **The chat box shows up.** Chat was never broken — messages arrived, typing worked, commands were sent — the box just wasn't being drawn. It's now made visible directly instead of relying on an animation that wasn't running.
- **Mouse wheel scrolls chat.** The bindings existed and had never been deployed either.
- **REGULAR START is gone from character creation.** The previous attempt filtered the wrong screen. It now removes the button on the actual one, so you can't accidentally start in the prologue.
- **The name box actually opens.** It could only ever trigger for a character with no name at all — which no character has, since names fall back to your Discord name. Everyone gets asked once now, on spawn if you already have a character.
- Builds now verify that tweaks and inputs reached the game, the same way scripts already were. That check is what would have caught all of this.

## What changed — v0.3.48

- **Your character gets a name, and the game asks for it.** Finish the creator and a box appears labelled **CHARACTER NAME**. Type one, press Enter, done — no command to know about. Escape skips it and `/name` still works whenever you change your mind.
- **That name is who you are to everyone else.** It shows over your head when someone scans you, and it is now what appears in chat instead of your Discord name. Your account name no longer leaks into the one place people read constantly.
- Everybody's name is their own — it lives on the character, not the account, so making a new character means picking a new name.

**This update changes how the client and server talk, so everyone needs it.** The launcher updates itself; if you were already in game, restart it.

## What changed — v0.3.47

- **No standard start when making a character.** A regular new game begins in the prologue — the whole of Act 1, which is exactly what the multiplayer start exists to skip. Only the Phantom Liberty start is offered, which lands you past Act 1 at level 15.
- Menu items are logged, so the remaining ones we want to hide can be named exactly rather than guessed at.

## What changed — v0.3.46

- **The character you make is kept.** The creator runs before you connect, so nothing was watching while you built a face — the server now asks for your appearance the moment you arrive and keeps that as your character. Previously it was only saved if you happened to visit a ripperdoc afterwards.
- **The menu says what it does.** Making a new character replaces the one the server holds, so the entry now reads **NEW CHARACTER (REPLACES YOURS)**.
- Half-built appearances are rejected. A 23-byte appearance was captured and used during testing — the customization state exists briefly before it is filled in, and the watcher caught it in that window. Both ends now require a plausible one.

## What changed — v0.3.45

- **MULTIPLAYER — NEW CHARACTER.** Runs the game's own New Game flow, so you get the real character creator — **including male or female**, which is the one thing no ripperdoc can change. Pick Phantom Liberty's start on the way through and you land past Act 1 at level 15, then connect straight to the server. **MULTIPLAYER** still drops you back in as you were.
- Your appearance still saves itself, and the server still remembers you on any machine.

## What changed — v0.3.44

- **Male or female.** Pick your body type in the launcher, under Settings → Character. It has to be chosen there rather than in game: ripperdocs change everything about how you look *except* body gender, and it is built into the world you load.
- Everything else about your appearance is still changed at any ripperdoc, and still saves itself.

**Phantom Liberty is required.** Both starting worlds are Phantom Liberty saves, so the expansion is needed to play on the server — not just to visit Dogtown.

## What changed — v0.3.43

- **Ripperdocs, not the apartment mirror.** They change appearance too — everything except body gender — and they are everywhere, so "go to a ripperdoc" is a far easier instruction than "go home". The prompts say so now.
- Diagnostics for the character creator. The mod writes what the game's customization system can actually do to the log on startup, so opening the creator automatically stops being guesswork.

**Note on everyone looking the same:** the shipped world template is one character, so until you change your appearance you and everyone else are the same V. Visit a ripperdoc once and the server remembers you from then on, on any machine.

## What changed — v0.3.42

- **Multiplayer no longer touches your own saves.** The mod ships a world template — Act 1 finished, level 15, standing free in Night City — and the launcher installs it and loads that instead. Your singleplayer saves are left alone entirely, and you no longer need a post-Act-1 save of your own to play.
- **Scanning someone shows their character's name**, not their Discord account name. Set yours with `/name`.
- **New players are told they need a character** when they join, instead of silently playing as whoever the template contains.

## What changed — v0.3.41

**Everyone must update.** The protocol changed, so older clients are refused at the handshake with "wrong client protocol identifier". The launcher will offer the update.

- **Your character now lives on the server, not in a save file.** Look in a mirror, change your face, close it — that's it. No command, no save picking. Rejoin from any save and you come back as yourself. Set what you're called with `/name`.
- **One MULTIPLAYER entry** on the main menu instead of two. Picking a save used to decide which character you played; it doesn't any more, so offering the choice implied a decision that no longer matters.
- **`/setstart`** — stand where new players should arrive and run it. Separate from `/setspawn`, which is where people wake up after being downed.
- **The pause menu no longer offers Save while connected.** A Cyberpunk save records a singleplayer game and knows nothing about the server, so offering it was telling you something untrue about what preserves your session. The server writes your position continuously.
- **Far-away players cost far less bandwidth.** Movement updates now degrade with distance instead of every player being sent every update, and nobody in a vehicle has their character position relayed at all — the client was already throwing those away on arrival.
- **Malformed packets are rejected.** A non-finite position used to silently switch off every system that measures distance: local chat stopped working for that player, jail stopped enforcing them, and the bad value was written to the persistent store where it survived a restart.

## What changed — v0.3.4

- **The coordination API starts with the game server.** It was started by hand, so it died on every reboot — and when it is down the far end gets a bare connection-refused with no way to tell whether the service is off, the machine is off, or their key is wrong. It had already died once unnoticed. It now has its own row in the admin panel showing how many keys are in use, and its own Start/Stop, because rebuilding the game server should not silence the channel.

## What changed — v0.3.3

- **The death screen is blocked at the engine level now, not by scripts.** Two previous attempts hooked `OnDeath` and put a floor under the health pool. Both are conventions the game's own scripts follow, and anything that sets the dead state directly — a scripted kill, falling out of the world, drowning — walked straight past them. The player is now flagged `Immortal`, which the engine checks *before* entering the dead state. Damage still lands and health still drops, so you still get downed and respawned; the death menu is simply never asked for.
- The backstop also lost a watchdog that put the menu **back** after three seconds if it had not closed — which turned a failed close into FLATLINED appearing slightly late, indistinguishable from the bug it was meant to prevent.
- **`/tp to <player>`** sends you to them, the counterpart to `/tp <player>` bringing them to you. `/return` works in both directions.
- **One person per seat.** Each client picks its own seat locally, so two people entering the same car from opposite doors could both claim `seat_front_left` and be replicated into each other. That is what "four people cannot fit in a four-door car" looked like from the inside.

## What changed — v0.3.2

- **A launcher-only release no longer breaks every launcher.** v0.3.1 published the installer and nothing else, and since `latest` had moved to it, every launcher 404'd on `server.json`, fell back to `127.0.0.1` and reported the server offline. Releases are now checked for completeness before being promoted.
- Anyone with the **dev** Discord role gets the dev key and the Tailscale invite in Settings.

## What changed — v0.3.0

- **Discord roles decide permissions, by name.** The role mapping existed but was keyed on role snowflakes, so nobody ever configured it and the `dev` role granted nothing. Roles named `dev`, `admin`, `moderator` and so on now resolve with no configuration at all.
- **The launcher reads the same roles the game does**, so the controls it shows match the commands you actually have.
- **`/tp` takes people out of the car properly.** It also stops them desynchronising: while a client believes it is driving it sends the *vehicle's* position as the player's, so teleporting out from under that left everyone else seeing them where the car was.

## What changed — v0.2.0

- **Remote players move smoothly.** The interpolation was chasing the target from the last drawn pose rather than interpolating between two network samples, so it accelerated into every update and snapped at the next. Update rate also went from 10 to 30 per second.
- **Cars stop duplicating.** Entering a car created a new server entity every single time and nothing ever destroyed it, so every entry told every other client to spawn another copy. One seven-minute session left seven of them stacked in the road — with full physics each, which is a large part of why frames collapsed while driving.
- **Cyber Engine Tweaks works.** The old instruction to disable it is withdrawn; the console is available again.
- A lock on the animation thread that every NPC in the city was queueing on is gone.
- Player cap raised from 4 to 16.

## What changed — v0.1.12

- **Cyber Engine Tweaks may now work alongside this mod — worth testing.** With the developer overlay off, the mod no longer creates *anything* on the graphics device and never takes part in a frame. CET draws its own overlay through the same path, and two overlays sharing one swapchain is what caused the GPU hard-lock. A mod that renders nothing cannot fight another renderer. **This is untested — if it hard-locks, tell us and turn CET back off.**

## What changed — v0.1.11

- **The mouse wheel actually scrolls chat now.** The previous attempt listened for an action called `mouse_wheel`, which does not exist in Cyberpunk — the game exposes the wheel as two separate buttons. Real bindings are now declared through Input Loader.
- All six bundled mods ship their licence texts. Input Loader's was the last one missing.

## What changed — v0.1.10

- **The mod no longer touches the GPU unless the developer overlay is on.** It was building and submitting a DirectX frame every single frame to draw an empty overlay. That work is now skipped entirely for normal players. A GPU crash was reported with no other explanation, and while this is not proven to be the cause, it removes the mod's renderer from the picture for anyone not running the overlay.

## What changed — v0.1.9

- **Chat reads as one line per message** — `name: what they said` — instead of the name sitting on its own line above. Halves how fast the chat box grows.
- **Mouse wheel scrolls the chat** while the input is open.
- **First-time install works again.** The launcher's "Install everything" was building its download URL from a constant that had been deleted, so it failed before downloading anything. The install package is now rebuilt and published with every release, with the current mod inside it rather than a days-old one.
- The install package now includes `INSTALL.txt` and the licence texts for the bundled mods, neither of which were actually in it.
- Release announcements name the installer explicitly instead of whichever file happened to be first, which is why the reported download size jumped around.

## What changed — v0.1.8

- The launcher shows **its own version** at the bottom of the window, and the update line now says **"Mod up to date"**. Those are two different version numbers and only one of them was ever on screen.
- The "Diagnostic build" link pointed at a fixed old release and went stale the moment releases became versioned. It now follows the current build.

## What changed — v0.1.7

- **`/return <player>`** puts someone back where `/tp` took them from. Staff pulling a player out of what they were doing can now undo it. Moderators and above.

## What changed — v0.1.6

- **Chat is colour-coded.** Yells are red, whispers pink-purple, adverts yellow. Local chat and server notices keep their normal colour, since those are most of what you see.
- **`/tp <player>`** brings someone to you, five metres in front, facing you. Admins only.
- **The debug overlay is off by default.** The in-game menu bar no longer appears for ordinary players. Devs and admins get a switch for it in launcher Settings.

## What changed — v0.1.5

- **Chat has range now.** Just typing is local and carries 30m. `/yell` carries 60m, `/whisper` 5m, and `/advert` reaches the whole server (admins only). `/help` lists what you personally can use. Press `;` to open chat.
- **Remote players should have their clothes and weapons.** Equipment was being sent as *names* produced by a debug helper that returns empty strings in release builds of the game — so every item arrived blank. It now travels as the item's actual numeric ID.
- Server messages addressed to you — usage text, refusals, `/who`, `/bans` — go to you alone instead of the whole server.

> **This build changes the network protocol.** Client and server must both be on v0.1.5; older clients will be turned away rather than half-working.

## What changed — 2026-08-13

- **Join from the main menu.** A `MULTIPLAYER` entry now sits beside Continue / New Game / Load Game. Picking it opens the game's own Load Game screen; choose a save and you arrive already connected.
- **Removed the automatic connect.** The previous build connected as soon as a world came up. Cyberpunk's main menu is itself a world, so it connected from the menu — before any save existed — and the game crashed as soon as the server sent player data. Joining is now something you choose.
- **The launcher updates itself.** It downloads new versions in the background and installs them when you restart it. No more running the installer by hand.
- **Proper install.** The launcher installs as *Night City Online Launcher* with its own icon, adds Desktop and Start Menu shortcuts, and has an uninstaller reachable from Settings.
- **Fixed a stray Windows cursor** sitting on top of the crosshair and the in-game cursor. The mod's debug overlay was forcing it on screen every frame.
- **Releases are versioned now** — `v0.1.4` rather than a dated test tag — so it is clear what you are running.
- Connection quality reads `n/a` instead of `-100%` before the network layer has measured it.
- In-game chat shows your Discord username.

## This is a work in progress

The **crash when a second player spawned** is fixed and confirmed with real players — a null component was being written to during the spawn handshake.

Still rough: vehicles are only loosely synchronised, so riding as a passenger in someone else's car is buggy, and other players' clothing does not always match what they are actually wearing.

## What's in the zip

- `mod/` — the mod itself: drop into `red4ext/plugins/` and rename to `zzzCyberpunkMP`
- `prerequisites/` — all six required mods, unmodified, so you can install in one pass
- `LICENSES/` — MIT license text for each bundled prerequisite
- `INSTALL.txt` — full instructions, including firewall and connection help

## Quick start

1. Back up `bin\x64`, `engine`, `r6` and `red4ext` from your game folder.
2. Extract all six prerequisite zips into your Cyberpunk 2077 folder.
3. Copy `mod` into `red4ext\plugins\` and rename it `zzzCyberpunkMP`.
4. Add launch options:

```
--online --ip=SERVER_ADDRESS --port=11778
```

The `=` signs are **not optional**. Writing `--ip 1.2.3.4` with a space silently fails — you connect to localhost and time out with no error explaining why. Without `--online` the mod stays dormant and the game runs completely normally.

## If it crashes, please send the log

This is the single most useful thing you can do right now.

The mod writes one log per launch to `red4ext\plugins\zzzCyberpunkMP\logs\`. Crashes no longer overwrite each other, so the file from the session that crashed is still there. Post the **whole file** in the Discord — not a screenshot, and not just the tail. The ordering across the entire log is what we read.

## Known issues

- **Crash when a remote player spawns.** A fix is in this build but is unconfirmed — it needs two people online at once to prove. Numbered checkpoints remain in the log to identify the exact failing statement if it happens again.
- Remote players have no clothes or weapons — item names come back empty on 2.31. Cosmetic.
- Remote player movement speed is reported as nonsense, so their animations look wrong.
- The `/` key does not open chat; a 2.2-era interface file is what registers it. Debug menu bar works as a fallback.

## Credits

CyberpunkMP is the work of **Tilted Phoques and contributors**. This is an unofficial community build and is not released by them.

Bundled prerequisites, all MIT licensed, all credit to their authors: [RED4ext](https://github.com/WopsS/RED4ext) (Octavian Dima), [redscript](https://github.com/jac3km4/redscript) (jac3km4), [Codeware](https://github.com/psiberx/cp2077-codeware), [ArchiveXL](https://github.com/psiberx/cp2077-archive-xl), [TweakXL](https://github.com/psiberx/cp2077-tweak-xl) (Pavel Siberx), and [Input Loader](https://github.com/jackhumbert/cyberpunk2077-input-loader) (Jack Humbert).

