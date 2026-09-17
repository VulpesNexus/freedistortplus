<#
.SYNOPSIS
    Records the hand checks for editing Free Distort wherever Illustrator
    accepts it, and for the editor saying why when it cannot edit.

.DESCRIPTION
    Only a person at Illustrator can make these, and they are reported here
    rather than read back:

      1. Select two objects and double-click the FreeDistort+ tool's icon: an
         alert says why nothing opened. Close it.
      2. With the two still selected and the tool active, click the canvas:
         the alert appears once. Close it and click again: it does not.
      3. Select one object, click its Fill row in the Appearance panel, and
         choose Effect > Distort & Transform > Free Distort, then OK. With
         the FreeDistort+ tool, handles appear, and a corner follows a real
         drag.

    Writes docs/evidence/manual-appearance.txt and manual-appearance.tsv.
#>
[CmdletBinding()]
param(
    [ValidateSet('yes', 'no', 'not reported')] [string] $DoubleClickExplains = 'not reported',
    [ValidateSet('yes', 'no', 'not reported')] [string] $CanvasClickExplainsOnce = 'not reported',
    [ValidateSet('yes', 'no', 'not reported')] [string] $FillFreeDistortDrags = 'not reported'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')
$repo = Split-Path -Parent $PSScriptRoot
$evidence = Join-Path $repo 'docs\evidence'

$log = New-Object Collections.Generic.List[string]
function Say([string] $s) { $log.Add($s); Write-Output $s }
function Reported([string] $case, [string] $answer) {
    $status = switch ($answer) { 'yes' { 'PASS' } 'no' { 'FAIL' } default { 'NOT RUN' } }
    Add-ProbeResult -Group 'by hand' -Case $case -Expected 'yes, as reported by the person' -Observed ("reported: {0}" -f $answer) -Status $status
    Say ("[{0}] {1}: reported {2}" -f $status, $case, $answer)
}

Start-ProbeResults -Probe 'manual-appearance'
Say ('FreeDistort+ -- checks made by hand at Illustrator: Free Distort wherever it is accepted, and explanations, {0}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm'))
Reported 'with two objects selected, a double-click on the tool icon shows an alert saying why nothing opened' $DoubleClickExplains
Reported 'with two objects selected, a click on the canvas with the tool explains once, and the next click does not' $CanvasClickExplainsOnce
Reported 'a Free Distort put inside a fill from the Appearance panel shows handles and follows a real drag' $FillFreeDistortDrags

Save-ProbeResults -Path (Join-Path $evidence 'manual-appearance.tsv')
Save-ProbeTranscript -Path (Join-Path $evidence 'manual-appearance.txt') -Lines $log
