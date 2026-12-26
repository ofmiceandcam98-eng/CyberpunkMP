# Compile-check the redscript half of the mod without shipping anything.
#
# The same gate Ship.ps1 runs, pulled out so it can be used as a fast inner loop. A
# single bad .reds file does not fail locally - redscript aborts the whole compilation
# and the game starts with NO scripts at all, which looks exactly like the mod doing
# nothing. Finding that out at ship time costs a full build.
#
# It doubles as an oracle for the game's own script API. redscript is not the dialect
# the game's .script sources are written in, and the RTTI is not documented anywhere;
# writing a call and asking scc whether it resolves is faster and more reliable than
# guessing at a method name.
#
#   .\tools\CheckScripts.ps1
#
[CmdletBinding()]
param(
    # Defaults to whatever tools\Environment.ps1 resolves. Pass it to override for one run.
    [string]$GameDir,

    # WHICH SCRIPTS TO COMPILE. Defaults to the repo's source tree, which is what the inner
    # loop wants. The ship passes the STAGED PAYLOAD instead - the .reds a player actually
    # receives - because nothing in the pipeline had ever compiled that. The repo was always
    # fine while v0.3.115-.117 shipped a payload that could not compile, and redscript aborts
    # the WHOLE mod on one bad file: no menu, no chat, no HUD, indistinguishable from the mod
    # doing nothing.
    [string]$ScriptDir,

    [switch]$Full,   # print the whole scc output, not just the errors

    # How long to let scc run before killing it. 120s was enough while r6\scripts held
    # only the game's own scripts; another multiplayer mod in there took the compile from
    # ~60 files to 134 and blew the budget, which then reported as a bare FAIL with no
    # error in it - the timeout and a real compile error were indistinguishable.
    [int]$TimeoutSeconds = 300
)

$ErrorActionPreference = 'Stop'

. (Join-Path $PSScriptRoot "Environment.ps1")

# A parameter beats the machine's own configuration; without one, Environment.ps1 decides.
if ($GameDir) { $script:GameDir = $GameDir }
Assert-GameDir
$GameDir = $script:GameDir

$scc = Join-Path $GameDir "engine\tools\scc.exe"
if (-not (Test-Path $scc)) { Write-Host "no scc.exe at $scc" -ForegroundColor Red; exit 2 }

$scratch = Join-Path $env:TEMP "check_scc"
New-Item -ItemType Directory -Force -Path $scratch | Out-Null

# Compile a COPY. distrib is a junction into the game's plugin folder, so checking the
# deployed scripts would mean writing them to their live location before knowing whether
# they compile.
$source = if ($ScriptDir) { $ScriptDir } else { Join-Path $Repo "code\assets\redscript" }

if (-not (Test-Path $source)) {
    Write-Host "no scripts at $source" -ForegroundColor Red
    Write-Host "      what   there is nothing to compile - an empty payload would pass a check that never ran" -ForegroundColor DarkYellow
    exit 2
}

$staged = Join-Path $scratch "redscript"
if (Test-Path $staged) { Remove-Item $staged -Recurse -Force }
New-Item -ItemType Directory -Force -Path $staged | Out-Null
Copy-Item (Join-Path $source "*") $staged -Recurse -Force

# Every path the game compiles, or the check is meaningless: with -compilePathsFile scc
# compiles ONLY the listed paths and ignores -compile entirely, so leaving the other
# plugins out makes our files fail on `import Codeware.*` - a fake error about real code.
# zzzCyberpunkMP is a junction to distrib and would compile our mod twice.
$scriptPaths = @($staged)
$scriptPaths += Get-ChildItem (Join-Path $GameDir "red4ext\plugins") -Directory |
    Where-Object { $_.Name -ne 'zzzCyberpunkMP' -and (Test-Path (Join-Path $_.FullName 'Scripts')) } |
    ForEach-Object { Join-Path $_.FullName 'Scripts' }

# NO BOM. PowerShell 5.1's -Encoding UTF8 writes one, scc reads the first path as
# garbage, silently compiles nothing and reports success - a false pass that is worse
# than no check at all.
$pathsFile = Join-Path $scratch "paths.txt"
[System.IO.File]::WriteAllLines($pathsFile, $scriptPaths, (New-Object System.Text.UTF8Encoding($false)))

# Run it detached, and be ready to kill it.
#
# scc.exe is the same binary the game's loader runs, and on failure it pops the
# player-facing "REDScript compilation has failed" MessageBox and BLOCKS until somebody
# clicks OK. Invoking it inline therefore puts a modal error dialog on the screen of
# whoever happens to be at the machine - Cam got one for a throwaway probe file that had
# never been anywhere near his install. The errors we actually want are already on
# stdout by the time the dialog appears, so capture those and end the process.
$stdout = Join-Path $scratch "scc.out"
$stderr = Join-Path $scratch "scc.err"

