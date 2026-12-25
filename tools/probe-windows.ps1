<#
.SYNOPSIS
    What the recorded checks by hand look at, as far as a script can reach it:
    the tool's icon, a double-click on it, the About window, the explanations,
    the arrow keys, the outline during a drag, and the corners dialog at other
    display scales and on a large canvas.

.DESCRIPTION
    The panels, the menu bar, and the dialogs of Illustrator take posted window
    messages, which neither move the pointer nor take the keyboard, so the
    icon in the Tools panel really is double-clicked, and the About window
    really is opened from the Help menu. The document's canvas does not take
    them (section F of the investigation), so a real click or drag there, the
    Shift key, and a row clicked in the Appearance panel are not covered. The
    record-manual-*.ps1 scripts are for those, and
    tools/make-support-matrix.py lists what neither has covered.

    The icon's place in the Tools panel is found by selecting the tool and
    another one and comparing two captures. A Tools panel that does not hold
    the FreeDistort+ tool leaves the rows about it NOT RUN.

    Restart Illustrator before running another probe in the same session: this
    one ends by placing a linked file.

    Needs Illustrator running with FreeDistortPlus.aip loaded. Writes
    docs/evidence/windows.txt, windows.tsv, and the captures tools-panel.png,
    corners-dialog.png, corners-dialog-150.png, and about-window.png.
#>
[CmdletBinding()]
param()

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ai.ps1')
$evidence = Get-EvidenceFolder
$inv = [Globalization.CultureInfo]::InvariantCulture

