<#
.SYNOPSIS
    Assembles the two distribution archives, one for each Illustrator, from
    the binaries that were tested.

.DESCRIPTION
    Produces dist\FreeDistortPlus-<version>-Illustrator-2026.zip and the same
    for 2027, each containing the plugin built with that year's SDK, an
    INSTALL.txt that names that Illustrator alone, the README, the license
    texts, and the release notes, and leaves the symbol files beside them in
    dist\symbols rather than inside the archives. Either both are packed or
    neither.

    It does not build. The order for a release is: tools\probe-build.ps1 from a
    clean tree with each SDK, tools\install.ps1 for each year, the host suite
    (tools\run-suite.ps1) in each Illustrator, any checks made by hand, then
    this. Packing a fresh build would ship a binary nobody tested: MSVC stamps
    a link time, so the same source built twice is two different files.

    Nothing is published.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')

$repo = Split-Path -Parent $PSScriptRoot
$dist = Join-Path $repo 'dist'
$years = 2026, 2027
$mayBeLeftOut = 'persistence: copy and paste carry the edited Free Distort, all sixteen numbers', 'persistence: where the pasted copy draws, against the original'
$byHand = 'mouse.tsv', 'manual-checks.tsv', 'manual-appearance.tsv', 'manual-snap.tsv'
$version = ''

# A text with a gap left for a result says something nobody has tested yet.
foreach ($text in 'README.md', 'RELEASE_NOTES.md') {
    if ([IO.File]::ReadAllText((Join-Path $repo $text)) -match 'TO FILL IN') { throw "$text still has a gap marked TO FILL IN." }
}

# The archives the README tells people to download, checked against the binaries below.
$readmeVersions = @([regex]::Matches([IO.File]::ReadAllText((Join-Path $repo 'README.md')), 'FreeDistortPlus-([^*\s]+)-Illustrator-\d{4}\.zip') | ForEach-Object { $_.Groups[1].Value } | Sort-Object -Unique)

