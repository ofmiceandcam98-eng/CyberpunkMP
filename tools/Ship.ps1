<#
    Ship.ps1 - build, package and publish in one command.

    Replaces the build -> package -> upload -> verify sequence that was being done by
    hand every time, which is where most of the wasted effort went: three or four
    round trips for a one-line change, and a real chance of publishing something that
    was never checked.

    Usage:
        .\Ship.ps1                 # everything that changed
        .\Ship.ps1 -Launcher       # launcher only
        .\Ship.ps1 -Mod            # client mod only
        .\Ship.ps1 -Server         # server only, no publish
        .\Ship.ps1 -WhatIf         # say what it would do, change nothing

    It refuses to publish anything that failed a check. A broken build reaching the
    release is worse than no build.
#>

[CmdletBinding()]
param(
    [switch]$Launcher,
    [switch]$Mod,
    [switch]$Server,
    [switch]$WhatIf,

    # Which part of the version moves.
    #
    # PATCH ONLY until this is genuinely 1.0-ready - Cam's call, 2026-08-14. Version
    # numbers are a promise about maturity, and arriving at 1.0 while players are still
    # finding crashes spends that promise on nothing. Passing -Bump minor or major now
    # requires -IKnowThisIsNotOneOh, which exists to make it a decision rather than a
    # habit.
    [ValidateSet('patch','minor','major')]
    [string]$Bump = 'patch',

    # Required to move anything but the patch number. See above.
    [switch]$IKnowThisIsNotOneOh,

    # Re-publish into the SAME version instead of cutting a new one. For fixing a bad
    # upload, not for shipping changes - two different builds sharing a version number is
    # how you end up unable to tell what someone is running.
    [switch]$NoBump,

    # Announcing is the default. Every build that reaches people should reach the Discord
    # too, or #server-update quietly drifts out of step with what is actually live.
    [switch]$NoAnnounce,

    # Leads the Discord message. Without it the announcement is just the release notes,
    # which is fine for a fix and thin for a breakthrough.
    [string]$Highlights,

    # Also publish the portable build. It is another ~98MB copy of the same application
    # and everyone is pointed at the installer, so it is off by default.
    [switch]$Portable,

    # Refuse to ship without a signed server-manifest.json. Off during migration - a
    # machine without a signing key warns loudly and ships manifest-less (which every
    # launcher treats as the legacy state) rather than blocking the other contributor's
    # ships. Flip to always-on once both owners hold keys.
    [switch]$RequireManifest,

    # Skip the Verify.ps1 gate. An escape hatch, not a habit - it exists so a genuine false
    # positive cannot block a release at midnight, and every use of it is a bug in Verify
    # that should be fixed rather than routed around.
    [switch]$SkipVerify
)

$ErrorActionPreference = 'Stop'

# Repo, LauncherDir, XMake, GhRepo and GameDir all come from here. They used to be absolute
# paths to one person's PC, which was invisible while the project lived on one machine and
# became a wall the moment a second contributor had a checkout.
. (Join-Path $PSScriptRoot "Environment.ps1")

Assert-XMake

# Nothing selected means everything - INCLUDING the server.
#
# It used to mean launcher and mod only, which is wrong in the one case that matters most.
# The client and server share code\protocol, so a change there has to reach both or the
# halves disagree about what the other is saying. Shipping v0.3.48 hit exactly that: the
# client went out with a new message the server had never been rebuilt to send, and the
# feature simply did nothing with no error anywhere to explain why.
#
# "Everything" now means everything. -Launcher, -Mod and -Server still narrow it when that
# is what you actually want.
$all = -not ($Launcher -or $Mod -or $Server)
if ($all) { $Launcher = $true; $Mod = $true; $Server = $true }

function Step  { param($T) Write-Host "`n=== $T" -ForegroundColor Cyan }
function Ok    { param($T) Write-Host "  OK  $T" -ForegroundColor Green }
function Warn  { param($T) Write-Host "  !!  $T" -ForegroundColor Yellow }
function Die   { param($T) Write-Host "`nSTOPPED: $T" -ForegroundColor Red; exit 1 }

# Runs a native command without PowerShell treating its stderr as fatal.
#
# PowerShell 5.1 wraps a native program's stderr in ErrorRecords, and this script runs
# with $ErrorActionPreference='Stop', which turns those into terminating errors. Anything
# a tool prints to stderr - including perfectly normal progress and "not found" answers -
# therefore kills the script where it stands.
#
# This has now broken two ships. Once probing for a release that did not exist, where the
# expected answer was fatal. Once on a network timeout inside a RETRY LOOP, where the
# throw jumped clean over the retry and out of the script - so the loop that existed
# specifically to survive that failure never ran even once.
function Invoke-Native {
    param([scriptblock]$Command)

    # The odd name is deliberate. A scriptblock passed in here is EXECUTED here, so any
    # variable it reads resolves against this function's scope first - and this one used a
    # local called $previous. A caller that passed { & gh release download $previous ... }
    # got this function's saved preference string as the tag, and gh answered "release not
    # found" about a release that plainly existed.
    $__invokeNativeSavedPreference = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try { & $Command } finally { $ErrorActionPreference = $__invokeNativeSavedPreference }
}

Set-Location $Repo

# ---------------------------------------------------------------------------
# Version
#
# One number for the whole project. The launcher's package.json holds it because
# electron-builder must read it from there, and the release tag is that number with a v
# in front - so "which build is this?" has exactly one answer, whether you are looking at
# the launcher's title bar, a GitHub tag, or a Discord post.
#
# The bump happens HERE, before anything is built, because electron-builder stamps the
# version into the installer filename and into latest.yml at package time. Bumping
# afterwards would produce a release whose contents disagree with its name.
# ---------------------------------------------------------------------------

$pkgPath = Join-Path $LauncherDir "package.json"
$version = (Get-Content $pkgPath -Raw -Encoding UTF8 | ConvertFrom-Json).version

# Patch only, until this is 1.0-ready. See the -Bump parameter.
if ($Bump -ne 'patch' -and -not $IKnowThisIsNotOneOh) {
    Die "-Bump $Bump is held back while this is in beta. Patch releases only until 1.0-ready; pass -IKnowThisIsNotOneOh if you really mean it."
}

# The notes must mention the version being shipped.
#
# publish\release-notes.md is the body of EVERY release, and it is maintained by hand. It
# stopped being updated at v0.1.12 and nobody noticed for five releases - so v0.2.0 through
# v0.3.3 all published a page headed "What changed - v0.1.12", describing work from days
# earlier. Anyone reading the releases to find out what shipped was told the wrong thing,
# confidently, every time.
#
# Checked here rather than at the end, so the failure costs nothing but a moment's typing.
$notesPath = Join-Path $Repo "publish\release-notes.md"
if (-not $WhatIf -and -not $NoBump) {
    $nextVersion = $version
    if ($Launcher) {
        $peek = $version.Split('.')
        switch ($Bump) {
            'major' { $peek[0] = [int]$peek[0] + 1; $peek[1] = 0; $peek[2] = 0 }
            'minor' { $peek[1] = [int]$peek[1] + 1; $peek[2] = 0 }
            default { $peek[2] = [int]$peek[2] + 1 }
        }
        $nextVersion = $peek -join '.'
    }

    $notes = if (Test-Path $notesPath) { Get-Content $notesPath -Raw -Encoding UTF8 } else { "" }
    if ($notes -notmatch [regex]::Escape("v$nextVersion")) {
        Die "publish\release-notes.md does not mention v$nextVersion. Every release publishes this file as its body - shipping now would put stale notes on the release page. Add a 'What changed - v$nextVersion' section first."
    }
}