$log = New-Object Collections.Generic.List[string]
function Say([string] $s) { $log.Add($s); Write-Output $s }
function Check([string] $group, [string] $case, [string] $expected, [string] $observed, [bool] $ok) {
    $status = if ($ok) { 'PASS' } else { 'FAIL' }
    Add-ProbeResult -Group $group -Case $case -Expected $expected -Observed $observed -Status $status
    Say ("[{0}] {1}: {2}" -f $status, $case, $observed)
}
function NotRun([string] $group, [string] $case, [string] $why) {
    Add-ProbeResult -Group $group -Case $case -Observed $why -Status 'NOT RUN'
    Say ("[NOT RUN] {0}: {1}" -f $case, $why)
}
function Record([string] $group, [string] $case, [string] $observed) {
    Add-ProbeResult -Group $group -Case $case -Observed $observed -Status 'MEASURED'
    Say ("[MEASURED] {0}: {1}" -f $case, $observed)
}
function Field([string] $text, [string] $name) {
    foreach ($line in ($text -split "`r?`n")) { if ($line -like "$name`t*") { return $line.Substring($name.Length + 1) } }
    return ''
}
function Dst { ((Send-AiMessage 'fd read' '0') -replace '^.*dst ', '').Trim() }
function Past { [int] (Field (Send-AiMessage 'undo count') 'past') }
function Redraw { Invoke-AiScript 'app.redraw(); "r";' | Out-Null }
function Numbers([string] $text) { @([regex]::Matches($text, '-?[0-9]+(\.[0-9]+)?(e-?[0-9]+)?') | ForEach-Object { [double]::Parse($_.Value, $inv) }) }
function QuadNear([string] $text, [double[]] $want, [double] $tolerance) {
    $n = @(Numbers $text)
    if ($n.Count -ne 8) { return $false }
    for ($i = 0; $i -lt 8; $i++) { if ([math]::Abs($n[$i] - $want[$i]) -gt $tolerance) { return $false } }
    return $true
}

Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Collections.Generic;
using System.Text;
using System.Runtime.InteropServices;
public static class ProbeWin {
    delegate bool EnumProc(IntPtr h, IntPtr l);
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] struct POINT { public int X, Y; }
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc cb, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr p, EnumProc cb, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern IntPtr GetParent(IntPtr h);
    [DllImport("user32.dll")] static extern int GetDlgCtrlID(IntPtr h);
    [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr h, ref POINT p);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
    [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
    [DllImport("user32.dll")] public static extern bool IsWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool GetClientRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, string l);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, StringBuilder l);
    [DllImport("user32.dll", SetLastError = true)] static extern IntPtr SendMessageTimeoutW(IntPtr h, uint m, IntPtr w, ref RECT l, uint flags, uint ms, out IntPtr res);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr m);
    [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr m, int i);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr m, int i);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetMenuStringW(IntPtr m, uint i, StringBuilder s, int n, uint flags);

    public static string Cls(IntPtr h) { var s = new StringBuilder(128); GetClassNameW(h, s, 128); return s.ToString(); }
    public static string Txt(IntPtr h) { var s = new StringBuilder(256); GetWindowTextW(h, s, 256); return s.ToString(); }
    public static string ControlText(IntPtr h) { var s = new StringBuilder(1024); SendMessageW(h, 0x000D, (IntPtr) 1024, s); return s.ToString(); }
    public static List<IntPtr> Tops(uint pid) {
        var list = new List<IntPtr>();
        EnumWindows(delegate(IntPtr h, IntPtr l) {
            uint p; GetWindowThreadProcessId(h, out p);
            if (p == pid && IsWindowVisible(h)) list.Add(h);
            return true;
        }, IntPtr.Zero);
        return list;
    }
    public static IntPtr Top(uint pid, string cls, string title) {
        foreach (IntPtr h in Tops(pid)) if (Cls(h) == cls && (String.IsNullOrEmpty(title) || Txt(h) == title)) return h;
        return IntPtr.Zero;
    }
    public static string AllText(IntPtr top) {
        var sb = new StringBuilder(ControlText(top));
        EnumChildWindows(top, delegate(IntPtr h, IntPtr l) { sb.Append(" | ").Append(ControlText(h)); return true; }, IntPtr.Zero);
        return sb.ToString();
    }
    // The first visible child of a class, or the panel view inside one.
    public static IntPtr Child(IntPtr main, string cls) {
        IntPtr hit = IntPtr.Zero;
        EnumChildWindows(main, delegate(IntPtr h, IntPtr l) { if (IsWindowVisible(h) && Cls(h) == cls) { hit = h; return false; } return true; }, IntPtr.Zero);
        return hit;
    }
    public static IntPtr ViewIn(IntPtr main, string parentClass) {
        IntPtr hit = IntPtr.Zero;
        EnumChildWindows(main, delegate(IntPtr h, IntPtr l) {
            if (IsWindowVisible(h) && Txt(h) == "OS_ViewContainer" && Cls(GetParent(h)) == parentClass) { hit = h; return false; }
            return true;
        }, IntPtr.Zero);
        return hit;
    }
    public static bool Print(IntPtr h, IntPtr hdc) { return PrintWindow(h, hdc, 2); }
    // Each control's place in the dialog's client area: id,x,y,width,height.
    public static string[] Places(IntPtr dlg) {
        var rows = new List<string>();
        EnumChildWindows(dlg, delegate(IntPtr h, IntPtr l) {
            RECT r; GetWindowRect(h, out r); POINT p; p.X = r.L; p.Y = r.T; ScreenToClient(dlg, ref p);
            rows.Add(GetDlgCtrlID(h) + "," + p.X + "," + p.Y + "," + (r.R - r.L) + "," + (r.B - r.T)); return true;
        }, IntPtr.Zero);
        return rows.ToArray();
    }
    // WM_DPICHANGED, as Windows sends it to a window that changed monitors.
    public static bool SendScale(IntPtr dlg, int dpi, RECT to) {
        IntPtr res;
        return SendMessageTimeoutW(dlg, 0x02E0, (IntPtr) ((dpi << 16) | dpi), ref to, 2, 5000, out res) != IntPtr.Zero;
    }
    // The command of one item in a submenu of an open menu, by both titles; 0
    // when it is not there. Nothing else in the menu is read out.
    public static uint Command(IntPtr popup, string submenu, string item) {
        IntPtr menu = SendMessageW(popup, 0x01E1, IntPtr.Zero, IntPtr.Zero);
        var s = new StringBuilder(256);
        for (int i = 0; i < GetMenuItemCount(menu); i++) {
            IntPtr sub = GetSubMenu(menu, i);
            GetMenuStringW(menu, (uint) i, s, 256, 0x400);
            if (sub == IntPtr.Zero || s.ToString() != submenu) continue;
            for (int k = 0; k < GetMenuItemCount(sub); k++) {
                GetMenuStringW(sub, (uint) k, s, 256, 0x400);
                if (s.ToString() == item) return GetMenuItemID(sub, k);
            }
        }
        return 0;
    }
}
"@
# Before any window is looked at: a process that is not aware of the display
# scale is told scaled sizes.
[ProbeWin]::SetProcessDPIAware() | Out-Null

$WM_SETTEXT = 0x000C; $WM_CANCELMODE = 0x001F; $WM_KEYDOWN = 0x0100; $WM_KEYUP = 0x0101; $WM_COMMAND = 0x0111
$WM_MOUSEMOVE = 0x0200; $WM_LBUTTONDOWN = 0x0201; $WM_LBUTTONUP = 0x0202; $WM_LBUTTONDBLCLK = 0x0203
$EN_KILLFOCUS = 0x0200; $IDOK = 1; $IDCANCEL = 2; $kEdit = 2000
$illustrator = [uint32] (Get-AiProcess | Select-Object -First 1).Id

