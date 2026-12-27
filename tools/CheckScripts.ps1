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
    [int]$TimeoutSeconds = 300,

    # How long scc may produce NO new output while burning no CPU before it is treated
    # as blocked on a dialog. Generous on purpose: the cost of being wrong in this
    # direction is waiting, and the cost of being wrong in the other is a false failure.
    [int]$StallSeconds = 45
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

# PRESERVE THE GAME'S OWN COMPILE LOG.
#
# scc always writes r6\logs\redscript_rCURRENT.log, rotating the previous one out to a
# timestamped file - so every run of THIS check destroyed the record of the game's last
# real compile. That record is not ours to spend. The launcher's player-facing health
# check reads exactly that file to decide whether the player's scripts compiled, so a
# dev inner loop here made it report OUR tooling run as though it were the game's - and
# the four "older" logs sitting beside it turned out to be rotations of earlier runs of
# this script, not game launches. Snapshot the directory; put it back once scc is done.
$gameLogDir = Join-Path $GameDir "r6\logs"
$curLog     = Join-Path $gameLogDir "redscript_rCURRENT.log"
$logBefore  = @{}
$curExisted = $false
$curSaved   = $null
if (Test-Path $gameLogDir) {
    foreach ($f in Get-ChildItem $gameLogDir -Filter "redscript_r*.log" -ErrorAction SilentlyContinue) {
        $logBefore[$f.Name] = $true
    }
    $curExisted = Test-Path $curLog
    # Copy them ALL aside, not just CURRENT: scc does not merely rotate, it PRUNES - a run
    # deletes the oldest log to stay inside its retention count. Backing up CURRENT alone
    # left a hole, measured: rCURRENT came back byte-identical and the oldest file was gone.
    $curSaved = Join-Path $scratch "gamelogs"
    try {
        New-Item -ItemType Directory -Force -Path $curSaved -ErrorAction Stop | Out-Null
        foreach ($f in Get-ChildItem $gameLogDir -Filter "redscript_r*.log" -ErrorAction SilentlyContinue) {
            Copy-Item $f.FullName (Join-Path $curSaved $f.Name) -Force -ErrorAction Stop
        }
    } catch { $curSaved = $null }
}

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
$stalled = $false
$lastLen = -1
$lastCpu = 0.0
$lastGrew = Get-Date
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

    # THE "REDscript migration" DIALOG, caught by what a BLOCKED process looks like.
    #
    # A second modal dialog, distinct from the compilation-failed one above and far more
    # confusing: scc pops a window titled "REDscript migration" and BLOCKS on it forever.
    # Measured 2026-12-26: 1 second of CPU across six minutes, no error written, no
    # progress - indistinguishable from a slow compile until the budget expires, with a
    # dialog nobody asked for sitting on the screen the whole time.
    #
    # THIS CHECK USED TO KEY ON THE LINE "The final.redscripts file is not ours" AND THAT
    # WAS WRONG. That line is tagged [INFO] and scc carries straight on past it - the very
    # next line is "Compiling N files:" followed by the whole list. redscript prints it
    # whenever it backs up a cache it did not itself write, which is EVERY clean install.
    # So the gate fired on the first poll of every run and named a cause ("another
    # toolchain owns the cache, verify through Steam") that was not the problem. A gate
    # that fails a healthy build is worse than no gate: it teaches people to reach for
    # -SkipVerify, which is the one habit that must never form.
    #
    # What actually separates the two: a compile BURNS CPU and a modal dialog does not.
    # So the trigger is output that has stopped growing while the process accrues
    # essentially no processor time - which is what being blocked on input looks like,
    # whatever the dialog turns out to be asking.
    if (-not $proc.HasExited) {
        $len = if ($seen) { $seen.Length } else { 0 }

        if ($len -ne $lastLen) {
            $lastLen = $len
            $lastGrew = Get-Date
            try { $lastCpu = $proc.TotalProcessorTime.TotalSeconds } catch { }
        }
        elseif (((Get-Date) - $lastGrew).TotalSeconds -ge $StallSeconds) {
            $cpuNow = $lastCpu
            try { $cpuNow = $proc.TotalProcessorTime.TotalSeconds } catch { }

            if (($cpuNow - $lastCpu) -lt 0.5) {
                $stalled = $true
                $blocked = $true
                break
            }

            # Working, just quietly. Re-arm, so a genuinely long compile is never killed
            # merely for being slow.
            $lastGrew = Get-Date
            $lastCpu = $cpuNow
        }
    }

    Start-Sleep -Milliseconds 250
}

