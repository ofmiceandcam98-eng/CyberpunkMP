<#
.SYNOPSIS
    Switch the game install between playing NCRP (Open//77) and testing NCO.

.DESCRIPTION
    ONE game install, two mod sets that must never run together.

    Cam plays NCRP on this machine through Open//77, and NCO is developed on the same
    install. Both are multiplayer mods: both hook rendering, networking and entity spawning,
    and nobody has ever run them in one process on purpose. RED4ext has no profiles - the
    only lever is the `ignored` list in red4ext/config.ini - so this script is that lever,
    with the checks that make flipping it safe.

    WHY A SCRIPT RATHER THAN "JUST EDIT THE LINE". Three things have to happen together, and
    the two that are not the edit are the ones that bite:

      1. The compiled script blob. RED4ext runs scc at launch and writes
         r6/cache/final.redscripts.modded. Switching mod sets without clearing it leaves
         the PREVIOUS profile's compiled scripts on disk, and if scc then fails for any
         reason the game loads that stale blob - the other mod's scripts, silently. This
         removes it so the next launch regenerates, and a scc failure degrades to "no mods"
         rather than "the wrong mods".

      2. tools/CheckScripts.ps1 rewrites r6/cache/final.redscripts IN PLACE on every run
         (measured 2026-12-27: 19,283,507 bytes dated to the game exe before, 19,689,537
         bytes containing our scripts after). scc parks the displaced blob at .bk. This
         restores it, so a mode switch always leaves the cache as the patch shipped it.

      3. The game must not be running. Writing config.ini under a live game is read once at
         startup and ignored, which looks exactly like the switch not working.

.PARAMETER Mode
    play   - NCRP / Open//77. Our mod and Codeware OFF. This is the state Cam plays in.
    nco    - NCO testing. Our mod, Codeware and input_loader ON, Open//77 OFF.
    status - Report what is set now and change nothing. The default.

.PARAMETER GameDir
    Override the game path. Defaults to the Steam install.

.EXAMPLE
    .\tools\GameMode.ps1                 # what am I set to?
    .\tools\GameMode.ps1 -Mode nco       # switch to NCO testing
    .\tools\GameMode.ps1 -Mode play      # switch back to playing NCRP
#>

[CmdletBinding()]
param(
    [ValidateSet('play', 'nco', 'status')]
    [string] $Mode = 'status',

    [string] $GameDir = 'C:\Program Files (x86)\Steam\steamapps\common\Cyberpunk 2077'
)

$ErrorActionPreference = 'Stop'

# ---------------------------------------------------------------------------------------
# The two profiles.
#
# Names are matched by RED4ext against the plugin it is about to load. Both the FOLDER name
# and the plugin's own declared name are listed where they differ, which is why the shipped
# list carries CyberpunkMP and zzzCyberpunkMP as separate entries - belt and braces, and
# cheap. GameNetworkingSockets is Open//77's bundled transport DLL; RED4ext tries to load it
# as a plugin and skips it, and naming it here makes the intent explicit rather than relying
# on that.
#
# input_loader is OFF for play and ON for nco because it is one of NCO's pinned
# prerequisites (publish/manifest-source.json) and Open//77 does not use it.
$Profiles = @{
    'play' = @{
        Ignored  = @('Codeware', 'CyberpunkMP', 'input_loader', 'zzzCyberpunkMP')
        Summary  = 'NCRP / Open//77 - the state to play in'
        Expect   = 'ArchiveXL, Open77, TweakXL  (3 plugins)'
    }
    'nco'  = @{
        Ignored  = @('Open77', 'GameNetworkingSockets')
        Summary  = 'NCO testing - Open//77 is OFF'
        Expect   = 'ArchiveXL, Codeware, TweakXL, input_loader, zzzCyberpunkMP  (5 plugins)'
    }
}

function Fail {
    param([string] $What, [string] $Where, [string] $Fix)
    Write-Host "FAIL  $What" -ForegroundColor Red
    if ($Where) { Write-Host "      where  $Where" -ForegroundColor DarkGray }
    if ($Fix)   { Write-Host "      fix    $Fix" -ForegroundColor DarkGray }
    exit 1
}

function Get-IgnoredList {
    param([string] $Text)
    $m = [regex]::Match($Text, '(?m)^\s*ignored\s*=\s*\[(?<body>[^\]]*)\]')
    if (-not $m.Success) { return $null }
    $body = $m.Groups['body'].Value
    $names = [regex]::Matches($body, '"([^"]*)"') | ForEach-Object { $_.Groups[1].Value }
    return ,@($names)
}

function Resolve-ModeFromList {
    param([string[]] $Ignored)
    foreach ($name in @('play', 'nco')) {
        $want = $Profiles[$name].Ignored | Sort-Object
        $have = @($Ignored) | Sort-Object
        if (($want -join '|') -eq ($have -join '|')) { return $name }
    }
    return 'custom'
}

# ---------------------------------------------------------------------------------------
$configPath = Join-Path $GameDir 'red4ext\config.ini'
$cacheDir   = Join-Path $GameDir 'r6\cache'

if (-not (Test-Path $GameDir)) {
    Fail "the game is not at the path this script was given" $GameDir `
         "pass the right one: .\tools\GameMode.ps1 -Mode $Mode -GameDir '<path to Cyberpunk 2077>'"
}
if (-not (Test-Path $configPath)) {
    Fail "red4ext/config.ini is missing, so there is no ignore list to switch" $configPath `
         "RED4ext is not installed in this game directory - install it, or check the path"
}

$text    = Get-Content $configPath -Raw
$current = Get-IgnoredList -Text $text
if ($null -eq $current) {
    Fail "config.ini has no 'ignored = [...]' line, so this script cannot tell what is on" $configPath `
         "add one under [plugins], or set the mod set by hand this once"
}

$currentMode = Resolve-ModeFromList -Ignored $current

# ---------------------------------------------------------------------------------------
# status: report and stop. Read-only, so it is the default and safe to run any time.
if ($Mode -eq 'status') {
    Write-Host ""
    Write-Host "  mode     $currentMode" -ForegroundColor Cyan
    if ($currentMode -ne 'custom') {
        Write-Host "           $($Profiles[$currentMode].Summary)"
        Write-Host "           expect at launch: $($Profiles[$currentMode].Expect)" -ForegroundColor DarkGray
    } else {
        Write-Host "           the ignore list matches neither profile - somebody edited it by hand" -ForegroundColor Yellow
    }
    Write-Host "  ignored  $($current -join ', ')" -ForegroundColor DarkGray

    $modded = Join-Path $cacheDir 'final.redscripts.modded'
    if (Test-Path $modded) {
        $age = (Get-Item $modded).LastWriteTime
        Write-Host "  blob     final.redscripts.modded from $age" -ForegroundColor DarkGray
    } else {
        Write-Host "  blob     no final.redscripts.modded - the next launch builds one" -ForegroundColor DarkGray
    }
    Write-Host ""
    Write-Host "  switch with:  .\tools\PlayNCRP.ps1   (play NCRP)   or   .\tools\TestNCO.ps1   (test NCO)" -ForegroundColor DarkGray
    Write-Host ""
    exit 0
}

# ---------------------------------------------------------------------------------------
# A switch from here on. The game must be closed: config.ini is read once at startup, so
# editing it under a live game changes nothing and looks like the script failing.
#
# Matched by the running exe's PATH, not just its name. A process called Cyberpunk2077
# somewhere else on disk - a second install, or a sandbox copy being tested against - says
# nothing about the directory this invocation is editing, and a guard that blocks on it
# cannot be tested without being disabled, which is how guards end up disabled.
$gameFull = (Resolve-Path $GameDir).Path.TrimEnd('\')
$running  = @(Get-Process -Name 'Cyberpunk2077' -ErrorAction SilentlyContinue | Where-Object {
    $p = $null
    try { $p = $_.Path } catch { $p = $null }   # Path throws on a process we cannot open
    # No readable path: assume it IS this install. Refusing wrongly costs a relaunch;
    # allowing wrongly silently does nothing and looks like the script is broken.
    if (-not $p) { $true } else { $p.StartsWith($gameFull, [StringComparison]::OrdinalIgnoreCase) }
})
if ($running.Count -gt 0) {
    Fail "Cyberpunk 2077 is running from this install, and config.ini is only read at startup" `
         "pid $($running.Id -join ', '), game at $gameFull" `
         "quit the game, then run this again - switching now would change nothing and look like a bug"
}

if ($currentMode -eq $Mode) {
    Write-Host ""
    Write-Host "  already in $Mode mode - nothing to do" -ForegroundColor Green
    Write-Host "  ignored  $($current -join ', ')" -ForegroundColor DarkGray
    Write-Host ""
    exit 0
}

$target = $Profiles[$Mode]

# Back up config.ini before touching it. Timestamped rather than overwritten, because the
# interesting copy is usually not the most recent one.
$backupDir = Join-Path $env:USERPROFILE 'nco-gamemode-backups'
if (-not (Test-Path $backupDir)) { New-Item -ItemType Directory -Path $backupDir | Out-Null }
$stamp  = Get-Date -Format 'yyyyMMdd-HHmmss'
$backup = Join-Path $backupDir "config.ini.$stamp.$currentMode"
Copy-Item $configPath $backup -Force

# Rewrite only the ignored line, leaving every other setting and the file's own formatting
# alone - logging levels, [dev] flags and anything added later are none of this script's
# business.
$replacement = 'ignored = [' + (($target.Ignored | ForEach-Object { '"' + $_ + '"' }) -join ', ') + ']'
$updated     = [regex]::Replace($text, '(?m)^\s*ignored\s*=\s*\[[^\]]*\]', $replacement)

if ($updated -eq $text) {
    Fail "the ignore list did not change when it should have" $configPath `
         "the regex matched for reading but not for writing - inspect the line by hand"
}

Set-Content -Path $configPath -Value $updated -NoNewline -Encoding ascii

# Read it back. A write that reports success and changes nothing is the failure mode this
# project has been bitten by twice, so the switch is not announced until it is confirmed on
# disk.
$verifyText = Get-Content $configPath -Raw
$verify     = Get-IgnoredList -Text $verifyText
$verifyMode = Resolve-ModeFromList -Ignored $verify

if ($verifyMode -ne $Mode) {
    Copy-Item $backup $configPath -Force
    Fail "the switch did not take, and config.ini has been restored from the backup" `
         "wanted $Mode, read back '$($verify -join ', ')'" `
         "check the file is not read-only and that no other tool is rewriting it"
}

# The compiled blob. Remove .modded so the next launch regenerates it for the mod set that
# is now active; leaving it would let a scc failure silently load the other profile's
# scripts. And put final.redscripts back to what the patch shipped, undoing CheckScripts.
$removedBlob = $false
$restoredBase = $false
$noReference = $false

$modded = Join-Path $cacheDir 'final.redscripts.modded'
if (Test-Path $modded) { Remove-Item $modded -Force; $removedBlob = $true }

#
# The reference copy is OURS, not scc's .bk, because .bk is transient. scc parks the blob it
# displaces there and then removes it once it is satisfied again - observed on 2026-12-30,
# where a launch cleaned up the .bk that had existed since the 27th and logged no "not ours"
# warning at all. Depending on it means the restore quietly stops working exactly when the
# cache has been left alone long enough for scc to tidy up.
#
# So: keep a pristine copy next to the config backups, seeded from .bk the first time one is
# seen. If neither exists there is nothing to restore from and that is said out loud rather
# than passed over - the next launch regenerates .modded anyway, so it is a warning, not a
# failure.
$base     = Join-Path $cacheDir 'final.redscripts'
$bk       = Join-Path $cacheDir 'final.redscripts.bk'
$pristine = Join-Path $backupDir 'final.redscripts.pristine'

if ((Test-Path $bk) -and -not (Test-Path $pristine)) {
    Copy-Item $bk $pristine -Force   # first sighting: keep one before scc tidies it away
}

$reference = $null
if (Test-Path $pristine)      { $reference = $pristine }
elseif (Test-Path $bk)        { $reference = $bk }

if ((Test-Path $base) -and $reference) {
    $hBase = (Get-FileHash $base      -Algorithm MD5).Hash
    $hRef  = (Get-FileHash $reference -Algorithm MD5).Hash
    if ($hBase -ne $hRef) {
        Copy-Item $reference $base -Force
        $after = (Get-FileHash $base -Algorithm MD5).Hash
        if ($after -ne $hRef) {
            Fail "could not restore r6/cache/final.redscripts from the pristine copy" `
                 "reference $reference" `
                 "copy it over r6\cache\final.redscripts by hand, then launch once"
        }
        $restoredBase = $true
    }
} elseif (Test-Path $base) {
    $noReference = $true
}

Write-Host ""
Write-Host "  switched $currentMode -> $Mode" -ForegroundColor Green
Write-Host "           $($target.Summary)"
Write-Host "  ignored  $($verify -join ', ')" -ForegroundColor DarkGray
Write-Host "  backup   $backup" -ForegroundColor DarkGray
if ($removedBlob)  { Write-Host "  cache    removed final.redscripts.modded - the next launch rebuilds it" -ForegroundColor DarkGray }
if ($restoredBase) { Write-Host "  cache    restored final.redscripts from the pristine copy (CheckScripts had rewritten it)" -ForegroundColor DarkGray }
if ($noReference)  { Write-Host "  cache    NO pristine copy of final.redscripts to compare against - cannot tell if CheckScripts left it dirty" -ForegroundColor Yellow }
Write-Host ""
Write-Host "  at the next launch expect: $($target.Expect)" -ForegroundColor DarkGray
Write-Host "  check it in red4ext\logs\red4ext-<date>.log - the 'N plugin(s) loaded' line." -ForegroundColor DarkGray
if ($Mode -eq 'nco') {
    Write-Host ""
    Write-Host "  Open//77 is OFF, so NCRP will not work until you switch back:" -ForegroundColor Yellow
    Write-Host "      .\tools\PlayNCRP.ps1" -ForegroundColor Yellow
}
Write-Host ""
exit 0
