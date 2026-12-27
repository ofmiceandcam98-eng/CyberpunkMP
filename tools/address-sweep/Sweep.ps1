<#
.SYNOPSIS
    Checks every raw address hash our client uses against the installed game's address library.

.DESCRIPTION
    Wrapper around sweep.mjs. See tools/address-sweep/README.md for the whole story; the short
    version is that Core::RawFunc resolves lazily and an unresolved hash does not fail at
    startup - it calls TerminateProcess the first time that code path runs. Run this after
    every game patch.

    Exit 0 = clean. Exit 1 = a hash our code uses is gone. Exit 2 = the tool could not run, or
    its self-check failed, in which case nothing it printed is trustworthy.

.EXAMPLE
    .\tools\address-sweep\Sweep.ps1
.EXAMPLE
    .\tools\address-sweep\Sweep.ps1 -Quiet
.EXAMPLE
    .\tools\address-sweep\Sweep.ps1 -Find 'rtti::Class'
#>
[CmdletBinding()]
param(
    # Only the hashes that are MISSING.
    [switch] $Quiet,
    # Machine-readable output.
    [switch] $Json,
    # Also check vendored upstream (RED4ext.SDK, Codeware, ArchiveXL, TweakXL), reported apart.
    [switch] $IncludeVendor,
    # Look one hash up: is it in the library, and what does it name?
    [string] $Hash,
    # Search symbol names. NOTE: only 76 of 1,007,628 entries are named - see the README.
    [string] $Find,
    # Same, as a regex.
    [string] $FindRe,
    # Path to cyberpunk2077_addresses.json, if it is not in a standard install location.
    [string] $Addresses,
    # Run the tool's own tests instead of the sweep.
    [switch] $SelfTest
)

$ErrorActionPreference = 'Stop'

$node = Get-Command node -ErrorAction SilentlyContinue
if (-not $node) {
    Write-Error @"
FAIL: node was not found on PATH.
  what:  address-sweep is a Node script; there is no PowerShell implementation.
  where: Get-Command node found nothing.
  fix:   install Node (any current LTS) and re-run, or run the sweep on the other machine.
         The game's address library is the only other input, and it ships with the game.
"@
    exit 2
}

$script = Join-Path $PSScriptRoot ($(if ($SelfTest) { 'selftest.mjs' } else { 'sweep.mjs' }))

$sweepArgs = @()
if ($Quiet)         { $sweepArgs += '--quiet' }
if ($Json)          { $sweepArgs += '--json' }
if ($IncludeVendor) { $sweepArgs += '--include-vendor' }
if ($Hash)          { $sweepArgs += @('--hash', $Hash) }
if ($Find)          { $sweepArgs += @('--find', $Find) }
if ($FindRe)        { $sweepArgs += @('--find-re', $FindRe) }
if ($Addresses)     { $sweepArgs += @('--addresses', $Addresses) }

& $node.Source $script @sweepArgs
exit $LASTEXITCODE
