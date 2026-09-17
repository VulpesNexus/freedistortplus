// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 Vixen420
//
// FreeDistort+ is free software: you may redistribute it and/or
// modify it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or (at your
// option) any later version. It comes with ABSOLUTELY NO WARRANTY. See the
// file LICENSE, or <https://www.gnu.org/licenses/>, for the full text.
//
// Additional permission under GPL-3.0 section 7: this file may be combined with
// the Adobe Illustrator SDK, whose sample framework sources are compiled into
// every plugin built from it. See LICENSE-EXCEPTION.

//  CornerDialog.cpp -- see CornerDialog.h.
//
//  A plain Win32 window built at run time, drawn in Illustrator's own dialog
//  colors, in the manner of LiveShear's dialog: owner-drawn buttons, check box
//  and radio buttons, because the stock ones paint system colors that no
//  message can change. Every text call uses the wide-character entry points.

#include "CornerDialog.h"
#include "DialogPlacement.h"

#ifdef WIN_ENV

#include <windows.h>
#include <commctrl.h>
#include <d2d1_3.h>
#include <shlwapi.h>
#include <cstring>
#include <iterator>
#include <string>

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "shlwapi.lib")

namespace
{
    const int kIdEditBase = 2000;      // + corner * 2 + axis
    const int kIdAxisLabelBase = 2020; // + corner * 2 + axis
    const int kIdPosition = 2101;
    const int kIdOffset = 2102;
    const int kIdPreview = 2103;
    const int kIdUndo = 2104;
    const int kIdLink = 2105;

    const wchar_t* const kClassName = L"VulpesNexusFreeDistortCorners";
    const wchar_t* const kTitle = L"Free Distort Corners";
    const wchar_t* const kCornerNames[4] = { L"Top Left", L"Top Right", L"Bottom Left", L"Bottom Right" };
    bool gClassRegistered = false;
    HINSTANCE gClassInstance = nullptr;

    // ---- layout, in pixels at 96 dots per inch ----------------------------

    const int kMargin = 12;
    const int kAxisLabelWidth = 22;
    const int kEditWidth = 88;
    const int kAxisGap = 18;
    const int kBlockWidth = (kAxisLabelWidth + kEditWidth) * 2 + kAxisGap;
    const int kBlockGap = 24;
    const int kEditHeight = 24;
    const int kRowHeight = 62;
    // Adobe's own Free Distort dialog: buttons about 96 wide and 26 high.
    const int kButtonWidth = 96;
    const int kButtonGap = 12;
    const int kButtonHeight = 26;
    const int kClientWidth = kMargin * 2 + kBlockWidth * 2 + kBlockGap;
    const int kModeTop = kMargin + kRowHeight * 2 + 4;
    const int kButtonsTop = kModeTop + 32;
    const int kLinkWidth = 96;
    const int kClientHeight = kButtonsTop + kButtonHeight + kMargin;

    struct DialogData
    {
        CornerDialogHost* host = nullptr;
        CornerDialogState* state = nullptr;
        fdmath::Quad current;
        /** The text this dialog last put in each field. A field whose text
            still matches has not been edited, and keeps the exact value. */
        std::wstring shown[8];
        HWND edits[8] = {};
        HWND axisLabels[8] = {};
        bool committed = false;
        bool finished = false;
        bool updating = false;
        bool previewShowsCurrent = false;
        /** Alt is held, so Undo reads Reset. */
        bool altReset = false;
        HWND tooltip = nullptr;
        /** Illustrator's link and broken-link icons, as SVG text; empty when
            they could not be read. */
        std::string linkIcon;
        std::string unlinkIcon;
        fdmath::Quad previewed;

        int dpi = 96;
        HFONT font = nullptr;
        CornerDialogColors theme;
        HBRUSH backBrush = nullptr;
        HBRUSH editBrush = nullptr;
        int hot = 0;
    };

