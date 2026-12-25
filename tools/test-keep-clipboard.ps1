<#
.SYNOPSIS
    Tries keep-clipboard.ps1 with everything a clipboard may hold. Runs in a
    virtual machine only, because it fills and empties the clipboard.

.DESCRIPTION
    Each case puts something on the clipboard and writes down every format's
    bytes. Then a second program copies, as Illustrator would, and the first
    content must be back, byte for byte, afterward. Prints one line for each
    check and ends with exit code 1 when one failed.

        powershell -STA -NoProfile -ExecutionPolicy Bypass -File test-keep-clipboard.ps1
#>
[CmdletBinding()]
param([string] $Child = '', [string] $Ready = '')

$ErrorActionPreference = 'Stop'
if ((Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS').SystemManufacturer -ne 'QEMU') { throw 'This empties the clipboard, so it runs in a QEMU virtual machine only.' }
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$W = [Windows.Forms.Clipboard]

# --- the other programs ---------------------------------------------------------------------
if ($Child) {
    switch ($Child) {
        # Copies the way a big program does: the data itself is made only when somebody asks.
        'copy' {
            $data = New-Object Windows.Forms.DataObject
            $data.SetData('UnicodeText', 'the probe''s own'); $data.SetData('VulpesNexus test', (New-Object IO.MemoryStream (, [byte[]] (1..200))))
            $W::SetDataObject($data, $false)
        }
        'delayed' { $data = New-Object Windows.Forms.DataObject; $data.SetData('UnicodeText', 'made on request'); $W::SetDataObject($data, $false) }
        'newer' { $W::SetText('newer') }
        'look' { Start-Sleep -Milliseconds 150; $null = $W::GetText() }
        'nothing' { }
    }
    [IO.File]::WriteAllText($Ready, 'ready')
    $end = (Get-Date).AddSeconds(60)
    while ((Test-Path $Ready) -and (Get-Date) -lt $end) { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 20 }
    exit 0
}

. (Join-Path $PSScriptRoot 'keep-clipboard.ps1')
Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Text;
public static class RawClipboard {
    [DllImport("user32.dll")] static extern bool OpenClipboard(IntPtr owner);
    [DllImport("user32.dll")] static extern bool CloseClipboard();
    [DllImport("user32.dll")] static extern bool EmptyClipboard();
    [DllImport("user32.dll")] static extern uint EnumClipboardFormats(uint format);
    [DllImport("user32.dll")] static extern IntPtr GetClipboardData(uint format);
    [DllImport("user32.dll")] static extern IntPtr SetClipboardData(uint format, IntPtr data);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterClipboardFormatW(string name);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClipboardFormatNameW(uint format, StringBuilder name, int size);
    [DllImport("kernel32.dll")] static extern IntPtr GlobalLock(IntPtr h);
    [DllImport("kernel32.dll")] static extern bool GlobalUnlock(IntPtr h);
    [DllImport("kernel32.dll")] static extern UIntPtr GlobalSize(IntPtr h);
    [DllImport("kernel32.dll")] static extern IntPtr GlobalAlloc(uint flags, UIntPtr size);
    [DllImport("gdi32.dll")] static extern uint GetEnhMetaFileBits(IntPtr h, uint size, byte[] bits);
    static void Open() { for (int i = 0; i < 100; i++) { if (OpenClipboard(IntPtr.Zero)) return; System.Threading.Thread.Sleep(30); } throw new Exception("clipboard busy"); }
    public static uint Id(string name) { return RegisterClipboardFormatW(name); }
    // Every format with bytes: its name, its length, and the hash of the bytes.
    public static string[] Table() {
        var rows = new List<string>();
        Open();
        try {
            for (uint f = EnumClipboardFormats(0); f != 0; f = EnumClipboardFormats(f)) {
                var name = new StringBuilder(200);
                if (f < 0xC000 || GetClipboardFormatNameW(f, name, 200) == 0) { name.Clear(); name.Append(f); }
                if (name.ToString() == "DataObject" || name.ToString() == "Ole Private Data" || name.ToString() == "FileContents" || name.ToString() == "FileGroupDescriptorW" || f == 2 || f == 3 || (f >= 0x200 && f < 0x400)) continue;
                IntPtr h = GetClipboardData(f);
                if (h == IntPtr.Zero) { rows.Add(name + " empty"); continue; }
                byte[] b;
                if (f == 14) { b = new byte[GetEnhMetaFileBits(h, 0, null)]; GetEnhMetaFileBits(h, (uint) b.Length, b); }
                else { b = new byte[(int) GlobalSize(h).ToUInt64()]; IntPtr p = GlobalLock(h); Marshal.Copy(p, b, 0, b.Length); GlobalUnlock(h); }
                rows.Add(name + " " + b.Length + " " + BitConverter.ToString(MD5.Create().ComputeHash(b)).Replace("-", ""));
            }
        }
        finally { CloseClipboard(); }
        return rows.ToArray();
    }
    public static void Put(uint[] formats, byte[][] data) {
        Open();
        try {
            EmptyClipboard();
            for (int i = 0; i < formats.Length; i++) {
                IntPtr h = GlobalAlloc(2, new UIntPtr((uint) data[i].Length));
                IntPtr p = GlobalLock(h); Marshal.Copy(data[i], 0, p, data[i].Length); GlobalUnlock(h);
                if (SetClipboardData(formats[i], h) == IntPtr.Zero) throw new Exception("SetClipboardData " + formats[i]);
            }
        }
        finally { CloseClipboard(); }
    }
    [DllImport("gdi32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateEnhMetaFileW(IntPtr dc, string file, IntPtr rect, string text);
    [DllImport("gdi32.dll")] static extern bool Rectangle(IntPtr dc, int l, int t, int r, int b);
    [DllImport("gdi32.dll")] static extern IntPtr CloseEnhMetaFile(IntPtr dc);
    public static void PutMetafile() {
        IntPtr dc = CreateEnhMetaFileW(IntPtr.Zero, null, IntPtr.Zero, null); Rectangle(dc, 5, 5, 90, 60); IntPtr h = CloseEnhMetaFile(dc);
        Open(); try { EmptyClipboard(); SetClipboardData(14, h); } finally { CloseClipboard(); }
    }
}
"@

$script:failed = 0
function Check([string] $what, [bool] $ok, [string] $seen) {
    if (-not $ok) { $script:failed++ }
    '[{0}] {1}: {2}' -f $(if ($ok) { 'PASS' } else { 'FAIL' }), $what, $seen
}
function Start-Other([string] $does) {
    $flag = Join-Path $env:TEMP ('fdp-clip-{0}.txt' -f [guid]::NewGuid())
    $p = Start-Process powershell -PassThru -WindowStyle Hidden -ArgumentList '-STA', '-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $PSCommandPath + '"'), '-Child', $does, '-Ready', ('"' + $flag + '"')
    $end = (Get-Date).AddSeconds(60)
    while (-not (Test-Path $flag)) { if ((Get-Date) -gt $end) { throw "the program that does '$does' did not start" }; Start-Sleep -Milliseconds 50 }
    @{ Id = $p.Id; Flag = $flag; Process = $p }
}
function Stop-Other($other) { [IO.File]::Delete($other.Flag); $null = $other.Process.WaitForExit(15000) }

# Something is there, another program copies, and it must be back byte for byte.
function Case([string] $what, [scriptblock] $fill, [scriptblock] $read, [string[]] $also = @(), [string] $expected = 'clipboard: put back') {
    & $fill
    Start-Sleep -Milliseconds 700
    $table = @([RawClipboard]::Table()); $meant = [string] (& $read)
    $script:others = @()
    # The copying program's process is known only once it runs, so the two halves are called one after the other here.
    $kept = Save-Clipboard
    $copier = Start-Other 'copy'; $script:others += $copier
    $between = $W::GetText()
    foreach ($a in $also) { $script:others += Start-Other $a }
    $said = (Restore-Clipboard $kept $copier.Id) -join '; '
    $after = @([RawClipboard]::Table()); $now = [string] (& $read)
    foreach ($o in $script:others) { Stop-Other $o }
    $same = ($after -join '|') -eq ($table -join '|')
    Check $what ($between -eq 'the probe''s own' -and $said -eq $expected -and $same -and $now -eq $meant) ("{0} formats, bytes the same: {1}, reads as before: {2}; {3}" -f $table.Count, $same, ($now -eq $meant), $said)
    if ($now -ne $meant) { "    read before: $meant"; "    read after:  $now" }
    if (-not $same) { '    before: ' + ($table -join ' | '); '    after:  ' + ($after -join ' | ') }
}
function Pasted([string] $what, [int] $stay) {
    $to = Join-Path $env:TEMP ('fdp-clip-to-{0}' -f [guid]::NewGuid()); $null = New-Item -ItemType Directory $to
    (New-Object -ComObject Shell.Application).NameSpace($to).Self.InvokeVerb('paste')
    $end = (Get-Date).AddSeconds(20); while (@(Get-ChildItem $to).Count -lt 2 -and (Get-Date) -lt $end) { [Windows.Forms.Application]::DoEvents(); Start-Sleep -Milliseconds 100 }
    Start-Sleep 1
    $there = @(Get-ChildItem $to).Count; $here = @(Get-ChildItem $files).Count
    Check $what ($there -eq 2 -and $here -eq $stay) "$there pasted, $here in the first folder"
    [IO.Directory]::Delete($to, $true)
}
# As a bitmap, which Windows may have to make first.
function Pixels { $i = $W::GetImage(); if (-not $i) { return 'no image' }; $b = New-Object Drawing.Bitmap $i; '{0}x{1} {2} {3}' -f $b.Width, $b.Height, $b.GetPixel(3, 2).Name, $b.GetPixel(40, 30).Name }

'Windows {0}; clipboard history on: {1}, its service running: {2}' -f [Environment]::OSVersion.Version, (Get-ItemProperty 'HKCU:\Software\Microsoft\Clipboard' -ErrorAction SilentlyContinue).EnableClipboardHistory, [bool] (Get-Service 'cbdhsvc_*' -ErrorAction SilentlyContinue | Where-Object Status -eq 'Running')
$word = 'Gr' + [char] 0xFC + [char] 0xDF + 'e ' + [char] 0x65E5 + [char] 0x672C + [char] 0x8A9E + ' ' + [char] 0xD83D + [char] 0xDE00
Case 'text' { $W::SetText($word) } { $W::GetText() }
Case 'text, HTML, and RTF together' {
    $d = New-Object Windows.Forms.DataObject
    $d.SetText("plain $word", 'UnicodeText'); $d.SetText('{\rtf1 rich}', 'Rtf')
    $d.SetData('HTML Format', (New-Object IO.MemoryStream (, [Text.Encoding]::UTF8.GetBytes("Version:0.9`r`nStartHTML:0`r`n<html><b>$word</b></html>`0"))))
    $W::SetDataObject($d, $true)
} { $W::GetText('Html') + $W::GetText('Rtf') + $W::GetText() }
$picture = New-Object Drawing.Bitmap 64, 48
for ($x = 0; $x -lt 64; $x++) { for ($y = 0; $y -lt 48; $y++) { $picture.SetPixel($x, $y, [Drawing.Color]::FromArgb(255, $x * 4, $y * 5, 77)) } }
Case 'a picture' { $W::SetImage($picture) } { Pixels }
Case 'a copy of the screen, as Print Screen makes it' { [Windows.Forms.SendKeys]::SendWait('{PRTSC}'); Start-Sleep 1 } { Pixels }
$dib = New-Object byte[] (40 + 64 * 48 * 4); $dib[0] = 40; $dib[4] = 64; $dib[8] = 48; $dib[12] = 1; $dib[14] = 32
for ($i = 40; $i -lt $dib.Length; $i++) { $dib[$i] = $i % 253 }
Case 'a picture, as a DIB' { [RawClipboard]::Put([uint32[]] (, 8), [byte[][]] (, $dib)) } { Pixels }
$png = New-Object IO.MemoryStream; $picture.Save($png, [Drawing.Imaging.ImageFormat]::Png)
$v5 = New-Object byte[] (124 + 4 * 8 * 8)
[BitConverter]::GetBytes(124).CopyTo($v5, 0); [BitConverter]::GetBytes(8).CopyTo($v5, 4); [BitConverter]::GetBytes(8).CopyTo($v5, 8); $v5[12] = 1; $v5[14] = 32; $v5[16] = 3
[BitConverter]::GetBytes(0x00FF0000).CopyTo($v5, 40); [BitConverter]::GetBytes(0x0000FF00).CopyTo($v5, 44); [BitConverter]::GetBytes(0x000000FF).CopyTo($v5, 48); [BitConverter]::GetBytes(0x73524742).CopyTo($v5, 56); [byte[]] (0, 0, 0, 255) | ForEach-Object -Begin { $i = 52 } { $v5[$i++] = $_ }
for ($i = 124; $i -lt $v5.Length; $i++) { $v5[$i] = $i % 251 }
Case 'a picture with transparency, as DIBV5 and PNG' { [RawClipboard]::Put([uint32[]] (17, [RawClipboard]::Id('PNG')), [byte[][]] ($v5, $png.ToArray())) } { $W::GetData('PNG').Length }
Case 'an enhanced metafile' { [RawClipboard]::PutMetafile() } { $W::ContainsData('EnhancedMetafile') }
$files = Join-Path $env:TEMP 'fdp-clip-files'; $null = New-Item -ItemType Directory -Force $files
'one', 'two' | ForEach-Object { [IO.File]::WriteAllText((Join-Path $files "$_.txt"), $_) }
Case 'files copied in Explorer' { $f = (New-Object -ComObject Shell.Application).NameSpace($files); $f.Items().InvokeVerbEx('copy'); Start-Sleep 2 } { ($W::GetFileDropList() | Sort-Object) -join ',' }
Pasted 'and Explorer pastes them: two files, and the originals stay' 2
Case 'files cut in Explorer' { $f = (New-Object -ComObject Shell.Application).NameSpace($files); $f.Items().InvokeVerbEx('cut'); Start-Sleep 2 } { [string] ($W::GetFileDropList().Count) + ',' + $W::GetData('Preferred DropEffect').ReadByte() }
Pasted 'and Explorer moves them: two files, and the originals are gone' 0
Case 'a password, marked to stay out of the history' { [RawClipboard]::Put([uint32[]] (13, [RawClipboard]::Id('ExcludeClipboardContentFromMonitorProcessing'), [RawClipboard]::Id('CanIncludeInClipboardHistory')), [byte[][]] ([Text.Encoding]::Unicode.GetBytes("hunter2`0"), [byte[]] (0, 0, 0, 0), [byte[]] (0, 0, 0, 0))) } { $W::GetText() }
Case 'an empty clipboard' { $W::Clear() } { @([RawClipboard]::Table()).Count }
Case 'text, while another program looks at the copy' { $W::SetText($word) } { $W::GetText() } @('look')

$script:source = $null
Case 'text its own program makes only on request' { $script:source = Start-Other 'delayed' } { $W::GetText() }
Stop-Other $script:source

# Newer content stays, whenever it arrives.
$W::SetText('first'); Start-Sleep -Milliseconds 500
$kept = Save-Clipboard; $copier = Start-Other 'copy'; $third = Start-Other 'newer'
$said = (Restore-Clipboard $kept $copier.Id) -join '; '
Check 'something newer from another program stays' ($W::GetText() -eq 'newer' -and $said -like '*left alone*') ("'{0}'; {1}" -f $W::GetText(), $said); Stop-Other $copier; Stop-Other $third
$W::SetText('first'); Start-Sleep -Milliseconds 500
$kept = Save-Clipboard; $copier = Start-Other 'copy'; $kept.Mark($copier.Id); $W::SetText('later'); $said = $kept.PutBack()
Check 'something that arrives at the last moment stays' ($W::GetText() -eq 'later' -and $said -eq 'newer') ("'{0}'; {1}" -f $W::GetText(), $said); Stop-Other $copier

$W::SetText('first'); Start-Sleep -Milliseconds 500
$before = [RawClipboard]::Table() -join '|'
$said = (Use-Clipboard { 'a step that copies nothing' } $PID) -join '; '
Check 'a step that copies nothing leaves the clipboard untouched' (($([RawClipboard]::Table()) -join '|') -eq $before -and $said -eq 'clipboard: not touched by the copy') $said
$threw = ''; try { $said = (Use-Clipboard { $W::SetText('the probe''s own'); throw 'the step failed' } $PID) -join '; ' } catch { $threw = [string] $_ }
Check 'a step that fails after copying still gets the clipboard put back' ($W::GetText() -eq 'first' -and $threw -eq 'the step failed') ("'{0}'; {1}" -f $W::GetText(), $threw)

[RawClipboard]::Put([uint32[]] ([RawClipboard]::Id('FileGroupDescriptorW'), [RawClipboard]::Id('FileContents'), 13), [byte[][]] ([byte[]] (1, 0, 0, 0), [byte[]] (1, 2, 3), [byte[]] (65, 0, 0, 0)))
$ran = $false; $threw = ''; try { $null = Use-Clipboard { $script:ran = $true } $PID } catch { $threw = [string] $_ }
Check 'with files on it that exist only inside another program, nothing is copied' (-not $ran -and $threw -like '*FileContents*') $threw
[RawClipboard]::Put([uint32[]] (, 0x201), [byte[][]] (, [byte[]] (1, 2, 3)))
$ran = $false; $threw = ''; try { $null = Use-Clipboard { $script:ran = $true } $PID } catch { $threw = [string] $_ }
Check 'when nothing there can be kept, nothing is copied' (-not $ran -and $threw -like '*a private format*') $threw
$W::SetText('first')
$env:FDP_NO_CLIPBOARD = '1'; $ran = $false; $threw = ''; try { $null = Use-Clipboard { $script:ran = $true } $PID } catch { $threw = [string] $_ }
Check 'with FDP_NO_CLIPBOARD set, nothing is copied' (-not $ran -and $threw -like 'FDP_NO_CLIPBOARD*') $threw
[IO.Directory]::Delete($files, $true)
'{0} failed' -f $script:failed
exit [int] ($script:failed -gt 0)
