# DoctorBuildEnv.ps1 - catches environment rot before it costs a shipping evening.
#
# WHY THIS EXISTS
#
# On 2026-09-10 the test.29 ship took SIX attempts (tags 23-28 burned) because the build
# environment had rotted invisibly while the code was fine:
#
#   - the xmake package cache (%LOCALAPPDATA%\.xmake) had been wiped mid-day, so every
#     C++ unit test failed on missing nlohmann/glm/spdlog headers;
#   - restoring it was a SILENT NO-OP twice, because stale fetch caches still claimed the
#     hollow package dirs were installed;
#   - and the surviving PCHs in build\.objs were baked against the OLD Windows SDK while
#     fresh compiles used the new one - C2011 corecrt redefinitions that survived even a
#     full `xmake f -c` reconfigure, because the .pch lives outside the config.
#
# Every one of those is a one-line check BEFORE a build and a forensic session after one.
# This script is that check. It runs first in Verify, read-only apart from one fingerprint
# file under build\, and every failure says what / where / fix per the repo rule.
#
#   .\tools\DoctorBuildEnv.ps1            # check this machine
#   .\tools\DoctorBuildEnv.ps1 -SelfTest  # exercise the detectors against a temp tree
#
# Exit 0 = environment sound. Exit 1 = at least one finding; details printed.
[CmdletBinding()]
param(
    [switch]$SelfTest
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------
# Detectors - pure functions over paths, so the selftest can aim them at a temp tree.
# ---------------------------------------------------------------------------

# ONE walk of the xmake package tree (letter/pkg/ver/hash). Both the hollow-package
# detector and the environment fingerprint read the result, so a doctor run enumerates the
# cache once instead of twice. A row per version dir: its pkg/ver label, the hash-dir
# leaves beneath it, and whether the version subtree holds any file at all - emptiness by
# first-entry enumeration, not a full count, because this runs on every Verify.
function Get-PackageTree {
    param([Parameter(Mandatory)][string]$PackagesRoot)

    $rows = @()
    if (-not (Test-Path $PackagesRoot)) { return $rows }

    foreach ($letter in [System.IO.Directory]::EnumerateDirectories($PackagesRoot)) {
        foreach ($pkg in [System.IO.Directory]::EnumerateDirectories($letter)) {
            foreach ($ver in [System.IO.Directory]::EnumerateDirectories($pkg)) {
                $hashes = @()
                foreach ($hash in [System.IO.Directory]::EnumerateDirectories($ver)) {
                    $hashes += (Split-Path $hash -Leaf)
                }
                $first = $null
                foreach ($f in [System.IO.Directory]::EnumerateFiles($ver, '*', 'AllDirectories')) { $first = $f; break }
                $rows += [pscustomobject]@{
                    Label    = (Split-Path $pkg -Leaf) + '/' + (Split-Path $ver -Leaf)
                    Hashes   = $hashes
                    HasFiles = [bool]$first
                }
            }
        }
    }
    return $rows
}

# A package install that is a directory skeleton with NO files is a lie xmake will happily
# repeat: its fetch caches keep answering "installed" for a dir the wipe emptied, and
# nothing re-checks the bytes. Read straight off the single walk above.
function Get-HollowPackages {
    param([AllowEmptyCollection()][object[]]$Tree = @())
    return @($Tree | Where-Object { -not $_.HasFiles } | ForEach-Object { $_.Label })
}

# The package NAMES the build actually declares, across every xmake.lua. A hollow package
# whose name is NOT in here is a STRAY skeleton nobody requires - left by someone once
# typing the wrong name (`xmake require opus` when the dep is `libopus`). The build never
# looks at it, so it is harmless to the build; but the old advice ("delete then re-require")
# RECREATES it, because the name it re-requires is not a real package. So the doctor must
# split needed-and-hollow from stray-and-hollow and advise each differently.
function Get-DeclaredPackages {
    param([Parameter(Mandatory)][string]$RepoRoot)

    $names = @{}
    foreach ($lua in (Get-ChildItem $RepoRoot -Recurse -Filter xmake.lua -ErrorAction SilentlyContinue)) {
        # Strip Lua line comments FIRST. The root xmake.lua carries a comment that quotes
        # "opus" to warn it is not a package ('"libopus", not "opus"') - without this the
        # extractor read that comment as a declaration and classified a stray opus/ as
        # NEEDED, which is the exact bug this fixes (Atlas: the-build-doctor-tells-you-to-
        # re-require-a-hollow-package). Package names never contain '--', so this is safe.
        $text = ((Get-Content $lua.FullName) -replace '--.*$', '') -join "`n"
        foreach ($call in [regex]::Matches($text, '(?s)add_(?:requires|packages)\s*\((.*?)\)')) {
            foreach ($q in [regex]::Matches($call.Groups[1].Value, '"([^"]+)"')) {
                # first token drops the version: "libopus 1.5.2" -> "libopus"
                $base = ($q.Groups[1].Value -split '\s+')[0]
                if ($base) { $names[$base] = $true }
            }
        }
    }
    return $names.Keys
}

# The environment fingerprint: everything a compiled artifact silently bakes in. If any
# of it changes while build\.objs still holds artifacts from the old world, the next
# build MIXES worlds - the exact C2011 two-SDK failure - so the artifacts must go first.
function Get-EnvFingerprint {
    param(
        [Parameter(Mandatory)][string]$ConfPath,
        [AllowEmptyCollection()][object[]]$PackageTree = @(),
        [Parameter(Mandatory)][string]$SdkIncludeRoot,
        [AllowEmptyCollection()][string[]]$MsvcToolsRoot = @()
    )

    $parts = @()

    if (Test-Path $ConfPath) {
        $conf = Get-Content $ConfPath -Raw
        foreach ($k in 'vs_sdkver', 'vs ', 'mode', 'arch') {
            if ($conf -match "$k\s*=\s*""?([^"",\r\n]+)") { $parts += "$($k.Trim())=$($Matches[1])" }
        }
    }

    foreach ($root in (@($SdkIncludeRoot) + @($MsvcToolsRoot))) {
        if (Test-Path $root) {
            $parts += (Get-ChildItem $root -Directory | ForEach-Object { $_.Name } | Sort-Object) -join ','
        }
    }

    if ($PackageTree.Count) {
        $dirs = @()
        foreach ($row in $PackageTree) {
            foreach ($hash in $row.Hashes) { $dirs += $row.Label + '/' + $hash }
        }
        $parts += ($dirs | Sort-Object) -join ';'
    }

    $bytes = [System.Text.Encoding]::UTF8.GetBytes(($parts -join "`n"))
    $sha = [System.Security.Cryptography.SHA256]::Create()
    try { return ([BitConverter]::ToString($sha.ComputeHash($bytes)) -replace '-', '').ToLower() }
    finally { $sha.Dispose() }
}

# ---------------------------------------------------------------------------
# Selftest - the detectors against a temp tree, per the tests-live-in-the-repo rule.
# ---------------------------------------------------------------------------

if ($SelfTest) {
    $failures = 0
    $ran = 0
    # Count each assertion as it runs, so the summary total is derived from the cases that
    # actually executed - add a Test-Case call and the "/N" moves with it, no hardcoded total.
    function Test-Case {
        param([bool]$Pass, [string]$Ok, [string]$Fail)
        $script:ran++
        if ($Pass) { Write-Host "  ok    $Ok" } else { Write-Host "  FAIL  $Fail"; $script:failures++ }
    }

    $t = Join-Path ([System.IO.Path]::GetTempPath()) ("doctor-selftest-" + [guid]::NewGuid().ToString('N').Substring(0, 8))

    try {
        # One hollow package, one real one.
        New-Item -ItemType Directory -Force (Join-Path $t 'packages\g\glm\1.0.3\aaaa') | Out-Null
        New-Item -ItemType Directory -Force (Join-Path $t 'packages\n\nlohmann_json\v3.12.0\bbbb\include') | Out-Null
        Set-Content (Join-Path $t 'packages\n\nlohmann_json\v3.12.0\bbbb\include\json.hpp') 'x'

        # The single walk both detectors read from.
        $pkgTree = @(Get-PackageTree -PackagesRoot (Join-Path $t 'packages'))

        # @() re-wrap first: a one-element array returned from a function unwraps to a
        # scalar string, and [0] on a string is its first CHARACTER.
        $hollow = @(Get-HollowPackages -Tree $pkgTree)
        Test-Case ($hollow.Count -eq 1 -and $hollow[0] -eq 'glm/1.0.3') `
            "hollow detector finds exactly the empty package" `
            "hollow detector: expected ['glm/1.0.3'], got [$($hollow -join ', ')]"

        # Fingerprint changes when the SDK set changes, is stable when nothing moves.
        New-Item -ItemType Directory -Force (Join-Path $t 'sdk\10.0.22621.0'), (Join-Path $t 'msvc\14.44.1') | Out-Null
        Set-Content (Join-Path $t 'xmake.conf') 'vs_sdkver = "10.0.22621.0",'
        $args1 = @{ ConfPath = (Join-Path $t 'xmake.conf'); PackageTree = $pkgTree; SdkIncludeRoot = (Join-Path $t 'sdk'); MsvcToolsRoot = (Join-Path $t 'msvc') }
        $fp1 = Get-EnvFingerprint @args1
        $fp2 = Get-EnvFingerprint @args1
        New-Item -ItemType Directory -Force (Join-Path $t 'sdk\10.0.26100.0') | Out-Null
        $fp3 = Get-EnvFingerprint @args1

        Test-Case ($fp1 -eq $fp2) `
            "fingerprint is stable when nothing changes" `
            "fingerprint differs across identical runs"
        Test-Case ($fp1 -ne $fp3) `
            "fingerprint moves when an SDK appears" `
            "fingerprint blind to a new SDK"

        # Declared-package extraction: a real dep name is found (version dropped), a stray is
        # not - INCLUDING a stray quoted inside a comment (the exact bug: '"libopus", not "opus"').
        Set-Content (Join-Path $t 'xmake.lua') 'add_requires(
    -- "libopus", not "opus" - the latter is not a package
    "libopus 1.5.2", "glm")
add_packages("mimalloc")'
        $declared = @{}; Get-DeclaredPackages -RepoRoot $t | ForEach-Object { $declared[$_] = $true }
        Test-Case ($declared.ContainsKey('libopus') -and $declared.ContainsKey('glm') -and $declared.ContainsKey('mimalloc') -and -not $declared.ContainsKey('opus')) `
            "declared-package extraction: real names in (version dropped), stray 'opus' out" `
            "declared-package extraction: got [$(($declared.Keys | Sort-Object) -join ', ')]"
    }
    finally {
        Remove-Item $t -Recurse -Force -ErrorAction SilentlyContinue
    }

    Write-Host "doctor selftest: $($ran - $failures)/$ran passed"
    exit $(if ($failures) { 1 } else { 0 })
}