# Only a launcher build can move the version, because the version IS the launcher's
# version as far as the auto-updater is concerned. Bumping it on a mod-only ship would
# advertise a launcher release that was never built.
if ($Launcher -and -not $NoBump -and -not $WhatIf) {
    $parts = $version.Split('.')
    switch ($Bump) {
        'major' { $parts[0] = [int]$parts[0] + 1; $parts[1] = 0; $parts[2] = 0 }
        'minor' { $parts[1] = [int]$parts[1] + 1; $parts[2] = 0 }
        default { $parts[2] = [int]$parts[2] + 1 }
    }
    $version = $parts -join '.'

    # Rewrite just the version line. Round-tripping through ConvertTo-Json would reformat
    # the entire file and reorder the build config for no reason.
    $raw = Get-Content $pkgPath -Raw -Encoding UTF8
    $raw = $raw -replace '("version"\s*:\s*")[^"]+(")', "`${1}$version`${2}"
    [System.IO.File]::WriteAllText($pkgPath, $raw, (New-Object System.Text.UTF8Encoding($false)))
}

$Tag = "v$version"

# The release identity, into the binaries. BuildInfo.h reads this at configure time so
# the DLL can finally say WHICH build it is (the handshake's build_stamp, and RED4ext's
# own plugin version display). Without it a build honestly claims "0.0.0-dev".
$env:NCO_BUILD_VERSION = $version

# ---------------------------------------------------------------------------
# Pre-flight. Cheap checks that catch the mistakes actually made before.
# ---------------------------------------------------------------------------

Step "Pre-flight"

# Publishing a credential would be unrecoverable - the file is public the moment it
# uploads. Worth the two seconds.
foreach ($secret in @("tools\.discord-bot", "tools\.discord-webhook", ".env")) {
    if (Test-Path $secret) {
        $ignored = git check-ignore $secret 2>$null
        if (-not $ignored) { Die "$secret exists and is NOT gitignored." }
    }
}
Ok "secrets are ignored"

if ($Server) {
    if (Get-Process -Name "Server.Loader" -ErrorAction SilentlyContinue) {
        Die "The server is running - close it, or the DLL cannot be relinked."
    }
    Ok "server not running"
}

if ($Launcher) {
    # Both names: the app was renamed to "Night City Online Launcher", and an old install
    # still running under the previous name would block electron-builder just the same.
    Get-Process -ErrorAction SilentlyContinue |
        Where-Object { $_.ProcessName -like 'NightCityOnline*' -or $_.ProcessName -like 'Night City Online*' } |
        Stop-Process -Force -ErrorAction SilentlyContinue
    Start-Sleep -Seconds 1
    Ok "launcher closed"
}

# ---------------------------------------------------------------------------
# Build
# ---------------------------------------------------------------------------