$proc = Start-Process -FilePath $scc -PassThru -WindowStyle Hidden `
    -RedirectStandardOutput $stdout -RedirectStandardError $stderr `
    -ArgumentList @(
        # Quoted by hand. Start-Process passes ArgumentList through verbatim, so an
        # unquoted "C:\Program Files (x86)\..." arrives as several arguments and scc
        # fails on the fragment after the space.
        '-compile', ('"{0}"' -f (Join-Path $GameDir "r6\scripts")),
        ('"{0}"' -f (Join-Path $GameDir "r6\cache\final.redscripts")),
        '-compilePathsFile', ('"{0}"' -f $pathsFile),
        '-outputCacheFile', ('"{0}"' -f (Join-Path $scratch "final.redscripts"))
    )

# Kill it the moment an error shows up on stdout rather than waiting out a timeout -
# the dialog is on screen for every second we wait.
$blocked = $false
$timedOut = $false
$foreignBlob = $false
$started = Get-Date
$deadline = $started.AddSeconds($TimeoutSeconds)

while ($true) {
    if ($proc.HasExited) { break }

    if ((Get-Date) -gt $deadline) { $blocked = $true; $timedOut = $true; break }

    $seen = if (Test-Path $stdout) { Get-Content $stdout -Raw } else { $null }
    if ($seen -and $seen -match '\[ERROR') {
        Start-Sleep -Milliseconds 750   # let the rest of the diagnostics land
        $blocked = $true
        break
    }

    # THE "REDscript migration" DIALOG, caught by the line scc prints just before it.
    #
    # A second modal dialog, distinct from the compilation-failed one above and far more
    # confusing: when final.redscripts was produced by somebody else's toolchain, scc logs
    # "The final.redscripts file is not ours", pops a window titled "REDscript migration",
    # and BLOCKS on it forever. Measured 2026-12-26: 1 second of CPU across six minutes,
    # no error written, no progress - so it is indistinguishable from a slow compile until
    # the budget expires, and meanwhile a dialog nobody asked for sits on the screen.
    #
    # Caught here rather than waited out, because waiting is the worst of both: minutes
    # gone, a modal window up, and a verdict of "crashed" that is simply wrong.
    if ($seen -and $seen -match 'final\.redscripts file is not ours') {
        $foreignBlob = $true
        $blocked = $true
        break
    }

    Start-Sleep -Milliseconds 250
}

if ($blocked) {
    try { $proc | Stop-Process -Force } catch {}
    Start-Sleep -Milliseconds 250
}

$out = @()
if (Test-Path $stdout) { $out += Get-Content $stdout }
if (Test-Path $stderr) { $out += Get-Content $stderr }

if ($Full) { $out | ForEach-Object { Write-Host $_ } }

# Judged on what scc SAID, not on its exit code. A Process object from Start-Process
# -PassThru reports a stale ExitCode, and a check that reports FAIL on a clean compile
# gets ignored within a day - which is the same as not having one.
$text = ($out -join "`n")
$failed = $blocked -or ($text -match '\[ERROR') -or ($text -notmatch 'Compilation complete')

