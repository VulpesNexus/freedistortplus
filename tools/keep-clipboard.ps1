<#
.SYNOPSIS
    Keeps what is on the clipboard while a probe copies and pastes, and puts
    it back afterward.

.DESCRIPTION
    The clipboard belongs to whoever uses the computer. A probe that copies
    may run only when that person has allowed it; with FDP_NO_CLIPBOARD set
    to 1, the probes leave these steps out. When they are allowed, each runs
    inside Use-Clipboard. Dot-source this file, then:

        Use-Clipboard { Invoke-Fdp 'app.copy(); app.paste();' } (Get-AiProcess).Id

    What was there may be a password, so it stays in this process's memory,
    is overwritten there afterward, and never reaches a file, a log, or the
    output. The output says whether it was put back, and names the kind of a
    format that could not be kept, nothing more.

    Every format is kept as the bytes it is made of. Left out are
      - "DataObject" and "Ole Private Data", which describe the program that
        copied and mean nothing without it;
      - what Explorer adds to the paths of copied files for programs that do
        not take paths;
      - formats that are a handle to a drawing object. A bitmap is kept as the
        DIB Windows makes from it, an enhanced metafile as its bytes, and a
        metafile picture comes back with the enhanced metafile.

    It is put back only while the clipboard still holds what the probe
    copied: nothing newer is ever overwritten. Windows counts every change of
    the clipboard. The count is read once the copy has settled, because a
    clipboard viewer or the clipboard history asks for the copied formats
    right after the copy, and each one that is made then counts as a change,
    too; the clipboard's owner stays the same meanwhile.

    Pure ASCII on purpose: Windows PowerShell 5.1 reads scripts in the system
    codepage. tools\test-keep-clipboard.ps1 tries it, in a virtual machine
    only.
#>