function Wait-Window([scriptblock] $find, [int] $timeoutMs = 10000) {
    $deadline = (Get-Date).AddMilliseconds($timeoutMs)
    while ((Get-Date) -lt $deadline) {
        $h = & $find
        if ($h -and $h -ne [IntPtr]::Zero) { return $h }
        Start-Sleep -Milliseconds 100
    }
    return [IntPtr]::Zero
}
function Wait-Closed($h) {
    $deadline = (Get-Date).AddSeconds(10)
    while ([ProbeWin]::IsWindow($h) -and (Get-Date) -lt $deadline) { Start-Sleep -Milliseconds 100 }
    -not [ProbeWin]::IsWindow($h)
}
function CornersDialog { [ProbeWin]::Top($illustrator, 'VulpesNexusFreeDistortCorners', $null) }
function MakeWParam([int] $low, [int] $high) { [IntPtr] (($high -shl 16) -bor ($low -band 0xFFFF)) }
function Press($dlg, [int] $id) { [ProbeWin]::PostMessageW($dlg, $WM_COMMAND, (MakeWParam $id 0), [IntPtr]::Zero) | Out-Null }
function SetField($dlg, [int] $k, [string] $text) {
    $edit = [ProbeWin]::GetDlgItem($dlg, $kEdit + $k)
    [ProbeWin]::SendMessageW($edit, $WM_SETTEXT, [IntPtr]::Zero, $text) | Out-Null
    [ProbeWin]::SendMessageW($dlg, $WM_COMMAND, (MakeWParam ($kEdit + $k) $EN_KILLFOCUS), $edit) | Out-Null
}
function FieldText($dlg, [int] $k) { [ProbeWin]::ControlText([ProbeWin]::GetDlgItem($dlg, $kEdit + $k)) }
function Get-Capture($h) {
    $r = New-Object ProbeWin+RECT
    [ProbeWin]::GetWindowRect($h, [ref] $r) | Out-Null
    $bmp = New-Object Drawing.Bitmap ([math]::Max(1, $r.R - $r.L)), ([math]::Max(1, $r.B - $r.T))
    $g = [Drawing.Graphics]::FromImage($bmp)
    $hdc = $g.GetHdc()
    [ProbeWin]::Print($h, $hdc) | Out-Null
    $g.ReleaseHdc($hdc); $g.Dispose()
    return , $bmp
}
function Save-Capture($h, [string] $name) {
    $bmp = Get-Capture $h
    $bmp.Save((Join-Path $evidence $name), [Drawing.Imaging.ImageFormat]::Png)
    $size = '{0}x{1}' -f $bmp.Width, $bmp.Height
    $bmp.Dispose()
    $size
}
function Post-Click($h, [int] $x, [int] $y, [switch] $Double) {
    $at = [IntPtr] (($y -shl 16) -bor $x)
    $messages = @(@($WM_MOUSEMOVE, 0), @($WM_LBUTTONDOWN, 1), @($WM_LBUTTONUP, 0))
    if ($Double) { $messages += @($WM_LBUTTONDBLCLK, 1), @($WM_LBUTTONUP, 0) }
    foreach ($m in $messages) { [ProbeWin]::PostMessageW($h, $m[0], [IntPtr] $m[1], $at) | Out-Null; Start-Sleep -Milliseconds 60 }
}
function Arrow([int] $vk) {
    $view = [ProbeWin]::ViewIn($main, 'OWL.Document')
    [ProbeWin]::PostMessageW($view, $WM_KEYDOWN, [IntPtr] $vk, [IntPtr]::Zero) | Out-Null
    [ProbeWin]::PostMessageW($view, $WM_KEYUP, [IntPtr] $vk, [IntPtr]::Zero) | Out-Null
    Start-Sleep -Milliseconds 400
    Redraw
}
# The corners dialog opened through the bridge, which does not ask for the foreground.
function Session([int] $corner, [scriptblock] $work) {
    $job = Start-Job -ScriptBlock {
        param($tools, $corner)
        . (Join-Path $tools 'ai.ps1')
        Send-AiMessage 'editor numeric' ("{0}|0" -f $corner)
    } -ArgumentList $PSScriptRoot, $corner
    $dlg = Wait-Window { CornersDialog } 15000
    if ($dlg -eq [IntPtr]::Zero) { Stop-Job $job; Remove-Job $job -Force; throw 'the corners dialog never appeared' }
    Start-Sleep -Milliseconds 400
    $observed = & $work $dlg
    $said = (Receive-Job -Job $job -Wait | Out-String).Trim()
    Remove-Job -Job $job -Force -ErrorAction SilentlyContinue
    return [pscustomobject]@{ Said = $said; Observed = $observed }
}
function Fresh([string] $corner = '') {
    Invoke-Fdp "FDP.clear(); FDP.pentagon('pent'); FDP.selectOnly('pent');" | Out-Null
    Send-AiMessage 'fd append' | Out-Null
    Send-AiMessage 'editor open' | Out-Null
    if ($corner) { Send-AiMessage 'editor drag' $corner | Out-Null }
    Redraw
    Send-AiMessage 'undo clear' | Out-Null
}

Start-ProbeResults -Probe 'windows'
Say ('FreeDistort+ -- the icon, the windows, and the outline, reached by script, {0}' -f (Get-Date -Format 'yyyy-MM-dd HH:mm'))
Initialize-AiSession | Out-Null
# Asked only now: before the first document of a session is open, the process
# can name another window as its main one.
$main = (Get-AiProcess | Select-Object -First 1).MainWindowHandle
$dialogPreferences = Set-FdpDialogPreferences
trap { Restore-FdpDialogPreferences $dialogPreferences; break }