if ($Mod) {
    Step "Client mod"
    # The game is needed HERE - the redscript check compiles against the installed game.
    # Asserted per-path rather than at the top, matching Environment.ps1's own rule
    # ("called by anything that actually needs the game"), so a launcher-only ship runs
    # on a machine with no game installed at all.
    Assert-GameDir
    if ($WhatIf) { Warn "would build + install Client" }
    else {
        & $XMake build -j 4 Client 2>&1 | Select-Object -Last 3
        if ($LASTEXITCODE -ne 0) { Die "client build failed" }
        # EVERY asset target, not just the DLL.
        #
        # Only Client was installed here, so Tweaks, Inputs and Archives never left the
        # repo. Two real bugs lived in that gap for days and both looked like broken
        # features rather than undeployed files:
        #
        #   Tweaks - Character.MaMuppet/WaMuppet inherit from Character.Panam, and the
        #            fix that blanks her name was written, committed, and never shipped.
        #            Every remote player kept showing up as PANAM, and scanning one
        #            returned her affiliation and criminal record.
        #   Inputs - the mouse-wheel chat bindings were declared and never deployed, so
        #            scrolling could not have worked no matter what the handler did.
        #
        # Neither produced an error anywhere. The repo said fixed, the game said broken,
        # and nothing in between said why. Install everything.
        foreach ($target in @('Client', 'Archives', 'Inputs', 'Tweaks')) {
            & $XMake install -o distrib $target 2>&1 | Out-Null
            if ($LASTEXITCODE -ne 0) { Die "installing $target failed" }
        }

        $dll = Get-Item "distrib\launcher\mod\CyberpunkMP.dll"
        Ok "built $([math]::Round($dll.Length/1MB,2)) MB at $($dll.LastWriteTime.ToString('HH:mm:ss'))"

        # COMPILE FIRST, deploy second.
        #
        # distrib is the junction target - writing there IS writing to the game's plugin
        # folder. Deploying before the check meant broken scripts sat in their live
        # location for however long the check took, and launching the game in that window
        # produced a compilation-error dialog for a state that was fixed a minute later.
        # Nothing reaches the install until it is known to compile.
        #
        # This exists because a single bad .reds file does not fail quietly and locally -
        # redscript aborts the whole compilation, so the game starts with NO scripts at
        # all. No menu entry, no chat, no HUD, and nothing that points at the real cause.
        # It looks exactly like the mod doing nothing.
        #
        # The mistake that earned this check: copying a method signature straight out of
        # the game's own .script source. That dialect writes `data : PauseMenuListItemData`;
        # redscript requires `ref<PauseMenuListItemData>`. The two languages look alike
        # enough that the difference is invisible until the game refuses to run any script.
        #
        # Output goes to a scratch file. Pointing this at the real cache would let a ship
        # check overwrite the compiled scripts the game actually loads.
        $scc = Join-Path $GameDir "engine\tools\scc.exe"
        if (-not (Test-Path $scc)) {
            Warn "no scc.exe - skipping the redscript compile check"
        } else {
            $scratch  = Join-Path $env:TEMP "ship_scc"
            New-Item -ItemType Directory -Force -Path $scratch | Out-Null
            # Every script path the game compiles, or the check is meaningless.
            #
            # `r6\scripts` is EMPTY on this install - nothing comes from there. RED4ext
            # registers each plugin's Scripts folder instead, and when -compilePathsFile
            # is supplied scc compiles ONLY the listed paths and ignores the -compile
            # directory entirely. Leaving the other plugins out makes our own files fail
            # on `import Codeware.*`, which is a fake error about real code.
            #
            # zzzCyberpunkMP is excluded because it is a junction to distrib: including it
            # would compile our mod twice and collide on every definition.
            # Compile a COPY, never the deployed scripts.
            #
            # distrib is the junction target - it IS the game's plugin folder. Checking
            # there meant the scripts had to be written to their live location before
            # anyone knew whether they compiled, leaving a window where launching the game
            # loaded a half-applied change. Cam hit exactly that: a compilation-error
            # dialog for a broken intermediate state that was fixed a minute later.
            #
            # Staging first means the install is only ever written to by the copy above,
            # after the code is known good.
            $staged = Join-Path $scratch "redscript"
            if (Test-Path $staged) { Remove-Item $staged -Recurse -Force }
            New-Item -ItemType Directory -Force -Path $staged | Out-Null
            Copy-Item (Join-Path $Repo "code\assets\redscript\*") $staged -Recurse -Force

            $scriptPaths = @($staged)
            $scriptPaths += Get-ChildItem (Join-Path $GameDir "red4ext\plugins") -Directory |
                Where-Object { $_.Name -ne 'zzzCyberpunkMP' -and (Test-Path (Join-Path $_.FullName 'Scripts')) } |
                ForEach-Object { Join-Path $_.FullName 'Scripts' }

            # NO BOM. PowerShell 5.1's -Encoding UTF8 writes one, scc reads the first path
            # as garbage, silently compiles nothing, and reports success. That false pass
            # is worse than no check at all - it printed "OK" over a build that disabled
            # every script in the mod.
            $pathsFile = Join-Path $scratch "paths.txt"
            [System.IO.File]::WriteAllLines($pathsFile, $scriptPaths, (New-Object System.Text.UTF8Encoding($false)))

            $sccOut = & $scc -compile (Join-Path $GameDir "r6\scripts") `
                             (Join-Path $GameDir "r6\cache\final.redscripts") `
                             -compilePathsFile $pathsFile `
                             -outputCacheFile (Join-Path $scratch "final.redscripts") 2>&1

            if ($LASTEXITCODE -ne 0) {
                $sccOut | Where-Object { $_ -match 'ERROR|error' } | Select-Object -First 12 | ForEach-Object { Write-Host "      $_" -ForegroundColor Red }
                Die "redscript does not compile - nothing was deployed, your install is untouched"
            }
            Ok "redscript compiles"
        }

        # Then everything a compiler cannot see. Cam's rule, 2026-09-03: run this before
        # shipping anything.
        #
        # GATED RATHER THAN REMEMBERED, because remembering is what failed. /call shipped as
        # dead code - two dispatches, the older matching first and returning - and it
        # compiled perfectly, was reported as working, and would have gone to players.
        # Verify catches that class: duplicate dispatch, natives with no RTTI behind them
        # (which fail at LOAD and take every script down), unhandled requests, BOMs, and the
        # unit tests.
        #
        # This script already refuses to publish anything that failed a check. This is one
        # more check, on the release path where the cost of being wrong is highest.
        if ($SkipVerify) {
            Warn "verification SKIPPED by -SkipVerify"
        } else {
            & (Join-Path $PSScriptRoot "Verify.ps1") | Out-Null
            if ($LASTEXITCODE -ne 0) {
                Write-Host ""
                & (Join-Path $PSScriptRoot "Verify.ps1")
                Die "verification failed - nothing was deployed. Fix it, or pass -SkipVerify if you are certain"
            }
            Ok "verified"
        }

        # NOW deploy. `xmake install` refreshes the DLL but was caught leaving edited .reds
        # files at their previous contents, which is the worst kind of failure: the build
        # succeeds, the version moves, the DLL is new, and the script half of the mod is
        # silently whatever it was last time. That looks exactly like a redscript change
        # that "did not work" and sends you debugging code the game never received.
        # MIRROR, NOT MERGE. Copy-Item -Force adds and overwrites but never REMOVES, and
        # distrib/ is gitignored, so anything the repo stops shipping stays there forever.
        # Twelve Ink controllers moved from assets/redscript/ into assets/redscript/Ink/
        # and their old flat copies sat in distrib for weeks. Every payload since carried
        # BOTH, so redscript saw twelve duplicate class definitions and refused to compile
        # any of them - "The game will start but no scripts will take effect", naming
        # exactly those twelve files. The check below passed the whole time because it only
        # asked "is every repo file shipped correctly?" and never "is anything shipped that
        # the repo does not have?".
        $shippedRoot = "distrib\launcher\mod\assets\redscript"
        if (Test-Path $shippedRoot) { Remove-Item $shippedRoot -Recurse -Force }
        New-Item -ItemType Directory -Path $shippedRoot -Force | Out-Null
        Copy-Item "code\assets\redscript\*" -Destination "$shippedRoot\" -Recurse -Force

        $stale = @()
        Get-ChildItem "code\assets\redscript" -Recurse -Filter *.reds | ForEach-Object {
            $relative = $_.FullName.Substring((Resolve-Path "code\assets\redscript").Path.Length + 1)
            $shipped = "$shippedRoot\$relative"
            if (-not (Test-Path $shipped)) { $stale += "$relative (missing)" }
            elseif ((Get-FileHash $_.FullName).Hash -ne (Get-FileHash $shipped).Hash) { $stale += $relative }
        }
        if ($stale.Count -gt 0) { Die "scripts did not ship: $($stale -join ', ')" }

        # And the other direction, which is the one that actually bit. A file the repo no
        # longer has is not a harmless leftover in redscript: two definitions of one class
        # is a compile error for the WHOLE mod, not just for that file.
        $sourceRel = @{}
        Get-ChildItem "code\assets\redscript" -Recurse -Filter *.reds | ForEach-Object {
            $sourceRel[$_.FullName.Substring((Resolve-Path "code\assets\redscript").Path.Length + 1)] = $true
        }
        $orphans = @()
        Get-ChildItem $shippedRoot -Recurse -Filter *.reds | ForEach-Object {
            $relative = $_.FullName.Substring((Resolve-Path $shippedRoot).Path.Length + 1)
            if (-not $sourceRel.ContainsKey($relative)) { $orphans += $relative }
        }
        if ($orphans.Count -gt 0) {
            Die ("shipped scripts the repo does not have: $($orphans -join ', '). " +
                 "Duplicate class definitions stop the ENTIRE mod compiling - delete $shippedRoot and re-run.")
        }
        Ok "scripts deployed, match source, and nothing extra"

        # THE DURABLE GATE, and it is Cam's idea rather than mine: refuse to publish if any
        # class, struct or enum is DEFINED IN MORE THAN ONE .reds. The mirror above removes
        # the cause we found; this catches the whole class of bug regardless of cause, which
        # is the difference between fixing an incident and closing it.
        #
        # Redscript refuses the ENTIRE mod on a duplicate definition - not the file, the mod
        # - so the game starts and no script takes effect. Every player who updated to
        # v0.3.115, .116 or .117 got that, and nothing in the pipeline noticed for three
        # releases, because everything we check compiles the REPO and the repo was fine.
        $definitions = @{}
        Get-ChildItem $shippedRoot -Recurse -Filter *.reds | ForEach-Object {
            $file = $_.FullName.Substring((Resolve-Path $shippedRoot).Path.Length + 1)
            foreach ($line in (Get-Content $_.FullName)) {
                # Deliberately loose: any leading modifiers, then the keyword and the name.
                # A false positive here costs a re-run; a false negative costs every player.
                if ($line -match '^\s*(?:public\s+|private\s+|protected\s+|native\s+|abstract\s+|final\s+|importonly\s+|persistent\s+)*(class|struct|enum)\s+([A-Za-z_][A-Za-z0-9_]*)') {
                    $key = "$($Matches[1]) $($Matches[2])"
                    if (-not $definitions.ContainsKey($key)) { $definitions[$key] = @() }
                    $definitions[$key] += $file
                }
            }
        }

        $dupes = $definitions.GetEnumerator() |
                 Where-Object { ($_.Value | Sort-Object -Unique).Count -gt 1 } |
                 Sort-Object Name

        if ($dupes) {
            $lines = $dupes | ForEach-Object { "    $($_.Name)  ->  $(($_.Value | Sort-Object -Unique) -join ', ')" }
            Die (@"
DUPLICATE REDSCRIPT DEFINITIONS in the staged payload - publishing this would ship a mod
that cannot compile, and redscript takes the WHOLE mod down over it, not just these files:

$($lines -join "`n")

Delete $shippedRoot and re-run. If two files legitimately need the same name, they cannot
both ship - redscript has one flat namespace.
"@)
        }
        Ok "no duplicate redscript definitions in the payload"

        # The same check for the assets that are NOT redscript.
        #
        # Redscript had this guard and the others did not, which is exactly why the gap
        # went unnoticed for so long: the one asset class anybody verified was the one
        # class that was fine. A stale tweak or input file is indistinguishable from a
        # feature that does not work, and the game reports neither.
        $staleAssets = @()
        foreach ($pair in @(
            @{ Source = "code\assets\Tweaks"; Shipped = "distrib\launcher\mod\assets\Tweaks"; Filter = "*.tweak" },
            @{ Source = "code\assets\Inputs"; Shipped = "distrib\launcher\mod\assets\Inputs"; Filter = "*.xml" }
        )) {
            if (-not (Test-Path $pair.Source)) { continue }
            Get-ChildItem $pair.Source -Recurse -Filter $pair.Filter | ForEach-Object {
                $relative = $_.FullName.Substring((Resolve-Path $pair.Source).Path.Length + 1)
                $shipped = Join-Path $pair.Shipped $relative
                if (-not (Test-Path $shipped)) { $staleAssets += "$relative (missing)" }
                elseif ((Get-FileHash $_.FullName).Hash -ne (Get-FileHash $shipped).Hash) { $staleAssets += $relative }
            }
        }
        if ($staleAssets.Count -gt 0) { Die "assets did not ship: $($staleAssets -join ', ')" }
        Ok "tweaks and inputs deployed and match source"
    }
}

if ($Server) {
    Step "Server"
    if ($WhatIf) { Warn "would build Server.Loader" }
    else {
        & $XMake build -j 4 Server.Loader 2>&1 | Select-Object -Last 3
        if ($LASTEXITCODE -ne 0) { Die "server build failed" }
        Ok "server built"
    }
}