if (-not ('KeptClipboard' -as [type])) {
    Add-Type @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;

public sealed class KeptClipboard {
    [DllImport("user32.dll", SetLastError = true)] static extern bool OpenClipboard(IntPtr owner);
    [DllImport("user32.dll")] static extern bool CloseClipboard();
    [DllImport("user32.dll")] static extern bool EmptyClipboard();
    [DllImport("user32.dll")] static extern uint EnumClipboardFormats(uint format);
    [DllImport("user32.dll")] static extern IntPtr GetClipboardData(uint format);
    [DllImport("user32.dll")] static extern IntPtr SetClipboardData(uint format, IntPtr data);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClipboardFormatNameW(uint format, StringBuilder name, int size);
    [DllImport("user32.dll")] static extern uint GetClipboardSequenceNumber();
    [DllImport("user32.dll")] static extern IntPtr GetClipboardOwner();
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr window, out int process);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern IntPtr CreateWindowExW(int ex, string cls, string title, int style, int x, int y, int w, int h, IntPtr parent, IntPtr menu, IntPtr module, IntPtr param);
    [DllImport("user32.dll")] static extern bool DestroyWindow(IntPtr window);
    [DllImport("kernel32.dll")] static extern IntPtr GlobalAlloc(uint flags, UIntPtr size);
    [DllImport("kernel32.dll")] static extern IntPtr GlobalFree(IntPtr memory);
    [DllImport("kernel32.dll")] static extern IntPtr GlobalLock(IntPtr memory);
    [DllImport("kernel32.dll")] static extern bool GlobalUnlock(IntPtr memory);
    [DllImport("kernel32.dll")] static extern UIntPtr GlobalSize(IntPtr memory);
    [DllImport("gdi32.dll")] static extern uint GetEnhMetaFileBits(IntPtr metafile, uint size, byte[] bits);
    [DllImport("gdi32.dll")] static extern IntPtr SetEnhMetaFileBits(uint size, byte[] bits);
    [DllImport("gdi32.dll")] static extern bool DeleteEnhMetaFile(IntPtr metafile);

    [DllImport("gdi32.dll")] static extern IntPtr CreateDIBitmap(IntPtr dc, IntPtr header, uint init, IntPtr bits, IntPtr info, uint usage);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(IntPtr handle);
    [DllImport("user32.dll")] static extern IntPtr GetDC(IntPtr window);
    [DllImport("user32.dll")] static extern int ReleaseDC(IntPtr window, IntPtr dc);

    const uint CF_BITMAP = 2, CF_METAFILEPICT = 3, CF_DIB = 8, CF_PALETTE = 9, CF_ENHMETAFILE = 14, CF_HDROP = 15, CF_DIBV5 = 17;

    sealed class Item { public uint Format; public byte[] Bytes; }
    readonly List<Item> items = new List<Item>();
    readonly List<string> lost = new List<string>();
    uint before, mark;
    bool newer;

    public int Count { get { return items.Count; } }
    public string[] Lost { get { return lost.ToArray(); } }

    // Another program may hold the clipboard for a moment.
    static bool Open(IntPtr window) {
        for (int i = 0; i < 60; i++) { if (OpenClipboard(window)) return true; Thread.Sleep(50); }
        return false;
    }

    static string Name(uint format) {
        var text = new StringBuilder(256);
        return format >= 0xC000 && GetClipboardFormatNameW(format, text, text.Capacity) > 0 ? text.ToString() : "";
    }

    // The kind of a format, for the output. A registered name is some other
    // program's text, so only names that are generally known are repeated.
    static string Kind(uint format, string name) {
        if (format == CF_BITMAP) return "a bitmap";
        if (format == CF_METAFILEPICT) return "a metafile picture";
        if (format == CF_ENHMETAFILE) return "an enhanced metafile";
        if (format == CF_PALETTE) return "a palette";
        if (format >= 0x80 && format <= 0x8F) return "a display format";
        if (format >= 0x200 && format <= 0x2FF) return "a private format";
        if (format >= 0x300 && format <= 0x3FF) return "a private drawing object";
        foreach (var known in new[] { "FileContents", "FileGroupDescriptorW", "FileGroupDescriptor", "Embed Source", "Embedded Object", "Link Source", "HTML Format", "Rich Text Format", "PNG" })
            if (name == known) return known;
        return format < 0xC000 ? "standard format " + format : "another program's format";
    }

    void Lose(string kind) { if (!lost.Contains(kind)) lost.Add(kind); }

    static byte[] Bytes(uint format, IntPtr data) {
        if (format == CF_ENHMETAFILE) {
            uint size = GetEnhMetaFileBits(data, 0, null);
            if (size == 0) return null;
            var bits = new byte[size];
            return GetEnhMetaFileBits(data, size, bits) == size ? bits : null;
        }
        ulong length = GlobalSize(data).ToUInt64();
        if (length == 0 || length > int.MaxValue) return null;
        IntPtr at = GlobalLock(data);
        if (at == IntPtr.Zero) return null;
        try { var bytes = new byte[(int) length]; Marshal.Copy(at, bytes, 0, bytes.Length); return bytes; }
        finally { GlobalUnlock(data); }
    }

    // Reads the clipboard. Null when another program did not let go of it.
    public static KeptClipboard Read() {
        var kept = new KeptClipboard();
        if (!Open(IntPtr.Zero)) return null;
        try {
            var formats = new List<uint>();
            for (uint f = EnumClipboardFormats(0); f != 0; f = EnumClipboardFormats(f)) formats.Add(f);
            foreach (uint f in formats) {
                string name = Name(f);
                if (name == "DataObject" || name == "Ole Private Data") continue;
                if (f == CF_BITMAP && (formats.Contains(CF_DIB) || formats.Contains(CF_DIBV5))) continue;
                if (f == CF_METAFILEPICT && formats.Contains(CF_ENHMETAFILE)) continue;
                // Contents of files are handed out one by one, which bytes on the clipboard cannot do. Explorer offers
                // them beside the paths of the files, which are enough.
                if ((name == "FileContents" || name.StartsWith("FileGroupDescriptor")) && formats.Contains(CF_HDROP)) continue;
                bool handle = f == CF_BITMAP || f == CF_METAFILEPICT || f == CF_PALETTE || (f >= 0x80 && f <= 0x8F) || (f >= 0x200 && f <= 0x3FF) || name == "FileContents" || name.StartsWith("FileGroupDescriptor");
                IntPtr data = handle ? IntPtr.Zero : GetClipboardData(f);
                byte[] bytes = data == IntPtr.Zero ? null : Bytes(f, data);
                // Windows makes the one kind of DIB from the other, and now and then cannot.
                if (bytes == null && ((f == CF_DIB && formats.Contains(CF_DIBV5)) || (f == CF_DIBV5 && formats.Contains(CF_DIB)))) continue;
                if (bytes == null) kept.Lose(Kind(f, name));
                else kept.items.Add(new Item { Format = f, Bytes = bytes });
            }
            // A bitmap that a program put there (Print Screen does) is kept as the DIB that Windows makes from it, and
            // is made a bitmap again. Put back as DIBs, it would be off by three pixels for some programs: Windows
            // reads its own DIBV5 wrongly when it has to make a bitmap from it (measured on Windows 10). What a
            // program put there is listed first, and what Windows made of it after.
            int bitmap = formats.IndexOf(CF_BITMAP);
            Item dib = kept.items.Find(i => i.Format == CF_DIB), v5 = kept.items.Find(i => i.Format == CF_DIBV5);
            if (bitmap >= 0 && dib != null && v5 != null && bitmap < formats.IndexOf(CF_DIB) && bitmap < formats.IndexOf(CF_DIBV5) &&
                BitConverter.ToInt32(dib.Bytes, 0) == 40 && BitConverter.ToInt32(dib.Bytes, 16) == 3 &&
                BitConverter.ToInt32(v5.Bytes, 16) == 3 && BitConverter.ToInt32(v5.Bytes, 52) == 0) {
                kept.items.Remove(v5);
                kept.items.Remove(dib);
                kept.items.Insert(kept.items.FindAll(i => formats.IndexOf(i.Format) < bitmap).Count, new Item { Format = CF_BITMAP, Bytes = dib.Bytes });
            }
            bool picture = formats.Contains(CF_BITMAP) || formats.Contains(CF_DIB) || formats.Contains(CF_DIBV5);
            if (picture && !kept.items.Exists(i => i.Format == CF_BITMAP || i.Format == CF_DIB || i.Format == CF_DIBV5)) kept.Lose(Kind(CF_BITMAP, ""));
        }
        finally { CloseClipboard(); }
        kept.before = GetClipboardSequenceNumber();
        return kept;
    }

    // Once the copy is made: which state of the clipboard is the probe's own.
    public void Mark(int process) {
        uint now = GetClipboardSequenceNumber();
        IntPtr owner = GetClipboardOwner();
        for (int still = 0, i = 0; still < 10 && i < 200; i++) {
            Thread.Sleep(30);
            uint next = GetClipboardSequenceNumber();
            IntPtr nextOwner = GetClipboardOwner();
            if (nextOwner != owner && now != before) { newer = true; return; }
            if (next == now) still++; else still = 0;
            now = next; owner = nextOwner;
        }
        int pid = 0;
        if (owner != IntPtr.Zero) GetWindowThreadProcessId(owner, out pid);
        if (now != before && pid != 0 && pid != process) { newer = true; return; }
        mark = now;
    }

    // "back", "unchanged" (nothing was copied), "newer" (left alone), or "failed".
    public string PutBack() {
        if (newer) return "newer";
        if (mark == before) return GetClipboardSequenceNumber() == mark ? "unchanged" : "newer";
        // SetClipboardData wants an owner. The window goes again right away:
        // this thread answers no messages, and the next program that copies
        // would wait for the owner's answer.
        IntPtr window = CreateWindowExW(0, "STATIC", null, 0, 0, 0, 0, 0, new IntPtr(-3), IntPtr.Zero, IntPtr.Zero, IntPtr.Zero);
        try {
            if (window == IntPtr.Zero || !Open(window)) return "failed";
            bool all = true;
            try {
                // Read while the clipboard is open, so that nobody can write between this and the writing.
                if (GetClipboardSequenceNumber() != mark) return "newer";
                if (!EmptyClipboard()) return "failed";
                foreach (var item in items) all &= Put(item);
            }
            finally { CloseClipboard(); }
            return all ? "back" : "failed";
        }
        finally { if (window != IntPtr.Zero) DestroyWindow(window); }
    }

    static bool Put(Item item) {
        if (item.Format == CF_ENHMETAFILE) {
            IntPtr metafile = SetEnhMetaFileBits((uint) item.Bytes.Length, item.Bytes);
            if (metafile == IntPtr.Zero) return false;
            if (SetClipboardData(item.Format, metafile) != IntPtr.Zero) return true;
            DeleteEnhMetaFile(metafile);
            return false;
        }
        if (item.Format == CF_BITMAP) {
            // The colors start after the header's 40 bytes and three masks of 4.
            var header = GCHandle.Alloc(item.Bytes, GCHandleType.Pinned);
            IntPtr screen = GetDC(IntPtr.Zero);
            IntPtr bitmap = CreateDIBitmap(screen, header.AddrOfPinnedObject(), 4, new IntPtr(header.AddrOfPinnedObject().ToInt64() + 52), header.AddrOfPinnedObject(), 0);
            ReleaseDC(IntPtr.Zero, screen);
            header.Free();
            if (bitmap == IntPtr.Zero) return false;
            if (SetClipboardData(item.Format, bitmap) != IntPtr.Zero) return true;
            DeleteObject(bitmap);
            return false;
        }
        IntPtr memory = GlobalAlloc(2, new UIntPtr((uint) item.Bytes.Length));
        if (memory == IntPtr.Zero) return false;
        IntPtr at = GlobalLock(memory);
        if (at != IntPtr.Zero) {
            Marshal.Copy(item.Bytes, 0, at, item.Bytes.Length);
            GlobalUnlock(memory);
            if (SetClipboardData(item.Format, memory) != IntPtr.Zero) return true;
        }
        GlobalFree(memory);
        return false;
    }

    public void Forget() {
        foreach (var item in items) Array.Clear(item.Bytes, 0, item.Bytes.Length);
        items.Clear();
    }
}
"@
}

