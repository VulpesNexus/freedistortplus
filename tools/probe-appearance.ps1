<#
.SYNOPSIS
    Free Distort wherever Illustrator accepts it: inside a fill, inside a
    stroke, above every fill and stroke, and on an object that has none yet;
    and what the editor says when there is nothing it can edit.

.DESCRIPTION
    Adobe's renderer and edit path are measured for each place first -- the
    input bounds its silent commit reports, and where the expanded appearance
    puts every anchor against the bilinear formula -- and then the editor is
    run there through the same code a mouse drag, the corners dialog, and an
    arrow key run, counting undo steps.

    An object with no Free Distort gets handles on the input bounds the effect
    would take, and the first edit adds the effect in that edit's own undo
    step. Those bounds are asked of Adobe by adding an identity for the
    question and taking it away again, so they are checked against what the
    same object reports once a Free Distort has really been added.

    The corners dialog is worked with window messages from a background job
    that holds the bridge call open, as tools/probe-numeric.ps1 does, and arrow
    keys are posted to the document view. The one alert is found among
    Illustrator's windows and closed with a message. Nothing takes the pointer
    or the keyboard.

    Needs Illustrator running with FreeDistortPlus.aip loaded. Writes
    docs/evidence/appearance.txt and appearance.tsv.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')
$repo = Split-Path -Parent $PSScriptRoot
$evidence = Join-Path $repo 'docs\evidence'
$inv = [Globalization.CultureInfo]::InvariantCulture

$log = New-Object Collections.Generic.List[string]
function Say([string] $s) { $log.Add($s); Write-Output $s }
function Check([string] $group, [string] $case, [string] $expected, [string] $observed, [bool] $ok) {
    $status = if ($ok) { 'PASS' } else { 'FAIL' }
    Add-ProbeResult -Group $group -Case $case -Expected $expected -Observed $observed -Status $status
    Say ("[{0}] {1}: {2}" -f $status, $case, $observed)
}
function Record([string] $group, [string] $case, [string] $observed) {
    Add-ProbeResult -Group $group -Case $case -Observed $observed -Status 'MEASURED'
    Say ("[MEASURED] {0}: {1}" -f $case, $observed)
}
function Field([string] $text, [string] $name) {
    foreach ($line in ($text -split "`r?`n")) { if ($line -like "$name`t*") { return $line.Substring($name.Length + 1) } }
    return ''
}
function Past { [int] (Field (Send-AiMessage 'undo count') 'past') }
function Redraw { Invoke-AiScript 'app.redraw(); "r";' | Out-Null }
function Read-Fd([string] $at) { (Send-AiMessage 'fd read' $at).Trim() }
function Dst([string] $at) { ((Send-AiMessage 'fd read' $at) -replace '^.*dst ', '').Trim() }
function Listed { ((Send-AiMessage 'fd list') -split "`r?`n" | Where-Object { $_ -like 'object*' } | Select-Object -First 1) -replace "`t", ' ' }

# ---- the formula ---------------------------------------------------------------

$B = @(90.0, 330.0, 340.0, 100.0)                                  # left, top, right, bottom
$E = @(60.0, 360.0, 380.0, 340.0, 90.0, 100.0, 340.0, 60.0)        # TL, TR, BL, BR (h, v)
$EText = '60,360,380,340,90,100,340,60'
$pentagon = @(@(100.0, 100.0), @(300.0, 120.0), @(340.0, 260.0), @(180.0, 330.0), @(90.0, 240.0))

function MapPoint([double[]] $q, [double[]] $b, [double] $h, [double] $v) {
    $u = ($h - $b[0]) / ($b[2] - $b[0]); $t = ($v - $b[3]) / ($b[1] - $b[3])
    $bh = $q[4] * (1 - $u) + $q[6] * $u; $bv = $q[5] * (1 - $u) + $q[7] * $u
    $th = $q[0] * (1 - $u) + $q[2] * $u; $tv = $q[1] * (1 - $u) + $q[3] * $u
    return @(($bh * (1 - $t) + $th * $t), ($bv * (1 - $t) + $tv * $t))
}
$distorted = @($pentagon | ForEach-Object { , (MapPoint $E $B $_[0] $_[1]) })