# ---------------------------------------------------------------------------
# The checks.
# ---------------------------------------------------------------------------

. (Join-Path $PSScriptRoot "Environment.ps1")

$packagesRoot  = Join-Path $env:LOCALAPPDATA '.xmake\packages'
$confPath      = Join-Path $Repo '.xmake\windows\x64\xmake.conf'
$sdkRoot       = 'C:\Program Files (x86)\Windows Kits\10\include'

# The ONE SDK this project builds against. docs/CLAUDE-HANDOFF.md names the same version and
# the two must not drift: this script used to suggest whichever SDK sorted NEWEST, so the doc
# said 10.0.22621.0 while the tool said 10.0.26100.0 - and whoever followed the tool got a
# build nobody else could reproduce. Cam's call, 2026-12-27: pin it, for reproducible builds.
# Change it HERE and in the handoff in the SAME commit, or the disagreement comes straight back.
$ProjectSdk    = '10.0.22621.0'
# EVERY edition's toolset root, under BOTH Program Files - x86 is where BuildTools
# lands, plain Program Files is the installer default for full VS. Picking one edition
# (or falling back to the VS root, whose children are edition names and never change)
# left the fingerprint blind to a toolset update on the layouts it skipped.
$msvcRoots     = @(Get-ChildItem 'C:\Program Files (x86)\Microsoft Visual Studio\2022\*\VC\Tools\MSVC',
                                 'C:\Program Files\Microsoft Visual Studio\2022\*\VC\Tools\MSVC' `
                                 -Directory -ErrorAction SilentlyContinue | ForEach-Object { $_.FullName } | Sort-Object)
$objsDir       = Join-Path $Repo 'build\.objs'
$gensDir       = Join-Path $Repo 'build\.gens'
$fpFile        = Join-Path $Repo 'build\.env-fingerprint'

# Walk the package cache ONCE; the hollow check and the fingerprint both read this.
$pkgTree       = @(Get-PackageTree -PackagesRoot $packagesRoot)

$findings = 0
function Finding {
    param([string]$Summary, [string]$What, [string]$Where, [string]$Fix)
    $script:findings++
    Write-Host "  FAIL  $Summary" -ForegroundColor Red
    Write-Host "        what   $What" -ForegroundColor DarkYellow
    if ($Where) { Write-Host "        where  $Where" -ForegroundColor DarkYellow }
    Write-Host "        fix    $Fix" -ForegroundColor DarkYellow
}
function Ok($m) { Write-Host "  ok    $m" -ForegroundColor DarkGray }
# A note that does NOT fail the gate - for things worth cleaning up that do not block a build.
function Warn($m) { Write-Host "  note  $m" -ForegroundColor DarkYellow }

# 1. The package cache exists at all. Its total absence is what started the 2026-09-10
#    cascade - and plain `xmake require -y` will NOT cure it (stale fetch caches).
if (-not (Test-Path $packagesRoot)) {
    Finding -Summary "the xmake package cache is GONE" `
            -What "every C++ unit test fails on missing vendored headers, and a client build dies mid-compile. Plain 'xmake require -y' is a SILENT NO-OP here - stale fetch caches still claim the packages are installed" `
            -Where $packagesRoot `
            -Fix "delete $(Join-Path $Repo '.xmake\windows\x64\cache\package') if present, then 'xmake require --force -y' the missing packages - and force the PINNED versions separately (mimalloc 2.1.7, flecs v4.0.3, catch2 2.13.9) or bare names pull latest. Full recipe: Atlas branch the-xmake-package-cache-vanished-from-zeldfep-s-box-mid-day"
} else {
    # 2. Hollow packages - dirs the wipe emptied but the caches still vouch for. Split the
    #    ones the build DECLARES (real problem, re-require) from STRAYS nobody requires (a
    #    stray is harmless to the build and re-requiring it recreates it - Atlas: the-build-
    #    doctor-tells-you-to-re-require-a-hollow-package).
    $hollow = @(Get-HollowPackages -Tree $pkgTree)
    if ($hollow.Count -eq 0) {
        Ok "package cache present, no hollow packages"
    } else {
        $declared = @{}; Get-DeclaredPackages -RepoRoot $Repo | ForEach-Object { $declared[$_] = $true }
        $needed = @($hollow | Where-Object { $declared.ContainsKey(($_ -split '/')[0]) })
        $stray  = @($hollow | Where-Object { -not $declared.ContainsKey(($_ -split '/')[0]) })

        if ($needed.Count -gt 0) {
            Finding -Summary "$($needed.Count) hollow xmake package(s) the build NEEDS: $(($needed | Select-Object -First 6) -join ', ')$(if ($needed.Count -gt 6) { ', and more' })" `
                    -What "each is an empty directory skeleton xmake's caches still report as installed, so builds fail on missing headers while every restore attempt silently no-ops" `
                    -Where $packagesRoot `
                    -Fix "delete the hollow dirs and $(Join-Path $Repo '.xmake\windows\x64\cache\package'), then 'xmake require --force -y <names>' - pinned versions by their exact strings (mimalloc 2.1.7, flecs v4.0.3, catch2 2.13.9)"
        }
        if ($stray.Count -gt 0) {
            # A stray does NOT block: the build never looks at it. Note it for cleanup only.
            Warn "$($stray.Count) hollow package(s) NOTHING in any xmake.lua declares (stray skeletons): $($stray -join ', '). Harmless to the build - it ignores them. Delete to keep the cache clean (Remove-Item under $packagesRoot), but do NOT 'xmake require' them: that name is not a real package (e.g. 'opus' - the dep is 'libopus'), so re-requiring just recreates the skeleton."
        }
        if ($needed.Count -eq 0 -and $stray.Count -eq 0) { Ok "package cache present, no hollow packages" }
    }
}

# 3. The SDK is pinned, and the pin is installed. Unpinned + two installed SDKs is how
#    detection drift starts; a pin that points at a missing SDK fails immediately instead.
$pinned = $null
if (Test-Path $confPath) {
    $conf = Get-Content $confPath -Raw
    if ($conf -match 'vs_sdkver\s*=\s*"([^"]+)"') { $pinned = $Matches[1] }

    if (-not $pinned) {
        $installed = @(Get-ChildItem $sdkRoot -Directory -ErrorAction SilentlyContinue)
        if ($installed.Count -gt 1) {
            Finding -Summary "no vs_sdkver pin with $($installed.Count) Windows SDKs installed" `
                    -What "toolchain detection picks an SDK per detect-cache lifetime; after any cache reset it can pick a DIFFERENT one than the artifacts in build\.objs were baked with - two SDKs on one compile line, C2011 corecrt redefinitions" `
                    -Where $confPath `
                    -Fix "pin it: xmake f --vs_sdkver=$(if (Test-Path (Join-Path $sdkRoot $ProjectSdk)) { $ProjectSdk } else { ($installed | Sort-Object Name | Select-Object -Last 1).Name }) --game=""<game exe path>"" (a partial 'xmake f' RESETS --game to its default - always re-pass it)"
        } else {
            Ok "single SDK installed; pin optional"
        }
    } elseif (-not (Test-Path (Join-Path $sdkRoot $pinned))) {
        Finding -Summary "pinned SDK $pinned is not installed" `
                -What "every compile fails at the first system header" `
                -Where (Join-Path $sdkRoot $pinned) `
                -Fix "install that SDK, or re-pin to an installed one: xmake f --vs_sdkver=<ver> --game=""<game exe path>"""
    } elseif ($pinned -ne $ProjectSdk -and (Test-Path (Join-Path $sdkRoot $ProjectSdk))) {
        # A note, not a FAIL. This pin IS installed and WILL build - it just will not build the
        # same bytes as everybody else, which is the entire point of pinning. Deliberately
        # non-fatal so somebody testing another SDK on purpose is not blocked by their own test.
        Warn "SDK pinned to $pinned, but this project builds against $ProjectSdk (installed here)"
        Warn "  reproducible builds want the project pin: xmake f --vs_sdkver=$ProjectSdk --game=""<game exe path>"""
    } elseif ($pinned -ne $ProjectSdk) {
        Warn "SDK pinned to $pinned; the project pin $ProjectSdk is NOT installed on this box"
    } else {
        Ok "SDK pinned to $pinned (the project pin) and installed"
    }

    # 4. The game path survived the last reconfigure ('xmake f' with partial flags resets it).
    if ($conf -match 'game\s*=\s*(?:\[\[)?([^\]",\r\n]+\.exe)') {
        if (Test-Path $Matches[1]) { Ok "game path set and exists" }
        else {
            Finding -Summary "configured game path does not exist" `
                    -What "the redscript compile check and the mod build both need it; CheckScripts will SKIP and Verify loses its script gate" `
                    -Where $Matches[1] `
                    -Fix "xmake f --vs_sdkver=$pinned --game=""<real Cyberpunk2077.exe path>"""
        }
    } else {
        Ok "no game path configured (fine on a box without the game - CheckScripts skips loudly)"
    }
} else {
    Ok "no xmake project config yet (first build will create it)"
}