function Save-Clipboard {
    <#
    .SYNOPSIS
        What is on the clipboard now, in memory. Throws, before anything is
        copied, when it cannot be read, or when what it holds cannot be kept:
        nothing of it at all, or files that exist only inside another program.
    #>
    [CmdletBinding()]
    param()
    if ($env:FDP_NO_CLIPBOARD) { throw 'FDP_NO_CLIPBOARD is set: nothing here may use the clipboard.' }
    $kept = [KeptClipboard]::Read()
    if (-not $kept) { throw 'The clipboard could not be read, so nothing was copied.' }
    if ($kept.Lost.Count -and ($kept.Count -eq 0 -or $kept.Lost -contains 'FileContents')) { throw ('The clipboard holds what cannot be kept ({0}), so nothing was copied.' -f ($kept.Lost -join ', ')) }
    $kept
}

function Restore-Clipboard {
    <#
    .SYNOPSIS
        Puts back what Save-Clipboard kept, unless something newer is there,
        and says what it did.
    .PARAMETER ProcessId
        The program that copied.
    #>
    [CmdletBinding()]
    param([Parameter(Mandatory)] $Kept, [Parameter(Mandatory)] [int] $ProcessId)
    try {
        $Kept.Mark($ProcessId)
        $done = $Kept.PutBack()
    }
    finally { $Kept.Forget() }
    switch ($done) {
        'back' { 'clipboard: put back' }
        'unchanged' { 'clipboard: not touched by the copy' }
        'newer' { 'clipboard: holds something newer, left alone' }
        default { 'clipboard: COULD NOT BE PUT BACK' }
    }
    if ($Kept.Lost.Count -and $done -ne 'unchanged') { 'clipboard: could not keep {0}' -f ($Kept.Lost -join ', ') }
}

function Use-Clipboard {
    <#
    .SYNOPSIS
        Runs a step that copies and pastes, with the clipboard kept around it.
    #>
    [CmdletBinding()]
    param([Parameter(Mandatory)] [scriptblock] $Work, [Parameter(Mandatory)] [int] $ProcessId)
    $kept = Save-Clipboard
    try { $null = & $Work }
    finally { Restore-Clipboard $kept $ProcessId }
}