# The anchors of one kind of expanded path, as h,v pairs.
function Anchors([string] $rows, [string] $tag) {
    $out = @()
    foreach ($line in ($rows -split "`r?`n")) {
        $f = $line -split "`t"
        if ($f.Count -ge 4 -and $f[0] -eq $tag) { $out += , @([double]::Parse($f[2], $inv), [double]::Parse($f[3], $inv)) }
    }
    return , $out
}
# Worst distance from each expected point to the nearest point found, or
# infinity when the counts differ.
function Worst($expected, $found) {
    if ($expected.Count -ne $found.Count -or $expected.Count -eq 0) { return [double]::PositiveInfinity }
    $worst = 0.0
    foreach ($e in $expected) {
        $best = [double]::PositiveInfinity
        foreach ($f in $found) { $d = [math]::Sqrt([math]::Pow($e[0] - $f[0], 2) + [math]::Pow($e[1] - $f[1], 2)); if ($d -lt $best) { $best = $d } }
        if ($best -gt $worst) { $worst = $best }
    }
    return $worst
}
# Worst distance from each point found to the nearest expected one, when every
# path found has the expected number of anchors: for an appearance whose paints
# may be expanded into one path or several.
function WorstFound($expected, $found) {
    if ($found.Count -eq 0 -or $found.Count % $expected.Count -ne 0) { return [double]::PositiveInfinity }
    $worst = 0.0
    foreach ($f in $found) {
        $best = [double]::PositiveInfinity
        foreach ($e in $expected) { $d = [math]::Sqrt([math]::Pow($e[0] - $f[0], 2) + [math]::Pow($e[1] - $f[1], 2)); if ($d -lt $best) { $best = $d } }
        if ($best -gt $worst) { $worst = $best }
    }
    return $worst
}
function AllAnchors([string] $rows) {
    $out = @()
    foreach ($tag in @('RF', 'RS', 'RFS', 'R')) { foreach ($a in (Anchors $rows $tag)) { $out += , $a } }
    return , $out
}
function Show([double] $x) { if ([double]::IsInfinity($x)) { 'count differs' } else { $x.ToString('G3', $inv) + ' pt' } }

# ---- windows ---------------------------------------------------------------------

Add-Type @"
using System;
using System.Collections.Generic;
using System.Text;
using System.Runtime.InteropServices;
public static class AppearanceWin {
    public delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc cb, IntPtr l);
    [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] public static extern IntPtr GetParent(IntPtr h);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, string l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, StringBuilder l);
    public static string ControlText(IntPtr h) { var s = new StringBuilder(512); SendMessageW(h, 0x000D, (IntPtr) 512, s); return s.ToString(); }
    public static string Cls(IntPtr h) { var s = new StringBuilder(128); GetClassNameW(h, s, 128); return s.ToString(); }
    public static string Txt(IntPtr h) { var s = new StringBuilder(128); GetWindowTextW(h, s, 128); return s.ToString(); }
    public static IntPtr TopOfClass(uint pid, string cls) {
        IntPtr hit = IntPtr.Zero;
        EnumWindows(delegate(IntPtr h, IntPtr l) {
            uint p; GetWindowThreadProcessId(h, out p);
            if (p == pid && IsWindowVisible(h) && Cls(h) == cls) { hit = h; return false; }
            return true;
        }, IntPtr.Zero);
        return hit;
    }
    public static List<IntPtr> VisibleTops(uint pid) {
        var list = new List<IntPtr>();
        EnumWindows(delegate(IntPtr h, IntPtr l) {
            uint p; GetWindowThreadProcessId(h, out p);
            if (p == pid && IsWindowVisible(h)) list.Add(h);
            return true;
        }, IntPtr.Zero);
        return list;
    }
    // Every text a window and its children hold, joined, for finding an alert by what it says.
    public static string AllText(IntPtr top) {
        var sb = new StringBuilder(ControlText(top));
        EnumChildWindows(top, delegate(IntPtr h, IntPtr l) { sb.Append(" | ").Append(ControlText(h)); return true; }, IntPtr.Zero);
        return sb.ToString();
    }
    public static IntPtr DocumentView(IntPtr main) {
        IntPtr hit = IntPtr.Zero;
        EnumChildWindows(main, delegate(IntPtr h, IntPtr x) {
            if (Txt(h) != "OS_ViewContainer") return true;
            if (Cls(GetParent(h)) == "OWL.Document") { hit = h; return false; }
            return true;
        }, IntPtr.Zero);
        return hit;
    }
}
"@

$WM_SETTEXT = 0x000C; $WM_COMMAND = 0x0111; $WM_KEYDOWN = 0x0100; $WM_KEYUP = 0x0101
$EN_KILLFOCUS = 0x0200; $IDOK = 1; $IDCANCEL = 2; $kEdit = 2000
$illustrator = [uint32] (Get-Process Illustrator | Select-Object -First 1).Id