    HMENU ControlId(int id) { return reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)); }

    CornerDialogColors SystemColorsUnlessSet(const CornerDialogColors& given)
    {
        if (given.set) return given;
        CornerDialogColors c;
        c.background = GetSysColor(COLOR_BTNFACE);
        c.text = GetSysColor(COLOR_BTNTEXT);
        c.editText = GetSysColor(COLOR_WINDOWTEXT);
        c.editBackground = GetSysColor(COLOR_WINDOW);
        c.border = GetSysColor(COLOR_3DSHADOW);
        c.focusRing = GetSysColor(COLOR_HOTLIGHT);
        c.control = GetSysColor(COLOR_BTNFACE);
        c.controlHot = GetSysColor(COLOR_3DLIGHT);
        c.controlPressed = GetSysColor(COLOR_3DSHADOW);
        return c;
    }

    /** Dark caption, on the Windows versions that can: attribute 20, and 19 for
        builds 17763 to 18985. */
    void ApplyDarkTitleBar(HWND hwnd)
    {
        typedef HRESULT (WINAPI *SetAttrProc)(HWND, DWORD, LPCVOID, DWORD);
        const HMODULE dwm = LoadLibraryW(L"dwmapi.dll");
        if (dwm == nullptr) return;
        const SetAttrProc setAttr = reinterpret_cast<SetAttrProc>(reinterpret_cast<void*>(GetProcAddress(dwm, "DwmSetWindowAttribute")));
        if (setAttr != nullptr)
        {
            const BOOL on = TRUE;
            setAttr(hwnd, 20, &on, sizeof(on));
            setAttr(hwnd, 19, &on, sizeof(on));
        }
        FreeLibrary(dwm);
    }
    int Px(int dip, int dpi) { return MulDiv(dip, dpi, 96); }

    fdmath::Pt BoundsCorner(const fdmath::Rect& b, int corner)
    {
        return fdmath::RectQuad(b).c[corner];
    }

    /** What a field holds, in points: a component of the display position,
        or of the display offset from the undistorted corner. */
    double FieldValue(DialogData* dd, int corner, int axis)
    {
        fdmath::Pt d = dd->host->ToDisplay(dd->current.c[corner]);
        if (dd->state->offsets) d = fdmath::Sub(d, dd->host->ToDisplay(BoundsCorner(dd->state->bounds, corner)));
        return axis == 0 ? d.h : d.v;
    }

    /** Sets one component of a corner from a field's value, leaving the other
        component exactly as it was. */
    void SetFieldValue(DialogData* dd, int corner, int axis, double value)
    {
        fdmath::Pt d = dd->host->ToDisplay(dd->current.c[corner]);
        double target = value;
        if (dd->state->offsets)
        {
            const fdmath::Pt base = dd->host->ToDisplay(BoundsCorner(dd->state->bounds, corner));
            target += axis == 0 ? base.h : base.v;
        }
        if (axis == 0) d.h = target; else d.v = target;
        const fdmath::Pt artwork = dd->host->FromDisplay(d);
        // The ruler maps horizontal to horizontal and vertical to vertical, so
        // only the component this field shows is taken from the conversion.
        if (axis == 0) dd->current.c[corner].h = artwork.h;
        else dd->current.c[corner].v = artwork.v;
    }

    /** The offset of one component of a corner from its undistorted place, as
        the ruler measures it, whichever mode the fields are showing. */
    double DisplayOffset(DialogData* dd, int corner, int axis)
    {
        const fdmath::Pt d = fdmath::Sub(dd->host->ToDisplay(dd->current.c[corner]),
                                         dd->host->ToDisplay(BoundsCorner(dd->state->bounds, corner)));
        return axis == 0 ? d.h : d.v;
    }

    void SetDisplayOffset(DialogData* dd, int corner, int axis, double offset)
    {
        fdmath::Pt d = dd->host->ToDisplay(dd->current.c[corner]);
        const fdmath::Pt base = dd->host->ToDisplay(BoundsCorner(dd->state->bounds, corner));
        if (axis == 0) d.h = base.h + offset; else d.v = base.v + offset;
        const fdmath::Pt artwork = dd->host->FromDisplay(d);
        if (axis == 0) dd->current.c[corner].h = artwork.h;
        else dd->current.c[corner].v = artwork.v;
    }

    /** The field on the other corner of the same edge: for an X field the
        other end of its horizontal edge, for a Y field the other end of its
        vertical edge. Corners are numbered 0 top left, 1 top right, 2 bottom
        left, 3 bottom right. */
    int LinkedField(int k)
    {
        const int corner = k / 2, axis = k % 2;
        const int partner = axis == 0 ? (corner ^ 1) : (corner ^ 2);
        return partner * 2 + axis;
    }

    void ShowField(DialogData* dd, int k);

    /** With the link on, the other corner of the edge takes the mirror image
        of field `k`'s offset, so the edge narrows or widens about its middle.
        Returns the field that changed, or -1. */
    int MirrorAcrossEdge(DialogData* dd, int k)
    {
        if (!dd->state->linked) return -1;
        const int other = LinkedField(k);
        SetDisplayOffset(dd, other / 2, other % 2, -DisplayOffset(dd, k / 2, k % 2));
        ShowField(dd, other);
        return other;
    }

    void ShowField(DialogData* dd, int k)
    {
        dd->updating = true;
        dd->shown[k] = dd->host->FormatLength(FieldValue(dd, k / 2, k % 2));
        SetWindowTextW(dd->edits[k], dd->shown[k].c_str());
        dd->updating = false;
    }

    void ShowAll(DialogData* dd)
    {
        for (int k = 0; k < 8; ++k)
        {
            ShowField(dd, k);
            const wchar_t* label = (k % 2 == 0)
                ? (dd->state->offsets ? L"\x0394X" : L"X")
                : (dd->state->offsets ? L"\x0394Y" : L"Y");
            SetWindowTextW(dd->axisLabels[k], label);
        }
        const HWND position = GetDlgItem(GetParent(dd->edits[0]), kIdPosition);
        const HWND offset = GetDlgItem(GetParent(dd->edits[0]), kIdOffset);
        if (position) InvalidateRect(position, nullptr, TRUE);
        if (offset) InvalidateRect(offset, nullptr, TRUE);
    }

    void Republish(DialogData* dd)
    {
        if (dd->state->preview)
        {
            if (dd->previewShowsCurrent && fdmath::Near(dd->previewed, dd->current, 0.0)) return;
            dd->host->Preview(&dd->current);
            dd->previewed = dd->current;
            dd->previewShowsCurrent = true;
        }
        else if (dd->previewShowsCurrent)
        {
            dd->host->Preview(nullptr);
            dd->previewShowsCurrent = false;
        }
    }

    /** Takes a field's text into the quad, if it was edited. */
    void CommitField(DialogData* dd, int k)
    {
        if (dd->updating || k < 0 || k > 7) return;
        wchar_t buf[128] = { 0 };
        GetWindowTextW(dd->edits[k], buf, static_cast<int>(std::size(buf)));
        if (dd->shown[k] == buf) return;
        double points = 0.0;
        if (!dd->host->ParseLength(buf, &points))
        {
            // Unreadable text goes back to the value in effect.
            ShowField(dd, k);
            return;
        }
        SetFieldValue(dd, k / 2, k % 2, points);
        ShowField(dd, k);
        MirrorAcrossEdge(dd, k);
        Republish(dd);
    }

    int FieldOf(HWND hwnd, DialogData* dd)
    {
        for (int k = 0; k < 8; ++k) if (dd->edits[k] == hwnd) return k;
        return -1;
    }

    /** Up and down arrows step a field by one unit of the document's ruler,
        by ten with Shift, the way Illustrator's own numeric fields do. */
    LRESULT CALLBACK EditSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref)
    {
        DialogData* dd = reinterpret_cast<DialogData*>(ref);
        if (msg == WM_KEYDOWN && dd != nullptr && (wp == VK_UP || wp == VK_DOWN))
        {
            const int k = static_cast<int>(id) - kIdEditBase;
            CommitField(dd, k);
            double unit = 1.0;
            if (!dd->host->ParseLength(L"1", &unit) || !(unit > 0.0)) unit = 1.0;
            const double step = unit * ((GetKeyState(VK_SHIFT) < 0) ? 10.0 : 1.0);
            SetFieldValue(dd, k / 2, k % 2, FieldValue(dd, k / 2, k % 2) + (wp == VK_UP ? step : -step));
            ShowField(dd, k);
            MirrorAcrossEdge(dd, k);
            Republish(dd);
            SendMessageW(hwnd, EM_SETSEL, 0, -1);
            return 0;
        }
        if (msg == WM_NCDESTROY) RemoveWindowSubclass(hwnd, EditSubclassProc, id);
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    LRESULT CALLBACK HoverSubclassProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp, UINT_PTR id, DWORD_PTR ref)
    {
        DialogData* dd = reinterpret_cast<DialogData*>(ref);
        if (msg == WM_MOUSEMOVE && dd != nullptr && dd->hot != static_cast<int>(id))
        {
            const HWND was = dd->hot != 0 ? GetDlgItem(GetParent(hwnd), dd->hot) : nullptr;
            dd->hot = static_cast<int>(id);
            if (was != nullptr) InvalidateRect(was, nullptr, TRUE);
            InvalidateRect(hwnd, nullptr, TRUE);
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
            TrackMouseEvent(&tme);
        }
        else if (msg == WM_MOUSELEAVE && dd != nullptr && dd->hot == static_cast<int>(id))
        {
            dd->hot = 0;
            InvalidateRect(hwnd, nullptr, TRUE);
        }
        else if (msg == WM_NCDESTROY)
        {
            RemoveWindowSubclass(hwnd, HoverSubclassProc, id);
        }
        return DefSubclassProc(hwnd, msg, wp, lp);
    }

    int DpiOf(HWND hwnd)
    {
        typedef UINT (WINAPI *GetDpiForWindowProc)(HWND);
        const HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32 != nullptr && hwnd != nullptr)
        {
            const GetDpiForWindowProc forWindow = reinterpret_cast<GetDpiForWindowProc>(
                reinterpret_cast<void*>(GetProcAddress(user32, "GetDpiForWindow")));
            if (forWindow != nullptr)
            {
                const UINT dpi = forWindow(hwnd);
                if (dpi >= 48) return static_cast<int>(dpi);
            }
        }
        const HDC screen = GetDC(nullptr);
        int dpi = 96;
        if (screen != nullptr)
        {
            dpi = GetDeviceCaps(screen, LOGPIXELSX);
            ReleaseDC(nullptr, screen);
        }
        return dpi >= 48 ? dpi : 96;
    }

    /** The Support Files folder of the Illustrator this runs in, from where
        Illustrator.exe sits, or the one the caller named; empty outside
        Illustrator when none was named. */
    std::wstring SupportFiles(const std::wstring& given)
    {
        if (!given.empty()) return given;
        wchar_t exe[MAX_PATH] = { 0 };
        if (GetModuleFileNameW(nullptr, exe, MAX_PATH) == 0) return std::wstring();
        const std::wstring path = exe;
        const size_t windows = path.rfind(L"\\Contents\\Windows\\Illustrator.exe");
        return windows == std::wstring::npos ? std::wstring() : path.substr(0, windows);
    }

    /** Adobe Clean UX, added for this process only; null while it is not. */
    HANDLE gHostFont = nullptr;

    /** Illustrator's own interface typeface, Adobe Clean UX: the hinted cut of
        Adobe Clean that Illustrator carries in its dvaui.dll, read from the
        module Illustrator has loaded, or from the install's copy outside
        Illustrator. The plain Adobe Clean file in the install renders thin and
        gray through GDI at this size. At the size Illustrator's dialogs use:
        13 pixels at 96 dots per inch, whose capitals are as tall as the text
        of Adobe's Free Distort dialog. The system's message font when the
        typeface cannot be read. */
    HFONT MakeUiFont(int dpi, const std::wstring& supportFiles)
    {
        if (gHostFont == nullptr)
        {
            HMODULE module = GetModuleHandleW(L"dvaui.dll");
            const std::wstring folder = module == nullptr ? SupportFiles(supportFiles) : std::wstring();
            // Outside Illustrator the file stays open for the life of the
            // process, which is a test harness's.
            if (module == nullptr && !folder.empty())
                module = LoadLibraryExW((folder + L"\\Contents\\Windows\\dvaui.dll").c_str(), nullptr,
                                        LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            const HRSRC found = module != nullptr ? FindResourceW(module, L"ADOBECLEANUX-REGULAR", L"TTF") : nullptr;
            const HGLOBAL loaded = found != nullptr ? LoadResource(module, found) : nullptr;
            const void* bytes = loaded != nullptr ? LockResource(loaded) : nullptr;
            DWORD fonts = 0;
            if (bytes != nullptr)
                gHostFont = AddFontMemResourceEx(const_cast<void*>(bytes), SizeofResource(module, found), nullptr, &fonts);
        }
        if (gHostFont != nullptr)
        {
            LOGFONTW clean;
            ZeroMemory(&clean, sizeof(clean));
            wcscpy_s(clean.lfFaceName, L"Adobe Clean UX");
            clean.lfHeight = -MulDiv(13, dpi, 96);
            clean.lfCharSet = DEFAULT_CHARSET;
            clean.lfQuality = CLEARTYPE_QUALITY;
            const HFONT made = CreateFontIndirectW(&clean);
            // A face name that is not installed gets a substitute silently.
            wchar_t face[LF_FACESIZE] = { 0 };
            const HDC screen = GetDC(nullptr);
            if (made != nullptr && screen != nullptr)
            {
                const HGDIOBJ old = SelectObject(screen, made);
                GetTextFaceW(screen, LF_FACESIZE, face);
                SelectObject(screen, old);
            }
            if (screen != nullptr) ReleaseDC(nullptr, screen);
            if (made != nullptr && wcscmp(face, L"Adobe Clean UX") == 0) return made;
            if (made != nullptr) DeleteObject(made);
        }

        NONCLIENTMETRICSW metrics;
        ZeroMemory(&metrics, sizeof(metrics));
        metrics.cbSize = sizeof(metrics);
        LOGFONTW font;
        ZeroMemory(&font, sizeof(font));
        if (SystemParametersInfoW(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0)) font = metrics.lfMessageFont;
        else wcscpy_s(font.lfFaceName, L"Segoe UI");
        font.lfHeight = -MulDiv(9, dpi, 72);
        font.lfWidth = 0;
        return CreateFontIndirectW(&font);
    }

    void FillSolid(HDC dc, const RECT& rc, COLORREF color)
    {
        const HBRUSH brush = CreateSolidBrush(color);
        if (brush == nullptr) return;
        FillRect(dc, &rc, brush);
        DeleteObject(brush);
    }

    void FrameThick(HDC dc, RECT rc, COLORREF color, int n)
    {
        const HBRUSH brush = CreateSolidBrush(color);
        if (brush == nullptr) return;
        for (int i = 0; i < n; ++i)
        {
            FrameRect(dc, &rc, brush);
            rc.left += 1; rc.top += 1; rc.right -= 1; rc.bottom -= 1;
        }
        DeleteObject(brush);
    }

    int Hairline(int dpi) { const int n = MulDiv(1, dpi, 96); return n < 1 ? 1 : n; }

    void DrawText(DialogData* dd, HDC dc, HWND control, RECT rc, COLORREF color, UINT format)
    {
        wchar_t text[64] = { 0 };
        GetWindowTextW(control, text, static_cast<int>(std::size(text)));
        const HGDIOBJ oldFont = dd->font != nullptr ? SelectObject(dc, dd->font) : nullptr;
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, color);
        DrawTextW(dc, text, -1, &rc, format | DT_VCENTER | DT_SINGLELINE);
        if (oldFont != nullptr) SelectObject(dc, oldFont);
    }

    COLORREF Mix(COLORREF over, COLORREF under, int percent)
    {
        auto channel = [&](BYTE a, BYTE b) { return static_cast<BYTE>(b + (a - b) * percent / 100); };
        return RGB(channel(GetRValue(over), GetRValue(under)), channel(GetGValue(over), GetGValue(under)),
                   channel(GetBValue(over), GetBValue(under)));
    }

    D2D1_COLOR_F ColorOf(COLORREF c)
    {
        return D2D1::ColorF(GetRValue(c) / 255.0f, GetGValue(c) / 255.0f, GetBValue(c) / 255.0f);
    }

    /** Runs `draw` on a Direct2D target over `box` in `dc`, cleared to `back`,
        in pixels, for the shapes GDI cannot smooth. Direct2D is loaded here
        rather than linked, so the plugin names no library beyond the ones it
        already needs. False when it could not draw. */
    template <typename Draw>
    bool WithDirect2D(HDC dc, const RECT& box, COLORREF back, Draw draw)
    {
        const HMODULE d2d = LoadLibraryW(L"d2d1.dll");
        if (d2d == nullptr) return false;
        typedef HRESULT (WINAPI *CreateFactoryProc)(D2D1_FACTORY_TYPE, REFIID, const D2D1_FACTORY_OPTIONS*, void**);
        const CreateFactoryProc create = reinterpret_cast<CreateFactoryProc>(reinterpret_cast<void*>(GetProcAddress(d2d, "D2D1CreateFactory")));
        bool drawn = false;
        ID2D1Factory* factory = nullptr;
        if (create != nullptr &&
            SUCCEEDED(create(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory), nullptr, reinterpret_cast<void**>(&factory))))
        {
            const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), 96.0f, 96.0f);
            ID2D1DCRenderTarget* target = nullptr;
            if (SUCCEEDED(factory->CreateDCRenderTarget(&props, &target)))
            {
                if (SUCCEEDED(target->BindDC(dc, &box)))
                {
                    target->BeginDraw();
                    target->Clear(ColorOf(back));
                    const bool ok = draw(target);
                    drawn = SUCCEEDED(target->EndDraw()) && ok;
                }
                target->Release();
            }
            factory->Release();
        }
        FreeLibrary(d2d);
        return drawn;
    }

    /** A push button as Illustrator's own dialogs draw one: fully rounded, the
        default button filled in the accent color with white text, the others
        outlined in the text color. The square GDI button stands in when
        Direct2D cannot draw. */
    void DrawPushButton(DialogData* dd, const DRAWITEMSTRUCT* di)
    {
        const CornerDialogColors& t = dd->theme;
        const bool pressed = (di->itemState & ODS_SELECTED) != 0;
        const bool focused = (di->itemState & ODS_FOCUS) != 0;
        const bool hot = dd->hot == static_cast<int>(di->CtlID);
        const bool primary = di->CtlID == IDOK;
        const RECT rc = di->rcItem;
        const int line = Hairline(dd->dpi);
        const COLORREF white = RGB(0xFF, 0xFF, 0xFF);

        COLORREF fill = primary ? t.focusRing : t.background;
        if (primary && pressed) fill = Mix(RGB(0, 0, 0), t.focusRing, 15);
        else if (primary && hot) fill = Mix(white, t.focusRing, 12);
        else if (pressed) fill = Mix(t.text, t.background, 25);
        else if (hot) fill = Mix(t.text, t.background, 12);
        const COLORREF edge = primary ? fill : (focused ? t.focusRing : t.text);
        const COLORREF ink = primary ? white : t.text;

        const bool drawn = WithDirect2D(di->hDC, rc, t.background, [&](ID2D1DCRenderTarget* target) {
            const FLOAT w = static_cast<FLOAT>(rc.right - rc.left), h = static_cast<FLOAT>(rc.bottom - rc.top);
            // A stroke is centered on its path, so a line of n pixels sits n/2
            // in from the edge; a focused outline is twice as heavy.
            const FLOAT width = static_cast<FLOAT>(line * (focused && !primary ? 2 : 1));
            const FLOAT in = width / 2.0f;
            const D2D1_ROUNDED_RECT pill = { { in, in, w - in, h - in }, (h - width) / 2.0f, (h - width) / 2.0f };
            ID2D1SolidColorBrush* fillBrush = nullptr;
            ID2D1SolidColorBrush* edgeBrush = nullptr;
            bool ok = SUCCEEDED(target->CreateSolidColorBrush(ColorOf(fill), &fillBrush)) &&
                      SUCCEEDED(target->CreateSolidColorBrush(ColorOf(edge), &edgeBrush));
            if (ok)
            {
                target->FillRoundedRectangle(pill, fillBrush);
                target->DrawRoundedRectangle(pill, edgeBrush, width);
                if (focused && primary)
                {
                    // Inside the filled button, a white ring shows the focus.
                    const FLOAT ringIn = static_cast<FLOAT>(line * 2) + 0.5f;
                    const D2D1_ROUNDED_RECT ring = { { ringIn, ringIn, w - ringIn, h - ringIn }, (h - ringIn * 2) / 2.0f, (h - ringIn * 2) / 2.0f };
                    edgeBrush->SetColor(ColorOf(white));
                    target->DrawRoundedRectangle(ring, edgeBrush, static_cast<FLOAT>(line));
                }
            }
            if (fillBrush != nullptr) fillBrush->Release();
            if (edgeBrush != nullptr) edgeBrush->Release();
            return ok;
        });
        if (!drawn)
        {
            FillSolid(di->hDC, rc, pressed ? t.controlPressed : (hot ? t.controlHot : t.control));
            FrameThick(di->hDC, rc, primary ? t.focusRing : t.border, line);
            if (focused)
            {
                RECT ring = rc;
                InflateRect(&ring, -line * 2, -line * 2);
                FrameThick(di->hDC, ring, t.focusRing, line);
            }
        }
        DrawText(dd, di->hDC, di->hwndItem, rc, drawn ? ink : t.text, DT_CENTER);
    }

    /** The Preview check box and the two mode buttons, drawn alike: a box or
        a ring, then the label. */
    void DrawToggle(DialogData* dd, const DRAWITEMSTRUCT* di, bool radio, bool on)
    {
        const CornerDialogColors& t = dd->theme;
        const bool focused = (di->itemState & ODS_FOCUS) != 0;
        const bool hot = dd->hot == static_cast<int>(di->CtlID);
        RECT rc = di->rcItem;
        FillSolid(di->hDC, rc, t.background);
        const int line = Hairline(dd->dpi);
        const int side = Px(13, dd->dpi);
        RECT box = { rc.left, rc.top + (rc.bottom - rc.top - side) / 2, 0, 0 };
        box.right = box.left + side;
        box.bottom = box.top + side;

        if (radio)
        {
            const HBRUSH fill = CreateSolidBrush(t.editBackground);
            const HPEN edge = CreatePen(PS_SOLID, line, hot ? t.focusRing : t.border);
            const HGDIOBJ oldBrush = SelectObject(di->hDC, fill);
            const HGDIOBJ oldPen = SelectObject(di->hDC, edge);
            Ellipse(di->hDC, box.left, box.top, box.right, box.bottom);
            if (on)
            {
                const HBRUSH dot = CreateSolidBrush(t.editText);
                SelectObject(di->hDC, dot);
                const int inset = side / 4 + 1;
                Ellipse(di->hDC, box.left + inset, box.top + inset, box.right - inset, box.bottom - inset);
                SelectObject(di->hDC, fill);
                DeleteObject(dot);
            }
            SelectObject(di->hDC, oldBrush);
            SelectObject(di->hDC, oldPen);
            DeleteObject(fill);
            DeleteObject(edge);
        }
        else
        {
            FillSolid(di->hDC, box, t.editBackground);
            FrameThick(di->hDC, box, hot ? t.focusRing : t.border, line);
            if (on)
            {
                const HPEN pen = CreatePen(PS_SOLID, line * 2, t.editText);
                const HGDIOBJ oldPen = SelectObject(di->hDC, pen);
                const int w = box.right - box.left;
                const POINT pts[3] = {
                    { box.left + w / 4, box.top + w / 2 },
                    { box.left + w / 2 - line, box.bottom - w / 3 },
                    { box.right - w / 5, box.top + w / 4 }
                };
                Polyline(di->hDC, pts, 3);
                SelectObject(di->hDC, oldPen);
                DeleteObject(pen);
            }
        }

        RECT label = rc;
        label.left = box.right + Px(6, dd->dpi);
        DrawText(dd, di->hDC, di->hwndItem, label, t.text, DT_LEFT);
        if (focused)
        {
            RECT ring = rc;
            InflateRect(&ring, -line, -line);
            FrameThick(di->hDC, ring, t.focusRing, line);
        }
    }

    /** One of Illustrator's own icons, as the SVG text in its UserInterface.aip:
        the ones its dialogs show, read from the module Illustrator has loaded,
        or from the install's copy outside Illustrator, so none of Adobe's
        artwork is copied into this plugin. Empty when it is not there. */
    std::string HostIcon(const std::wstring& supportFiles, const wchar_t* name)
    {
        HMODULE module = GetModuleHandleW(L"UserInterface.aip");
        bool opened = false;
        const std::wstring folder = module == nullptr ? SupportFiles(supportFiles) : std::wstring();
        if (module == nullptr && !folder.empty())
        {
            const std::wstring library = folder + L"\\Required\\Plug-ins\\UserInterface.aip";
            module = LoadLibraryExW(library.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
            opened = module != nullptr;
        }
        std::string svg;
        const HRSRC found = module != nullptr ? FindResourceW(module, name, L"SVG") : nullptr;
        const HGLOBAL loaded = found != nullptr ? LoadResource(module, found) : nullptr;
        const void* bytes = loaded != nullptr ? LockResource(loaded) : nullptr;
        if (bytes != nullptr) svg.assign(static_cast<const char*>(bytes), SizeofResource(module, found));
        if (opened) FreeLibrary(module);
        return svg;
    }

    /** Draws an icon from its SVG text into `box`, in one color, on `back`.
        Illustrator's icons style their shapes from a stylesheet, which
        Direct2D does not read, so the rule it sets becomes an attribute and
        the color is given on the root. False when it could not draw. */
    bool DrawIcon(HDC dc, const RECT& box, std::string svg, COLORREF ink, COLORREF back)
    {
        if (svg.empty()) return false;
        const size_t styleStart = svg.find("<style");
        const size_t styleEnd = svg.find("</style>");
        if (styleStart != std::string::npos && styleEnd != std::string::npos && styleEnd > styleStart)
            svg.erase(styleStart, styleEnd + 8 - styleStart);
        const std::string shape = "class=\"fill\"";
        const std::string rule = "fill-rule=\"evenodd\"";
        for (size_t at = svg.find(shape); at != std::string::npos; at = svg.find(shape, at + rule.size()))
            svg.replace(at, shape.size(), rule);
        const size_t root = svg.find("<svg");
        if (root == std::string::npos) return false;
        // The icon's own size, 36 for an 18 pixel icon drawn at twice the
        // size, would be taken literally and cropped; without it the view box
        // fills the box it is drawn in.
        for (const char* attribute : { " width=\"", " height=\"" })
        {
            const size_t rootEnd = svg.find('>', root);
            const size_t at = svg.find(attribute, root);
            const size_t close = at != std::string::npos ? svg.find('"', at + std::strlen(attribute)) : std::string::npos;
            if (at < rootEnd && close != std::string::npos) svg.erase(at, close + 1 - at);
        }
        char color[32];
        wsprintfA(color, " fill=\"#%02x%02x%02x\"", GetRValue(ink), GetGValue(ink), GetBValue(ink));
        svg.insert(root + 4, color);

        return WithDirect2D(dc, box, back, [&](ID2D1DCRenderTarget* target) {
            ID2D1DeviceContext5* context = nullptr;
            bool ok = false;
            IStream* const stream = SHCreateMemStream(reinterpret_cast<const BYTE*>(svg.data()), static_cast<UINT>(svg.size()));
            if (stream != nullptr && SUCCEEDED(target->QueryInterface(&context)))
            {
                ID2D1SvgDocument* document = nullptr;
                const D2D1_SIZE_F size = { static_cast<FLOAT>(box.right - box.left), static_cast<FLOAT>(box.bottom - box.top) };
                if (SUCCEEDED(context->CreateSvgDocument(stream, size, &document)))
                {
                    context->DrawSvgDocument(document);
                    document->Release();
                    ok = true;
                }
                context->Release();
            }
            if (stream != nullptr) stream->Release();
            return ok;
        });
    }

    /** The link toggle, drawn as Illustrator draws the one that links bleed
        values in Document Setup: its own broken-link icon when off, and its
        link icon on a pressed face when on; then the label. Two chain links of
        this plugin's own stand in when Illustrator's icons cannot be read. */
    void DrawLink(DialogData* dd, const DRAWITEMSTRUCT* di, bool on)
    {
        const CornerDialogColors& t = dd->theme;
        const bool focused = (di->itemState & ODS_FOCUS) != 0;
        const bool hot = dd->hot == static_cast<int>(di->CtlID);
        RECT rc = di->rcItem;
        FillSolid(di->hDC, rc, t.background);
        const int line = Hairline(dd->dpi);

        const int side = rc.bottom - rc.top;
        const int left = rc.left;
        RECT face = { left, rc.top, left + side, rc.bottom };
        const COLORREF faceColor = on ? t.controlPressed : (hot ? t.controlHot : t.background);
        FillSolid(di->hDC, face, faceColor);
        const int icon = Px(18, dd->dpi);
        RECT iconBox = { left + (side - icon) / 2, rc.top + (side - icon) / 2, 0, 0 };
        iconBox.right = iconBox.left + icon;
        iconBox.bottom = iconBox.top + icon;
        // Illustrator draws its icons at 65 percent of the text color.
        const COLORREF iconInk = Mix(hot || on ? t.editText : t.text, faceColor, 65);
        if (!DrawIcon(di->hDC, iconBox, on ? dd->linkIcon : dd->unlinkIcon, iconInk, faceColor))
        {
            const int cx = left + side / 2, cy = (rc.top + rc.bottom) / 2;
            const int w = Px(7, dd->dpi), linkHeight = Px(9, dd->dpi), reach = Px(2, dd->dpi);
            // Joined: each link reaches past the middle into the other. Apart:
            // a gap between them.
            const int topBottom = on ? cy + reach : cy - reach - 1;
            const int bottomTop = on ? cy - reach : cy + reach + 1;
            const HPEN pen = CreatePen(PS_SOLID, line * 2, iconInk);
            const HGDIOBJ oldPen = SelectObject(di->hDC, pen);
            const HGDIOBJ oldBrush = SelectObject(di->hDC, GetStockObject(HOLLOW_BRUSH));
            const int round = Px(5, dd->dpi);
            RoundRect(di->hDC, cx - w / 2, topBottom - linkHeight, cx + w / 2 + 1, topBottom, round, round);
            RoundRect(di->hDC, cx - w / 2, bottomTop, cx + w / 2 + 1, bottomTop + linkHeight, round, round);
            SelectObject(di->hDC, oldBrush);
            SelectObject(di->hDC, oldPen);
            DeleteObject(pen);
        }

        RECT label = rc;
        label.left = left + side + Px(6, dd->dpi);
        DrawText(dd, di->hDC, di->hwndItem, label, t.text, DT_LEFT);
        if (focused)
        {
            RECT ring = rc;
            InflateRect(&ring, -line, -line);
            FrameThick(di->hDC, ring, t.focusRing, line);
        }
    }

    HWND Make(HWND parent, HINSTANCE inst, const wchar_t* cls, const wchar_t* text, DWORD style,
              int x, int y, int w, int h, int id, int dpi)
    {
        return CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style,
                               Px(x, dpi), Px(y, dpi), Px(w, dpi), Px(h, dpi), parent,
                               id ? ControlId(id) : nullptr, inst, nullptr);
    }

    LRESULT CALLBACK DialogProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp)
    {
        DialogData* dd = reinterpret_cast<DialogData*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        switch (msg)
        {
            case WM_CREATE:
            {
                const CREATESTRUCTW* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
                dd = static_cast<DialogData*>(cs->lpCreateParams);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(dd));
                const HINSTANCE inst = cs->hInstance;
                dd->dpi = DpiOf(hwnd);
                const int dpi = dd->dpi;
                dd->theme = SystemColorsUnlessSet(dd->state->colors);
                dd->backBrush = CreateSolidBrush(dd->theme.background);
                dd->editBrush = CreateSolidBrush(dd->theme.editBackground);
                if (dd->theme.dark) ApplyDarkTitleBar(hwnd);

                // The corners where they sit: top row above bottom row.
                for (int corner = 0; corner < 4; ++corner)
                {
                    const int x = kMargin + (corner % 2) * (kBlockWidth + kBlockGap);
                    const int y = kMargin + (corner / 2) * kRowHeight;
                    Make(hwnd, inst, L"STATIC", kCornerNames[corner], SS_LEFT, x, y, kBlockWidth, 18, 0, dpi);
                    for (int axis = 0; axis < 2; ++axis)
                    {
                        const int k = corner * 2 + axis;
                        const int ax = x + axis * (kAxisLabelWidth + kEditWidth + kAxisGap);
                        dd->axisLabels[k] = Make(hwnd, inst, L"STATIC", L"", SS_LEFT | SS_CENTERIMAGE,
                                                 ax, y + 22, kAxisLabelWidth, kEditHeight, kIdAxisLabelBase + k, dpi);
                        dd->edits[k] = Make(hwnd, inst, L"EDIT", L"", WS_TABSTOP | ES_RIGHT | ES_AUTOHSCROLL,
                                            ax + kAxisLabelWidth, y + 22, kEditWidth, kEditHeight, kIdEditBase + k, dpi);
                    }
                }
                Make(hwnd, inst, L"BUTTON", L"Position", WS_TABSTOP | BS_OWNERDRAW,
                     kMargin, kModeTop, 96, 22, kIdPosition, dpi);
                Make(hwnd, inst, L"BUTTON", L"Offset from the undistorted corner", WS_TABSTOP | BS_OWNERDRAW,
                     kMargin + 104, kModeTop, 260, 22, kIdOffset, dpi);
                Make(hwnd, inst, L"BUTTON", L"Preview", WS_TABSTOP | BS_OWNERDRAW,
                     kMargin, kButtonsTop, 96, kButtonHeight, kIdPreview, dpi);
                const int right = kClientWidth - kMargin;
                // With the mode buttons, because it changes what a typed value
                // does, and labeled, because a chain alone among eight fields
                // read as belonging to whichever label it sat next to.
                Make(hwnd, inst, L"BUTTON", L"Link edges", WS_TABSTOP | BS_OWNERDRAW,
                     right - kLinkWidth, kModeTop, kLinkWidth, 22, kIdLink, dpi);
                dd->linkIcon = HostIcon(dd->state->supportFiles, L"S_LINK_MD_N_AT_2X");
                dd->unlinkIcon = HostIcon(dd->state->supportFiles, L"S_UNLINK_MD_N_AT_2X");
                Make(hwnd, inst, L"BUTTON", L"Undo", WS_TABSTOP | BS_OWNERDRAW,
                     right - kButtonWidth * 3 - kButtonGap * 2, kButtonsTop, kButtonWidth, kButtonHeight, kIdUndo, dpi);
                Make(hwnd, inst, L"BUTTON", L"Cancel", WS_TABSTOP | BS_OWNERDRAW,
                     right - kButtonWidth * 2 - kButtonGap, kButtonsTop, kButtonWidth, kButtonHeight, IDCANCEL, dpi);
                Make(hwnd, inst, L"BUTTON", L"OK", WS_TABSTOP | BS_OWNERDRAW,
                     right - kButtonWidth, kButtonsTop, kButtonWidth, kButtonHeight, IDOK, dpi);

                dd->font = MakeUiFont(dpi, dd->state->supportFiles);
                if (dd->font != nullptr)
                    EnumChildWindows(hwnd, [](HWND child, LPARAM font) -> BOOL {
                        SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(font), TRUE);
                        return TRUE;
                    }, reinterpret_cast<LPARAM>(dd->font));

                for (int k = 0; k < 8; ++k)
                    SetWindowSubclass(dd->edits[k], EditSubclassProc, static_cast<UINT_PTR>(kIdEditBase + k), reinterpret_cast<DWORD_PTR>(dd));
                for (int id : { kIdPosition, kIdOffset, kIdPreview, kIdLink, kIdUndo, static_cast<int>(IDCANCEL), static_cast<int>(IDOK) })
                    SetWindowSubclass(GetDlgItem(hwnd, id), HoverSubclassProc, static_cast<UINT_PTR>(id), reinterpret_cast<DWORD_PTR>(dd));

                dd->tooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, nullptr, WS_POPUP | TTS_ALWAYSTIP | TTS_NOPREFIX,
                                              CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, hwnd, nullptr, inst, nullptr);
                if (dd->tooltip != nullptr)
                {
                    const struct { int id; const wchar_t* text; } tips[] = {
                        { kIdPosition, L"Each field is where the corner is on Illustrator's rulers." },
                        { kIdOffset, L"Each field is how far the corner is from where it sits with no distortion." },
                        { kIdLink, L"The other corner of the same edge takes the mirror image of each X or Y offset, so the edge stays centered." },
                    };
                    for (const auto& entry : tips)
                    {
                        TOOLINFOW tip;
                        ZeroMemory(&tip, sizeof(tip));
                        tip.cbSize = sizeof(tip);
                        tip.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
                        tip.hwnd = hwnd;
                        tip.uId = reinterpret_cast<UINT_PTR>(GetDlgItem(hwnd, entry.id));
                        tip.lpszText = const_cast<wchar_t*>(entry.text);
                        SendMessageW(dd->tooltip, TTM_ADDTOOLW, 0, reinterpret_cast<LPARAM>(&tip));
                    }
                    SendMessageW(dd->tooltip, TTM_SETMAXTIPWIDTH, 0, Px(320, dpi));
                    if (dd->font != nullptr) SendMessageW(dd->tooltip, WM_SETFONT, reinterpret_cast<WPARAM>(dd->font), FALSE);
                }

                ShowAll(dd);
                return 0;
            }

            case WM_ERASEBKGND:
                if (dd != nullptr && dd->backBrush != nullptr)
                {
                    RECT rc;
                    GetClientRect(hwnd, &rc);
                    FillRect(reinterpret_cast<HDC>(wp), &rc, dd->backBrush);
                    return 1;
                }
                break;

            case WM_PAINT:
                // The fields' borders, in the host's line color, drawn on the
                // dialog's face around each field.
                if (dd != nullptr)
                {
                    PAINTSTRUCT ps;
                    const HDC dc = BeginPaint(hwnd, &ps);
                    const int line = Hairline(dd->dpi);
                    for (HWND field : dd->edits)
                    {
                        if (field == nullptr) continue;
                        RECT rc;
                        GetWindowRect(field, &rc);
                        MapWindowPoints(nullptr, hwnd, reinterpret_cast<POINT*>(&rc), 2);
                        InflateRect(&rc, line, line);
                        FrameThick(dc, rc, GetFocus() == field ? dd->theme.focusRing : dd->theme.border, line);
                    }
                    EndPaint(hwnd, &ps);
                    return 0;
                }
                break;

            case WM_CTLCOLORSTATIC:
                if (dd != nullptr && dd->backBrush != nullptr)
                {
                    SetBkMode(reinterpret_cast<HDC>(wp), TRANSPARENT);
                    SetTextColor(reinterpret_cast<HDC>(wp), dd->theme.text);
                    SetBkColor(reinterpret_cast<HDC>(wp), dd->theme.background);
                    return reinterpret_cast<LRESULT>(dd->backBrush);
                }
                break;

            case WM_CTLCOLOREDIT:
                if (dd != nullptr && dd->editBrush != nullptr)
                {
                    SetTextColor(reinterpret_cast<HDC>(wp), dd->theme.editText);
                    SetBkColor(reinterpret_cast<HDC>(wp), dd->theme.editBackground);
                    return reinterpret_cast<LRESULT>(dd->editBrush);
                }
                break;

            case WM_DRAWITEM:
                if (dd != nullptr)
                {
                    const DRAWITEMSTRUCT* di = reinterpret_cast<const DRAWITEMSTRUCT*>(lp);
                    if (di->CtlType == ODT_BUTTON)
                    {
                        if (di->CtlID == kIdPreview) DrawToggle(dd, di, false, dd->state->preview);
                        else if (di->CtlID == kIdLink) DrawLink(dd, di, dd->state->linked);
                        else if (di->CtlID == kIdPosition) DrawToggle(dd, di, true, !dd->state->offsets);
                        else if (di->CtlID == kIdOffset) DrawToggle(dd, di, true, dd->state->offsets);
                        else DrawPushButton(dd, di);
                        return TRUE;
                    }
                }
                break;

            case WM_COMMAND:
            {
                if (dd == nullptr) break;
                const int id = LOWORD(wp);
                if (id >= kIdEditBase && id < kIdEditBase + 8)
                {
                    if (HIWORD(wp) == EN_KILLFOCUS) { CommitField(dd, id - kIdEditBase); InvalidateRect(hwnd, nullptr, TRUE); }
                    else if (HIWORD(wp) == EN_SETFOCUS) InvalidateRect(hwnd, nullptr, TRUE);
                    return 0;
                }
                switch (id)
                {
                    case kIdPosition:
                    case kIdOffset:
                    {
                        const int focused = FieldOf(GetFocus(), dd);
                        if (focused >= 0) CommitField(dd, focused);
                        dd->state->offsets = (id == kIdOffset);
                        ShowAll(dd);
                        return 0;
                    }
                    case kIdPreview:
                        dd->state->preview = !dd->state->preview;
                        InvalidateRect(GetDlgItem(hwnd, kIdPreview), nullptr, TRUE);
                        Republish(dd);
                        return 0;
                    case kIdLink:
                        dd->state->linked = !dd->state->linked;
                        InvalidateRect(GetDlgItem(hwnd, kIdLink), nullptr, TRUE);
                        return 0;
                    case kIdUndo:
                        // With Alt held, Undo reads Reset, and puts the fields
                        // back to what they were when the dialog opened, the
                        // way Adobe's dialogs reset. Without, every corner goes
                        // back where it is with no distortion. Either way the
                        // dialog stays open.
                        if (dd->altReset && reinterpret_cast<HWND>(lp) == GetDlgItem(hwnd, kIdUndo))
                            dd->current = dd->state->start;
                        else
                            dd->current = fdmath::RectQuad(dd->state->bounds);
                        ShowAll(dd);
                        Republish(dd);
                        return 0;
                    case IDOK:
                    {
                        for (int k = 0; k < 8; ++k) CommitField(dd, k);
                        dd->committed = true;
                        DestroyWindow(hwnd);
                        return 0;
                    }
                    case IDCANCEL:
                        dd->committed = false;
                        DestroyWindow(hwnd);
                        return 0;
                    default:
                        break;
                }
                break;
            }

            case WM_ACTIVATE:
                // Alt held and then Alt+Tab to another window: the key-up goes
                // there, so the dialog would keep reading Reset.
                if (dd != nullptr && LOWORD(wp) == WA_INACTIVE && dd->altReset)
                {
                    dd->altReset = false;
                    const HWND undo = GetDlgItem(hwnd, kIdUndo);
                    SetWindowTextW(undo, L"Undo");
                    InvalidateRect(undo, nullptr, TRUE);
                }
                break;

            case WM_CLOSE:
                if (dd) dd->committed = false;
                DestroyWindow(hwnd);
                return 0;

            case WM_DESTROY:
                if (dd) dd->finished = true;
                // Wake the modal loop without posting WM_QUIT, which belongs to
                // the application and not to one dialog.
                PostMessageW(nullptr, WM_NULL, 0, 0);
                return 0;

            default:
                break;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }

    HINSTANCE OwnInstance()
    {
        HMODULE mod = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&OwnInstance), &mod);
        return reinterpret_cast<HINSTANCE>(mod);
    }
}

