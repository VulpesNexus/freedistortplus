<#
.SYNOPSIS
    Builds FreeDistortPlus.aip against a local copy of the Adobe
    Illustrator SDK.

.DESCRIPTION
    The SDK is not redistributable and is not vendored into this repository.
    Point -SdkRoot at your copy, or set the AI_SDK_ROOT environment variable.

    With -Year, the result goes into build\<year>\<configuration>, so that the
    builds for two Illustrator versions stay apart, and an SDK of another year
    is refused. Without it, the result goes into build\<configuration>.

.EXAMPLE
    .\tools\build.ps1
    .\tools\build.ps1 -Year 2027 -SdkRoot '<path to>\Adobe Illustrator 2027 SDK'
#>
[CmdletBinding()]
param(
    [ValidateSet('Release', 'Debug')]
    [string] $Configuration = 'Release',
    [string] $SdkRoot = $env:AI_SDK_ROOT,
    # Which Illustrator the build is for; 0 keeps the one shared folder.
    [ValidateSet(0, 2026, 2027)]
    [int] $Year = 0
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')

$repo = Split-Path -Parent $PSScriptRoot
$project = Join-Path $repo 'plugin\FreeDistortPlus.vcxproj'
if (-not $SdkRoot) {
    throw 'Set the AI_SDK_ROOT environment variable, or pass -SdkRoot, to point at your copy of the Adobe Illustrator SDK.'
}
if (-not (Test-Path (Join-Path $SdkRoot 'illustratorapi\illustrator\AILiveEffect.h'))) {
    throw "That does not look like an Illustrator SDK: $SdkRoot"
}
$yearFolder = ''
if ($Year) {
    $sdkYear = Get-AiSdkYear $SdkRoot
    if ($sdkYear -ne $Year) { throw "The SDK is the one for Illustrator $sdkYear, not $Year." }
    $yearFolder = "$Year\"
}

$toolchain = Get-VcToolchain
if (-not (Test-Path $toolchain.MSBuild)) { throw 'MSBuild.exe not found.' }

$output = & $toolchain.MSBuild $project "/p:Configuration=$Configuration" '/p:Platform=x64' '/v:minimal' '/nologo' '/nodeReuse:false' "/p:AISDKRoot=$SdkRoot" $(if ($Year) { "/p:FDPYear=$Year" }) 2>&1
$output | ForEach-Object { Hide-Personal ([string] $_) }
if ($LASTEXITCODE -ne 0) { throw "Build failed with exit code $LASTEXITCODE." }

$aip = Join-Path $repo "build\$yearFolder$Configuration\FreeDistortPlus.aip"
if (-not (Test-Path $aip)) { throw "Build reported success but the plugin is missing." }
Write-Output (Hide-Personal $aip)