function Dialog([int] $timeoutMs = 15000) {
    $deadline = (Get-Date).AddMilliseconds($timeoutMs)
    while ((Get-Date) -lt $deadline) {
        $h = [AppearanceWin]::TopOfClass($illustrator, 'VulpesNexusFreeDistortCorners')
        if ($h -ne [IntPtr]::Zero) { return $h }
        Start-Sleep -Milliseconds 100
    }
    return [IntPtr]::Zero
}
function MakeWParam([int] $low, [int] $high) { [IntPtr] (($high -shl 16) -bor ($low -band 0xFFFF)) }
function SetField($dlg, [int] $k, [string] $text) {
    $edit = [AppearanceWin]::GetDlgItem($dlg, $kEdit + $k)
    [AppearanceWin]::SendMessageW($edit, $WM_SETTEXT, [IntPtr]::Zero, $text) | Out-Null
    [AppearanceWin]::SendMessageW($dlg, $WM_COMMAND, (MakeWParam ($kEdit + $k) $EN_KILLFOCUS), $edit) | Out-Null
}
function Press($dlg, [int] $id) { [AppearanceWin]::PostMessageW($dlg, $WM_COMMAND, (MakeWParam $id 0), [IntPtr]::Zero) | Out-Null }
function Session([int] $corner, [scriptblock] $work) {
    $job = Start-Job -ScriptBlock {
        param($tools, $corner)
        . (Join-Path $tools 'ai.ps1')
        Send-AiMessage 'editor numeric' ("{0}|0" -f $corner)
    } -ArgumentList $PSScriptRoot, $corner
    $dlg = Dialog
    if ($dlg -eq [IntPtr]::Zero) { Stop-Job $job; Remove-Job $job -Force; throw 'the corners dialog never appeared' }
    Start-Sleep -Milliseconds 400
    & $work $dlg | Out-Null
    # Received, then removed separately: -AutoRemoveJob once failed to find
    # the job it was removing, after the output had already been read.
    $said = (Receive-Job -Job $job -Wait | Out-String).Trim()
    Remove-Job -Job $job -Force -ErrorAction SilentlyContinue
    return $said
}
function Arrow([int] $vk) {
    $view = [AppearanceWin]::DocumentView((Get-Process Illustrator | Select-Object -First 1).MainWindowHandle)
    [AppearanceWin]::PostMessageW($view, $WM_KEYDOWN, [IntPtr] $vk, [IntPtr]::Zero) | Out-Null
    [AppearanceWin]::PostMessageW($view, $WM_KEYUP, [IntPtr] $vk, [IntPtr]::Zero) | Out-Null
    Start-Sleep -Milliseconds 400
    Redraw
}

Start-ProbeResults -Probe 'appearance'
Say ('FreeDistort+ -- Free Distort wherever Illustrator accepts it, {0}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm'))
Initialize-AiSession | Out-Null
# The corners dialog's remembered settings, as the checks below expect them;
# the person's own are put back however the probe ends.
$dialogPreferences = Set-FdpDialogPreferences
trap { Restore-FdpDialogPreferences $dialogPreferences; break }

# A stroked pentagon, with an empty Free Distort added where `where` says,
# rendered, and the undo history cleared. Field 0 is the stroke, 1 the fill.
function Fresh([string] $where, [string] $fixture = 'stroked') {
    Invoke-Fdp ("FDP.clear(); FDP.{0}('pent'); FDP.selectOnly('pent');" -f $fixture) | Out-Null
    $added = ''
    if ($where -eq 'post') { Send-AiMessage 'fd append' | Out-Null; $added = '0' }
    elseif ($where) { $added = Field (Send-AiMessage 'fd append' $where) 'location' }
    Redraw
    Send-AiMessage 'undo clear' | Out-Null
    return $added
}

# ---- Adobe's own effect, in each place -----------------------------------------------

foreach ($case in @(
        @{ Group = 'fill'; Where = 'paint:1'; Moved = 'RF'; Kept = 'RS'; What = "inside the fill" },
        @{ Group = 'stroke'; Where = 'paint:0'; Moved = 'RS'; Kept = 'RF'; What = "inside the stroke" },
        @{ Group = 'pre-effect'; Where = 'pre'; Moved = ''; Kept = ''; What = "above the fill and stroke" })) {
    $at = Fresh $case.Where
    Check $case.Group ("a Free Distort can be put {0}" -f $case.What) 'a location' ("at {0}; {1}" -f $at, (Listed)) ($at -ne '')
    $bounds = Send-AiMessage 'fd bounds' $at
    $tries = 1
    if ((Field $bounds 'from') -ne 'Adobe') {
        # An effect added a moment ago can still answer with the placeholder
        # box it gives before it has rendered (section M of the investigation).
        Record $case.Group ("a Free Distort just put {0} answered before it had rendered" -f $case.What) (Field $bounds 'report')
        Redraw
        $bounds = Send-AiMessage 'fd bounds' $at
        $tries = 2
    }
    Check $case.Group ("Adobe's edit path answers for one {0}: the input bounds are the path's geometric bounds, the stroke not counted" -f $case.What) '[90 330 340 100] from Adobe' ("{0} from {1}, asked {2} times" -f (Field $bounds 'input bounds'), (Field $bounds 'from'), $tries) ((Field $bounds 'input bounds') -eq '[90 330 340 100]' -and (Field $bounds 'from') -eq 'Adobe')
    Send-AiMessage 'fd write' ("{0}|90,330,340,100|{1}" -f $at, $EText) | Out-Null
    Redraw
    $rows = Invoke-Fdp "FDP.resultByPaint('pent');"
    if ($case.Moved) {
        $moved = Worst $distorted (Anchors $rows $case.Moved)
        $kept = Worst $pentagon (Anchors $rows $case.Kept)
        Check $case.Group ("Adobe draws one {0} with the same bilinear map, on that paint alone" -f $case.What) 'within 1e-6 pt' (Show $moved) ($moved -lt 1e-6)
        Check $case.Group '...and the other paint keeps the undistorted path' 'within 1e-6 pt' (Show $kept) ($kept -lt 1e-6)
    }
    else {
        $all = AllAnchors $rows
        $gap = WorstFound $distorted $all
        Check $case.Group ("Adobe draws one {0} with the same bilinear map, on the fill and the stroke alike" -f $case.What) 'every expanded anchor within 1e-6 pt' ("{0} anchors, {1}" -f $all.Count, (Show $gap)) ($gap -lt 1e-6)
    }
}

