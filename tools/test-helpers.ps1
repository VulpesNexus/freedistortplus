<#
.SYNOPSIS
    Checks that the tools act only on the Illustrator they drive, and build
    for the Illustrator they are asked to.

.DESCRIPTION
    The tools quit, and when that fails end, the Illustrator they drive. With
    two versions installed they once could not tell which one was open, and
    would have ended a session of the other version with its unsaved work.
    This checks, on made-up processes, that they leave that one alone. The
    real process list, COM, and Illustrator are never touched. A made-up SDK
    folder shows that a build for one year refuses the SDK of another.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')

$script:pass = 0
$script:fail = 0
function Check([string] $what, [bool] $ok, [string] $detail) {
    if ($ok) { $script:pass++; Write-Output "[PASS] $what" }
    else { $script:fail++; Write-Output "[FAIL] $what -- $detail" }
}

# Stand-ins for everything that would reach a real Illustrator. A function
# answers before a cmdlet of the same name, in ai.ps1's functions too.
$script:running = @()
$script:reached = ''
function Get-Process { [CmdletBinding()] param([string] $Name) $script:running }
function Invoke-AiScript { $script:reached = 'a script'; throw 'reached Illustrator' }
function Invoke-WorkspaceGuard { $script:reached = 'the launch'; throw 'reached the launch' }
function New-FakeAi([int] $year) {
    [pscustomobject]@{ Year = $year; Path = "C:\Program Files\Adobe\Adobe Illustrator $year\Support Files\Contents\Windows\Illustrator.exe" }
}
function Get-Refusal([scriptblock] $action) {
    try { & $action | Out-Null; 'nothing was refused' } catch { $_.Exception.Message }
}

$script:AiExe = (New-FakeAi 2026).Path
$script:running = @((New-FakeAi 2026), (New-FakeAi 2027))
$found = @(Get-AiProcess | ForEach-Object { $_.Year }) -join ', '
Check 'with two versions open, only the driven one is found' ($found -eq '2026') "found $found"

$script:running = @(New-FakeAi 2027)
Check 'with only the other version open, there is nothing to end' (@(Get-AiProcess).Count -eq 0) 'the other version was found'
$said = Stop-Ai
Check 'and nothing to quit' ($said -eq 'Illustrator was not running.' -and -not $script:reached) "$said $script:reached"
$said = Get-Refusal { Start-Ai }
Check 'and the driven one is not started beside it' ($said -like 'Another Illustrator*' -and -not $script:reached) $said

$script:running = @(New-FakeAi 2026)
Check 'with only the driven version open, nothing is refused' ((Get-Refusal { Assert-NoOtherAi }) -eq 'nothing was refused') 'refused'

# Quitting closes every document without saving. Only the probes' own may go
# that way.
function Invoke-AiScript([string] $Code) { $script:reached += "$Code;"; if ($Code -match 'fdp-') { 1 } }
$script:reached = ''
$said = Get-Refusal { Stop-Ai }
Check 'an Illustrator with a document no probe made is not quit' ($said -like 'Illustrator holds 1 document that*' -and $script:reached -notmatch 'close|quit') $said

# No tool may go around those functions: every other look at the process list
# has to say which version it means, but install.ps1, which refuses while any
# version is open.
$byName = @(Get-ChildItem -Path $PSScriptRoot -Filter *.ps1 | Where-Object { $_.Name -notin 'test-helpers.ps1', 'install.ps1' } |
            Select-String -Pattern 'Stop-Process -Name', "GetActiveObject\('Illustrator\.Application'\)", 'Get-Process Illustrator(?!.*\.Path)' |
            ForEach-Object { '{0}:{1}' -f $_.Filename, $_.LineNumber })
Check 'no tool finds, ends, or attaches to an Illustrator by name alone' ($byName.Count -eq 0) ($byName -join ', ')

# Two editions, two sets of results: neither may replace the other's.
$folders = @(2026, 2027 | ForEach-Object { (Get-EvidenceFolder $_) -replace '^.*?(?=docs.evidence)', '' })
Check 'the results of the two editions have a folder each' (($folders -join ' ') -eq 'docs\evidence docs\evidence\2027') ($folders -join ' ')

# A build for one Illustrator with the SDK of the other would look like any
# other build.
$sdk = Join-Path ([IO.Path]::GetTempPath()) ('fdp-sdk-' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$null = New-Item -ItemType Directory -Force -Path (Join-Path $sdk 'illustratorapi\illustrator')
[IO.File]::WriteAllText((Join-Path $sdk 'illustratorapi\illustrator\AILiveEffect.h'), '')
[IO.File]::WriteAllText((Join-Path $sdk 'illustratorapi\illustrator\AITypes.h'),
    "#define kPluginInterfaceVersion30081    0x30000081`r`n#define kPluginInterfaceVersion31001    0x31000001`r`n#define kPluginInterfaceVersion`t`t`tkPluginInterfaceVersion31001`r`n")
try {
    $year = Get-AiSdkYear $sdk
    Check 'an SDK says which Illustrator it is for' ($year -eq 2027) "said $year"
    $said = Get-Refusal { & (Join-Path $PSScriptRoot 'build.ps1') -Year 2026 -SdkRoot $sdk }
    Check 'and a build for another year refuses it' ($said -eq 'The SDK is the one for Illustrator 2027, not 2026.') $said
}
finally { [IO.Directory]::Delete($sdk, $true) }

Write-Output ''
Write-Output ("{0} passed, {1} failed" -f $script:pass, $script:fail)
if ($script:fail) { exit 1 }