foreach ($year in $years) {
    Write-Output "--- Illustrator $year"
    $binary = Join-Path $repo "build\$year\Release\FreeDistortPlus.aip"
    $evidence = Get-EvidenceFolder $year
    if (-not (Test-Path $binary)) { throw "No Release binary for $year. Run tools\probe-build.ps1 with that year's SDK first." }

    # --- identity ------------------------------------------------------------
    $info = (Get-Item $binary).VersionInfo
    if ($version -and $info.FileVersion -ne $version) { throw "The two editions have different versions: $version and $($info.FileVersion)." }
    $version = $info.FileVersion
    $hash = (Get-FileHash $binary -Algorithm SHA256).Hash
    Write-Output ("Version:   {0}" -f $version)
    Write-Output ("Product:   {0} ({1})" -f $info.ProductName, $info.CompanyName)
    Write-Output ("SHA-256:   {0}" -f $hash)
    if ($info.CompanyName -match 'Adobe') { throw 'The binary claims Adobe as its publisher: it carries the SDK sample version resource.' }
    if ($version -notmatch '^\d+\.\d+\.\d+(-rc\.\d+)?$') { throw "The binary's version is not a release version: $version" }
    if (($readmeVersions -join ', ') -ne $version) { throw "README.md names archives of version $($readmeVersions -join ', '), and the binary is $version." }

    # --- this is the binary the build record and the host describe -----------
    $buildRecord = Join-Path $evidence 'build.txt'
    if (-not (Test-Path $buildRecord)) { throw "No build record for $year. Run tools\probe-build.ps1 with that year's SDK first." }
    $record = [IO.File]::ReadAllText($buildRecord)
    if ($record -notmatch [regex]::Escape($hash)) {
        throw "The binary is not the one the build record for $year names. It was rebuilt after the build probe; run the probe and the suite again."
    }
    if ($record -notmatch "Adobe Illustrator $year SDK") { throw "The build record for $year is for another year's SDK." }
    $installed = $null
    $folder = Get-AiAdditionalPluginFolder -Generation ($year - 1996)
    if ($folder) { $installed = Join-Path $folder 'FreeDistortPlus.aip' }
    if (-not $installed -or -not (Test-Path $installed)) {
        throw "FreeDistortPlus.aip is not installed in the Additional Plug-ins Folder of Illustrator $year, so nothing shows that the host evidence describes this binary. Run tools\install.ps1 -Year $year and the suite again."
    }
    if ((Get-FileHash $installed -Algorithm SHA256).Hash -ne $hash) {
        throw "The FreeDistortPlus.aip installed for Illustrator $year is not this binary, so the host evidence describes a different one."
    }

    # --- no developer paths ---------------------------------------------------
    $ascii = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($binary))
    $patterns = @('[A-Za-z]:\\Users[ -~]{0,120}', '[A-Za-z]:\\Documents and Settings[ -~]{0,120}')
    foreach ($secret in @($repo, $env:USERPROFILE, (Split-Path -Parent $repo))) {
        if ($secret) { $patterns += [regex]::Escape($secret) + '[ -~]{0,120}' }
    }
    # The account name only as a whole word: a short one can be the start of an
    # ordinary English word.
    if ($env:USERNAME -and $env:USERNAME.Length -gt 2) {
        $patterns += '(?<![A-Za-z0-9])' + [regex]::Escape($env:USERNAME) + '(?![A-Za-z0-9])'
    }
    if ([regex]::Matches($ascii, ($patterns -join '|')).Count -gt 0) { throw 'The binary contains an absolute path from the build machine.' }
    Write-Output 'No build-machine paths in the binary.'

    # --- the evidence describes this binary -----------------------------------
    #
    # Every result, transcript, and screenshot has to be newer than the build
    # record, which is written when the binary is built. A probe that dies partway
    # leaves its previous results behind, and the matrix would then quote rows
    # measured against another binary as though they described this one.
    #
    # A file is exempt only if it does not describe this plugin at all. Being slow
    # or made by hand is a reason to run it, not a reason to excuse it.
    # docs\evidence\history\ is not examined: its files carry their date in their
    # name and nothing cites them as current.
    $exempt = @(
        'build.txt', 'build.tsv',           # the build record itself
        'distort-strings.txt',              # strings in Adobe's own Distort.aip
        'free-transform-points.tsv'         # what Adobe's Free Transform tool did, recorded by hand
    )
    $builtAt = (Get-Item $buildRecord).LastWriteTimeUtc
    $stale = @(Get-ChildItem $evidence -File | Where-Object {
        @('.tsv', '.txt', '.png') -contains $_.Extension.ToLower() -and $_.LastWriteTimeUtc -lt $builtAt -and $exempt -notcontains $_.Name
    })
    if ($stale.Count -gt 0) {
        $stale | ForEach-Object { Write-Output ("  stale: {0}  written {1}" -f $_.Name, $_.LastWriteTime.ToString('yyyy-MM-dd HH:mm')) }
        throw ("{0} the build record, so {1} a binary this archive does not contain. Run the probes again." -f (Format-Count $stale.Count 'evidence file predates' 'evidence files predate'), $(if ($stale.Count -eq 1) { 'it describes' } else { 'they describe' }))
    }
    # A capture of a window that did not paint is one flat color, and it is still
    # a fresh file. PrintWindow gave exactly that for the document view while the
    # corners dialog was open, in a run with Illustrator minimized.
    Add-Type -AssemblyName System.Drawing
    $blank = @(foreach ($png in Get-ChildItem (Join-Path $evidence '*.png')) {
        $bmp = New-Object Drawing.Bitmap $png.FullName
        try {
            $first = $bmp.GetPixel(0, 0).ToArgb()
            $flat = $true
            for ($y = 0; $y -lt $bmp.Height -and $flat; $y += [math]::Max(1, [int] ($bmp.Height / 40))) {
                for ($x = 0; $x -lt $bmp.Width; $x += [math]::Max(1, [int] ($bmp.Width / 40))) {
                    if ($bmp.GetPixel($x, $y).ToArgb() -ne $first) { $flat = $false; break }
                }
            }
            if ($flat) { $png.Name }
        }
        finally { $bmp.Dispose() }
    })
    if ($blank.Count -gt 0) {
        $blank | ForEach-Object { Write-Output ("  blank: " + $_) }
        throw ("{0}: the window did not paint. Capture again with Illustrator's window not minimized." -f (Format-Count $blank.Count 'capture is a single flat color' 'captures are a single flat color'))
    }
    # Illustrator 2027 has a folder of its own, where a probe that never ran leaves
    # nothing at all, rather than an old file.
    if ($year -ne 2026) {
        $shared = 'mathtest.tsv', 'corner-dialog.tsv', 'free-transform.tsv', 'free-transform-points.tsv'
        $notRun = @(Get-ChildItem (Join-Path (Get-EvidenceFolder 2026) '*.tsv') | ForEach-Object { $_.Name } |
                    Where-Object { $shared -notcontains $_ -and $byHand -notcontains $_ -and -not (Test-Path (Join-Path $evidence $_)) })
        if ($notRun.Count -gt 0) {
            $notRun | ForEach-Object { Write-Output ("  missing: " + $_) }
            throw "The suite has not finished in Illustrator $year. Run tools\run-suite.ps1 with AI_GENERATION set to $($year - 1996)."
        }
    }
    # The checks a person makes may be left out. The support matrix then says
    # what a script covered of each and what nothing did, and the release page
    # has to say so, too.
    $byHand | Where-Object { -not (Test-Path (Join-Path $evidence $_)) } | ForEach-Object { Write-Output ("  not made by hand in Illustrator {0}: {1}" -f $year, $_) }
    $failed = @()
    $left = @()
    foreach ($file in Get-ChildItem (Join-Path $evidence '*.tsv')) {
        $rows = @(Import-Csv -Path $file.FullName -Delimiter "`t")
        if ($rows.Count -and ($rows[0].PSObject.Properties.Name -contains 'status')) {
            $failed += @($rows | Where-Object { @('FAIL', 'ERROR') -contains $_.status } | ForEach-Object { '{0}: {1}' -f $file.BaseName, $_.case })
            $left += @($rows | Where-Object { $_.status -eq 'NOT RUN' } | ForEach-Object { '{0}: {1}' -f $_.probe, $_.case })
        }
    }
    # Only the two rows that need the clipboard may be left out, because its
    # user may not want it touched, and the release notes have to say so.
    $unexpected = @($left | Where-Object { $mayBeLeftOut -notcontains $_ })
    if ($unexpected.Count -gt 0) {
        $unexpected | Select-Object -First 10 | ForEach-Object { Write-Output ("  NOT RUN " + $_) }
        throw ("{0} not run in Illustrator {1}." -f (Format-Count $unexpected.Count 'check was' 'checks were'), $year)
    }
    if ($left.Count -gt 0) {
        if ([IO.File]::ReadAllText((Join-Path $repo 'RELEASE_NOTES.md')) -notmatch "copying and pasting a distorted object[^\r\n]*$year") { throw "Copy and paste was not checked in Illustrator $year, and RELEASE_NOTES.md does not say so." }
        $left | ForEach-Object { Write-Output ("  not run in Illustrator {0}, as the notes say: {1}" -f $year, $_) }
    }
    if ($failed.Count -gt 0) {
        $failed | Select-Object -First 10 | ForEach-Object { Write-Output ("  FAIL " + $_) }
        throw ("{0} failed against this binary." -f (Format-Count $failed.Count 'check' 'checks'))
    }
    Write-Output 'Evidence checked: every result postdates the build, and none failed.'
}