# ---- the editor, inside a fill ------------------------------------------------------------

# A drag made through the bridge the moment the editor is selected, on a
# history the script has just cleared, now and then records no undo step.
# Recorded, not checked: 0.1.0 does the same, 1 of 20 tries in a fresh session
# and at the same try as this build, so it is Illustrator's. While a scripted
# call sits blocked on a modal alert, every such change is lost.
$lost = 0
foreach ($round in 1..6) {
    $where = if ($round % 2) { 'post' } else { 'paint:1' }
    $at = Fresh $where
    Send-AiMessage 'editor open' | Out-Null
    Send-AiMessage 'editor drag' '0|free|-1|80,340;70,350;60,360' | Out-Null
    $recorded = Past
    Invoke-AiScript 'app.undo(); app.redraw(); "u";' | Out-Null
    if ($recorded -ne 1 -or (Dst $at) -match '^\(60,360') { $lost++ }
}
Record 'editor' 'drags made the moment the editor is selected, on a history a script has just cleared, that recorded no undo step (0.1.0: 1 of 20)' ("{0} of 6" -f $lost)

$at = Fresh 'paint:1'
Send-AiMessage 'editor open' | Out-Null
$st = Send-AiMessage 'editor status'
Check 'editor' "the editor takes a Free Distort inside a fill, with the bounds Adobe gives for it (the path's geometry, taken without asking), and puts the handles on them" 'paint:1:0, fill 1, effect 0, from geometry, (90,330 340,330 90,100 340,100)' ("{0}, {1}, from {2}, {3}" -f (Field $st 'location'), (Field $st 'where'), (Field $st 'bounds from'), (Field $st 'quad')) ((Field $st 'location') -eq 'paint:1:0' -and (Field $st 'where') -eq 'fill 1, effect 0' -and (Field $st 'bounds from') -eq 'geometry' -and (Field $st 'quad') -eq '(90,330 340,330 90,100 340,100)')
Send-AiMessage 'editor drag' '0|free|-1|80,340;70,350;60,360' | Out-Null
Redraw
Check 'editor' "a drag writes into the fill's Free Distort" '(60,360 340,330 90,100 340,100)' (Dst 'paint:1:0') ((Dst 'paint:1:0') -eq '(60,360 340,330 90,100 340,100)')
Check 'editor' '...as one undo step, adding nothing to the whole object' 'past 1; object paint:1:0' ("past {0}; {1}" -f (Past), (Listed)) ((Past) -eq 1 -and (Listed) -eq 'object paint:1:0')
Invoke-AiScript 'app.undo(); app.redraw(); "u";' | Out-Null
Check 'editor' '...which one Undo takes back' 'entries 0' (Read-Fd 'paint:1:0') ((Read-Fd 'paint:1:0') -match '^entries 0')

$at = Fresh 'paint:1'
Send-AiMessage 'editor open' | Out-Null
$said = Session 0 { param($dlg) SetField $dlg 0 '70 pt'; Start-Sleep -Milliseconds 300; Press $dlg $IDOK }
Redraw
Check 'editor' "the corners dialog commits into the fill's Free Distort" '(70,330 340,330 90,100 340,100); past 1' ("{0}; past {1}; {2}" -f (Dst 'paint:1:0'), (Past), $said) ((Dst 'paint:1:0') -eq '(70,330 340,330 90,100 340,100)' -and (Past) -eq 1)

