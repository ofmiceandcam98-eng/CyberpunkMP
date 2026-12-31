<#
.SYNOPSIS
    Switch the game install back to playing NCRP (Open//77). One command, no arguments.

.DESCRIPTION
    The "I want to play now" button. Turns Open//77 back on and NCO off, clears the compiled
    script blob so the next launch rebuilds for the right mod set, and refuses to do any of
    it while the game is running.

    This is the safe default state of the machine: if you are ever unsure which mode you are
    in, running this is always the right move, and it costs nothing when you are already in
    it.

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
    & $core -Mode play -GameDir $GameDir
} else {
    & $core -Mode play
}
exit $LASTEXITCODE