# --- assemble -------------------------------------------------------------
foreach ($year in $years) {
    $binary = Join-Path $repo "build\$year\Release\FreeDistortPlus.aip"
    $symbols = Join-Path $repo "build\$year\Release\FreeDistortPlus.pdb"
    $name = "FreeDistortPlus-$version-Illustrator-$year"
    $stage = Join-Path $dist $name
    if (Test-Path $stage) { [IO.Directory]::Delete($stage, $true) }
    $null = New-Item -ItemType Directory -Force -Path $stage
    $null = New-Item -ItemType Directory -Force -Path (Join-Path $dist 'symbols')

    [IO.File]::Copy($binary, (Join-Path $stage 'FreeDistortPlus.aip'))
    # LICENSE-EXCEPTION travels with the binary: it is the permission that lets a
    # GPL binary built partly from Adobe's sample framework be distributed at all.
    foreach ($doc in @('README.md', 'LICENSE', 'LICENSE-EXCEPTION', 'RELEASE_NOTES.md')) {
        [IO.File]::Copy((Join-Path $repo $doc), (Join-Path $stage $doc))
    }
    # INSTALL.txt is the file a downloader reads first, and it says not to
    # double-click the .aip before it says anything else.
    $installText = [IO.File]::ReadAllText((Join-Path $repo 'packaging\INSTALL.txt')).Replace('{VERSION}', $version).Replace('{YEAR}', $year).Replace('{GENERATION}', $year - 1996)
    [IO.File]::WriteAllText((Join-Path $stage 'INSTALL.txt'), $installText, (New-Object Text.UTF8Encoding($false)))

    $archive = Join-Path $dist ($name + '.zip')
    if (Test-Path $archive) { [IO.File]::Delete($archive) }
    Compress-Archive -Path (Join-Path $stage '*') -DestinationPath $archive
    # The symbol file records the absolute paths of the machine that built it,
    # which is what makes it useful for a crash dump and why it stays out.
    if (Test-Path $symbols) { [IO.File]::Copy($symbols, (Join-Path $dist ("symbols\" + $name + '.pdb')), $true) }

    Write-Output ''
    Write-Output ("Archive:  dist\{0}.zip ({1:N0} bytes)" -f $name, (Get-Item $archive).Length)
    Get-ChildItem $stage | ForEach-Object { Write-Output ("  {0,-24} {1,10:N0} bytes" -f $_.Name, $_.Length) }
}
Write-Output 'Nothing has been published.'