$at = Fresh 'paint:1'
Send-AiMessage 'editor open' | Out-Null
$increment = [double]::Parse((Field (Send-AiMessage 'editor status') 'keyboard increment'), $inv)
Send-AiMessage 'editor corner' '3' | Out-Null
Arrow 0x27
$want = '(90,330 340,330 90,100 {0},100)' -f (Format-AiNumber (340 + $increment))
Check 'editor' "an arrow key moves the selected corner of the fill's Free Distort, as one undo step" ("{0}; past 1" -f $want) ("{0}; past {1}" -f (Dst 'paint:1:0'), (Past)) ((Dst 'paint:1:0') -eq $want -and (Past) -eq 1)

$at = Fresh 'paint:0'
Send-AiMessage 'editor open' | Out-Null
Send-AiMessage 'editor drag' '3|free|-1|350,80' | Out-Null
Redraw
Check 'editor' "a drag writes into a stroke's Free Distort the same way" '(90,330 340,330 90,100 350,80); past 1' ("{0}; past {1}; {2}" -f (Dst 'paint:0:0'), (Past), (Listed)) ((Dst 'paint:0:0') -eq '(90,330 340,330 90,100 350,80)' -and (Past) -eq 1)

$at = Fresh 'pre'
Send-AiMessage 'editor open' | Out-Null
$st = Send-AiMessage 'editor status'
Send-AiMessage 'editor drag' '1|free|-1|360,350' | Out-Null
Redraw
Check 'editor' 'and into a pre-effect' 'pre:0; (90,330 360,350 90,100 340,100); past 1' ("{0}; {1}; past {2}" -f (Field $st 'location'), (Dst 'pre:0'), (Past)) ((Field $st 'location') -eq 'pre:0' -and (Dst 'pre:0') -eq '(90,330 360,350 90,100 340,100)' -and (Past) -eq 1)

# ---- the outline during a drag --------------------------------------------------------------

$at = Fresh 'paint:1' 'pentagon'
$whole = Send-AiMessage 'fd whole' $at
Send-AiMessage 'editor open' | Out-Null
$open = Send-AiMessage 'editor preview open' '1|free|380,350'
$points = Send-AiMessage 'editor preview points'
Send-AiMessage 'editor preview close' | Out-Null
Redraw
$previewAnchors = @()
$i = 0
foreach ($line in ($points -split "`r?`n")) {
    if (-not $line) { continue }
    if ($i % 3 -eq 1) { $f = $line -split ','; $previewAnchors += , @([double]::Parse($f[0], $inv), [double]::Parse($f[1], $inv)) }
    $i++
}
$drawn = Anchors (Invoke-Fdp "FDP.resultByPaint('pent');") 'RF'
$gap = Worst $previewAnchors $drawn
Check 'outline' "with a Free Distort inside the only paint there is, the drag's outline is exactly where Adobe draws on release" ("whole yes; within 1e-6 pt") ("whole {0}; {1}; {2}" -f (Field $whole 'whole'), ($open -split "`r?`n")[0], (Show $gap)) ((Field $whole 'whole') -eq 'yes' -and $gap -lt 1e-6)

$at = Fresh 'paint:1'
$whole = Send-AiMessage 'fd whole' $at
Check 'outline' "with another fill or stroke drawn beside it, the outline is not offered, and the status says why" 'whole no; a reason' ("whole {0}; {1}" -f (Field $whole 'whole'), (Field $whole 'why')) ((Field $whole 'whole') -eq 'no' -and (Field $whole 'why') -match 'another fill or stroke')

# ---- several ----------------------------------------------------------------------------------

Invoke-Fdp "FDP.clear(); FDP.stroked('pent'); FDP.selectOnly('pent');" | Out-Null
Send-AiMessage 'fd append' 'paint:1' | Out-Null
Send-AiMessage 'fd append' | Out-Null
Redraw
Check 'several' 'a Free Distort inside a fill and one on the whole object are both found' 'object paint:1:0 0' (Listed) ((Listed) -eq 'object paint:1:0 0')
Send-AiMessage 'appearance focus' 'effect:paint:1:0' | Out-Null
Send-AiMessage 'editor open' | Out-Null
$st = Send-AiMessage 'editor status'
Check 'several' "the one the Appearance panel has in focus is the one edited, inside the fill included" 'paint:1:0, chosen by focus' ("{0}, chosen by focus {1}" -f (Field $st 'location'), (Field $st 'chosen by focus')) ((Field $st 'location') -eq 'paint:1:0' -and (Field $st 'chosen by focus') -eq 'yes')
Send-AiMessage 'appearance focus' 'effect:post:0' | Out-Null
$st = Send-AiMessage 'editor refresh'
Check 'several' '...and moving the focus while the tool stays active moves the editor' '0, chosen by focus' ("{0}, chosen by focus {1}" -f (Field $st 'location'), (Field $st 'chosen by focus')) ((Field $st 'location') -eq '0' -and (Field $st 'chosen by focus') -eq 'yes')