# ---- the icon in the Tools panel ----------------------------------------------------

# Where the first capture differs from both others: left, top, right, bottom.
# Selecting a tool lights its slot, so that is the tool's own slot, whether the
# panel has one column or two.
function Own-Slot($a, $b, $c) {
    $l = [int]::MaxValue; $top = [int]::MaxValue; $r = -1; $bottom = -1
    for ($y = 0; $y -lt $a.Height; $y++) {
        for ($x = 0; $x -lt $a.Width; $x++) {
            $g = $a.GetPixel($x, $y).G
            if ([math]::Abs($g - $b.GetPixel($x, $y).G) -le 8 -or [math]::Abs($g - $c.GetPixel($x, $y).G) -le 8) { continue }
            if ($x -lt $l) { $l = $x }; if ($x -gt $r) { $r = $x }
            if ($y -lt $top) { $top = $y }; $bottom = $y
        }
    }
    if ($bottom - $top -gt 10 -and $bottom - $top -lt 60 -and $r - $l -gt 10 -and $r - $l -lt 60) { return , @($l, $top, $r, $bottom) }
}
# The lightest gray in a slot, and whether anything in it is colored.
function Slot-Look($bmp, [int] $left, [int] $top, [int] $right, [int] $bottom) {
    $lightest = 0; $colored = 0; $light = 0
    for ($y = [math]::Max(0, $top); $y -le [math]::Min($bmp.Height - 1, $bottom); $y++) {
        for ($x = $left; $x -le $right; $x++) {
            $c = $bmp.GetPixel($x, $y)
            $max = [math]::Max($c.R, [math]::Max($c.G, $c.B)); $min = [math]::Min($c.R, [math]::Min($c.G, $c.B))
            if ($max - $min -gt 12) { $colored++ }
            if ($max -gt $lightest) { $lightest = $max }
            if ($min -gt 140) { $light++ }
        }
    }
    [pscustomobject]@{ Lightest = $lightest; Colored = $colored; Light = $light }
}
# A double-click on the icon with nothing to edit. Alerts are allowed for it;
# each is a dialog of Illustrator's that Enter closes.
function Explained([string] $case, [string] $want) {
    Send-AiMessage 'editor open' | Out-Null
    $known = @([ProbeWin]::Tops($illustrator))
    Invoke-AiScript 'app.userInteractionLevel = UserInteractionLevel.DISPLAYALERTS; "on";' | Out-Null
    Post-Click $toolbar $iconX $iconY -Double
    $alert = Wait-Window { foreach ($h in [ProbeWin]::Tops($illustrator)) { if ($known -notcontains $h -and [ProbeWin]::AllText($h) -match 'FreeDistort\+ cannot edit') { return $h } } }
    $text = ''; $closed = $false
    if ($alert -ne [IntPtr]::Zero) {
        $text = [regex]::Match(([ProbeWin]::AllText($alert) -replace '\s+', ' '), 'FreeDistort\+ cannot edit[^|]*').Value.Trim()
        Start-Sleep -Milliseconds 400
        [ProbeWin]::PostMessageW($alert, $WM_KEYDOWN, [IntPtr] 0x0D, [IntPtr]::Zero) | Out-Null
        [ProbeWin]::PostMessageW($alert, $WM_KEYUP, [IntPtr] 0x0D, [IntPtr]::Zero) | Out-Null
        $closed = Wait-Closed $alert
    }
    Invoke-AiScript 'app.userInteractionLevel = UserInteractionLevel.DONTDISPLAYALERTS; "off";' | Out-Null
    Check 'icon' $case $want ("{0}; closed with Enter: {1}" -f $(if ($text) { $text } else { 'no alert' }), $closed) ($text -eq $want -and $closed)
}
$toolbar = [ProbeWin]::ViewIn($main, 'OWL.Toolbar')
$slot = $null
if ($toolbar -ne [IntPtr]::Zero) {
    $shots = foreach ($tool in 'VulpesNexus FreeDistort+ Tool', 'Adobe Select Tool', 'Adobe Direct Select Tool') {
        Send-AiMessage 'tool select' $tool | Out-Null
        Redraw; Start-Sleep -Milliseconds 700
        , (Get-Capture $toolbar)
    }
    if ($shots[0].Size -eq $shots[1].Size -and $shots[0].Size -eq $shots[2].Size) { $slot = Own-Slot $shots[0] $shots[1] $shots[2] }
}
if (-not $slot) {
    foreach ($case in 'the tool''s icon is drawn in its slot of the Tools panel, light and without color',
                      'a double-click on the tool''s icon opens the corners dialog on the selected object',
                      'a double-click on the tool''s icon with two objects selected shows an alert saying why nothing opened') {
        NotRun 'icon' $case 'the Tools panel does not show the FreeDistort+ tool'
    }
}
else {
    $size = Save-Capture $toolbar 'tools-panel.png'
    $pitch = $slot[3] - $slot[1] + 3
    $own = Slot-Look $shots[1] $slot[0] $slot[1] $slot[2] $slot[3]
    $above = Slot-Look $shots[1] $slot[0] ($slot[1] - $pitch) $slot[2] ($slot[3] - $pitch)
    $below = Slot-Look $shots[1] $slot[0] ($slot[1] + $pitch) $slot[2] ($slot[3] + $pitch)
    Check 'icon' 'the tool''s icon is drawn in its slot of the Tools panel, light and without color' 'more than 10 light pixels, none colored' ("{0} light and {1} colored pixels; slot at {2}, panel {3}" -f $own.Light, $own.Colored, ($slot[0..1] -join ','), $size) ($own.Light -gt 10 -and $own.Colored -eq 0)
    # Whether it goes well with the others is a matter of judgment, so the
    # grays are recorded and not checked.
    Record 'icon' 'the lightest gray of the tool''s icon, and of the icons above and below it, of 255' ("{0}; {1} and {2}" -f $own.Lightest, $above.Lightest, $below.Lightest)

    $iconX = [int] (($slot[0] + $slot[2]) / 2); $iconY = [int] (($slot[1] + $slot[3]) / 2)
    Fresh '1|free|-1|400,360'
    Send-AiMessage 'tool select' 'Adobe Select Tool' | Out-Null
    $before = Dst
    Post-Click $toolbar $iconX $iconY -Double
    $dlg = Wait-Window { CornersDialog }
    $shown = ''; $closed = $false
    if ($dlg -ne [IntPtr]::Zero) {
        Start-Sleep -Milliseconds 500
        $shown = '{0}; top-right X {1}; {2}' -f [ProbeWin]::Txt($dlg), (FieldText $dlg 2), (Save-Capture $dlg 'corners-dialog.png')
        Press $dlg $IDCANCEL
        $closed = Wait-Closed $dlg
    }
    $status = Send-AiMessage 'editor status'
    Check 'icon' 'a double-click on the tool''s icon opens the corners dialog on the selected object' 'Free Distort Corners, showing the corner at 400; Cancel closes it and changes nothing' ("{0}; closed {1}; {2}; tool active {3}" -f $(if ($shown) { $shown } else { 'no dialog' }), $closed, (Dst), (Field $status 'active')) ($shown -like 'Free Distort Corners; top-right X 400 pt;*' -and $closed -and (Dst) -eq $before -and (Field $status 'active') -eq 'yes')

    Invoke-Fdp "FDP.clear(); FDP.pentagon('a'); FDP.pentagon('b', 200, 0); app.activeDocument.selection = null; FDP.named('a').selected = true; FDP.named('b').selected = true;" | Out-Null
    Explained 'a double-click on the tool''s icon with two objects selected shows an alert saying why nothing opened' 'FreeDistort+ cannot edit multiple objects at once. Select only one object.'
}
foreach ($s in $shots) { $s.Dispose() }