if ($failed) {
    $elapsed = [int]((Get-Date) - $started).TotalSeconds
    $compiling = ($out | Where-Object { $_ -match 'Compiling (\d+) files' } | Select-Object -First 1)
    $fileCount = if ($compiling -match 'Compiling (\d+) files') { $Matches[1] } else { 'an unknown number of' }

    # THREE different failures used to print the same bare word.
    #
    # On 2026-12-26 this check failed with no error in its output at all, and the script
    # discarded everything needed to tell why: scc had printed its file list and was still
    # working when the 120s deadline killed it. A reader saw "FAIL" and nothing else, which
    # is the exact what/where/fix violation this project has a rule about - and it was the
    # one check where a bare verdict costs the most, because the next step is to open a
    # file and there was no file named.
    if ($foreignBlob) {
        Write-Host "FAIL  another mod's toolchain owns r6\cache\final.redscripts - scc stopped to ask about it" -ForegroundColor Red
        Write-Host "      what   OUR SCRIPTS ARE NOT KNOWN TO BE BROKEN. scc never compiled them: it found a" -ForegroundColor DarkYellow
        Write-Host "             script cache it did not produce, opened a modal 'REDscript migration' window," -ForegroundColor DarkYellow
        Write-Host "             and blocked on it. Killed after ${elapsed}s rather than left on screen." -ForegroundColor DarkYellow
        Write-Host "      where  $(Join-Path $GameDir 'r6\cache\final.redscripts')" -ForegroundColor DarkYellow
        Write-Host "             scc said: 'The final.redscripts file is not ours'. Full log: $stdout" -ForegroundColor DarkYellow
        Write-Host "      fix    the cache belongs to whatever last compiled scripts in this install - with" -ForegroundColor DarkYellow
        Write-Host "             another multiplayer mod present that is usually its loader. Verify the game" -ForegroundColor DarkYellow
        Write-Host "             files through Steam to restore the vanilla cache, or point this at a clean" -ForegroundColor DarkYellow
        Write-Host "             install with -GameDir. Do NOT just delete final.redscripts.bk - that is the" -ForegroundColor DarkYellow
        Write-Host "             backup scc made of the original." -ForegroundColor DarkYellow
        exit 1
    }

    if ($timedOut) {
        Write-Host "FAIL  scc did not finish within ${TimeoutSeconds}s and was killed" -ForegroundColor Red
        Write-Host "      what   the scripts are NOT known to be broken and NOT known to be fine - this check" -ForegroundColor DarkYellow
        Write-Host "             produced no verdict. scc was compiling $fileCount files and had reported no error" -ForegroundColor DarkYellow
        Write-Host "             when the deadline hit." -ForegroundColor DarkYellow
        Write-Host "      where  full scc output: $stdout" -ForegroundColor DarkYellow

        # Foreign scripts in r6\scripts are the known cause of a compile large enough to
        # blow the budget, so name them rather than leaving somebody to find them.
        $foreign = Get-ChildItem (Join-Path $GameDir "r6\scripts") -Directory -ErrorAction SilentlyContinue |
                   ForEach-Object { "$($_.Name) ($((Get-ChildItem $_.FullName -Recurse -Filter *.reds -ErrorAction SilentlyContinue).Count) .reds)" }

        if ($foreign) {
            Write-Host "      note   other mods' scripts in r6\scripts are compiled too: $($foreign -join ', ')." -ForegroundColor DarkYellow
            Write-Host "             That is the usual reason this gets slow enough to time out." -ForegroundColor DarkYellow
        }

        Write-Host "      fix    re-run with a longer budget and the whole log:" -ForegroundColor DarkYellow
        Write-Host "             .\tools\CheckScripts.ps1 -TimeoutSeconds 900 -Full" -ForegroundColor DarkYellow
        Write-Host "             If it still does not finish, move the other mods' script folders out of" -ForegroundColor DarkYellow
        Write-Host "             r6\scripts and try again - ours are the only ones this gate is about." -ForegroundColor DarkYellow
        exit 1
    }

    $errors = @($out | Where-Object { $_ -match '\[ERROR' -or $_ -match '(?i)^error' })

    if ($errors.Count -gt 0) {
        if (-not $Full) { $errors | Select-Object -First 30 | ForEach-Object { Write-Host $_ -ForegroundColor Red } }
        Write-Host "FAIL  redscript does not compile - $($errors.Count) error line(s), listed above" -ForegroundColor Red
        Write-Host "      what   one bad .reds aborts ALL script compilation, so the game starts with NO scripts" -ForegroundColor DarkYellow
        Write-Host "             at all - no menu entry, no chat, no HUD - looking exactly like the mod doing nothing" -ForegroundColor DarkYellow
        Write-Host "      where  the file:line is in each error line above; full log: $stdout" -ForegroundColor DarkYellow
        Write-Host "      fix    fix the first error and re-run; the rest are often cascades of it. UNRESOLVED_REF" -ForegroundColor DarkYellow
        Write-Host "             is usually a renamed local or a method that does not exist on that type - scc is" -ForegroundColor DarkYellow
        Write-Host "             the oracle for the game's API, so ask it rather than guessing" -ForegroundColor DarkYellow
        exit 1
    }

    # Neither a timeout nor an error, so scc exited without ever saying it finished.
    Write-Host "FAIL  scc exited after ${elapsed}s without reporting 'Compilation complete'" -ForegroundColor Red
    Write-Host "      what   no verdict either way, and no error to read - scc stopped early, which usually" -ForegroundColor DarkYellow
    Write-Host "             means a bad path, an unreadable cache, or that it crashed" -ForegroundColor DarkYellow
    Write-Host "      where  full scc output: $stdout ; paths it was given: $pathsFile" -ForegroundColor DarkYellow
    Write-Host "      fix    read the last lines of that log; they name the last file it got to:" -ForegroundColor DarkYellow
    if ($out.Count -gt 0) {
        Write-Host "             last line was: $($out[-1])" -ForegroundColor DarkYellow
    } else {
        Write-Host "             the log is EMPTY - scc produced no output at all, so check it still runs: $scc" -ForegroundColor DarkYellow
    }
    exit 1
}

# Report the cost, not just the verdict. This check times out when the compile grows, and
# a run that took 280 of its 300 seconds is a warning worth seeing BEFORE it becomes a
# failure nobody can explain.
$okElapsed = [int]((Get-Date) - $started).TotalSeconds
$okCount = if (($out | Where-Object { $_ -match 'Compiling (\d+) files' } | Select-Object -First 1) -match 'Compiling (\d+) files') { $Matches[1] } else { '?' }

Write-Host "OK - redscript compiles ($okCount files, ${okElapsed}s of a ${TimeoutSeconds}s budget)" -ForegroundColor Green

if ($okElapsed -gt ($TimeoutSeconds * 0.7)) {
    Write-Host "  !!  that is close to the budget - raise -TimeoutSeconds before it starts failing for no visible reason" -ForegroundColor Yellow
}
exit 0