# ---- no Free Distort yet ----------------------------------------------------------------------

Fresh '' 'pentagon' | Out-Null
Send-AiMessage 'editor open' | Out-Null
$st = Send-AiMessage 'editor status'
Check 'none yet' 'an object with no Free Distort gets handles on its input bounds, the ones Adobe gives, and selecting the editor adds nothing' 'valid, none yet, from geometry, (90,330 340,330 90,100 340,100); object; past 0' ("{0}, {1}, from {2}, {3}; {4}; past {5}" -f (Field $st 'target'), (Field $st 'location'), (Field $st 'bounds from'), (Field $st 'quad'), (Listed), (Past)) ((Field $st 'target') -eq 'valid' -and (Field $st 'location') -eq 'none yet' -and (Field $st 'bounds from') -eq 'geometry' -and (Field $st 'quad') -eq '(90,330 340,330 90,100 340,100)' -and (Listed) -eq 'object' -and (Past) -eq 0)

# Asked about an identity added for the question and taken away again, the
# bounds must be the ones the same object reports once a Free Distort has
# really been added and rendered: for text, the glyphs' outlines rather than
# the frame.
foreach ($kind in @(@('path', 'pentagon'), @('compound path', 'compound'), @('group', 'group'), @('clipping group', 'clipGroup'),
                    @('point text', 'pointText'), @('area text', 'areaText'), @('symbol instance', 'symbolInstance'))) {
    Invoke-Fdp ("FDP.clear(); FDP.{0}('pent');" -f $kind[1]) | Out-Null
    # Selected in a call of its own: in the call that removed the previous
    # fixture, a new text frame's selection can be stale for the plugin.
    Invoke-Fdp "FDP.selectOnly('pent');" | Out-Null
    Redraw
    Send-AiMessage 'editor open' | Out-Null
    $st = Send-AiMessage 'editor status'
    $pending = Field $st 'input bounds'
    $listedBefore = Listed
    Send-AiMessage 'fd append' | Out-Null
    Redraw
    $asked = Send-AiMessage 'fd bounds' '0'
    $real = Field $asked 'input bounds'
    $geometric = Field $asked 'geometric bounds'
    $text = if ($kind[0] -like '*text') { ', which is not the frame' } else { '' }
    # Text, and a symbol whose inside the editor does not walk, are asked of
    # Adobe; the rest take their geometric bounds, which must be Adobe's answer.
    $source = if ($kind[0] -like '*text' -or $kind[0] -eq 'symbol instance') { 'Adobe' } else { 'geometry' }
    Check 'none yet' ("{0}: the handles' bounds, taken before the object has a Free Distort, from {1}, are the ones Adobe reports once it has one{2}" -f $kind[0], $source, $text) ("{0} from {1}{2}" -f $real, $source, $(if ($text) { ", not $geometric" } else { '' })) ("{0} from {1}; nothing added before: {2}" -f $pending, (Field $st 'bounds from'), $listedBefore) ($pending -eq $real -and (Field $st 'bounds from') -eq $source -and (Field $asked 'from') -eq 'Adobe' -and $listedBefore -eq 'object' -and (-not $text -or $pending -ne $geometric))
}

# The first drag keeps Adobe's answer from when the editor was selected: the
# identity asked about at a real mouse-down could not render there.
Invoke-Fdp "FDP.clear(); FDP.pointText('pent');" | Out-Null
Invoke-Fdp "FDP.selectOnly('pent');" | Out-Null
Redraw
Send-AiMessage 'editor open' | Out-Null
$glyphs = Field (Send-AiMessage 'editor status') 'input bounds'
Send-AiMessage 'editor drag' '0|free|-1|110,400' | Out-Null
Redraw
$st = Send-AiMessage 'editor status'
$source = ((Send-AiMessage 'fd read' '0') -replace '^.*src \(', '(' -replace ' dst.*$', '').Trim()
$g = @([regex]::Matches($glyphs, '-?[0-9.]+') | ForEach-Object { $_.Value })
$wantSource = '({0},{1} {2},{1} {0},{3} {2},{3})' -f $g[0], $g[1], $g[2], $g[3]
Check 'none yet' "the first drag on point text with no Free Distort writes the glyphs' bounds as its source, the ones Adobe gave when the editor was selected" $wantSource ("{0}; bounds from {1}" -f $source, (Field $st 'bounds from')) ($source -eq $wantSource)