if ($blocked) {
    try { $proc | Stop-Process -Force } catch {}
    Start-Sleep -Milliseconds 250
}

# Put the game's log directory back exactly as found (see the snapshot above). Every step
# is guarded on purpose: a locked or read-only game folder must never turn a script check
# into a failure, so the worst case here is a log we could not restore, never a false FAIL.
if (Test-Path $gameLogDir) {
    foreach ($f in Get-ChildItem $gameLogDir -Filter "redscript_r*.log" -ErrorAction SilentlyContinue) {
        if (-not $logBefore.ContainsKey($f.Name)) {
            try { Remove-Item $f.FullName -Force -ErrorAction Stop } catch {}
        }
    }
    if ($curSaved -and (Test-Path $curSaved)) {
        foreach ($s in Get-ChildItem $curSaved -Filter "redscript_r*.log" -ErrorAction SilentlyContinue) {
            try { Copy-Item $s.FullName (Join-Path $gameLogDir $s.Name) -Force -ErrorAction Stop } catch {}
        }
    }
    if (-not $curExisted -and (Test-Path $curLog)) {
        try { Remove-Item $curLog -Force -ErrorAction Stop } catch {}
    }
}

$out = @()
if (Test-Path $stdout) { $out += Get-Content $stdout }
if (Test-Path $stderr) { $out += Get-Content $stderr }

if ($Full) { $out | ForEach-Object { Write-Host $_ } }