if ($Launcher) {
    Step "Launcher"

    Push-Location $LauncherDir

    # Syntax-check BEFORE packaging. electron-builder happily packages a file with a
    # syntax error, and you only find out when the window comes up blank.
    foreach ($file in @("main.js", "preload.mjs")) {
        node --check $file 2>&1 | Out-Null
        if ($LASTEXITCODE -ne 0) { Pop-Location; Die "$file has a syntax error" }
    }
    Ok "javascript parses"

    # Every declared dependency must actually be installed BEFORE packaging.
    #
    # v0.3.93 shipped a launcher that could not start for anybody: "Cannot find package
    # '7zip-bin'". The package was correctly declared - it arrived with the .7z/.rar
    # support - but nobody ran pnpm install after merging, so electron-builder packaged an
    # app importing modules that were not on disk. Every existing gate passed: the
    # javascript parsed, the ids resolved, the markup balanced.
    #
    # The smoke test did not catch it either, and could not: an uncaught exception in the
    # main process puts up a modal error dialog and the process STAYS ALIVE behind it, so
    # "still running after 8 seconds" is exactly what a fatally broken launcher looks like.
    #
    # This check is the one that would have. It is a directory listing - no launching, no
    # timing, no ambiguity about what "running" means.
    $pkgJson = Get-Content (Join-Path $LauncherDir "package.json") -Raw | ConvertFrom-Json
    $missing = @()

    foreach ($dep in $pkgJson.dependencies.PSObject.Properties.Name) {
        if (-not (Test-Path (Join-Path $LauncherDir "node_modules\$dep"))) { $missing += $dep }
    }

    if ($missing.Count -gt 0) {
        Pop-Location
        Die ("these dependencies are declared but not installed: {0}. Run 'pnpm install' in {1} - packaging now would ship a launcher that cannot start." -f ($missing -join ', '), $LauncherDir)
    }

    Ok "every declared dependency is installed"

    # The launcher's own tests. manifest.selftest.mjs held 113 checks and no gate ever ran it,
    # so they only meant something when somebody remembered. prereq.selftest.mjs lifts real
    # functions out of main.js, which is the one thing here that catches an undeclared
    # identifier before a player presses the button: that is how installFull broke, twice.
    # renderer.selftest.mjs does the same for index.html's inline script, which nothing else reads.
    #
    # ALL of them, the same list Verify runs. This loop knew three of nine: the checks added
    # since (require, undeclared, session, testbuild, menupaths, and the button kit) ran in
    # Verify and not here, and a launcher-only ship does not go through Verify at all.
    $launcherTests = @(
        "require.selftest.mjs", "undeclared.selftest.mjs", "session.selftest.mjs", "testbuild.selftest.mjs",
        "menupaths.selftest.mjs", "manifest.selftest.mjs", "prereq.selftest.mjs", "renderer.selftest.mjs",
        (Join-Path $Repo "tools\tests\launcher_buttons_test.mjs")
    )
    foreach ($test in $launcherTests) {
        $testOutput = node $test 2>&1
        if ($LASTEXITCODE -ne 0) {
            Pop-Location
            $testOutput | Select-Object -Last 20 | ForEach-Object { Write-Host $_ }
            Die "$test failed - nothing was packaged. The failures are printed above; reproduce with: node $test (in $LauncherDir)"
        }
    }
    Ok "launcher selftests pass"

    # The same failure as the check above, one layer over: a file the launcher imports that
    # is not IN the package.
    #
    # v0.3.97 shipped importing './manifest.js' and did not include it, so it died on
    # start with "Cannot find module manifest.js" for everybody who updated - and because
    # the updater lives inside the launcher, nobody could update out of it. The manifest
    # work landed with the import wired up correctly; what nobody touched was the
    # electron-builder "files" list, which is an ALLOWLIST naming each file individually.
    # Add a source file and forget that list and it is silently left out of the build.
    #
    # Every gate passed again, for the same reason as v0.3.93: the javascript parses, the
    # dependencies are installed, and the start-up test runs the SOURCE folder, where the
    # file is present. Only the packaged artifact is missing it, and nothing looked there.
    #
    # Transitive, because manifest.js may import something too - following only main.js
    # would move the same hole one file deeper.
    $allow = @($pkgJson.build.files)
    $pending = [System.Collections.Generic.Queue[string]]::new()
    $seen = @{}
    $notPackaged = @()

    foreach ($f in $allow) { if ($f -match '\.(js|mjs)$') { $pending.Enqueue($f) } }

    while ($pending.Count -gt 0) {
        $file = $pending.Dequeue()
        if ($seen.ContainsKey($file)) { continue }
        $seen[$file] = $true

        $full = Join-Path $LauncherDir $file
        if (-not (Test-Path $full)) { continue }

        foreach ($m in [regex]::Matches((Get-Content $full -Raw), "['""](\./[^'""]+)['""]")) {
            $imported = $m.Groups[1].Value -replace '^\./', ''

            # Covered by a literal entry, or by a directory glob like "fonts/**".
            $covered = $false
            foreach ($entry in $allow) {
                if ($entry -eq $imported) { $covered = $true; break }
                if ($entry -match '^(.+?)/\*\*$' -and $imported.StartsWith($Matches[1] + '/')) { $covered = $true; break }
            }

            if (-not $covered) { $notPackaged += "$imported (imported by $file)" }
            elseif ($imported -match '\.(js|mjs)$') { $pending.Enqueue($imported) }
        }
    }

    if ($notPackaged.Count -gt 0) {
        Pop-Location
        Die ("the launcher imports files that the build does not package: {0}. Add them to build.files in {1}\package.json - packaging now would ship a launcher that cannot start, and cannot update itself out of it." -f (($notPackaged | Sort-Object -Unique) -join ', '), $LauncherDir)
    }

    Ok "every imported file is inside the package"

    # Every id the script reaches for must exist in the markup. Getting this wrong
    # produces a dead button and no error at all.
    $html = Get-Content "index.html" -Raw
    $missing = @()
    foreach ($m in [regex]::Matches($html, "\`$\('([A-Za-z0-9_]+)'\)")) {
        $id = $m.Groups[1].Value
        if ($html -notmatch "id=`"$id`"") { $missing += $id }
    }
    if ($missing.Count -gt 0) { Pop-Location; Die "script references missing ids: $($missing -join ', ')" }
    Ok "every referenced element exists"

    $open  = ([regex]::Matches($html, '<div')).Count
    $close = ([regex]::Matches($html, '</div>')).Count
    if ($open -ne $close) { Pop-Location; Die "unbalanced divs: $open open, $close close" }
    Ok "markup balanced"

    # makensis cannot open a file whose full path reaches Windows' old 260-character limit,
    # and pnpm's folder names put electron-builder's installer templates within a few
    # characters of it. From a worktree with a long folder name the app builds, the installer
    # does not, and all this script said was "packaging failed" (2026-12-08, a worktree named
    # CyberpunkMP-launcher-require: 268 characters). Measured here, before the build, with the
    # fix in the message.
    $longestTemplate = 0
    $templatesUnreadable = $false
    try {
        Get-ChildItem (Join-Path $LauncherDir "node_modules\.pnpm") -Directory -Filter "app-builder-lib@*" -ErrorAction Stop |
            ForEach-Object { Join-Path $_.FullName "node_modules\app-builder-lib\templates\nsis" } |
            Where-Object { Test-Path $_ } |
            ForEach-Object { Get-ChildItem $_ -Recurse -File -ErrorAction Stop } |
            ForEach-Object { if ($_.FullName.Length -gt $longestTemplate) { $longestTemplate = $_.FullName.Length } }
    }
    catch [System.IO.PathTooLongException] { $templatesUnreadable = $true }
    catch { Warn "could not measure the installer templates' paths ($($_.Exception.Message)) - packaging will say if they are too long" }

    if ($templatesUnreadable -or $longestTemplate -ge 260) {
        $reach = if ($templatesUnreadable) { "over 260" } else { "$longestTemplate" }
        Pop-Location
        Die "this checkout's path is too long to build the installer from: electron-builder's installer templates reach $reach characters under $LauncherDir, and makensis stops at 259. Ship from a checkout with a shorter folder name (a worktree called NCO-rel beside the repo works), then run pnpm install there."
    }
    if ($longestTemplate -gt 0) { Ok "installer templates fit in a path ($longestTemplate of 259 characters)" }

    if ($WhatIf) { Warn "would package launcher" }
    else {
        pnpm run dist 2>&1 | Select-Object -Last 2
        if ($LASTEXITCODE -ne 0) { Pop-Location; Die "packaging failed" }
        Ok "packaged"

        # SMOKE TEST: does the thing we just built actually start?
        #
        # `node --check` proves the file PARSES. It cannot catch anything that only fails
        # when the module is executed - and the one that got through was exactly that: a
        # const read before its declaration, which is valid syntax and throws on load.
        # v0.1.18 shipped a launcher that could not open at all, for everybody, and every
        # check passed.
        #
        # Starting it and seeing whether it is still alive a few seconds later is crude,
        # but it is the difference between shipping a broken launcher and not.
        $built = Join-Path $LauncherDir "dist\win-unpacked\Night City Online Launcher.exe"
        if (-not (Test-Path $built)) {
            Warn "no unpacked build to smoke test - skipping"
        } else {
            # Close any running launcher FIRST, immediately before the test.
            #
            # Pre-flight already does this, but the build between then and now takes
            # minutes and people reopen the launcher in the meantime. The app holds a
            # single-instance lock so nxm:// downloads reach the copy already open, so a
            # second instance quits cleanly with code 0 - which this check read as "the
            # launcher will not start for anyone" and refused to ship a perfectly good
            # build.
            Get-Process -ErrorAction SilentlyContinue |
                Where-Object { $_.ProcessName -like 'Night City Online*' -or $_.ProcessName -like 'NightCityOnline*' } |
                Stop-Process -Force -ErrorAction SilentlyContinue
            Start-Sleep -Seconds 2

            $proc = Start-Process -FilePath $built -PassThru -WindowStyle Minimized
            Start-Sleep -Seconds 8

            if ($proc.HasExited) {
                Pop-Location

                # Exit code 0 within seconds almost always means it lost the
                # single-instance race to a copy that was reopened mid-build, not that it
                # is broken. Say so, rather than sending someone hunting a startup crash
                # that does not exist.
                if ($proc.ExitCode -eq 0) {
                    Die "the launcher exited cleanly on startup - close any running copy and ship again"
                }

                Die "the packaged launcher crashed on startup (code $($proc.ExitCode)) - it would not start for anyone"
            }

            Stop-Process -Id $proc.Id -Force -ErrorAction SilentlyContinue
            Ok "launcher starts and stays running"
        }
    }

    Pop-Location
}

# ---------------------------------------------------------------------------
# Publish
# ---------------------------------------------------------------------------

if ($WhatIf) { Write-Host "`n(dry run - nothing published)" -ForegroundColor Yellow; exit 0 }

Step "Publish"

$uploads = @()

if ($Mod) {
    # Full payload, so redscript fixes reach people too - shipping only the DLL meant
    # script changes silently never arrived.
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $stage = Join-Path $env:TEMP ("ship_" + (Get-Date -Format 'HHmmss'))
    New-Item -ItemType Directory -Path $stage -Force | Out-Null
    Copy-Item "distrib\launcher\mod\CyberpunkMP.dll" $stage
    Copy-Item "distrib\launcher\mod\assets" (Join-Path $stage "assets") -Recurse
    Copy-Item "distrib\launcher\mod\Rpc"    (Join-Path $stage "Rpc")    -Recurse

    $payload = Join-Path $env:TEMP "ModPayload.zip"
    if (Test-Path $payload) { Remove-Item -LiteralPath $payload -Force }
    [System.IO.Compression.ZipFile]::CreateFromDirectory($stage, $payload,
        [System.IO.Compression.CompressionLevel]::Optimal, $false)

    # COMPILE WHAT IS ACTUALLY SHIPPING, before it is uploaded.
    #
    # The earlier CheckScripts compiled the REPO, and the repo was always fine - which is how
    # v0.3.115-.117 went out with a payload that could not compile while the gate reported OK.
    # redscript aborts the WHOLE mod on one bad file, so a payload-only defect is total: no
    # menu, no chat, no HUD, indistinguishable from the mod doing nothing.
    #
    # The ZIP is unpacked rather than the stage folder checked, so what is compiled is what
    # gets uploaded. If unpacking fails, the stage is compiled instead and says so.
    $checkDir = Join-Path $env:TEMP "nco-ship-payload-check"
    if (Test-Path $checkDir) { Remove-Item $checkDir -Recurse -Force }

    $checkRoot = $null
    try {
        [System.IO.Compression.ZipFile]::ExtractToDirectory($payload, $checkDir)
        $checkRoot = $checkDir
    } catch {
        Warn "could not unpack the payload to check it ($($_.Exception.Message)) - compiling the stage instead"
        $checkRoot = $stage
    }

    $payloadScripts = Join-Path $checkRoot "assets\redscript"
    & (Join-Path $PSScriptRoot "CheckScripts.ps1") -ScriptDir $payloadScripts | Out-Null

    if ($LASTEXITCODE -ne 0) {
        Write-Host ""
        & (Join-Path $PSScriptRoot "CheckScripts.ps1") -ScriptDir $payloadScripts   # visibly, so the errors are readable
        Die "the STAGED PAYLOAD does not compile - not publishing. The repo compiling is a different question from the payload compiling; this is the one players live with."
    }

    Ok "staged payload compiles"

    $uploads += $payload
    $uploads += (Join-Path $Repo "distrib\launcher\mod\CyberpunkMP.dll")
    Ok "mod payload staged"

    # FullInstall.zip - what a NEW player gets. Rebuilt every ship.
    #
    # This is the launcher's "Install everything" download, and it went missing entirely
    # when releases became versioned: it lived only on one old tag, and the launcher was
    # still building its URL from a constant that had been deleted. First-time install
    # was broken outright and nothing surfaced it, because nobody does a fresh install
    # while they already have one.
    #
    # Assembled rather than copied forward, so the mod inside is the build being shipped.
    # The old zip carried a mod from days earlier, which meant a new player installed a
    # stale build and was immediately asked to update.
    $base = Join-Path $Repo "publish\fullinstall-base"
    if (-not (Test-Path $base)) {
        Warn "no publish\fullinstall-base - FullInstall.zip NOT shipped, new installs will fail"
    } else {
        $fullStage = Join-Path $env:TEMP ("fullinstall_" + (Get-Date -Format 'HHmmss'))
        New-Item -ItemType Directory -Path $fullStage -Force | Out-Null

        # The parts that do not change: prerequisites and their licence texts.
        Copy-Item (Join-Path $base "*") $fullStage -Recurse -Force

        # The part that does: this build's mod.
        $modOut = Join-Path $fullStage "mod"
        New-Item -ItemType Directory -Path $modOut -Force | Out-Null
        Copy-Item "distrib\launcher\mod\CyberpunkMP.dll" $modOut
        Copy-Item "distrib\launcher\mod\assets" (Join-Path $modOut "assets") -Recurse
        Copy-Item "distrib\launcher\mod\Rpc"    (Join-Path $modOut "Rpc")    -Recurse

        # Instructions ship INSIDE the package, where someone who downloaded a zip will
        # actually look. The Discord post has told people to read this file for days
        # while it was not there.
        if (Test-Path (Join-Path $Repo "publish\INSTALL.txt")) {
            Copy-Item (Join-Path $Repo "publish\INSTALL.txt") $fullStage
        }

        $fullZip = Join-Path $env:TEMP "FullInstall.zip"
        if (Test-Path $fullZip) { Remove-Item -LiteralPath $fullZip -Force }
        [System.IO.Compression.ZipFile]::CreateFromDirectory($fullStage, $fullZip,
            [System.IO.Compression.CompressionLevel]::Optimal, $false)

        $uploads += $fullZip
        Ok "full install package assembled ($([math]::Round((Get-Item $fullZip).Length/1MB,1)) MB)"
    }
}

# ---------------------------------------------------------------------------
# EVERY release carries the whole runtime set, whatever was actually rebuilt.
#
# "releases/latest/download/<name>" is how the launcher finds all of this, and `latest`
# moves to whatever was published last. A launcher-only ship used to publish ONLY the
# installer - so the moment v0.3.1 went out, every launcher in existence got a 404 for
# server.json, fell back to 127.0.0.1, decided its own PC was the server and reported it
# offline. The mod update check broke the same way.
#
# Nothing about that ship was wrong except what it left out, and it looked completely
# clean: every check passed. So completeness cannot be a property of which switches were
# passed - it has to be checked here, every time.
# ---------------------------------------------------------------------------

# The small published files, which are decided by people rather than by a build.
# Required here means "must exist LOCALLY to stage" - modlist.json is optional at this
# stage only because an unchanged copy rides forward from the previous release; the
# promote gate below still hard-requires it ON the release, because every launcher
# fetches it from releases/latest unconditionally. The two answers different questions.
$sideFiles = @(
    @{ Path = "publish\modlist.json";            Label = "mod list";       Required = $false },
    @{ Path = "publish\server.json";             Label = "server address"; Required = $true  },
    @{ Path = "publish\roles.json";              Label = "role map";       Required = $false },
    @{ Path = "publish\assistant-updates.json";  Label = "dev updates";    Required = $false }
)

foreach ($side in $sideFiles) {
    $full = Join-Path $Repo $side.Path
    if (Test-Path $full) {
        $uploads += $full
        Ok "$($side.Label) staged"
    } elseif ($side.Required) {
        Die "missing $($side.Path) - every launcher would fall back to 127.0.0.1 and report the server offline"
    } else {
        Warn "no $($side.Path) - that feature will be inert for everyone"
    }
}

# ---------------------------------------------------------------------------
# THE ADDRESS EVERY PLAYER DIALS IS DECIDED ON main AND SHIPPED FROM ANYWHERE.
#
# v0.3.115 was cut from feat/world-state, whose copy of server.json predated the server
# migration. This step duly published it, and every launcher went back to dialling a node
# that had been retired the day before. Both servers ran normally the entire time; the
# launcher's Checkup named the fault precisely ("Server target - <dead>:11778 - the
# published server") and it still took an hour, because valid JSON pointing at a dead host
# passes the notes gate, Verify and the manifest without a murmur.
#
# So it gets checked here, where the file is actually published, for the same reason the
# completeness check above exists: nothing about that ship was wrong except what it carried.
# ---------------------------------------------------------------------------

$serverJson = Join-Path $Repo "publish\server.json"
$shipBranch = (& git -C $Repo rev-parse --abbrev-ref HEAD 2>$null)

if ((Test-Path $serverJson) -and $shipBranch -and $shipBranch -ne "main") {
    $mainCopy = & git -C $Repo show origin/main:publish/server.json 2>$null

    if ($LASTEXITCODE -ne 0 -or -not $mainCopy) {
        Warn "cannot read publish\server.json from origin/main - fetch main, then compare by hand before trusting this ship"
    }
    else {
        $here  = ((Get-Content $serverJson -Raw) -replace "`r`n", "`n").TrimEnd()
        $there = (($mainCopy -join "`n") -replace "`r`n", "`n").TrimEnd()

        if ($here -ne $there) {
            Die @"
publish\server.json differs from origin/main, and this ship publishes THIS copy.

  shipping from: $shipBranch

That file is canonical on main. A stale copy on a feature branch silently repoints every
launcher at whatever address the branch remembers - which is exactly how v0.3.115 sent the
whole player base to a retired node while both servers were running fine.

  Fix:  git checkout origin/main -- publish/server.json

then re-run. If the difference here is deliberate, land it on main first - the workflow
that republishes this asset only watches main, so anything else is a change that survives
one ship and then silently reverts on the next one cut from a different branch.
"@
        }
        Ok "server address matches origin/main"
    }
}

# The world template every player loads.
#
# Zipped here rather than stored zipped, so the save stays inspectable in the repo - being
# able to read its metadata is how we know what state it is in. The launcher extracts it
# into the player's saves folder and stamps it newest; see ensureTemplateSave.
# One per body type. Body gender cannot be changed in game - not at a ripperdoc, not at a
# mirror - so the only way to offer both is to ship both worlds and let the launcher
# install whichever was chosen.
#
# The male one is optional: while it does not exist the launcher shows that choice as
# unavailable rather than pretending to honour it.
Add-Type -AssemblyName System.IO.Compression.FileSystem

$templates = @(
    @{ Dir = "publish\character-template";      Zip = "character-template.zip";      Label = "female" },
    @{ Dir = "publish\character-template-male"; Zip = "character-template-male.zip"; Label = "male"   }
)

foreach ($template in $templates) {
    $templateDir = Join-Path $Repo $template.Dir

    if (-not (Test-Path (Join-Path $templateDir "sav.dat"))) {
        if ($template.Label -eq "female") {
            Warn "no $($template.Dir)\sav.dat - players will load their own saves instead"
        } else {
            Warn "no $($template.Label) template yet - that body type stays unavailable in the launcher"
        }
        continue
    }

    $templateZip = Join-Path $env:TEMP $template.Zip
    if (Test-Path $templateZip) { Remove-Item -LiteralPath $templateZip -Force }

    # Staged WITHOUT the README. That folder becomes a save directory on the player's
    # machine and Cyberpunk reads it looking for saves - a stray markdown file there is at
    # best noise and at worst something the game tries to parse.
    $templateStage = Join-Path $env:TEMP ("template_" + $template.Label + "_" + (Get-Date -Format 'HHmmss'))
    if (Test-Path $templateStage) { Remove-Item -LiteralPath $templateStage -Recurse -Force }
    New-Item -ItemType Directory -Path $templateStage -Force | Out-Null

    foreach ($part in @("sav.dat", "metadata.9.json", "screenshot.png")) {
        $from = Join-Path $templateDir $part
        if (Test-Path $from) { Copy-Item $from $templateStage }
    }

    [System.IO.Compression.ZipFile]::CreateFromDirectory($templateStage, $templateZip,
        [System.IO.Compression.CompressionLevel]::Optimal, $false)

    $uploads += $templateZip
    Ok "$($template.Label) world template staged ($([math]::Round((Get-Item $templateZip).Length/1MB,1)) MB)"
}

# The mod artifacts. Rebuilt above when -Mod, carried forward from the previous release
# otherwise, so a launcher-only ship never leaves players unable to update the mod.
if (-not $Mod) {
    $carry = Join-Path $env:TEMP ("ship_carry_" + (Get-Date -Format 'HHmmss'))
    New-Item -ItemType Directory -Path $carry -Force | Out-Null

    # The LATEST RELEASE as GitHub defines it - never a pre-release, never a draft.
    # `gh release view` with no tag returns the newest release INCLUDING pre-releases,
    # which is how a launcher-only ship once carried a test build's mod to every player:
    # the wrong DLL went out looking exactly like a clean ship, and nobody could connect.
    $carryFrom = Invoke-Native { & gh api "repos/$GhRepo/releases/latest" -q .tag_name }

    if (-not $carryFrom) {
        Warn "no previous release to carry the mod forward from - this release will have no mod payload"
    } else {
        $carried = 0

        # The manifest travels WITH the payload it describes: carried bytes are unchanged
        # bytes, so the previous signature stays valid and re-signing is not needed. Old
        # releases predate the manifest - a missing one here is the migration state, not
        # a fault (the launcher treats absent as legacy).
        foreach ($name in @("ModPayload.zip", "CyberpunkMP.dll", "FullInstall.zip", "server-manifest.json", "server-manifest.json.sig")) {
            Invoke-Native { & gh release download $carryFrom --repo $GhRepo --dir $carry --pattern $name } | Out-Null

            $got = Join-Path $carry $name
            if (Test-Path $got) { $uploads += $got; $carried++ }
            else { Warn "could not carry $name forward from $carryFrom" }
        }

        if ($carried -gt 0) { Ok "$carried mod artifact(s) carried forward from $carryFrom" }
        else { Warn "nothing could be carried forward from $carryFrom" }
    }
}

# The bundle a NEW player installs and the DLL an EXISTING player updates to must be
# the same bytes. They diverged once: FullInstall carried a months-old mod while the
# update path stayed current, so every fresh install was refused by the server with a
# protocol mismatch - while everyone already installed connected fine, which made it
# invisible until real new players arrived. Checked here on EVERY ship, whichever
# branch staged the files.
$dllUpload  = $uploads | Where-Object { (Split-Path $_ -Leaf) -eq "CyberpunkMP.dll" } | Select-Object -First 1
$fullUpload = $uploads | Where-Object { (Split-Path $_ -Leaf) -eq "FullInstall.zip" } | Select-Object -First 1
if ($dllUpload -and $fullUpload) {
    Add-Type -AssemblyName System.IO.Compression.FileSystem
    $zipCheck = [System.IO.Compression.ZipFile]::OpenRead($fullUpload)
    try {
        $entry = $zipCheck.Entries | Where-Object { $_.FullName -replace '\\', '/' -eq "mod/CyberpunkMP.dll" } | Select-Object -First 1
        if (-not $entry) { Die "FullInstall.zip contains no mod/CyberpunkMP.dll - a new player would install no mod at all" }

        $tmpDll = Join-Path $env:TEMP "fullinstall_dll_check.dll"
        [System.IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $tmpDll, $true)
        $bundleHash  = (Get-FileHash $tmpDll   -Algorithm SHA256).Hash
        $releaseHash = (Get-FileHash $dllUpload -Algorithm SHA256).Hash
        Remove-Item $tmpDll -Force

        if ($bundleHash -ne $releaseHash) {
            Die "FullInstall.zip carries a DIFFERENT mod than the release's CyberpunkMP.dll - new players would be refused with a protocol mismatch. Rebuild FullInstall from the current payload before shipping."
        }
        Ok "FullInstall's mod matches the release DLL"
    } finally { $zipCheck.Dispose() }
}

if ($Launcher) {
    # Take the version from package.json rather than repeating it here. electron-builder
    # stamps the installer filename with it, so a hardcoded number breaks this copy the
    # first time the version moves - silently shipping nothing, or the previous build.
    # ONE installer, under a stable name.
    #
    # This used to upload the same ~99MB file twice - once versioned, because latest.yml
    # names the file the auto-updater fetches, and once stable-named because every shared
    # link points at it. Plus a ~98MB portable build. Nearly 300MB per ship, of which two
    # thirds was the same bytes twice, pushed over Wi-Fi.
    #
    # That was the actual cause of three failed ships in one night: not a broken network,
    # just a multi-minute upload with plenty of time to hit a blip. electron-builder does
    # not require a version in the filename - latest.yml records whatever name is used -
    # so one file satisfies both the updater and the links.
    $built = Join-Path $LauncherDir "dist\NightCityOnline-Setup.exe"
    if (-not (Test-Path $built)) { Die "no installer at '$built' - did the build actually run?" }
    $uploads += $built

    # The portable build is a third copy of the same application, and the installer is
    # what everyone is pointed at. Uploaded only when explicitly asked for.
    if ($Portable) {
        $portableBuilt = Join-Path $LauncherDir "dist\NightCityOnline-Portable.exe"
        if (Test-Path $portableBuilt) {
            $portable = Join-Path $env:TEMP "NightCityOnline-Launcher.exe"
            Copy-Item $portableBuilt $portable -Force
            $uploads += $portable
        }
    }

    # latest.yml IS the auto-update mechanism: version, filename, and hash. Without it
    # electron-updater has nothing to compare against and every launcher silently stays
    # on the version it was installed at, which is the exact problem this replaced.
    $latestYml = Join-Path $LauncherDir "dist\latest.yml"
    if (-not (Test-Path $latestYml)) { Die "no latest.yml - is the github publish config still in package.json?" }
    $uploads += $latestYml

    # Kept for launchers too old to contain the auto-updater. They read the version out of
    # this filename and tell their owner to download manually. Harmless once everyone is
    # past 0.1.3, and the only thing those builds can still see.
    $marker = Join-Path $env:TEMP "launcher-version-$version.txt"
    Set-Content -Path $marker -Value $version -Encoding UTF8
    $uploads += $marker

    Ok "launcher $version staged"
}

# ---------------------------------------------------------------------------
# The signed manifest - generated fresh whenever this ship built the payload, because
# that is exactly when the protocol hashes and file hashes on this machine describe the
# bytes being shipped (docs/MANIFEST-ARCHITECTURE.md 9.1). Launcher-only ships carried
# the previous manifest forward above, alongside the unchanged payload it describes.
# ---------------------------------------------------------------------------

if ($Mod) {
    $manifestKeyFile = if ($env:NCO_MANIFEST_KEY_FILE) { $env:NCO_MANIFEST_KEY_FILE }
                       else { Join-Path $env:USERPROFILE ".nco-manifest-key" }

    if (-not (Test-Path $manifestKeyFile)) {
        if ($RequireManifest) { Die "no manifest signing key at $manifestKeyFile - run tools\manifest\keygen.cjs first" }
        # Loud but not fatal, deliberately: only owners hold keys, and a contributor
        # shipping a fix must not be blocked by a file they are not supposed to have.
        # A manifest-less release is the migration state every launcher understands.
        Warn "no manifest signing key at $manifestKeyFile - shipping WITHOUT server-manifest.json."
        Warn "Players get no manifest verification from this release. Run tools\manifest\keygen.cjs to fix permanently."
    } else {
        Step "Manifest"

        # The protocol identity this build was generated with - parsed from the netpack
        # output the build above just regenerated. Wrong-or-stale values here would name
        # the wrong protocol in every diagnostic, so absence is a hard stop, not a guess.
        $gensDir = Join-Path $Repo "build\.gens\Protocol\windows\x64\release\rules\netpack"
        $clientGen = Join-Path $gensDir "client.gen.h"
        $serverGen = Join-Path $gensDir "server.gen.h"
        if (-not (Test-Path $clientGen) -or -not (Test-Path $serverGen)) {
            Die "no generated protocol headers under $gensDir - did the mod build actually run?"
        }
        $protoClient = (Select-String -Path $clientGen -Pattern 'kIdentifier = (0x[0-9a-fA-F]+)ULL').Matches[0].Groups[1].Value
        $protoServer = (Select-String -Path $serverGen -Pattern 'kIdentifier = (0x[0-9a-fA-F]+)ULL').Matches[0].Groups[1].Value
        if (-not $protoClient -or -not $protoServer) { Die "could not parse kIdentifier from the generated headers" }

        # The previous manifest, for same-day serial arithmetic. Absent is fine - first
        # manifest of the day, or first manifest ever - so the failed download is
        # tolerated and detected by Test-Path, the same shape the carry block uses.
        $prevManifest = Join-Path $env:TEMP "ship_prev_manifest.json"
        if (Test-Path $prevManifest) { Remove-Item $prevManifest -Force }
        Invoke-Native { & gh release download --repo $GhRepo --pattern "server-manifest.json" --output $prevManifest } | Out-Null

        $manifestOut = Join-Path $env:TEMP "server-manifest.json"
        if (Test-Path $manifestOut) { Remove-Item $manifestOut -Force }

        $genArgs = @(
            (Join-Path $Repo "tools\manifest\generate-manifest.cjs"),
            '--staged', $stage,
            '--source', (Join-Path $Repo "publish\manifest-source.json"),
            '--out', $manifestOut,
            '--release', $Tag,
            '--channel', 'production',
            '--protocol-client', $protoClient,
            '--protocol-server', $protoServer,
            '--payload-zip', $payload,
            # The curated Nexus list, so the generator can ask whether satisfying any
            # entry's requires would install something the compatibility section calls
            # critically incompatible - the 22114 shape, which was caught by hand.
            '--modlist', (Join-Path $Repo "publish\modlist.json"),
            # The first launcher release that understands manifests. Bump deliberately,
            # never as a side effect - raising it strands older launchers on the legacy
            # path, which is a decision, not housekeeping.
            '--min-launcher', '0.3.97'
        )
        if (Test-Path $prevManifest) { $genArgs += @('--previous-manifest', $prevManifest) }

        Invoke-Native { & node @genArgs }
        if ($LASTEXITCODE -ne 0) { Die "manifest generation refused (RELEASE BLOCKED) - fix the source list and re-run" }

        Invoke-Native { & node (Join-Path $Repo "tools\manifest\sign.cjs") $manifestOut }
        if ($LASTEXITCODE -ne 0) { Die "manifest signing failed" }

        # Verified against the keys the LAUNCHER pins, not merely against the key that
        # signed - a manifest signed by a key no launcher trusts would verify locally and
        # fail on every player's machine. The pins are read from main.js itself, so this
        # gate and the launcher can never quietly disagree about who is trusted.
        $pins = Select-String -Path (Join-Path $LauncherDir "main.js") -Pattern "'(ed25519-public:[^']+)'" -AllMatches
        $pinLines = $pins.Matches | ForEach-Object { $_.Groups[1].Value }
        if (-not $pinLines) { Die "no pinned manifest keys found in main.js - the launcher cannot verify anything this signs" }
        $pinFile = Join-Path $env:TEMP "ship_pinned_keys.txt"
        Set-Content -Path $pinFile -Value ($pinLines -join "`n") -Encoding ASCII

        Invoke-Native { & node (Join-Path $Repo "tools\manifest\verify.cjs") $manifestOut $pinFile }
        if ($LASTEXITCODE -ne 0) { Die "the signed manifest does not verify against the launcher's pinned keys - this machine's key is not pinned. Add its public line to MANIFEST_PUBKEYS in main.js (and ship that launcher) first." }

        $uploads += $manifestOut
        $uploads += "$manifestOut.sig"
        Ok "manifest generated, signed and verified against the launcher's pins"
    }
}

if ($uploads.Count -eq 0) { Warn "nothing to publish"; exit 0 }

# Create the release if this version has never been published.
#
# Marked --latest deliberately. Everything downstream resolves through /releases/latest -
# the auto-updater, the status page download button, the launcher's own links - so a
# release that is not flagged latest is a release nobody receives. That already happened
# once: a build sat published-but-not-latest while every download link quietly served an
# older one.
# Asked as a LIST rather than "view this tag". A missing release makes `gh release view`
# print to stderr, and PowerShell 5.1 turns native stderr into an ErrorRecord that
# $ErrorActionPreference='Stop' treats as fatal - so probing for absence killed the whole
# ship, after the version had already been bumped and everything built.
$existingTags = (gh release list --repo $GhRepo --limit 100 --json tagName | ConvertFrom-Json).tagName

# Created as a PRERELEASE, and only promoted to latest once the files are verified.
#
# Everything downstream resolves through /releases/latest - the auto-updater, the status
# page, the launcher's links. Marking a release latest before its assets are up means any
# interruption leaves the current release pointing at files that are not there. That is
# not hypothetical: a 98MB upload timed out mid-flight on v0.1.6, leaving latest.yml
# published and the installer it names missing, so every launcher checking for updates
# would have got a 404. Nothing is "current" until it is complete.
if ($existingTags -notcontains $Tag) {
    Step "Create release $Tag"
    $branch = git rev-parse --abbrev-ref HEAD
    gh release create $Tag --repo $GhRepo `
        --target $branch `
        --title "Night City Online BETA $Tag" `
        --notes-file (Join-Path $Repo "publish\release-notes.md") `
        --prerelease 2>&1 | Select-Object -Last 1
    if ($LASTEXITCODE -ne 0) { Die "could not create release $Tag" }
    Ok "release created (held back until its files are verified)"
} else {
    # Refresh the notes so the launcher's patch-notes panel and the Discord post cannot
    # disagree with what was actually written.
    gh release edit $Tag --repo $GhRepo --notes-file (Join-Path $Repo "publish\release-notes.md") 2>&1 | Out-Null
}

# Uploads are retried. These are ~100MB over a home connection, and a transient timeout
# should cost a retry rather than the whole ship.
$uploaded = $false
foreach ($attempt in 1..4) {
    Invoke-Native { gh release upload $Tag @uploads --repo $GhRepo --clobber }

    if ($LASTEXITCODE -eq 0) { $uploaded = $true; break }

    if ($attempt -lt 4) {
        # Long enough for a DNS hiccup or a dropped route to recover. These are ~100MB
        # uploads over a home connection; failing fast helps nobody.
        Warn "upload attempt $attempt failed (exit $LASTEXITCODE) - retrying in 20s"
        Start-Sleep -Seconds 20
    }
}
if (-not $uploaded) { Die "upload failed after 4 attempts - $Tag is still a prerelease, so nothing is pointing at it" }

# Confirm what is actually on the release, rather than assuming the upload worked.
Step "Verify"
$release = gh api "repos/$GhRepo/releases/tags/$Tag" | ConvertFrom-Json
foreach ($asset in $release.assets) {
    "  {0,-34} {1,7} MB  {2}" -f $asset.name, [math]::Round($asset.size/1MB,1), $asset.updated_at
}

# The auto-updater cannot work without these two, and a release missing them fails in the
# worst way: silently, on everyone else's machine, days later.
$names = $release.assets.name

if ($Launcher) {
    foreach ($required in @("latest.yml", "NightCityOnline-Setup.exe")) {
        if ($names -notcontains $required) { Die "release is missing $required - auto-update would be broken" }
    }
    Ok "auto-update assets present"
}

if ($Mod -and $names -notcontains "ModPayload.zip") { Die "release is missing ModPayload.zip" }

# The runtime set, checked BEFORE this tag becomes `latest`.
#
# Every one of these is fetched by the launcher from releases/latest/download/, so a
# release without them does not fail here - it fails on everybody else's machine, quietly,
# as "server offline" or a mod that will not update. That is exactly what v0.3.1 did, and
# every check in this script passed while it happened.
#
# Checked against what GitHub actually has, not against what we meant to upload.
foreach ($required in @("server.json", "modlist.json", "ModPayload.zip", "CyberpunkMP.dll")) {
    if ($names -notcontains $required) {
        Die "release is missing $required - promoting it would break every launcher. Nothing was promoted; $Tag is still a prerelease."
    }
}

# When this ship staged a manifest, the release must carry BOTH halves - a manifest
# without its signature reads as tampering to every launcher, which is worse than no
# manifest at all.
if (($uploads | Where-Object { (Split-Path $_ -Leaf) -eq "server-manifest.json" })) {
    foreach ($required in @("server-manifest.json", "server-manifest.json.sig")) {
        if ($names -notcontains $required) {
            Die "release is missing $required - a manifest without its signature fails verification on every launcher. Nothing was promoted."
        }
    }
    Ok "manifest pair present"
}
Ok "runtime assets complete"

# Only NOW does this become the release everyone receives.
gh release edit $Tag --repo $GhRepo --prerelease=false --latest 2>&1 | Out-Null
if ($LASTEXITCODE -ne 0) { Die "uploaded fine but could not mark $Tag as latest - nobody will be offered it" }
Ok "promoted to latest"

# ---------------------------------------------------------------------------
# Announce
# ---------------------------------------------------------------------------

if (-not $NoAnnounce) {
    Step "Announce"
    $announce = @{ Tag = $Tag }
    if ($Highlights) { $announce.Highlights = $Highlights }

    & (Join-Path $Repo "tools\AnnounceRelease.ps1") @announce

    if ($LASTEXITCODE -ne 0) {
        # Not fatal. The build is already published and working; a failed Discord post is
        # worth knowing about but is not a reason to treat the ship as failed.
        Warn "announcement failed - post it by hand: tools\AnnounceRelease.ps1 -Tag $Tag"
    }
}

Write-Host "`nShipped $Tag." -ForegroundColor Green