bool RunCornerDialog(CornerDialogHost& host, CornerDialogState& state)
{
    const HINSTANCE inst = OwnInstance();
    INITCOMMONCONTROLSEX icc = { sizeof(icc), ICC_STANDARD_CLASSES };
    InitCommonControlsEx(&icc);

    if (!gClassRegistered)
    {
        WNDCLASSEXW wc;
        ZeroMemory(&wc, sizeof(wc));
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = DialogProc;
        wc.hInstance = inst;
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
        wc.lpszClassName = kClassName;
        if (!RegisterClassExW(&wc)) return false;
        gClassRegistered = true;
        gClassInstance = inst;
    }

    const HWND parent = static_cast<HWND>(state.owner);

    DialogData dd;
    dd.host = &host;
    dd.state = &state;
    dd.current = state.start;
    // The document already shows the starting quad, so nothing is written
    // just because the dialog opened.
    dd.previewed = state.start;
    dd.previewShowsCurrent = true;

    const int dpi = DpiOf(parent);
    RECT rc = { 0, 0, Px(kClientWidth, dpi), Px(kClientHeight, dpi) };
    AdjustWindowRectEx(&rc, WS_CAPTION | WS_SYSMENU, FALSE, WS_EX_DLGMODALFRAME);
    const POINT origin = DialogPlacement::Origin(parent, rc.right - rc.left, rc.bottom - rc.top);

    const DWORD exStyle = WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT | (state.activate ? 0 : WS_EX_NOACTIVATE);
    const HWND hwnd = CreateWindowExW(exStyle, kClassName, kTitle, WS_POPUPWINDOW | WS_CAPTION,
                                      origin.x, origin.y, rc.right - rc.left, rc.bottom - rc.top,
                                      parent, nullptr, inst, &dd);
    if (hwnd == nullptr) return false;
    ShowWindow(hwnd, state.activate ? SW_SHOW : SW_SHOWNOACTIVATE);

    if (parent) EnableWindow(parent, FALSE);
    const int focus = (state.focusCorner >= 0 && state.focusCorner < 4 ? state.focusCorner : 0) * 2;
    if (state.activate)
    {
        SetFocus(dd.edits[focus]);
        SendMessageW(dd.edits[focus], EM_SETSEL, 0, -1);
    }

    MSG msg;
    while (!dd.finished)
    {
        if (!GetMessageW(&msg, nullptr, 0, 0))
        {
            // The application is quitting: put the message back for its own
            // loop and close as a cancel.
            PostQuitMessage(static_cast<int>(msg.wParam));
            dd.committed = false;
            if (IsWindow(hwnd)) DestroyWindow(hwnd);
            break;
        }
        if (dd.finished) break;

        // Alt turns Undo into Reset while it is held. Its key messages are not
        // passed on: on their own they would put the window's system menu into
        // keyboard mode.
        if ((msg.message == WM_SYSKEYDOWN || msg.message == WM_SYSKEYUP || msg.message == WM_KEYUP) && msg.wParam == VK_MENU)
        {
            const bool held = msg.message == WM_SYSKEYDOWN;
            if (held != dd.altReset)
            {
                dd.altReset = held;
                const HWND undo = GetDlgItem(hwnd, kIdUndo);
                SetWindowTextW(undo, held ? L"Reset" : L"Undo");
                InvalidateRect(undo, nullptr, TRUE);
            }
            continue;
        }

        const int field = FieldOf(msg.hwnd, &dd);
        // IsDialogMessage would take the arrows for moving between controls.
        const bool nudge = msg.message == WM_KEYDOWN && (msg.wParam == VK_UP || msg.wParam == VK_DOWN) && field >= 0;

        // Enter: a focused push button presses itself; anywhere else it is OK,
        // after the field being typed in has been taken.
        if (msg.message == WM_KEYDOWN && msg.wParam == VK_RETURN)
        {
            const HWND focused = GetFocus();
            const int id = focused != nullptr ? GetDlgCtrlID(focused) : 0;
            const bool onButton = id == kIdUndo || id == IDCANCEL || id == IDOK || id == kIdPreview ||
                                  id == kIdPosition || id == kIdOffset || id == kIdLink;
            SendMessageW(hwnd, WM_COMMAND, MAKEWPARAM(onButton ? id : IDOK, BN_CLICKED),
                         reinterpret_cast<LPARAM>(onButton ? focused : nullptr));
            continue;
        }

        if (nudge || !IsDialogMessageW(hwnd, &msg))
        {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }

    if (dd.font != nullptr) DeleteObject(dd.font);
    if (dd.backBrush != nullptr) DeleteObject(dd.backBrush);
    if (dd.editBrush != nullptr) DeleteObject(dd.editBrush);
    if (parent)
    {
        EnableWindow(parent, TRUE);
        if (state.activate) SetForegroundWindow(parent);
    }

    state.result = dd.current;
    return dd.committed;
}

void ShutdownCornerDialog()
{
    if (gHostFont != nullptr)
    {
        RemoveFontMemResourceEx(gHostFont);
        gHostFont = nullptr;
    }
    if (!gClassRegistered) return;
    UnregisterClassW(kClassName, gClassInstance);
    gClassRegistered = false;
    gClassInstance = nullptr;
}

#else // !WIN_ENV

bool RunCornerDialog(CornerDialogHost&, CornerDialogState&) { return false; }
void ShutdownCornerDialog() {}

#endif