Fresh '' 'pentagon' | Out-Null
Send-AiMessage 'editor open' | Out-Null
Send-AiMessage 'editor drag' '3|free|2|350,90;360,80;370,70;380,60' | Out-Null
Check 'none yet' 'a drag canceled with Escape adds nothing and leaves no undo step' 'object; past 0' ("{0}; past {1}" -f (Listed), (Past)) ((Listed) -eq 'object' -and (Past) -eq 0)
Send-AiMessage 'editor drag' '3|free|-1|350,90;360,80' | Out-Null
Redraw
Check 'none yet' 'the first drag adds the Free Distort on the whole object, with the source Adobe would write, as one undo step' 'object 0; src (90,330 340,330 90,100 340,100) dst (90,330 340,330 90,100 360,80); past 1' ("{0}; {1}; past {2}" -f (Listed), (Read-Fd '0'), (Past)) ((Listed) -eq 'object 0' -and (Read-Fd '0') -match 'src \(90,330 340,330 90,100 340,100\) dst \(90,330 340,330 90,100 360,80\)$' -and (Past) -eq 1)
Invoke-AiScript 'app.undo(); app.redraw(); "u";' | Out-Null
$st = Send-AiMessage 'editor status'
Check 'none yet' '...one Undo takes the effect away again, and the editor goes back to offering handles' 'object; valid, none yet' ("{0}; {1}, {2}" -f (Listed), (Field $st 'target'), (Field $st 'location')) ((Listed) -eq 'object' -and (Field $st 'target') -eq 'valid' -and (Field $st 'location') -eq 'none yet')
Invoke-AiScript 'app.redo(); app.redraw(); "r";' | Out-Null
Check 'none yet' '...and Redo puts it back' 'object 0; dst (90,330 340,330 90,100 360,80)' ("{0}; {1}" -f (Listed), (Dst '0')) ((Listed) -eq 'object 0' -and (Dst '0') -eq '(90,330 340,330 90,100 360,80)')

Fresh '' 'pentagon' | Out-Null
Send-AiMessage 'editor open' | Out-Null
$said = Session 0 { param($dlg) Press $dlg $IDOK }
Check 'none yet' 'the corners dialog closed with OK and nothing typed adds nothing' 'object; past 0' ("{0}; past {1}; {2}" -f (Listed), (Past), $said) ((Listed) -eq 'object' -and (Past) -eq 0)
$said = Session 0 { param($dlg) SetField $dlg 0 '70 pt'; Start-Sleep -Milliseconds 300; Press $dlg $IDCANCEL }
Redraw
Check 'none yet' '...Cancel after a previewed value adds nothing either' 'object; past 0' ("{0}; past {1}; {2}" -f (Listed), (Past), $said) ((Listed) -eq 'object' -and (Past) -eq 0)
$said = Session 0 { param($dlg) SetField $dlg 0 '70 pt'; Start-Sleep -Milliseconds 300; Press $dlg $IDOK }
Redraw
Check 'none yet' '...and OK after a typed value adds it, as one undo step' 'object 0; dst (70,330 340,330 90,100 340,100); past 1' ("{0}; {1}; past {2}" -f (Listed), (Dst '0'), (Past)) ((Listed) -eq 'object 0' -and (Dst '0') -eq '(70,330 340,330 90,100 340,100)' -and (Past) -eq 1)

Fresh '' 'pentagon' | Out-Null
Send-AiMessage 'editor open' | Out-Null
Send-AiMessage 'editor corner' '3' | Out-Null
Arrow 0x27
$want = '(90,330 340,330 90,100 {0},100)' -f (Format-AiNumber (340 + $increment))
Check 'none yet' 'an arrow key adds it too, as one undo step' ("object 0; {0}; past 1" -f $want) ("{0}; {1}; past {2}" -f (Listed), (Dst '0'), (Past)) ((Listed) -eq 'object 0' -and (Dst '0') -eq $want -and (Past) -eq 1)

Fresh '' 'pentagon' | Out-Null
Send-AiMessage 'editor command' | Out-Null
Check 'none yet' 'the menu command selects the editor and adds nothing by itself' 'object; past 0' ("{0}; past {1}" -f (Listed), (Past)) ((Listed) -eq 'object' -and (Past) -eq 0)

# ---- nothing it can edit ------------------------------------------------------------------------

Invoke-Fdp "FDP.clear(); FDP.pentagon('a'); FDP.pentagon('b', 200, 0); app.activeDocument.selection = null; FDP.named('a').selected = true; FDP.named('b').selected = true;" | Out-Null
$st = Send-AiMessage 'editor double-click'
$noDialog = [AppearanceWin]::TopOfClass($illustrator, 'VulpesNexusFreeDistortCorners') -eq [IntPtr]::Zero
Check 'explain' 'a double-click on the tool with two objects selected opens no dialog and says why' 'no dialog; Select only one object' ("dialog {0}; {1}" -f $(if ($noDialog) { 'none' } else { 'open' }), (Field $st 'last explanation')) ($noDialog -and (Field $st 'last explanation') -match 'Select only one object')