# ---- the About window, from the Help menu ---------------------------------------------

# Illustrator draws its own menu bar, so the menu is opened to learn the
# command's number, closed again, and the command is posted. Help is the last
# title in the bar.
$case = 'Help > About VulpesNexus Plug-ins > FreeDistort+ opens the About window, which names this version'
$bar = [ProbeWin]::Child($main, 'OWL.MenuBar')
$command = 0
if ($bar -ne [IntPtr]::Zero) {
    $r = New-Object ProbeWin+RECT
    [ProbeWin]::GetWindowRect($bar, [ref] $r) | Out-Null
    $at = [IntPtr] (([int] (($r.B - $r.T) / 2) -shl 16) -bor ($r.R - $r.L - 20))
    [ProbeWin]::PostMessageW($bar, $WM_MOUSEMOVE, [IntPtr]::Zero, $at) | Out-Null
    [ProbeWin]::PostMessageW($bar, $WM_LBUTTONDOWN, [IntPtr] 1, $at) | Out-Null
    $popup = Wait-Window { [ProbeWin]::Top($illustrator, '#32768', $null) } 3000
    if ($popup -ne [IntPtr]::Zero) { $command = [ProbeWin]::Command($popup, 'About VulpesNexus Plug-ins', 'FreeDistort+...') }
    [ProbeWin]::PostMessageW($bar, $WM_LBUTTONUP, [IntPtr]::Zero, $at) | Out-Null
    Start-Sleep -Milliseconds 200
    foreach ($h in $bar, $main) {
        if ([ProbeWin]::Top($illustrator, '#32768', $null) -ne [IntPtr]::Zero) { [ProbeWin]::PostMessageW($h, $WM_CANCELMODE, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null; Start-Sleep -Milliseconds 400 }
    }
}
if (-not $command) { NotRun 'about' $case 'the menu did not open, or does not hold the command' }
else {
    [ProbeWin]::PostMessageW($main, $WM_COMMAND, [IntPtr] [int64] $command, [IntPtr]::Zero) | Out-Null
    $about = Wait-Window { [ProbeWin]::Top($illustrator, '#32770', 'About FreeDistort+') }
    $said = ''; $closed = $false
    if ($about -ne [IntPtr]::Zero) {
        Start-Sleep -Milliseconds 500
        $said = [ProbeWin]::AllText($about)
        $size = Save-Capture $about 'about-window.png'
        Press $about $IDOK
        $closed = Wait-Closed $about
    }
    $version = [regex]::Match((Send-AiMessage version), 'FreeDistort\+ \S+').Value
    Check 'about' $case "$version, and OK closes it" ("{0}; closed {1}" -f $(if ($said) { '{0}, {1}' -f $(if ($said.Contains($version)) { "names $version" } else { 'does not name the version' }), $size } else { 'no window' }), $closed) ($said.Contains($version) -and $closed)
}

# ---- arrow keys ------------------------------------------------------------------------

Fresh '1|free|-1|400,360'
Send-AiMessage 'editor corner' '1' | Out-Null
$increment = [double]::Parse((Field (Send-AiMessage 'editor status') 'keyboard increment'), $inv)
$preference = [double]::Parse((Invoke-AiScript 'String(app.preferences.getRealPreference("cursorKeyLength"));'), $inv)
Check 'keys' "the plugin's keyboard increment is the preference Illustrator's own settings hold" ("{0} pt" -f (Format-AiNumber $preference)) ("{0} pt" -f (Format-AiNumber $increment)) ([math]::Abs($preference - $increment) -lt 1e-6)
1..3 | ForEach-Object { Arrow 0x27 }
$want = '(90,330 {0},360 90,100 340,100)' -f (Format-AiNumber ([math]::Round(400 + 3 * $increment, 9)))
Check 'keys' 'Right three times moves the selected corner by three increments, one undo step per key press' ("{0}; past 3" -f $want) ("{0}; past {1}" -f (Dst), (Past)) ((Dst) -eq $want -and (Past) -eq 3)

Invoke-Fdp "FDP.clear(); FDP.pentagon('first'); FDP.pentagon('second', 300, 0); FDP.selectOnly('first');" | Out-Null
Send-AiMessage 'fd append' | Out-Null
Send-AiMessage 'editor open' | Out-Null
Send-AiMessage 'editor corner' '1' | Out-Null
$start = Dst
Arrow 0x27; $one = Dst
Invoke-AiScript 'app.undo(); app.redraw(); "undone";' | Out-Null
$undone = Dst
Arrow 0x27; $two = Dst
Check 'keys' 'an arrow key, Undo, and the arrow key again move the same corner both times' ("{0} moved, back, and moved again" -f $start) ("{0}; {1}; {2}" -f $one, $undone, $two) ($one -ne $start -and $undone -eq $start -and $two -eq $one)
Invoke-Fdp "FDP.selectOnly('second');" | Out-Null
Redraw
$corner = Field (Send-AiMessage 'editor status') 'active corner'
Arrow 0x27
$location = Field (Send-AiMessage 'editor status') 'location'
Invoke-Fdp "FDP.selectOnly('first');" | Out-Null
Check 'keys' 'after another object is selected, an arrow key gives that object no Free Distort and leaves the first one as it was' ("corner -1; none yet; {0}" -f $two) ("corner {0}; {1}; {2}" -f $corner, $location, (Dst)) ($corner -eq '-1' -and $location -eq 'none yet' -and (Dst) -eq $two)

# ---- the outline while a drag is open, and Adobe's drawing after it ---------------------------

$view = [ProbeWin]::ViewIn($main, 'OWL.Document')
$r = New-Object ProbeWin+RECT
[ProbeWin]::GetClientRect($view, [ref] $r) | Out-Null
$zoom = [math]::Min(1.0, [math]::Floor(100 * ($r.R - 40) / 400) / 100)
Fresh
Invoke-AiScript ('(function(){{ var v = app.activeDocument.views[0]; v.zoom = {0}; v.centerPoint = [245, 230]; app.redraw(); return "view"; }})();' -f (Format-AiNumber $zoom)) | Out-Null
Send-AiMessage 'editor refresh' 'measure' | Out-Null
$h = @((Send-AiMessage 'editor handles') -split "`r?`n" | Where-Object { $_ -match "^\d`t" } | ForEach-Object { , @(Numbers $_) })
$sx = ($h[3][1] - $h[0][1]) / ($h[3][3] - $h[0][3]); $sy = ($h[3][2] - $h[0][2]) / ($h[3][4] - $h[0][4])
function ToView([double] $ph, [double] $pv) { , @(($h[0][1] + ($ph - $h[0][3]) * $sx), ($h[0][2] + ($pv - $h[0][4]) * $sy)) }
# The share of a polyline's points, closed unless -Open, with a pixel of the outline's
# magenta on them or beside them: red and blue well above green.
function Outlined($bmp, $polygon, [switch] $Open) {
    $hit = 0; $all = 0
    for ($i = 0; $i -lt $polygon.Count - [int] [bool] $Open; $i++) {
        $a = ToView $polygon[$i][0] $polygon[$i][1]; $b = ToView $polygon[($i + 1) % $polygon.Count][0] $polygon[($i + 1) % $polygon.Count][1]
        $steps = [math]::Max(4, [int] ([math]::Max([math]::Abs($a[0] - $b[0]), [math]::Abs($a[1] - $b[1])) / 3))
        for ($s = 1; $s -lt $steps; $s++) {
            $x = [int] ($a[0] + ($b[0] - $a[0]) * $s / $steps); $y = [int] ($a[1] + ($b[1] - $a[1]) * $s / $steps)
            $all++; $found = $false
            for ($dx = -2; $dx -le 2 -and -not $found; $dx++) { for ($dy = -2; $dy -le 2 -and -not $found; $dy++) {
                if ($x + $dx -lt 0 -or $y + $dy -lt 0 -or $x + $dx -ge $bmp.Width -or $y + $dy -ge $bmp.Height) { continue }
                $c = $bmp.GetPixel($x + $dx, $y + $dy)
                if ($c.R -gt $c.G + 60 -and $c.B -gt $c.G + 50) { $found = $true }
            } }
            if ($found) { $hit++ }
        }
    }
    if ($all) { $hit / $all } else { 0 }
}
function Corners-Of([string] $text) {
    $out = @()
    foreach ($line in ($text -split "`r?`n")) {
        $n = @(Numbers $line)
        if ($n.Count -ne 2) { continue }
        if ($out.Count -and [math]::Abs($out[-1][0] - $n[0]) -lt 1e-6 -and [math]::Abs($out[-1][1] - $n[1]) -lt 1e-6) { continue }
        $out += , $n
    }
    if ($out.Count -gt 1 -and [math]::Abs($out[-1][0] - $out[0][0]) -lt 1e-6 -and [math]::Abs($out[-1][1] - $out[0][1]) -lt 1e-6) { $out = $out[0..($out.Count - 2)] }
    return , $out
}
# A point the fill covers only once the top-right corner is at (400, 360).
$probeAt = ToView 356 262
function Pixel { $bmp = Get-Capture $view; $c = $bmp.GetPixel([int] $probeAt[0], [int] $probeAt[1]); $bmp.Dispose(); '{0},{1},{2}' -f $c.R, $c.G, $c.B }
$fillBefore = Pixel
# The two edges of the undistorted shape that move the most.
$before = @(@(300, 120), @(340, 260), @(180, 330))
foreach ($to in '370,345', '400,360') {
    Send-AiMessage 'editor preview open' "1|free|$to" | Out-Null
    Redraw; Start-Sleep -Milliseconds 700
    $polygon = Corners-Of (Send-AiMessage 'editor preview points')
    $bmp = Get-Capture $view
    $share = Outlined $bmp $polygon; $old = Outlined $bmp $before -Open
    $bmp.Dispose()
    Check 'outline' ("while a drag through the bridge is open with the corner at ({0}), the magenta outline is on the screen where the corner puts it" -f ($to -replace ',', ', ')) 'at least 95 percent of it found, and less than 40 percent of the edges as they were' ("{0:P0} of {1} edges; as they were {2:P0}" -f $share, $polygon.Count, $old) ($polygon.Count -eq 5 -and $share -ge 0.95 -and $old -lt 0.4)
    Send-AiMessage 'editor preview close' | Out-Null
    Redraw; Start-Sleep -Milliseconds 500
}
$fillAfter = Pixel
$c = @(Numbers $fillAfter)
Check 'outline' "after the release, Adobe's fill covers a place on the screen that it covers only with the corner there" 'white before, the fill''s red after' ("{0} before, {1} after, at zoom {2}" -f $fillBefore, $fillAfter, (Format-AiNumber $zoom)) ($fillBefore -eq '255,255,255' -and $c[0] -gt $c[1] + 80 -and $c[0] -gt $c[2] + 80)

# ---- the corners dialog at other display scales ------------------------------------------------

# Windows tells a dialog that changed monitors which scale it is at now and
# suggests a rectangle. The same message is sent here; the monitor stays.
Fresh '1|free|-1|400,360'
$before = Dst
$s = Session 1 { param($dlg)
    [ProbeWin]::SendMessageW([ProbeWin]::GetDlgItem($dlg, $kEdit), $WM_SETTEXT, [IntPtr]::Zero, '12.5 pt') | Out-Null
    $start = New-Object ProbeWin+RECT; [ProbeWin]::GetWindowRect($dlg, [ref] $start) | Out-Null
    $w = $start.R - $start.L; $hh = $start.B - $start.T
    $first = [ProbeWin]::Places($dlg)
    foreach ($percent in 125, 150, 200, 100) {
        $dpi = [int] ($percent * 0.96)
        $to = New-Object ProbeWin+RECT
        $to.L = $start.L; $to.T = $start.T; $to.R = $start.L + [math]::Floor($w * $percent / 100); $to.B = $start.T + [math]::Floor($hh * $percent / 100)
        $sent = [ProbeWin]::SendScale($dlg, $dpi, $to)
        Start-Sleep -Milliseconds 400
        $client = New-Object ProbeWin+RECT; [ProbeWin]::GetClientRect($dlg, [ref] $client) | Out-Null
        $places = [ProbeWin]::Places($dlg); $moved = 0; $outside = 0
        for ($i = 0; $i -lt $first.Count; $i++) {
            $a = $first[$i] -split ','; $b = $places[$i] -split ','; $wrong = $false
            for ($k = 1; $k -lt 5; $k++) { if ([int] $b[$k] -ne [math]::Floor(([int] $a[$k] * $dpi + 48) / 96)) { $wrong = $true } }
            if (-not $wrong) { $moved++ }
            if ([int] $b[1] + [int] $b[3] -gt $client.R -or [int] $b[2] + [int] $b[4] -gt $client.B) { $outside++ }
        }
        if ($percent -eq 150) { Save-Capture $dlg 'corners-dialog-150.png' | Out-Null }
        [pscustomobject]@{ Percent = $percent; Sent = $sent; Moved = $moved; Of = $first.Count; Outside = $outside; Text = (FieldText $dlg 0) }
    }
    Press $dlg $IDCANCEL }
foreach ($o in $s.Observed) {
    Check 'scale' ("told of a change to {0} percent, the dialog lays every control out at that scale inside its window and keeps a typed value" -f $o.Percent) 'all controls, none outside, 12.5 pt' ("{0} of {1} controls in their scaled place, {2} outside, field '{3}'" -f $o.Moved, $o.Of, $o.Outside, $o.Text) ($o.Sent -and $o.Of -gt 20 -and $o.Moved -eq $o.Of -and $o.Outside -eq 0 -and $o.Text -eq '12.5 pt')
}
Check 'scale' '...and still answers: Cancel closes it and changes nothing' $before ("{0}; {1}" -f (Dst), $s.Said) ((Dst) -eq $before -and $s.Said -match 'canceled')

# ---- the corners dialog on a large canvas --------------------------------------------------------

Invoke-Fdp "FDP.useLargeCanvas('Millimeters');" | Out-Null
$scale = [double]::Parse((Invoke-Fdp 'String(FDP.doc().scaleFactor);'), $inv)
Fresh '1|free|-1|400.123456789,330'
$s = Session 1 { param($dlg) $t = FieldText $dlg 2; SetField $dlg 2 $t; Start-Sleep -Milliseconds 300; Press $dlg $IDOK; $t }
Check 'large canvas' 'in a large document measured in millimeters, a shown value retyped in the dialog leaves the corner where it is' '(90,330 400.123,330 90,100 340,100) within 0.01 pt' ("{0}; field showed {1} at scale {2}" -f (Dst), $s.Observed, (Format-AiNumber $scale)) ($scale -gt 1 -and (QuadNear (Dst) @(90, 330, 400.123456789, 330, 90, 100, 340, 100) 0.01))
Fresh '1|free|-1|400.123456789,330'
$origin = (Numbers (Field (Send-AiMessage 'coords' '0,330') 'ruler'))[0]
$s = Session 0 { param($dlg) SetField $dlg 0 '100 mm'; Start-Sleep -Milliseconds 300; $t = FieldText $dlg 0; Press $dlg $IDOK; $t }
$x = 100 / $scale * 72 / 25.4 - $origin
Check 'large canvas' "...and '100 mm' typed for a corner puts it at 100 mm on the ruler" ("X at {0} pt of artwork, within 0.01 pt" -f (Format-AiNumber ([math]::Round($x, 6)))) ("{0}; field showed {1}" -f (Dst), $s.Observed) (QuadNear (Dst) @($x, 330, 400.123456789, 330, 90, 100, 340, 100) 0.01)
Invoke-Fdp 'FDP.useLargeCanvas(false);' | Out-Null

# ---- a linked file, last -----------------------------------------------------------------------------

# Last, because for the rest of a session in which a linked file was placed,
# Illustrator drops the undo step of many edits that a plugin makes inside a
# scripting call (docs/evidence/history/linked-file-undo-2026-12-25.txt).
$case = 'a double-click on the tool''s icon with a linked file selected shows an alert saying why nothing opened'
if (-not $slot) { NotRun 'icon' $case 'the Tools panel does not show the FreeDistort+ tool' }
else {
    $pictures = Join-Path ([IO.Path]::GetTempPath()) 'fdp-probes'
    $null = New-Item -ItemType Directory -Force -Path $pictures
    $bmp = New-Object Drawing.Bitmap 200, 150
    $g = [Drawing.Graphics]::FromImage($bmp); $g.Clear([Drawing.Color]::Firebrick); $g.Dispose()
    $bmp.Save((Join-Path $pictures 'linked.png'), [Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
    Invoke-Fdp "FDP.clear(); FDP.linked('pic'); FDP.selectOnly('pic');" | Out-Null
    Explained $case 'FreeDistort+ cannot edit a linked file. Free Distort leaves it unchanged.'
}

Restore-FdpDialogPreferences $dialogPreferences
Save-ProbeResults -Path (Join-Path $evidence 'windows.tsv')
Save-ProbeTranscript -Path (Join-Path $evidence 'windows.txt') -Lines $log