# Judged on what scc SAID, not on its exit code. A Process object from Start-Process
# -PassThru reports a stale ExitCode, and a check that reports FAIL on a clean compile
# gets ignored within a day - which is the same as not having one.
$text = ($out -join "`n")
# TWO success strings, because the compiler changed its wording and this check did not.
# REDscript 0.5 ends with 'Compilation complete'; REDscript 1.0 ends with 'Compilation
# successful'. Against 1.0 the old single-string test reported FAIL on a compile that had
# just printed '0 errors' - measured 2026-12-27, when our scripts first compiled clean and
# this gate called it a failure, while printing its own fix line in the output. A gate that
# fails a green build is worse than no gate: it is the one result nobody believes twice.
$succeeded = ($text -match 'Compilation complete') -or ($text -match 'Compilation successful')
$failed = $blocked -or ($text -match '\[ERROR') -or (-not $succeeded)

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
if ($stalled) {
    Write-Host "FAIL  scc stopped making progress - it is almost certainly waiting on a dialog" -ForegroundColor Red
    Write-Host "      WHAT:  scc printed its file list and then produced no output and used no" -ForegroundColor DarkYellow
    Write-Host "             CPU for $StallSeconds seconds. A compile burns CPU; a modal window does not." -ForegroundColor DarkYellow
    Write-Host "             The likely window is 'REDscript migration', which REDscript 1.0 raises" -ForegroundColor DarkYellow
    Write-Host "             when it finds auto-fixable source it wants permission to rewrite." -ForegroundColor DarkYellow
    Write-Host "      WHERE: $stdout  -  read the end of it to see how far it got" -ForegroundColor DarkYellow
    Write-Host "      FIX:   do NOT click OK on that dialog. Its migration writes edits straight" -ForegroundColor DarkYellow
    Write-Host "             into the files it was given, and this script passes the game's own" -ForegroundColor DarkYellow
    Write-Host "             red4ext\plugins\*\Scripts folders - so accepting it rewrites other" -ForegroundColor DarkYellow
    Write-Host "             mods' installed scripts in place. Migrate our own sources in the repo" -ForegroundColor DarkYellow
    Write-Host "             instead. Under REDscript 1.0 structs are built WITHOUT 'new'." -ForegroundColor DarkYellow
    Write-Host "             Do NOT delete final.redscripts.bk - it is the only vanilla copy." -ForegroundColor DarkYellow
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

    # WHOSE FILE IS BROKEN. This gate answers "is OUR code shippable", and until 2026-12-27 it
    # could not tell that apart from "a mod installed on this machine is broken".
    #
    # On patch 2.51 the installed third-party Codeware does not compile, which produced 19
    # errors and a hard FAIL on every run here - with nothing wrong in our code at all. A gate
    # that always fails is a gate people start passing -SkipVerify to, and that habit is the one
    # thing the decree about -SkipVerify exists to prevent. So the false positive gets fixed,
    # exactly as that decree says it must.
    #
    # Our files are the ones staged into $staged; everybody else's live under
    # red4ext\plugins\<name>\Scripts.
    $ourErrors     = @($errors | Where-Object { $_ -like "*$staged*" })
    $foreignErrors = @($errors | Where-Object { $_ -notlike "*$staged*" })

    # A CASCADE IS NOT OUR BUG. All .reds compile as one unit, so when a third-party module
    # fails, every file of ours that imports it reports UNRESOLVED_IMPORT. Those errors sit in
    # our files and are caused entirely by somebody else's - blaming us for them sends a
    # developer hunting through correct code. An UNRESOLVED_IMPORT of ours counts as a cascade
    # ONLY when there is foreign breakage to cascade from; with none, it is a real missing
    # import and stays ours.
    $ourRealErrors = @($ourErrors | Where-Object {
        -not ($foreignErrors.Count -gt 0 -and $_ -match '\[UNRESOLVED_IMPORT\]')
    })

    $ourCascades = $ourErrors.Count - $ourRealErrors.Count

    if ($ourRealErrors.Count -eq 0 -and $errors.Count -gt 0) {
        # Nothing of ours is broken. Say so without burying it, and be honest that the game on
        # THIS machine still will not load scripts - a dev install is not a player's install, and
        # a third-party mod broken here is not something our release can fix.
        if (-not $Full) { $foreignErrors | Select-Object -First 10 | ForEach-Object { Write-Host $_ -ForegroundColor DarkYellow } }

        Write-Host "OK    our redscript compiles - $($errors.Count) error(s), NONE of them ours" -ForegroundColor Green
        Write-Host "      what   $($foreignErrors.Count) error(s) are inside third-party mod scripts INSTALLED ON" -ForegroundColor DarkYellow
        Write-Host "             THIS MACHINE, not in this repository." -ForegroundColor DarkYellow

        if ($ourCascades -gt 0) {
            Write-Host "             $ourCascades further error(s) ARE in our files, but every one is an" -ForegroundColor DarkYellow
            Write-Host "             UNRESOLVED_IMPORT caused by the above - all .reds compile as one unit, so a" -ForegroundColor DarkYellow
            Write-Host "             broken dependency makes every file importing it fail. Fix the dependency and" -ForegroundColor DarkYellow
            Write-Host "             these go with it; there is nothing to change in our code." -ForegroundColor DarkYellow
        }

        Write-Host "      where  full scc output: $stdout" -ForegroundColor DarkYellow
        Write-Host "      note   THE GAME ON THIS MACHINE STILL WILL NOT LOAD SCRIPTS. This does NOT block" -ForegroundColor DarkYellow
        Write-Host "             shipping our code - but do not read a green line here as the mod working in" -ForegroundColor DarkYellow
        Write-Host "             game. Update or remove the mod named above." -ForegroundColor DarkYellow

        if ($stalled) { exit 1 }
        exit 0
    }

    if ($ourRealErrors.Count -gt 0) {
        if (-not $Full) { $ourRealErrors | Select-Object -First 30 | ForEach-Object { Write-Host $_ -ForegroundColor Red } }
        Write-Host "FAIL  redscript does not compile - $($ourRealErrors.Count) error line(s) IN OUR FILES, listed above" -ForegroundColor Red
        Write-Host "      what   one bad .reds aborts ALL script compilation, so the game starts with NO scripts" -ForegroundColor DarkYellow
        Write-Host "             at all - no menu entry, no chat, no HUD - looking exactly like the mod doing nothing" -ForegroundColor DarkYellow
        Write-Host "      where  the file:line is in each error line above; full log: $stdout" -ForegroundColor DarkYellow
        Write-Host "      fix    fix the first error and re-run; the rest are often cascades of it. UNRESOLVED_REF" -ForegroundColor DarkYellow
        Write-Host "             is usually a renamed local or a method that does not exist on that type - scc is" -ForegroundColor DarkYellow
        Write-Host "             the oracle for the game's API, so ask it rather than guessing" -ForegroundColor DarkYellow
        exit 1
    }

    # The stall branch above already said what happened and why, and we killed the process
    # ourselves - so of course it never reported completion. Printing a second, vaguer
    # failure under the first one invites the reader to chase the wrong cause, which is the
    # exact thing the what/where/fix rule exists to prevent. One failure, one cause.
    if ($stalled) { exit 1 }

    # Neither a timeout, an error, nor a stall - so scc exited without ever saying it finished.
    Write-Host "FAIL  scc exited after ${elapsed}s without reporting success" -ForegroundColor Red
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