Invoke-Fdp "FDP.clear(); FDP.raster('r'); FDP.selectOnly('r');" | Out-Null
$st = Send-AiMessage 'editor double-click'
Check 'explain' '...on an embedded image, it says Free Distort does not change raster images' 'raster' (Field $st 'last explanation') ((Field $st 'last explanation') -match 'raster')

# Grouped with a path, the image is not refused, and Adobe's edit path is not
# asked about it: undoing that commit on images is what corrupts Illustrator's
# heap (docs/evidence/history/heap-corruption-2026-09-17.txt).
Invoke-Fdp "FDP.pentagon('p', 300, 0); var g = FDP.doc().groupItems.add(); FDP.named('p').move(g, ElementPlacement.PLACEATEND); FDP.named('r').move(g, ElementPlacement.PLACEATEND); FDP.register('g', g); 'grouped';" | Out-Null
Invoke-Fdp "FDP.selectOnly('g');" | Out-Null
$st = Send-AiMessage 'editor refresh' 'measure'
Check 'none yet' "a group holding an image gets handles on its geometric bounds, without Adobe's edit path being asked" 'valid, from geometry, the image named as the reason' ("{0}, from {1}, {2}" -f (Field $st 'target'), (Field $st 'bounds from'), (Field $st 'measure report').Trim()) ((Field $st 'target') -eq 'valid' -and (Field $st 'bounds from') -eq 'geometry' -and (Field $st 'measure report') -match 'holds an image')

Invoke-Fdp "FDP.clear(); FDP.pentagon('a'); FDP.pentagon('b', 200, 0); app.activeDocument.selection = null; FDP.named('a').selected = true; FDP.named('b').selected = true;" | Out-Null
$said = Send-AiMessage 'editor command'
Check 'explain' 'the menu command says why too' 'Nothing to edit: more than one object is selected' ($said.Trim() -replace "`r?`n", ' ') ($said -match 'Nothing to edit: more than one object is selected')

# With alerts allowed, the explanation is an alert. It is found as the window
# Illustrator opens during the call that says it, and closed with Enter.
$before = @([AppearanceWin]::VisibleTops($illustrator))
$job = Start-Job -ScriptBlock {
    param($tools)
    . (Join-Path $tools 'ai.ps1')
    Invoke-AiScript 'app.userInteractionLevel = UserInteractionLevel.DISPLAYALERTS; app.sendScriptMessage("FreeDistortPlus", "editor double-click", ""); "returned";'
} -ArgumentList $PSScriptRoot
$alert = [IntPtr]::Zero
$alertText = ''
$deadline = (Get-Date).AddSeconds(20)
while ((Get-Date) -lt $deadline -and $alert -eq [IntPtr]::Zero) {
    Start-Sleep -Milliseconds 300
    $fresh = @([AppearanceWin]::VisibleTops($illustrator) | Where-Object { $before -notcontains $_ })
    foreach ($h in $fresh) { if ([AppearanceWin]::AllText($h) -match 'FreeDistort\+ cannot edit') { $alert = $h } }
}
if ($alert -ne [IntPtr]::Zero) {
    $alertText = ('{0} "{1}": {2}' -f [AppearanceWin]::Cls($alert), [AppearanceWin]::Txt($alert), ([AppearanceWin]::AllText($alert) -replace '\s+', ' '))
    Start-Sleep -Milliseconds 300
    # Illustrator's alerts are Drover dialogs whose OK is not a window of its
    # own; Enter, posted as tools/watch-alerts.ps1 posts it, presses it.
    [AppearanceWin]::PostMessageW($alert, $WM_KEYDOWN, [IntPtr] 0x0D, [IntPtr]::Zero) | Out-Null
    [AppearanceWin]::PostMessageW($alert, $WM_KEYUP, [IntPtr] 0x0D, [IntPtr]::Zero) | Out-Null
}
$finished = Wait-Job -Job $job -Timeout 30
if (-not $finished) {
    Say 'the call did not return after Enter was posted; the alert is still open and needs closing by hand'
    Stop-Job $job
}
$returned = (Receive-Job -Job $job -ErrorAction SilentlyContinue | Out-String).Trim()
Remove-Job $job -Force
Invoke-AiScript 'app.userInteractionLevel = UserInteractionLevel.DONTDISPLAYALERTS; "alerts off";' | Out-Null
Check 'explain' 'with alerts allowed the explanation is shown in an alert, which Enter closes' 'an alert opened during the call; the call returned' ("{0}; call {1}" -f $(if ($alertText) { $alertText } else { 'no new window' }), $(if ($returned) { $returned } else { 'did not return' })) ($alert -ne [IntPtr]::Zero -and $returned -eq 'returned')

Restore-FdpDialogPreferences $dialogPreferences
Save-ProbeResults -Path (Join-Path $evidence 'appearance.tsv')
Save-ProbeTranscript -Path (Join-Path $evidence 'appearance.txt') -Lines $log
