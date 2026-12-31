<#
.SYNOPSIS
    Switch the game install to NCO testing. One command, no arguments.

.DESCRIPTION
    Turns our mod on - zzzCyberpunkMP, Codeware and input_loader - and Open//77 OFF, because
    two multiplayer mods hooking the same rendering, networking and entity spawning in one
    process is not a configuration anybody has ever tested on purpose.

    NCRP WILL NOT WORK UNTIL YOU SWITCH BACK:
        .\tools\PlayNCRP.ps1

    It also checks that the mod is actually deployed before claiming anything is ready. The
    mod reaches the game as a directory junction at red4ext/plugins/zzzCyberpunkMP pointing
    at distrib/launcher/mod, and an empty or missing junction is the difference between
    "testing NCO" and "testing nothing" - a distinction that costs a whole launch to spot
    otherwise.

    All of the actual logic, and the reasoning behind each step, is in GameMode.ps1.
#>

[CmdletBinding()]
param([string] $GameDir)

$ErrorActionPreference = 'Stop'

$core = Join-Path $PSScriptRoot 'GameMode.ps1'
if (-not (Test-Path $core)) {
    Write-Host "FAIL  GameMode.ps1 is missing - this script is only a wrapper around it" -ForegroundColor Red
    Write-Host "      where  $core" -ForegroundColor DarkGray
    Write-Host "      fix    restore tools/GameMode.ps1 from the repo" -ForegroundColor DarkGray
    exit 1
}

if ($PSBoundParameters.ContainsKey('GameDir')) {
    & $core -Mode nco -GameDir $GameDir
} else {
    & $core -Mode nco
}
$switched = $LASTEXITCODE
if ($switched -ne 0) { exit $switched }

# Switching the ignore list only says the mod is ALLOWED to load. Whether there is anything
# to load is a separate question, and the answer is a junction that is easy to leave stale.
$game = $GameDir
if (-not $game) { $game = 'C:\Program Files (x86)\Steam\steamapps\common\Cyberpunk 2077' }
$modDir = Join-Path $game 'red4ext\plugins\zzzCyberpunkMP'

if (-not (Test-Path $modDir)) {
    Write-Host "  WARNING  red4ext\plugins\zzzCyberpunkMP does not exist, so NCO cannot load." -ForegroundColor Yellow
    Write-Host "           The mode is switched, but there is no mod there to run." -ForegroundColor Yellow
    Write-Host "           fix  create the junction to the built mod, e.g." -ForegroundColor DarkGray
    Write-Host "                cmd /c mklink /J `"$modDir`" `"<repo>\distrib\launcher\mod`"" -ForegroundColor DarkGray
    exit 0
}

$dll = Join-Path $modDir 'CyberpunkMP.dll'
if (Test-Path $dll) {
    $f = Get-Item $dll
    "  mod      CyberpunkMP.dll {0:N0} bytes, built {1}" -f $f.Length, $f.LastWriteTime | Write-Host -ForegroundColor DarkGray
    if ($f.LastWriteTime -lt (Get-Date).AddDays(-7)) {
        Write-Host "  WARNING  that build is over a week old - you may be testing a stale mod." -ForegroundColor Yellow
    }
} else {
    Write-Host "  WARNING  no CyberpunkMP.dll under zzzCyberpunkMP - the junction exists but is empty." -ForegroundColor Yellow
    Write-Host "           fix  build and deploy first: xmake, then xmake install -o distrib" -ForegroundColor DarkGray
}

$reds = Join-Path $modDir 'r6\scripts'
if (Test-Path $reds) {
    $n = @(Get-ChildItem $reds -Recurse -Filter *.reds -ErrorAction SilentlyContinue).Count
    Write-Host "  scripts  $n .reds deployed" -ForegroundColor DarkGray
    if ($n -eq 0) {
        Write-Host "  WARNING  no .reds deployed. The DLL is symlinked but scripts are COPIED," -ForegroundColor Yellow
        Write-Host "           and xmake install reports success while leaving them stale." -ForegroundColor Yellow
    }
}

exit 0