# 5. The build tree matches the environment it was compiled under. PCHs bake the SDK's
#    headers in; artifacts from an older environment under a newer one mix worlds, and
#    NO reconfigure clears them - only deleting them does.
$current = Get-EnvFingerprint -ConfPath $confPath -PackageTree $pkgTree -SdkIncludeRoot $sdkRoot -MsvcToolsRoot $msvcRoots
if (Test-Path $objsDir) {
    $stored = if (Test-Path $fpFile) { (Get-Content $fpFile -Raw).Trim() } else { $null }
    if ($stored -and $stored -ne $current) {
        Finding -Summary "the environment changed under an existing build tree" `
                -What "build\.objs holds artifacts (PCHs included) baked against the OLD environment; the next build mixes old and new - the C2011 two-SDK corecrt failure that survived even 'xmake f -c' on 2026-09-10" `
                -Where $objsDir `
                -Fix "Remove-Item '$objsDir','$gensDir' -Recurse -Force  - then rebuild clean; this file re-baselines automatically"
    } elseif ($stored) {
        Ok "build tree consistent with the current environment"
        if ($findings -eq 0) { New-Item -ItemType Directory -Force (Split-Path $fpFile) | Out-Null; Set-Content $fpFile $current -NoNewline }
    } else {
        # First run over a PRE-EXISTING build tree: no baseline exists, so consistency
        # is UNKNOWN - claiming "consistent" here is exactly how the 2026-09-10 poisoned
        # tree would have sailed through its first doctor run. Say so, baseline anyway
        # (the check has to start somewhere), and leave the fix on screen.
        Write-Host "  warn  existing build tree but no baseline yet - cannot vouch for artifacts already in build\.objs" -ForegroundColor DarkYellow
        Write-Host "        if the next build fails C2011/corecrt or PCH-shaped: Remove-Item '$objsDir','$gensDir' -Recurse -Force and rebuild clean" -ForegroundColor DarkYellow
        if ($findings -eq 0) { New-Item -ItemType Directory -Force (Split-Path $fpFile) | Out-Null; Set-Content $fpFile $current -NoNewline }
    }
} else {
    # No artifacts to poison - record the baseline for the build about to happen.
    if ($findings -eq 0) { New-Item -ItemType Directory -Force (Split-Path $fpFile) | Out-Null; Set-Content $fpFile $current -NoNewline }
    Ok "no build artifacts yet; environment baseline recorded"
}

exit $(if ($findings) { 1 } else { 0 })
