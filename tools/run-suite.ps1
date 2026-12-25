<#
.SYNOPSIS
    Runs every host probe in order, then the solvers and the support matrix,
    and prints a count of results per probe.

.DESCRIPTION
    The release gate's host half. Each probe writes its own evidence; this
    only sequences them and reports. Probes that restart Illustrator run last.
    A probe that throws is reported and the suite moves on, so one failure
    does not hide the rest.

    Takes an hour or more, so start it detached:

        .\tools\run-detached.ps1 -Probe run-suite.ps1

    Once for each edition: as it is for Illustrator 2026, and with the
    environment variable AI_GENERATION set to 31 for Illustrator 2027, whose
    results go into docs/evidence/2027.

    Needs Illustrator running with FreeDistortPlus.aip installed, and an
    unlocked computer: Windows refuses the clipboard to every program while the
    screen is locked, so probe-persistence.ps1 cannot copy and paste. It keeps
    what is on the clipboard and puts it back; with the environment variable
    FDP_NO_CLIPBOARD set to 1 it leaves those rows out. The checks a
    person makes (record-manual-drag.ps1, record-manual-checks.ps1,
    record-free-transform.ps1) are not part of it.
#>
[CmdletBinding()]
param(
    [string[]] $Skip = @()
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')
Assert-NoOtherAi
$evidence = Get-EvidenceFolder
$env:PYTHONIOENCODING = 'utf-8'

$probes = @(
    @{ Name = 'probe-poc.ps1'; Args = @{} },
    @{ Name = 'probe-mapping.ps1'; Args = @{} },
    @{ Name = 'probe-semantics.ps1'; Args = @{} },
    @{ Name = 'probe-editor.ps1'; Args = @{} },
    @{ Name = 'probe-preview.ps1'; Args = @{} },
    @{ Name = 'probe-support.ps1'; Args = @{}; Rasterizes = $true; Links = $true },
    @{ Name = 'probe-persistence.ps1'; Args = @{} },
    @{ Name = 'probe-source-quads.ps1'; Args = @{} },
    @{ Name = 'probe-source-follow.ps1'; Args = @{} },
    @{ Name = 'probe-numeric.ps1'; Args = @{} },
    @{ Name = 'probe-appearance.ps1'; Args = @{}; Rasterizes = $true },
    @{ Name = 'probe-snap.ps1'; Args = @{} },
    @{ Name = 'probe-windows.ps1'; Args = @{}; Links = $true },
    @{ Name = 'probe-lifecycle.ps1'; Args = @{} },
    @{ Name = 'probe-churn.ps1'; Args = @{} },
    @{ Name = 'probe-missing-plugin.ps1'; Args = @{ Phase = 'all' } }
)

# Whether the host renders a live effect at all. One Illustrator session in a
# release run answered every scripting call but never rendered Free Distort:
# Adobe's edit path reported the unrendered box [0 100 100 0] from the first
# measurement on, the probes after it measured stale drawings and threw, and
# the session crashed. Its probes still wrote PASS rows. So no probe runs
# against a host that fails this, and one that fails it is restarted once.
function Test-AiRenders {
    Initialize-AiSession | Out-Null
    Invoke-Fdp 'FDP.clear(); FDP.pentagon("render-check"); FDP.selectOnly("render-check");' | Out-Null
    Send-AiMessage 'fd append' | Out-Null
    $answer = Send-AiMessage 'fd bounds' '0'
    return [bool] ($answer -match "(?m)^from`tAdobe")
}

$started = Get-Date
Write-Output ('Illustrator {0}, results in {1}' -f (1996 + $script:AiGeneration), (Hide-Personal $evidence))
foreach ($p in $probes) {
    if ($Skip -contains $p.Name) { Write-Output ("skip {0}" -f $p.Name); continue }
    # Another version opened by hand since the run began ends the run here:
    # every probe left would otherwise fail on a host that may not start.
    try { Assert-NoOtherAi }
    catch { Write-Output ('STOPPED before {0}: {1}' -f $p.Name, $_.Exception.Message); break }
    $t0 = Get-Date
    try {
        # After a crash the dying process can linger while its dump is
        # written, answering nothing; wait it out, then start afresh.
        $deadline = (Get-Date).AddMinutes(3)
        while ((Get-AiProcess) -and -not (Wait-AiReady -TimeoutSeconds 20) -and (Get-Date) -lt $deadline) { Start-Sleep -Seconds 5 }
        if (-not (Get-AiProcess)) { Start-Ai | Out-Null }
        if (-not (Test-AiRenders)) {
            Write-Output ("host did not render Free Distort before {0}; restarting Illustrator" -f $p.Name)
            Restart-Ai | Out-Null
            if (-not (Test-AiRenders)) { Write-Output 'STOPPED: Illustrator does not render Free Distort after a restart, so nothing it measures would be evidence.'; break }
        }
        $named = $p.Args
        & (Join-Path $PSScriptRoot $p.Name) @named *> $null
        Write-Output ("done {0} in {1:n0} s" -f $p.Name, ((Get-Date) - $t0).TotalSeconds)
        # Rasterizing an object by script and deleting it again, a few times in
        # one session, crashes Illustrator 30.7.0 with no plugin loaded at all
        # (docs/evidence/history/raster-churn-2026-09-17.txt). Twice the crash
        # landed on the first call of the probe after one that rasterizes, so
        # that probe gets a fresh session.
        # A linked file placed in a session makes later edits through the test
        # bridge lose undo steps (docs/evidence/history/linked-file-undo-2026-12-25.txt).
        if ($p.Rasterizes -or $p.Links) { Restart-Ai | Out-Null }
    }
    catch {
        Write-Output ("THREW {0}: {1}" -f $p.Name, (Hide-Personal ([string] $_)))
    }
}

& (Join-Path $PSScriptRoot 'run-mathtest.ps1') *> $null
python (Join-Path $PSScriptRoot 'solve-mapping.py') | Out-Null
python (Join-Path $PSScriptRoot 'solve-source-quads.py') | Out-Null
python (Join-Path $PSScriptRoot 'solve-free-transform.py') | Out-Null
python (Join-Path $PSScriptRoot 'make-support-matrix.py') | Out-Null

Write-Output ''
foreach ($file in Get-ChildItem (Join-Path $evidence '*.tsv')) {
    $rows = Import-Csv -Path $file.FullName -Delimiter "`t"
    if (-not $rows -or -not ($rows[0].PSObject.Properties.Name -contains 'probe')) { continue }
    $counts = $rows | Group-Object status | ForEach-Object { '{0} {1}' -f $_.Count, $_.Name }
    Write-Output ("{0,-22} {1}" -f $file.BaseName, ($counts -join ', '))
}
Write-Output ("suite finished in {0:n0} min" -f ((Get-Date) - $started).TotalMinutes)
