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

//  DistortEditor.cpp -- see DistortEditor.h.

#include "IllustratorSDK.h"
#include "DistortEditor.h"
#include "FDPSuites.h"
#include "FDPID.h"
#include "Introspect.h"
#include "CornerDialog.h"
#include "FDPTheme.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <sstream>

#ifdef WIN_ENV
#include <windows.h>
#endif

namespace
{
    /** Half the side of a corner handle, in view pixels. */
    constexpr int kHandleRadius = 4;
    /** How close the pointer has to be to a handle to take it, in view pixels. */
    constexpr double kHitRadius = 7.0;

    AIRealPoint ToAI(fdmath::Pt p)
    {
        AIRealPoint r;
        r.h = static_cast<AIReal>(p.h);
        r.v = static_cast<AIReal>(p.v);
        return r;
    }

    fdmath::Pt FromAI(const AIRealPoint& p) { return fdmath::Make(p.h, p.v); }

    /** Artwork to view coordinates, in the view given, or in the current view when
        none is. Drawing passes the view it was asked to draw into: the
        current view can belong to another document, or to one being closed. */
    bool ToView(fdmath::Pt artwork, AIPoint* out, AIDocumentViewHandle view = nullptr)
    {
        const AIRealPoint a = ToAI(artwork);
        return sAIDocumentView->ArtworkPointToViewPoint(view, &a, out) == kNoErr;
    }

    AIRGBColor Rgb(int r, int g, int b)
    {
        AIRGBColor c;
        c.red = static_cast<ai::uint16>(r * 257);
        c.green = static_cast<ai::uint16>(g * 257);
        c.blue = static_cast<ai::uint16>(b * 257);
        return c;
    }

    std::string Num(double v)
    {
        std::ostringstream o;
        o.precision(12);
        o << v;
        return o.str();
    }

}

std::string DistortEditor::ModeName(Mode mode)
{
    switch (mode)
    {
        case Mode::kAxis:       return "axis";
        case Mode::kSymmetric:  return "symmetric";
        case Mode::kConverging: return "converging";
        default:                return "free";
    }
}

bool DistortEditor::ModeFromName(const std::string& name, Mode* mode)
{
    for (Mode m : { Mode::kFree, Mode::kAxis, Mode::kSymmetric, Mode::kConverging })
        if (name == ModeName(m)) { *mode = m; return true; }
    return false;
}

// ---- arrow keys ---------------------------------------------------------------
//
// Illustrator sends a tool no key messages (only [ and ]), and an arrow key
// with any art selected nudges the art. So while this tool is active, a
// message hook on Illustrator's own UI thread -- in this process, on this
// thread, nothing injected anywhere -- looks at key presses as Illustrator
// takes them from its queue. With a corner selected and the keyboard in a
// document window, an arrow moves that corner instead, and the key is not
// passed on. With no corner selected, arrows do what they always do: the art
// moves, and its distortion with it.

namespace
{
#ifdef WIN_ENV
    HHOOK gKeyHook = nullptr;
    DistortEditor* gKeyEditor = nullptr;

    bool InDocumentWindow(HWND hwnd)
    {
        for (HWND h = hwnd; h != nullptr; h = GetParent(h))
        {
            wchar_t cls[64] = { 0 };
            GetClassNameW(h, cls, 64);
            if (wcscmp(cls, L"OWL.Document") == 0) return true;
        }
        return false;
    }

    LRESULT CALLBACK KeyMessageHook(int code, WPARAM removal, LPARAM lp)
    {
        MSG* msg = reinterpret_cast<MSG*>(lp);
        if (code == HC_ACTION && removal == PM_REMOVE && msg != nullptr && gKeyEditor != nullptr &&
            msg->message == WM_KEYDOWN &&
            (msg->wParam == VK_LEFT || msg->wParam == VK_RIGHT || msg->wParam == VK_UP || msg->wParam == VK_DOWN) &&
            GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_MENU) >= 0 && InDocumentWindow(msg->hwnd))
        {
            const int dh = msg->wParam == VK_LEFT ? -1 : (msg->wParam == VK_RIGHT ? 1 : 0);
            const int dv = msg->wParam == VK_DOWN ? -1 : (msg->wParam == VK_UP ? 1 : 0);
            const std::string said = gKeyEditor->Nudge(dh, dv, GetKeyState(VK_SHIFT) < 0);
            // Taken: Illustrator must not also nudge the art.
            if (said.rfind("moved", 0) == 0) msg->message = WM_NULL;
        }
        return CallNextHookEx(gKeyHook, code, removal, lp);
    }
#endif

    /** Illustrator's keyboard increment, from its own preference, in points;
        1 pt, Illustrator's default, when the preference cannot be read. */
    double KeyboardIncrement()
    {
        double value = 0.0;
        if (sAIPreference->GetRealPreference(nullptr, "cursorKeyLength", &value) == kNoErr && value > 0.0) return value;
        return 1.0;
    }
}

void DistortEditor::InstallKeyHook()
{
#ifdef WIN_ENV
    gKeyEditor = this;
    if (gKeyHook == nullptr) gKeyHook = SetWindowsHookExW(WH_GETMESSAGE, KeyMessageHook, nullptr, GetCurrentThreadId());
#endif
}

void DistortEditor::RemoveKeyHook()
{
#ifdef WIN_ENV
    if (gKeyHook != nullptr) UnhookWindowsHookEx(gKeyHook);
    gKeyHook = nullptr;
    gKeyEditor = nullptr;
#endif
}

void DistortEditor::Shutdown()
{
    RemoveKeyHook();
}

std::string DistortEditor::Nudge(int dh, int dv, bool large)
{
    if (!fActive || fActiveCorner < 0 || fDragCorner >= 0 || fNumericOpen || fBusy) return "not taken\n";
    // The hook runs between Illustrator's own messages, where no plugin
    // context is set up. Pushing one makes everything below one undo step.
    AIAppContextHandle context = nullptr;
    const bool pushed = fPlugin != nullptr && sAIAppContext->PushAppContext(fPlugin, &context) == kNoErr;
    std::ostringstream o;
    if (!Retarget(true))
    {
        o << "not taken: " << fTarget.why;
    }
    else if (fActiveCorner < 0)
    {
        // Looking at the selection again found another object.
        o << "not taken: no corner of this object is selected";
    }
    else
    {
        const double step = KeyboardIncrement() * (large ? 10.0 : 1.0);
        fdmath::Quad next = fTarget.quad;
        next.c[fActiveCorner] = fdmath::Add(next.c[fActiveCorner], fdmath::Make(dh * step, dv * step));
        std::string report;
        fd::Location at;
        const ASErr err = WriteTarget(next, &report, &at);
        if (err)
        {
            o << "not taken: the write failed (" << err << ")";
        }
        else
        {
            KeepWrite(at);
            sAIUndo->SetUndoTextUS(ai::UnicodeString("Undo Free Distort"), ai::UnicodeString("Redo Free Distort"));
            fTarget.quad = next;
            AIArtStyleHandle written = nullptr;
            sAIArtStyle->GetArtStyle(fTarget.art, &written);
            fTarget.styleAtMeasure = written;
            fd::Read(fTarget.art, fTarget.at, &fTarget.stored);
            ++fNudges;
            o << "moved corner " << fActiveCorner << " by " << Num(dh * step) << "," << Num(dv * step);
            Invalidate();
            sAIDocument->RedrawDocument();
        }
    }
    if (pushed) sAIAppContext->PopAppContext(context);
    fLastNudge = o.str();
    return fLastNudge + "\n";
}

ASErr DistortEditor::Startup(SPPluginRef self)
{
    fPlugin = self;
    AIAddToolData data;
    data.title = ai::UnicodeString(kFDPToolTitle);
    data.tooltip = ai::UnicodeString(kFDPToolTooltip);
    data.normalIconResID = kFDPToolIconResID;
    data.darkIconResID = kFDPToolIconDarkResID;
    data.iconType = ai::IconType::kSVG;
    data.sameGroupAs = kNoTool;
    data.sameToolsetAs = kNoTool;

    // Illustrator suspends live effects while a tool drags, by default. This
    // tool opts out, though Illustrator still does not repaint the document
    // until the mouse comes up (see PreviewContour).
    const ai::int32 options = kToolWantsToTrackCursorOption | kToolDoesntWantArtStyleExecutionSuspender;
    ASErr err = sAITool->AddTool(self, kFDPToolName, data, options, &fTool);
    if (err) return err;

    err = sAIAnnotator->AddAnnotator(self, kFDPAnnotatorName, &fAnnotator);
    if (err) return err;
    sAIAnnotator->SetAnnotatorActive(fAnnotator, false);

    sAINotifier->AddNotifier(self, kFDPNotifierName, kAIArtSelectionChangedNotifier, &fSelectionChanged);
    sAINotifier->AddNotifier(self, kFDPNotifierName, kAIArtPropertiesChangedNotifier, &fPropertiesChanged);
    sAINotifier->AddNotifier(self, kFDPNotifierName, kAIDocumentChangedNotifier, &fDocumentChanged);
    sAINotifier->AddNotifier(self, kFDPNotifierName, kAIDocumentAboutToCloseNotifier, &fDocumentClosing);
    sAINotifier->AddNotifier(self, kFDPNotifierName, kAIActiveDocumentWindowAboutToBeChangedNotifier, &fWindowChanging);
    return kNoErr;
}

bool DistortEditor::OwnsNotifier(AINotifierHandle notifier) const
{
    return notifier != nullptr &&
           (notifier == fSelectionChanged || notifier == fPropertiesChanged || notifier == fDocumentChanged ||
            notifier == fDocumentClosing || notifier == fWindowChanging);
}

ASErr DistortEditor::Activate()
{
    // Selecting a tool that is already selected sends no select message, and
    // the select message is where the target is found and its input bounds
    // measured -- in that message's own undo context, which matters: measuring
    // in the caller's context would undo whatever the caller just did, such as
    // adding the Free Distort. So an already selected editor is deselected
    // first, by way of Illustrator's Selection tool.
    AIToolHandle current = nullptr;
    if (!sAITool->GetSelectedTool(&current) && current == fTool)
        sAITool->SetSelectedToolByName("Adobe Select Tool");
    return sAITool->SetSelectedTool(fTool);
}

// ---- numeric entry -----------------------------------------------------------

/** What the corners dialog asks of Illustrator: the ruler's coordinates, the
    document's units, and writes to the document that a later write or a
    cancel replaces. Every write goes through fd::Write, so the dialog stores
    exactly what a drag would, and every preview write is undone before the
    next, so the undo history ends up with at most one change. */
class EditorDialogHost : public CornerDialogHost
{
public:
    EditorDialogHost(DistortEditor& editor, const fdmath::Quad& start, AIArtStyleHandle startStyle)
        : fEditor(editor), fStart(start), fStartStyle(startStyle) {}

    fdmath::Pt ToDisplay(fdmath::Pt artwork) override { return DistortEditor::RulerFromArtwork(artwork); }
    fdmath::Pt FromDisplay(fdmath::Pt display) override { return DistortEditor::ArtworkFromRuler(display); }

    std::wstring FormatLength(double points) override { return DistortEditor::FormatLength(points); }
    bool ParseLength(const std::wstring& text, double* points) override { return DistortEditor::ParseLength(text, points); }

    void Preview(const fdmath::Quad* quad) override
    {
        Discard();
        const fdmath::Quad show = quad ? *quad : fStart;
        if (quad != nullptr && !fdmath::Near(*quad, fStart, 0.0))
        {
            std::string report;
            if (fEditor.WriteTarget(*quad, &report, &fWrittenAt) == kNoErr)
            {
                fWrote = true;
                fWritten = *quad;
                AIArtStyleHandle written = nullptr;
                sAIArtStyle->GetArtStyle(fEditor.fTarget.art, &written);
                fEditor.fTarget.styleAtMeasure = written;
            }
        }
        fEditor.fTarget.quad = show;
        fEditor.Invalidate();
        sAIDocument->RedrawDocument();
    }

    /** Takes back the last preview write, if there is one. */
    void Discard()
    {
        if (!fWrote) return;
        sAIUndo->UndoChanges();
        // As for a canceled drag: put the starting style back if UndoChanges
        // left the write in place.
        AIArtStyleHandle now = nullptr;
        sAIArtStyle->GetArtStyle(fEditor.fTarget.art, &now);
        if (fStartStyle != nullptr && now != fStartStyle) sAIArtStyle->SetArtStyle(fEditor.fTarget.art, fStartStyle);
        fWrote = false;
        fEditor.fTarget.styleAtMeasure = fStartStyle;
        fEditor.fTarget.quad = fStart;
    }

    bool Wrote() const { return fWrote; }
    const fdmath::Quad& Written() const { return fWritten; }
    const fd::Location& WrittenAt() const { return fWrittenAt; }

private:
    DistortEditor& fEditor;
    const fdmath::Quad fStart;
    const AIArtStyleHandle fStartStyle;
    bool fWrote = false;
    fdmath::Quad fWritten;
    fd::Location fWrittenAt;
};

namespace
{
    /** Illustrator's ruler as an affine map from artwork coordinates: origin
        and the two axis scales, read from the host's forward conversion of
        three points. The ruler neither rotates nor shears, so this is exact. */
    struct Ruler { double oh, ov, sh, sv; };

    Ruler ReadRuler()
    {
        auto forward = [](double h, double v) {
            AIRealPoint p = { static_cast<AIReal>(h), static_cast<AIReal>(v) };
            if (sAIHardSoft != nullptr)
                sAIHardSoft->ConvertCoordinates(p, kAIDocumentCoordinateSystem, kAICurrentCoordinateSystem, true);
            return fdmath::Make(p.h, p.v);
        };
        const fdmath::Pt o = forward(0.0, 0.0), x = forward(1.0, 0.0), y = forward(0.0, 1.0);
        Ruler r = { o.h, o.v, x.h - o.h, y.v - o.v };
        if (r.sh == 0.0) r.sh = 1.0;
        if (r.sv == 0.0) r.sv = 1.0;
        return r;
    }
}

fdmath::Pt DistortEditor::RulerFromArtwork(fdmath::Pt artwork)
{
    const Ruler r = ReadRuler();
    return fdmath::Make(r.oh + r.sh * artwork.h, r.ov + r.sv * artwork.v);
}

fdmath::Pt DistortEditor::ArtworkFromRuler(fdmath::Pt ruler)
{
    // Not AIHardSoftSuite::ConvertCoordinates in the other direction: with
    // convertForDisplay set it is not the inverse of the forward conversion
    // (measured on 30.7.0: a point shown at y 270 on a 600 pt artboard came
    // back as -870, not 330). Inverting the forward map is exact.
    const Ruler r = ReadRuler();
    return fdmath::Make((ruler.h - r.oh) / r.sh, (ruler.v - r.ov) / r.sv);
}

std::wstring DistortEditor::FormatLength(double points)
{
    ai::UnicodeString s;
    // Four decimals, the most Illustrator's formatter offers. The dialog keeps
    // a field's exact value for as long as its text is not edited.
    if (sAIUser->IUAIRealToStringUnits(static_cast<AIReal>(points), 4, s) != kNoErr) return std::wstring();
    const std::basic_string<ASUnicode> u = s.as_ASUnicode();
    return std::wstring(u.begin(), u.end());
}

namespace
{
    /** The unit the expression evaluator gives its answer in, and so the unit
        it takes a bare number in: the document's ruler unit, the way
        Illustrator's own fields take one. */
    ai::uint32 DocumentExpressionUnit()
    {
        ai::int16 ruler = kUnknownUnits;
        if (sAIDocument == nullptr || sAIDocument->GetDocumentRulerUnits(&ruler) != kNoErr) return kAIPointUnits;
        switch (ruler)
        {
            case kInchesUnits:      return kAIInchUnits;
            case kCentimetersUnits: return kAICentimeterUnits;
            case kPointsUnits:      return kAIPointUnits;
            case kPicasUnits:       return kAIPicaUnits;
            case kMillimetersUnits: return kAIMillimeterUnits;
            case kPixelsUnits:      return kAIPixelUnits;
            case kQUnits:           return kAIQUnits;
            case kFeetInchesUnits:  return kAIFeetInchUnits;
            case kMetersUnits:      return kAIMeterUnits;
            case kYardsUnits:       return kAIYardUnits;
            case kFeetsUnits:       return kAIFeetUnits;
            default:                return kAIPointUnits;
        }
    }

    bool Evaluate(const ai::UnicodeString& text, ai::uint32 unit, double limit, double* value, ai::UnicodeString* shown)
    {
        AIExpressionOptions options;
        options.unit = unit;
        options.minValue = -limit;
        options.maxValue = limit;
        options.oldValue = 0.0;
        options.precision = 12;
        ai::UnicodeString evaluated;
        AIBoolean changed = false;
        AIDouble result = 0.0;
        const AIErr err = sAIUser->EvaluateExpressionWithoutScale(text, options, evaluated, changed, result);
        if (shown != nullptr) *shown = evaluated;
        // "Changed" is how the evaluator says the text was not a number it
        // could take as it stood: it fell back to the old value, or clipped.
        if (err != kNoErr || changed) return false;
        *value = result;
        return true;
    }
}

bool DistortEditor::ParseLength(const std::wstring& text, double* points, std::wstring* evaluatedText)
{
    // Asked in points, the evaluator took a bare "10" as 10 pt even in a
    // document measured in millimeters, where the field beside it showed
    // millimeters and Illustrator's own fields take 10 mm. So it is asked in
    // the document's unit, and the answer converted with the evaluator's own
    // length for that unit: a million points, which keeps every digit a
    // double holds even in yards.
    const std::basic_string<ASUnicode> u(text.begin(), text.end());
    const ai::uint32 unit = DocumentExpressionUnit();
    ai::UnicodeString shown;
    double value = 0.0;
    const bool ok = Evaluate(ai::UnicodeString(u), unit, 1.0e9, &value, &shown);
    if (evaluatedText != nullptr)
    {
        const std::basic_string<ASUnicode> e = shown.as_ASUnicode();
        *evaluatedText = std::wstring(e.begin(), e.end());
    }
    if (!ok) return false;
    double pointsPerUnit = 1.0;
    if (unit != kAIPointUnits)
    {
        double million = 0.0;
        if (!Evaluate(ai::UnicodeString("1000000 pt"), unit, 1.0e12, &million, nullptr) || !(million > 0.0)) return false;
        pointsPerUnit = 1.0e6 / million;
    }
    // A document on a large canvas has a scale, and shows every length
    // multiplied by it; FormatLength's text already is. Artwork coordinates
    // are the shown length divided by it, so the evaluator is asked without
    // the scale and it is taken out here, once.
    AIReal scale = 1.0;
    if (sAIDocument == nullptr || sAIDocument->GetDocumentScale(scale) != kNoErr || !(scale > 0.0)) scale = 1.0;
    const double result = value * pointsPerUnit / static_cast<double>(scale);
    if (!(std::fabs(result) <= 1.0e7)) return false;
    *points = result;
    return true;
}

namespace
{
    const char* const kPreferencePrefix = kFDPPluginName;

    bool ReadBoolPreference(const char* name, bool fallback)
    {
        AIBoolean value = fallback;
        if (sAIPreference->GetBooleanPreference(kPreferencePrefix, name, &value) != kNoErr) return fallback;
        return value != 0;
    }
}

std::string DistortEditor::DialogSettings(const std::string& changes)
{
    static const struct { const char* name; const char* key; bool fallback; } kSettings[] = {
        { "offsets", "NumericOffsets", false },
        { "preview", "NumericPreview", true },
        { "linked", "NumericLinked", false },
    };
    std::ostringstream out;
    for (const auto& s : kSettings)
        out << s.name << "\t" << (ReadBoolPreference(s.key, s.fallback) ? 1 : 0) << "\n";
    size_t start = 0;
    while (start < changes.size())
    {
        const size_t comma = changes.find(',', start);
        const std::string pair = changes.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
        start = comma == std::string::npos ? changes.size() : comma + 1;
        const size_t equals = pair.find('=');
        if (equals == std::string::npos) continue;
        for (const auto& s : kSettings)
            if (pair.compare(0, equals, s.name) == 0 && std::strlen(s.name) == equals)
                sAIPreference->PutBooleanPreference(kPreferencePrefix, s.key, pair.substr(equals + 1) == "1");
    }
    return out.str();
}

std::string DistortEditor::OpenNumeric(int corner, bool activate)
{
    if (fNumericOpen) return "the corners dialog is already open\n";
    if (fDragCorner >= 0) return "a drag is open\n";
    // Measured in this message's own context, before anything is written.
    if (!Retarget(true)) return "no target: " + fTarget.why + "\n";

    CornerDialogState state;
    state.start = fTarget.quad;
    state.bounds = fTarget.inputBounds;
    state.focusCorner = corner >= 0 && corner <= 3 ? corner : (fActiveCorner >= 0 ? fActiveCorner : 0);
    state.offsets = ReadBoolPreference("NumericOffsets", false);
    state.preview = ReadBoolPreference("NumericPreview", true);
    state.linked = ReadBoolPreference("NumericLinked", false);
    state.activate = activate;
    AIWindowRef appWindow = nullptr;
    if (!sAIAppContext->GetPlatformAppWindow(&appWindow)) state.owner = appWindow;
#ifdef WIN_ENV
    const fdptheme::Theme theme = fdptheme::Read();
    if (theme.fromHost)
    {
        state.colors.set = true;
        state.colors.dark = theme.dark;
        state.colors.background = theme.background;
        state.colors.text = theme.text;
        state.colors.editText = theme.editText;
        state.colors.editBackground = theme.editBackground;
        state.colors.border = theme.border;
        state.colors.focusRing = theme.focusRing;
        state.colors.control = theme.control;
        state.colors.controlHot = theme.controlHot;
        state.colors.controlPressed = theme.controlPressed;
    }
#endif

    // The outline shows where Adobe will draw while the fields change, from
    // the same capture a drag uses.
    AIArtStyleHandle style = nullptr;
    sAIArtStyle->GetArtStyle(fTarget.art, &style);
    if (!fPreviewSource.empty() && fPreviewSourceArt == fTarget.art && fPreviewSourceStyle == style &&
        fdmath::Near(fPreviewSourceQuad, fTarget.quad, 1e-9))
        fPreview = fPreviewSource;
    else
        CapturePreview(fTarget.quad, &fPreview, &fPreviewNote);

    EditorDialogHost host(*this, state.start, fTarget.styleAtMeasure);
    fNumericOpen = true;
    Invalidate();
    const bool ok = RunCornerDialog(host, state);
    fNumericOpen = false;

    std::ostringstream o;
    if (ok && !fdmath::Near(state.result, state.start, 0.0))
    {
        if (!host.Wrote() || !fdmath::Near(host.Written(), state.result, 0.0)) host.Preview(&state.result);
        if (host.Wrote()) KeepWrite(host.WrittenAt());
        sAIUndo->SetUndoTextUS(ai::UnicodeString("Undo Free Distort"), ai::UnicodeString("Redo Free Distort"));
        fd::Read(fTarget.art, fTarget.at, &fTarget.stored);
        o << "committed " << fd::Describe(state.result);
    }
    else
    {
        host.Discard();
        fTarget.quad = state.start;
        o << (ok ? "OK with nothing changed" : "canceled");
    }
    sAIPreference->PutBooleanPreference(kPreferencePrefix, "NumericOffsets", state.offsets);
    sAIPreference->PutBooleanPreference(kPreferencePrefix, "NumericPreview", state.preview);
    sAIPreference->PutBooleanPreference(kPreferencePrefix, "NumericLinked", state.linked);
    fPreview.clear();
    Invalidate();
    sAIDocument->RedrawDocument();
    fLastNumeric = o.str();
    return fLastNumeric + "\n";
}

ASErr DistortEditor::EditTool()
{
    // A double-click that opened nothing looked, to the person making it,
    // exactly like a double-click Illustrator never delivered.
    fLastExplanation.clear();
    const std::string said = OpenNumeric(fActiveCorner, true);
    if (said.rfind("no target: ", 0) == 0) Explain(fTarget.why);
    return kNoErr;
}

bool DistortEditor::CanEdit(std::string* why) const
{
    if (!fTarget.valid && why != nullptr) *why = fTarget.why;
    return fTarget.valid;
}

std::string DistortEditor::ExplanationFor(const std::string& why)
{
    // What cannot be edited, and what to do about it when there is something
    // to do; nothing more. The reason kept for the status can say more.
    // Reading the appearance, the effect, or the input bounds fails only if
    // Illustrator's own calls fail on an effect found a moment before, so
    // those three share one message.
    static const struct { const char* why; const char* said; } kSaid[] = {
        { "nothing is selected", "FreeDistort+ cannot edit without a selection. Select one object." },
        { "more than one object is selected", "FreeDistort+ cannot edit multiple objects at once. Select only one object." },
        { "Free Distort does not change raster images", "FreeDistort+ cannot edit raster images. Free Distort leaves them unchanged." },
        { "Free Distort does not change linked files", "FreeDistort+ cannot edit a linked file. Free Distort leaves it unchanged." },
        { "the input art has no area to distort", "FreeDistort+ cannot edit an object with no width or height, such as a straight line." },
        { "this Free Distort's stored source has no width or no height",
          "FreeDistort+ cannot edit this Free Distort, because its stored source has no width or height. Double-click it in the Appearance panel and click OK to repair it." },
        { "the selected object's appearance could not be read", "FreeDistort+ cannot read this object." },
        { "the Free Distort could not be read", "FreeDistort+ cannot read this object." },
        { "the input bounds could not be measured", "FreeDistort+ cannot read this object." },
        { "Adobe draws this Free Distort at ", "FreeDistort+ cannot edit this Free Distort. Illustrator draws it where the plugin does not expect." },
    };
    for (const auto& s : kSaid)
        if (why.rfind(s.why, 0) == 0) return s.said;
    return "FreeDistort+ cannot edit this selection.";
}

void DistortEditor::Explain(const std::string& why)
{
    fLastExplanation = ExplanationFor(why);
    // A script that turned Illustrator's alerts off must not be stopped by
    // one; the text is kept for the bridge either way.
    if (sASUserInteraction != nullptr && sASUserInteraction->GetInteractionAllowed() == kASInteractWithNone) return;
    sAIUser->MessageAlert(ai::UnicodeString(fLastExplanation));
}

ASErr DistortEditor::SelectTool()
{
    fActive = true;
    fExplainedThisSelection = false;
    sAIAnnotator->SetAnnotatorActive(fAnnotator, true);
    Retarget(true);
    Invalidate();
    InstallKeyHook();
    return kNoErr;
}

ASErr DistortEditor::DeselectTool()
{
    if (fDragCorner >= 0) EndDrag(false);
    RemoveKeyHook();
    Invalidate();
    fActive = false;
    fActiveCorner = -1;
    sAIAnnotator->SetAnnotatorActive(fAnnotator, false);
    fTarget = Target();
    return kNoErr;
}

ASErr DistortEditor::WriteTarget(const fdmath::Quad& quad, std::string* report, fd::Location* at)
{
    fd::Location where = fTarget.at;
    AIArtStyleHandle beforeAppend = nullptr;
    if (fTarget.pending)
    {
        // Added in the same undo context as the write, so undoing the write
        // takes the effect away with it and one edit is one undo step.
        sAIArtStyle->GetArtStyle(fTarget.art, &beforeAppend);
        const ASErr err = fd::AppendIdentity(fTarget.art, &where);
        if (err) return err;
        if (report) *report += "added a Free Distort as " + fd::Describe(where) + "\n";
    }
    const ASErr err = fd::Write(fTarget.art, where, fTarget.inputBounds, quad, report);
    if (err && fTarget.pending)
    {
        // The write failed after the effect went in. Nothing may be left
        // behind: a caller that sees the error does not undo, and would add
        // another Free Distort on its next try.
        if (beforeAppend != nullptr) sAIArtStyle->SetArtStyle(fTarget.art, beforeAppend);
        else sAIUndo->UndoChanges();
    }
    if (!err && at != nullptr) *at = where;
    return err;
}

void DistortEditor::KeepWrite(const fd::Location& at)
{
    if (!fTarget.pending) return;
    fTarget.pending = false;
    fTarget.at = at;
    fTarget.instanceCount = 1;
}

bool DistortEditor::Retarget(bool measure)
{
    struct BusyScope
    {
        bool& flag;
        const bool was;
        explicit BusyScope(bool& f) : flag(f), was(f) { flag = true; }
        ~BusyScope() { flag = was; }
    } busy(fBusy);

    const Target previous = fTarget;
    Target t;

    const std::vector<AIArtHandle> arts = introspect::SelectedTopLevelArt();
    if (arts.size() != 1)
    {
        t.why = arts.empty() ? "nothing is selected" : "more than one object is selected";
        fTarget = t;
        return false;
    }
    t.art = arts[0];
    // The selected corner belongs to the object it was clicked on. Kept for
    // the next one, it made an arrow key distort an object whose corners
    // nobody had clicked.
    if (t.art != previous.art) fActiveCorner = -1;

    // Adobe's effect accepts an embedded image and leaves it exactly as it
    // was, reporting a meaningless 100 pt input box at the origin
    // (docs/evidence/support.txt). Handles over it would move nothing.
    short artType = kUnknownArt;
    sAIArt->GetArtType(t.art, &artType);
    if (artType == kRasterArt)
    {
        t.why = "Free Distort does not change raster images";
        fTarget = t;
        return false;
    }
    if (artType == kPlacedArt)
    {
        t.why = "Free Distort does not change linked files";
        fTarget = t;
        return false;
    }

    std::vector<fd::Location> found;
    ai::int32 focus = -1;
    if (fd::FindAll(t.art, &found, &focus))
    {
        t.why = "the selected object's appearance could not be read";
        fTarget = t;
        return false;
    }
    t.instanceCount = static_cast<ai::int32>(found.size());
    // No Free Distort yet: Illustrator accepts one on any object, so the
    // editor offers its corners anyway and adds the effect with the first
    // edit, the way Adobe's own dialog adds it only on OK.
    t.pending = found.empty();

    if (!t.pending)
    {
        // Which Free Distort, wherever it is: on the whole object, or inside a
        // fill or stroke. The one the Appearance panel has in focus, so that
        // clicking another Free Distort's row while the tool is active moves
        // the editor to it; else the same one as before if it is still there;
        // else, when there is exactly one, that one. With several and no focus
        // there is no right answer to guess, so the last is taken and the
        // status says so.
        ai::int32 chosen = -1;
        if (focus >= 0)
        {
            chosen = focus;
            t.chosenByFocus = true;
        }
        else if (previous.valid && !previous.pending && previous.art == t.art)
        {
            for (size_t i = 0; i < found.size(); ++i)
                if (found[i].Same(previous.at))
                {
                    chosen = static_cast<ai::int32>(i);
                    t.chosenByFocus = previous.chosenByFocus;
                }
        }
        if (chosen < 0) chosen = static_cast<ai::int32>(found.size()) - 1;
        t.at = found[static_cast<size_t>(chosen)];

        if (fd::Read(t.art, t.at, &t.stored))
        {
            t.why = "the Free Distort could not be read";
            fTarget = t;
            return false;
        }

        // A source frame with no width or height leaves the renderer dividing
        // by zero. Checked before Adobe's edit path is asked anything about it.
        if (t.stored.hasSource && t.stored.hasDestination && !fdmath::HasUsableFrame(t.stored.source, 1e-6))
        {
            // Adobe draws one, and OK in its own dialog rewrites the source
            // as the input bounds without moving the drawing
            // (docs/evidence/editor.txt); the formula would divide by zero.
            t.why = "this Free Distort's stored source has no width or no height, which the formula cannot read";
            fTarget = t;
            return false;
        }
    }

    fdmath::Rect geometry;
    fd::GeometricBounds(t.art, &geometry);
    AIArtStyleHandle style = nullptr;
    sAIArtStyle->GetArtStyle(t.art, &style);
    t.styleAtMeasure = style;

    const bool sameArt = previous.valid && previous.art == t.art && previous.pending == t.pending &&
                         (t.pending || previous.at.Same(t.at));
    const bool sameGeometry = sameArt &&
        geometry.left == previous.geometryAtMeasure.left && geometry.top == previous.geometryAtMeasure.top &&
        geometry.right == previous.geometryAtMeasure.right && geometry.bottom == previous.geometryAtMeasure.bottom;

    fdmath::Quad drawnByAdobe;
    bool haveDrawnByAdobe = false;
    // An object with no Free Distort is asked about one added for the
    // question, which has to render before Adobe's edit path can answer for
    // it; inside a tool's mouse-down Illustrator renders nothing
    // (GetStyledArt fails there), so asking again at a mouse-down would get
    // the placeholder box and fall back to geometric bounds -- wrong for
    // text. Adobe's earlier answer stands while nothing it depends on has
    // changed.
    const bool keepPendingAnswer = measure && t.pending && previous.boundsMeasured &&
                                   previous.boundsSource == fd::BoundsSource::kAdobe && sameGeometry &&
                                   previous.styleAtMeasure == style;
    if ((!measure || keepPendingAnswer) && previous.boundsMeasured && sameGeometry && previous.styleAtMeasure == style)
    {
        // Nothing the input bounds depend on has changed since Adobe was
        // asked: not the art, and not its appearance. The answer stands.
        t.inputBounds = previous.inputBounds;
        t.boundsMeasured = true;
        t.boundsSource = previous.boundsSource;
        t.geometryAtMeasure = previous.geometryAtMeasure;
        t.measureReport = previous.measureReport;
        if (previous.quadFromAdobe)
        {
            drawnByAdobe = previous.quad;
            haveDrawnByAdobe = true;
        }
    }
    else if (measure)
    {
        // Adobe's edit path only when its answer can differ from the
        // geometric bounds, and never about images: undoing its commit is what
        // now and then corrupts Illustrator's heap.
        // A stored source that is not a rectangle, which only another writer
        // makes, is always checked against where Adobe's commit draws it.
        std::string rule;
        const bool oddSource = !t.pending && t.stored.hasSource && !fdmath::IsAxisAlignedRect(t.stored.source, 1e-6);
        if (oddSource) rule = "the stored source is not a rectangle, and Adobe's commit is where it draws";
        if (!oddSource && !fd::AskAdobeForBounds(t.art, t.pending ? nullptr : &t.at, &rule))
        {
            t.inputBounds = geometry;
            t.boundsSource = fd::BoundsSource::kGeometry;
            t.measureReport = "geometric bounds, without asking Adobe: " + rule + "\n";
        }
        else
        {
            std::string report;
            if (fd::MeasureInputBounds(t.art, t.pending ? nullptr : &t.at, &t.inputBounds, &t.boundsSource, &report,
                                       &drawnByAdobe, &haveDrawnByAdobe))
            {
                t.why = "the input bounds could not be measured";
                fTarget = t;
                return false;
            }
            t.measureReport = "asked Adobe, because " + rule + ": " + report;
        }
        t.boundsMeasured = true;
        t.geometryAtMeasure = geometry;
    }
    else if (sameArt && fdmath::HasArea(previous.geometryAtMeasure))
    {
        // Carry the last measurement along with the art. Exact when nothing
        // ahead of the effect changes geometry, and close when something
        // does; the next mouse-down measures again before anything is written.
        const fdmath::Quad moved = fdmath::Renormalize(fdmath::RectQuad(previous.inputBounds),
                                                       previous.geometryAtMeasure, geometry);
        t.inputBounds = fdmath::BoundingRect(moved);
        t.geometryAtMeasure = geometry;
        t.boundsSource = previous.boundsSource;
        t.measureReport = "estimated from the previous measurement";
    }
    else
    {
        t.inputBounds = geometry;
        t.geometryAtMeasure = geometry;
        t.measureReport = "estimated from geometric bounds";
    }

    if (!fdmath::HasArea(t.inputBounds))
    {
        t.why = "the input art has no area to distort";
        fTarget = t;
        return false;
    }

    if (!t.pending && t.stored.hasSource && t.stored.hasDestination)
    {
        // Adobe's dialog only ever stores a rectangle here. Anything else
        // came from another writer, and the renderer reads it through a frame
        // and per-corner offsets (section D of the investigation), which the
        // formula follows. The first drag writes the source as the input
        // bounds, exactly as Adobe's own OK converts it, without a jump.
        t.sourceIsRectangle = fdmath::IsAxisAlignedRect(t.stored.source, 1e-6);
        t.quad =fdmath::EffectiveQuad(t.stored.source, t.stored.destination, t.inputBounds);
        if (haveDrawnByAdobe)
        {
            // Adobe's own answer is where the handles go. The formula has to
            // agree with it, or the formula is not describing this host, and
            // nothing the editor would draw during a drag could be trusted.
            double worst = 0.0;
            for (int i = 0; i < 4; ++i) worst = (std::max)(worst, fdmath::Distance(t.quad.c[i], drawnByAdobe.c[i]));
            t.formulaDeviation = worst;
            if (worst > 1e-3)
            {
                t.why = "Adobe draws this Free Distort at " + fd::Describe(drawnByAdobe) +
                        ", not where the editor's reading of its source puts it, " + fd::Describe(t.quad);
                fTarget = t;
                return false;
            }
            t.quad = drawnByAdobe;
            t.quadFromAdobe = true;
        }
    }
    else
    {
        // An empty dictionary, or one missing keys, draws the art unchanged,
        // and so does the Free Distort a pending target does not have yet.
        t.quad = fdmath::RectQuad(t.inputBounds);
    }

    t.valid = true;
    fTarget = t;
    RefreshPreviewSource();
    return true;
}

int DistortEditor::HitCorner(const AIRealPoint& cursor) const
{
    if (!fTarget.valid) return -1;
    AIPoint at;
    if (!ToView(FromAI(cursor), &at)) return -1;
    int best = -1;
    double bestDistance = kHitRadius;
    for (int i = 0; i < 4; ++i)
    {
        AIPoint corner;
        if (!ToView(fTarget.quad.c[i], &corner)) continue;
        const double d = std::hypot(static_cast<double>(corner.h - at.h), static_cast<double>(corner.v - at.v));
        if (d <= bestDistance)
        {
            best = i;
            bestDistance = d;
        }
    }
    return best;
}

DistortEditor::Mode DistortEditor::ModeFromEvent(const AIEvent* event)
{
    if (event == nullptr) return Mode::kFree;
    const bool shift = (event->modifiers & aiEventModifiers_shiftKey) != 0;
    const bool alt = (event->modifiers & aiEventModifiers_optionKey) != 0;
    if (shift && alt) return Mode::kConverging;
    if (shift) return Mode::kAxis;
    if (alt) return Mode::kSymmetric;
    return Mode::kFree;
}

bool DistortEditor::BeginDrag(int corner)
{
    // Measure before anything is written in this context: the measurement
    // undoes its own change with UndoChanges, which would otherwise take the
    // drag's writes with it.
    if (!Retarget(true) || corner < 0 || corner > 3) return false;
    fDragCorner = corner;
    fDragCanceled = false;
    fDragWrote = false;
    fDragStart = fTarget.quad;
    fDragStartStyle = fTarget.styleAtMeasure;
    fLastWrite.clear();

    // Illustrator will not produce the styled result inside a tool's
    // mouse-down (GetStyledArt fails there, measured with a real drag), so
    // the preview is normally the one captured beforehand, if it still
    // describes this art as it now is.
    AIArtStyleHandle style = nullptr;
    sAIArtStyle->GetArtStyle(fTarget.art, &style);
    if (!fPreviewSource.empty() && fPreviewSourceArt == fTarget.art && fPreviewSourceStyle == style &&
        fdmath::Near(fPreviewSourceQuad, fDragStart, 1e-9))
    {
        fPreview = fPreviewSource;
        fPreviewNote = fPreviewSourceNote + " (captured before the drag)";
    }
    else
    {
        std::string note;
        CapturePreview(fDragStart, &fPreview, &note);
        fPreviewNote = note + " (captured at the start of the drag)";
    }
    SetSnapTargets();
    return true;
}

void DistortEditor::RefreshPreviewSource()
{
    if (!fTarget.valid || fDragCorner >= 0) return;
    AIArtStyleHandle style = nullptr;
    sAIArtStyle->GetArtStyle(fTarget.art, &style);
    if (!fPreviewSource.empty() && fPreviewSourceArt == fTarget.art && fPreviewSourceStyle == style &&
        fdmath::Near(fPreviewSourceQuad, fTarget.quad, 1e-9))
        return;
    std::vector<PreviewContour> captured;
    std::string note;
    const bool ok = CapturePreview(fTarget.quad, &captured, &note);
    // A failure in a context that cannot produce the styled result must not
    // throw away a capture that still describes the art.
    if (!ok && fPreviewSourceArt == fTarget.art && fPreviewSourceStyle == style) return;
    fPreviewSource = std::move(captured);
    fPreviewSourceArt = fTarget.art;
    fPreviewSourceStyle = style;
    fPreviewSourceQuad = fTarget.quad;
    fPreviewSourceNote = note;
}

bool DistortEditor::CapturePreview(const fdmath::Quad& quad, std::vector<PreviewContour>* preview, std::string* note)
{
    preview->clear();
    note->clear();

    // The styled result is Free Distort's output only when nothing comes
    // after it in the appearance. A pending target's Free Distort will be
    // appended last, so today's styled result is exactly what it will take in.
    std::string notWhole;
    if (!fTarget.pending && !fd::OutputIsWholeResult(fTarget.art, fTarget.at, &notWhole))
    {
        *note = "no preview: " + notWhole;
        return false;
    }

    AIArtHandle styled = nullptr;
    if (sAIArtStyle->GetStyledArt(fTarget.art, &styled) || styled == nullptr)
    {
        *note = "no preview: the styled result could not be read";
        return false;
    }

    // Walk the result, keeping every path's segments as (u, t) in the
    // starting quad. A limit keeps a drag over heavy artwork responsive.
    const size_t kMaxSegments = 20000;
    size_t segments = 0;
    bool unsolved = false;
    std::vector<AIArtHandle> stack(1, styled);
    while (!stack.empty() && segments < kMaxSegments && !unsolved)
    {
        const AIArtHandle art = stack.back();
        stack.pop_back();
        short type = kUnknownArt;
        sAIArt->GetArtType(art, &type);
        if (type == kPathArt)
        {
            ai::int16 count = 0;
            AIBoolean closed = false;
            sAIPath->GetPathSegmentCount(art, &count);
            sAIPath->GetPathClosed(art, &closed);
            if (count < 1) continue;
            std::vector<AIPathSegment> segs(static_cast<size_t>(count));
            if (sAIPath->GetPathSegments(art, 0, count, segs.data())) continue;
            PreviewContour contour;
            contour.closed = closed != 0;
            for (const AIPathSegment& s : segs)
            {
                for (const AIRealPoint* p : { &s.in, &s.p, &s.out })
                {
                    double u = 0, t = 0;
                    if (!fdmath::InverseBilinear(quad, FromAI(*p), &u, &t)) { unsolved = true; break; }
                    contour.points.push_back(fdmath::Make(u, t));
                }
                if (unsolved) break;
            }
            segments += segs.size();
            if (!unsolved) preview->push_back(std::move(contour));
            continue;
        }
        // Containers: groups, compound paths, and anything else with children.
        AIArtHandle child = nullptr;
        if (!sAIArt->GetArtFirstChild(art, &child))
        {
            std::vector<AIArtHandle> children;
            while (child != nullptr)
            {
                children.push_back(child);
                AIArtHandle next = nullptr;
                if (sAIArt->GetArtSibling(child, &next)) break;
                child = next;
            }
            for (auto it = children.rbegin(); it != children.rend(); ++it) stack.push_back(*it);
        }
    }

    if (unsolved)
    {
        preview->clear();
        *note = "no preview: the starting quad is folded";
        return false;
    }
    std::ostringstream o;
    o << "preview of " << preview->size() << (preview->size() == 1 ? " path, " : " paths, ")
      << segments << (segments == 1 ? " segment" : " segments");
    if (segments >= kMaxSegments) o << " (limited)";
    *note = o.str();
    return !preview->empty();
}

// ---- snapping -------------------------------------------------------------------
//
// Two layers. Illustrator's own engine, AICursorSnapSuite::Track, snaps to what
// Illustrator's tools snap to -- guides, the grid, artboards, the art's
// bounding-box guides, and the anchors Smart Guides pick up as the pointer
// passes over art -- and applies View > Smart Guides, Snap to Point, and Snap
// to Grid itself. It is given a real view: given none, it reports Smart Guides
// off whatever the menu says (measured).
//
// This drag's own targets need no search of the document: where each corner is
// with no distortion, the undistorted center, and where the other corners were
// when the drag began. They snap within a distance measured in screen pixels,
// so the feel is the same at every zoom, and win over the engine's answer when
// the pointer is within reach of one. Custom constraints handed to the engine
// with SetCustom had no measurable effect in a scripted drag, so they are not
// relied on. The target is marked on the canvas while it holds.
//
// Order: the pointer is snapped first and the mode applied after, so a mode's
// constraint is never broken by a snap. With Shift the corner keeps to one axis
// and only that component of the snapped point is used.

namespace
{
    /** How close, in screen pixels, the pointer has to come to one of the
        drag's own targets to take it. */
    constexpr double kTargetSnapPixels = 6.0;
}

void DistortEditor::SetSnapTargets()
{
    fSnapTargets.clear();
    if (fDragCorner < 0) return;
    const fdmath::Quad undistorted = fdmath::RectQuad(fTarget.inputBounds);
    for (int i = 0; i < 4; ++i) fSnapTargets.push_back(undistorted.c[i]);
    fSnapTargets.push_back(fdmath::Scale(fdmath::Add(undistorted.c[0], undistorted.c[3]), 0.5));
    for (int i = 0; i < 4; ++i)
        if (i != fDragCorner) fSnapTargets.push_back(fDragStart.c[i]);
}

fdmath::Pt DistortEditor::Snap(fdmath::Pt pointer, const AIEvent* event)
{
    fSnapMarked = false;
    AIDocumentViewHandle view = nullptr;
    if (sAICursorSnap == nullptr || sAIDocumentView->GetNthDocumentView(0, &view) || view == nullptr)
    {
        fLastSnap = "none: no document view";
        return pointer;
    }

    // The drag's own targets, when Smart Guides are on.
    if (sAICursorSnap->UseSmartGuides(view))
    {
        AIPoint at;
        if (ToView(pointer, &at, view))
        {
            double best = kTargetSnapPixels;
            int hit = -1;
            for (size_t i = 0; i < fSnapTargets.size(); ++i)
            {
                AIPoint p;
                if (!ToView(fSnapTargets[i], &p, view)) continue;
                const double d = std::hypot(static_cast<double>(p.h - at.h), static_cast<double>(p.v - at.v));
                if (d <= best) { best = d; hit = static_cast<int>(i); }
            }
            if (hit >= 0)
            {
                static const char* const kNames[] = { "undistorted corner", "undistorted corner", "undistorted corner", "undistorted corner", "undistorted center" };
                const fdmath::Pt target = fSnapTargets[hit];
                fSnapMark = target;
                fSnapMarked = true;
                fLastSnap = std::string("snapped ") + Num(pointer.h) + "," + Num(pointer.v) + " to " +
                            (hit < 5 ? kNames[hit] : "a corner where it was") + " " + Num(target.h) + "," + Num(target.v);
                return target;
            }
        }
    }

    // Shift and Alt choose this tool's modes; passed on, they would also ask
    // the engine for its own angle constraints.
    AIEvent plain;
    std::memset(&plain, 0, sizeof(plain));
    if (event != nullptr) plain = *event;
    plain.modifiers = 0;
    const AIRealPoint in = ToAI(pointer);
    AIRealPoint out = in;
    const AIErr err = sAICursorSnap->Track(view, in, &plain, "ATFPLMG v i o", &out);
    if (err)
    {
        fLastSnap = "none: Track returned " + std::to_string(err);
        return pointer;
    }
    const fdmath::Pt snapped = FromAI(out);
    fLastSnap = fdmath::Distance(snapped, pointer) > 1e-9
        ? "snapped " + Num(pointer.h) + "," + Num(pointer.v) + " by Illustrator to " + Num(snapped.h) + "," + Num(snapped.v)
        : "not snapped at " + Num(pointer.h) + "," + Num(pointer.v);
    return snapped;
}
void DistortEditor::StepDrag(fdmath::Pt pointer, Mode mode)
{
    if (fDragCorner < 0 || fDragCanceled || !fTarget.valid) return;

    fdmath::Quad next;
    switch (mode)
    {
        case Mode::kAxis:       next = fdmath::MoveCornerAxis(fDragStart, fDragCorner, pointer); break;
        case Mode::kSymmetric:  next = fdmath::MoveCornerSymmetric(fDragStart, fDragCorner, pointer); break;
        case Mode::kConverging: next = fdmath::MoveCornerConverging(fDragStart, fDragCorner, pointer); break;
        default:                next = fdmath::MoveCorner(fDragStart, fDragCorner, pointer); break;
    }

    // Replace, do not accumulate: the previous step's write is discarded
    // first, so the undo history ends up holding one change, and the
    // dictionary is always written from the gesture's start.
    if (fDragWrote) sAIUndo->UndoChanges();
    fDragWrote = false;
    fLastWrite.clear();
    const ASErr err = WriteTarget(next, &fLastWrite, &fDragWrittenAt);
    if (!err)
    {
        fDragWrote = true;
        fTarget.quad = next;
        // This write replaced the style, but not anything the input bounds
        // depend on: it changed only this effect's own destination.
        AIArtStyleHandle written = nullptr;
        sAIArtStyle->GetArtStyle(fTarget.art, &written);
        fTarget.styleAtMeasure = written;
        fd::Read(fTarget.art, fDragWrittenAt, &fTarget.stored);
    }
    // No redraw of the document is asked for: Illustrator does not repaint it
    // inside a tool's drag loop even when told to (see PreviewContour), and
    // asking only makes every step slower. The annotator's preview is what
    // moves during the drag; Adobe's own rendering lands on release.
    Invalidate();
}

void DistortEditor::TakeBackDrag()
{
    if (fDragWrote)
    {
        sAIUndo->UndoChanges();
        // Now and then UndoChanges leaves the last write in place: measured
        // through the bridge, 4 canceled drags in 42 kept their corners once
        // the editor stopped asking Adobe's edit path at every mouse-down. The
        // style the drag started from is then put back directly.
        AIArtStyleHandle now = nullptr;
        sAIArtStyle->GetArtStyle(fTarget.art, &now);
        if (fDragStartStyle != nullptr && now != fDragStartStyle) sAIArtStyle->SetArtStyle(fTarget.art, fDragStartStyle);
    }
    fDragWrote = false;
    fTarget.quad = fDragStart;
    fTarget.styleAtMeasure = fDragStartStyle;
}

void DistortEditor::EndDrag(bool commit)
{
    fSnapMarked = false;
    if (fDragCorner < 0) return;
    if (!commit && fDragWrote) TakeBackDrag();
    if (commit && fDragWrote)
    {
        KeepWrite(fDragWrittenAt);
        sAIUndo->SetUndoTextUS(ai::UnicodeString("Undo Free Distort"), ai::UnicodeString("Redo Free Distort"));
        // What the drag drew is what Adobe now draws: the same parts of the
        // source through the committed quad. It stays the preview for the next
        // drag, which it describes exactly. Read back instead, it would be lost
        // whenever the drag left the quad folded -- a corner dropped on
        // another corner -- and the next drag would show no outline.
        if (!fPreview.empty())
        {
            AIArtStyleHandle style = nullptr;
            sAIArtStyle->GetArtStyle(fTarget.art, &style);
            fPreviewSource = fPreview;
            fPreviewSourceArt = fTarget.art;
            fPreviewSourceStyle = style;
            fPreviewSourceQuad = fTarget.quad;
            fPreviewSourceNote = fPreviewNote.substr(0, fPreviewNote.find(" (")) + ", kept from the last drag";
        }
    }
    Invalidate();
    fDragCorner = -1;
    fPreview.clear();
    Invalidate();
}

ASErr DistortEditor::MouseDown(AIToolMessage* message)
{
    ++fMouseDowns;
    fLastCursor = message->cursor;
    fDownCursor = message->cursor;
    fDownAlt = message->event != nullptr && (message->event->modifiers & aiEventModifiers_optionKey) != 0;
    if (!fTarget.valid) Retarget(false);
    const int corner = HitCorner(message->cursor);
    fLastHitCorner = corner;
    if (corner < 0)
    {
        if (fActiveCorner >= 0) { fActiveCorner = -1; Invalidate(); }
        return kNoErr;
    }
    BeginDrag(corner);
    return kNoErr;
}

ASErr DistortEditor::MouseDrag(AIToolMessage* message)
{
    ++fMouseDrags;
    fLastCursor = message->cursor;
    if (fDragCorner < 0) return kNoErr;
#ifdef WIN_ENV
    if (!fDragCanceled && (GetAsyncKeyState(VK_ESCAPE) & 0x8000))
    {
        TakeBackDrag();
        fDragCanceled = true;
        Invalidate();
        return kNoErr;
    }
#endif
    StepDrag(Snap(FromAI(message->cursor), message->event), ModeFromEvent(message->event));
    return kNoErr;
}

ASErr DistortEditor::MouseUp(AIToolMessage* message)
{
    ++fMouseUps;
    fLastCursor = message->cursor;
    // A press and release within a couple of pixels is a click, not a drag:
    // it selects the corner, and with Alt it opens the corners dialog, the
    // way Alt-clicking with Illustrator's transform tools opens theirs.
    AIPoint down, up;
    const bool click = fDragCorner >= 0 && ToView(FromAI(fDownCursor), &down) && ToView(FromAI(message->cursor), &up) &&
                       std::abs(down.h - up.h) <= 2 && std::abs(down.v - up.v) <= 2;
    if (click)
    {
        const int corner = fDragCorner;
        EndDrag(false);
        fActiveCorner = corner;
        Invalidate();
        if (fDownAlt) OpenNumeric(corner, true);
        return kNoErr;
    }
    EndDrag(!fDragCanceled);
    // A click that found nothing to edit says why, once for each selection:
    // handles that never appear look like a tool that does not work. With
    // nothing selected there is nothing to explain.
    if (!fTarget.valid && !fExplainedThisSelection && fTarget.why != "nothing is selected")
    {
        fExplainedThisSelection = true;
        Explain(fTarget.why);
    }
    return kNoErr;
}

ASErr DistortEditor::Notify(AINotifierMessage* message)
{
    if (message->notifier == fSelectionChanged) fExplainedThisSelection = false;
    // A document closing, or another window coming forward: whatever the
    // editor held belongs to a document that is going away or going to the
    // back. Forget it without touching it -- no invalidation, no undo -- and
    // look again when something happens in the document that is left.
    if (message->notifier == fDocumentClosing || message->notifier == fWindowChanging)
    {
        fTarget = Target();
        fDragCorner = -1;
        fDragWrote = false;
        fHaveDrawnRect = false;
        return kNoErr;
    }
    // Our own writes raise these too, during a drag, while measuring, and
    // while the corners dialog previews; the target is already current then,
    // and the dialog holds on to it.
    if (!fActive || fBusy || fDragCorner >= 0 || fNumericOpen) return kNoErr;
    Invalidate();
    Retarget(false);
    Invalidate();
    return kNoErr;
}

void DistortEditor::Invalidate()
{
    AIRect rect = { 0, 0, 0, 0 };
    bool have = false;
    if (fTarget.valid)
    {
        fdmath::Quad everything = fTarget.quad;
        fdmath::Rect r = fdmath::BoundingRect(everything);
        // The preview's handles can reach outside the quad.
        for (const PreviewContour& contour : fPreview)
            for (const fdmath::Pt& uv : contour.points)
            {
                const fdmath::Pt p = fdmath::Bilinear(fTarget.quad, uv.h, uv.v);
                r.left = (std::min)(r.left, p.h); r.right = (std::max)(r.right, p.h);
                r.top = (std::max)(r.top, p.v); r.bottom = (std::min)(r.bottom, p.v);
            }
        r.left = (std::min)(r.left, fTarget.inputBounds.left);
        r.right = (std::max)(r.right, fTarget.inputBounds.right);
        r.top = (std::max)(r.top, fTarget.inputBounds.top);
        r.bottom = (std::min)(r.bottom, fTarget.inputBounds.bottom);
        AIRealRect artwork;
        artwork.left = static_cast<AIReal>(r.left);
        artwork.top = static_cast<AIReal>(r.top);
        artwork.right = static_cast<AIReal>(r.right);
        artwork.bottom = static_cast<AIReal>(r.bottom);
        if (!sAIDocumentView->ArtworkRectToViewRect(nullptr, &artwork, &rect))
        {
            const int pad = kHandleRadius + 3;
            rect.left -= pad; rect.top -= pad; rect.right += pad; rect.bottom += pad;
            have = true;
        }
    }
    if (fHaveDrawnRect) sAIAnnotator->InvalAnnotationRect(nullptr, &fDrawnRect);
    if (have) sAIAnnotator->InvalAnnotationRect(nullptr, &rect);
    fHaveDrawnRect = have;
    fDrawnRect = rect;
}

ASErr DistortEditor::Draw(AIAnnotatorMessage* message)
{
    if (!fActive || !fTarget.valid || message == nullptr || message->drawer == nullptr) return kNoErr;
    AIAnnotatorDrawer* drawer = message->drawer;

    AIPoint c[4];
    for (int i = 0; i < 4; ++i)
        if (!ToView(fTarget.quad.c[i], &c[i], message->view)) return kNoErr;

    const AIRGBColor accent = Rgb(0, 153, 255);
    const AIRGBColor quiet = Rgb(140, 140, 140);
    const AIRGBColor white = Rgb(255, 255, 255);

    // The input bounds: where the artwork would be with no distortion.
    AIPoint b0, b3;
    if (ToView(fdmath::Make(fTarget.inputBounds.left, fTarget.inputBounds.top), &b0, message->view) &&
        ToView(fdmath::Make(fTarget.inputBounds.right, fTarget.inputBounds.bottom), &b3, message->view))
    {
        AIRect box;
        box.left = (std::min)(b0.h, b3.h); box.right = (std::max)(b0.h, b3.h);
        box.top = (std::min)(b0.v, b3.v); box.bottom = (std::max)(b0.v, b3.v);
        sAIAnnotatorDrawer->SetColor(drawer, quiet);
        sAIAnnotatorDrawer->SetLineWidth(drawer, 1.0);
        sAIAnnotatorDrawer->SetLineDashed(drawer, true);
        sAIAnnotatorDrawer->DrawRect(drawer, box, false);
        sAIAnnotatorDrawer->SetLineDashed(drawer, false);
    }

    // The bilinear grid at thirds. In a bilinear patch every line of
    // constant u or t is straight, so each is one segment.
    sAIAnnotatorDrawer->SetColor(drawer, accent);
    sAIAnnotatorDrawer->SetOpacity(drawer, 0.35);
    for (int k = 1; k <= 2; ++k)
    {
        const double s = k / 3.0;
        AIPoint p, q;
        if (ToView(fdmath::Bilinear(fTarget.quad, s, 0.0), &p, message->view) && ToView(fdmath::Bilinear(fTarget.quad, s, 1.0), &q, message->view))
            sAIAnnotatorDrawer->DrawLine(drawer, p, q);
        if (ToView(fdmath::Bilinear(fTarget.quad, 0.0, s), &p, message->view) && ToView(fdmath::Bilinear(fTarget.quad, 1.0, s), &q, message->view))
            sAIAnnotatorDrawer->DrawLine(drawer, p, q);
    }
    sAIAnnotatorDrawer->SetOpacity(drawer, 1.0);

    // During a drag, where Adobe's effect is about to put the artwork.
    if (((fDragCorner >= 0 && !fDragCanceled) || fNumericOpen) && !fPreview.empty())
    {
        // Not the handles' blue: Illustrator outlines the selected source art
        // in its layer color, blue by default, and during a drag that outline
        // stays where the source is. The preview has to read as different.
        sAIAnnotatorDrawer->SetColor(drawer, Rgb(230, 0, 160));
        sAIAnnotatorDrawer->SetLineWidth(drawer, 1.0);
        auto toView = [&](fdmath::Pt uv, AIPoint* out) {
            return ToView(fdmath::Bilinear(fTarget.quad, uv.h, uv.v), out, message->view);
        };
        std::vector<std::array<AIPoint, 3>> sets;
        for (const PreviewContour& contour : fPreview)
        {
            const size_t n = contour.points.size() / 3;
            if (n == 0) continue;
            AIPoint start;
            if (!toView(contour.points[1], &start)) continue;
            sets.clear();
            const size_t last = contour.closed ? n : n - 1;
            for (size_t k = 0; k < last; ++k)
            {
                const size_t from = k, to = (k + 1) % n;
                std::array<AIPoint, 3> set;
                if (!toView(contour.points[from * 3 + 2], &set[0]) ||    // exit handle of the previous anchor
                    !toView(contour.points[to * 3 + 0], &set[1]) ||      // entry handle of the next
                    !toView(contour.points[to * 3 + 1], &set[2]))        // the next anchor
                    break;
                sets.push_back(set);
            }
            if (!sets.empty())
            {
                std::vector<AIPoint> flat;
                flat.reserve(sets.size() * 3);
                for (const auto& s : sets) flat.insert(flat.end(), s.begin(), s.end());
                sAIAnnotatorDrawer->DrawBezier(drawer, start,
                    reinterpret_cast<const AIPoint (*)[3]>(flat.data()),
                    static_cast<ai::uint32>(sets.size()), false);
            }
        }
    }

    // A snap to one of the drag's own targets: a small ring where it holds.
    if (fDragCorner >= 0 && fSnapMarked)
    {
        AIPoint m;
        if (ToView(fSnapMark, &m, message->view))
        {
            AIRect ring = { m.h - 6, m.v - 6, m.h + 6, m.v + 6 };
            sAIAnnotatorDrawer->SetColor(drawer, Rgb(230, 0, 160));
            sAIAnnotatorDrawer->SetLineWidth(drawer, 1.0);
            sAIAnnotatorDrawer->DrawEllipse(drawer, ring, false);
        }
    }

    // The destination outline, in drawing order rather than Adobe's numbering.
    for (int step = 0; step < 4; ++step)
        sAIAnnotatorDrawer->DrawLine(drawer, c[fdmath::OutlineOrder(step)], c[fdmath::OutlineOrder(step + 1)]);

    for (int i = 0; i < 4; ++i)
    {
        AIRect handle;
        handle.left = c[i].h - kHandleRadius; handle.right = c[i].h + kHandleRadius;
        handle.top = c[i].v - kHandleRadius; handle.bottom = c[i].v + kHandleRadius;
        sAIAnnotatorDrawer->SetColor(drawer, (i == fDragCorner || i == fActiveCorner) ? accent : white);
        sAIAnnotatorDrawer->DrawRect(drawer, handle, true);
        sAIAnnotatorDrawer->SetColor(drawer, accent);
        sAIAnnotatorDrawer->DrawRect(drawer, handle, false);
    }
    return kNoErr;
}

std::string DistortEditor::Status() const
{
    std::ostringstream o;
    o << "active\t" << (fActive ? "yes" : "no") << "\n";
    o << "tool messages\tdown " << fMouseDowns << " drag " << fMouseDrags << " up " << fMouseUps
      << " last hit " << fLastHitCorner << " at " << Num(fLastCursor.h) << "," << Num(fLastCursor.v) << "\n";
    o << "target\t" << (fTarget.valid ? "valid" : "none") << "\n";
    if (!fLastExplanation.empty())
    {
        std::string oneLine = fLastExplanation;
        std::replace(oneLine.begin(), oneLine.end(), '\n', ' ');
        o << "last explanation\t" << oneLine << "\n";
    }
    if (!fLastNumeric.empty()) o << "last numeric\t" << fLastNumeric << "\n";
    if (!fTarget.valid)
    {
        o << "why\t" << fTarget.why << "\n";
        return o.str();
    }
    o << "location\t" << (fTarget.pending ? std::string("none yet") : fd::LocationText(fTarget.at)) << "\n";
    o << "where\t" << (fTarget.pending ? std::string("no Free Distort yet: the first edit adds one") : fd::Describe(fTarget.at)) << "\n";
    if (!fTarget.pending && fTarget.at.kind == fd::Location::Kind::kPost) o << "post-effect\t" << fTarget.at.index << "\n";
    o << "instances\t" << fTarget.instanceCount << "\n";
    o << "chosen by focus\t" << (fTarget.chosenByFocus ? "yes" : "no") << "\n";
    o << "stored\t" << fd::Describe(fTarget.stored) << "\n";
    o << "input bounds\t" << fd::Describe(fTarget.inputBounds) << "\n";
    o << "bounds from\t" << (fTarget.boundsMeasured
        ? (fTarget.boundsSource == fd::BoundsSource::kAdobe ? "Adobe"
           : fTarget.boundsSource == fd::BoundsSource::kGeometry ? "geometry"
           : "geometric bounds (Adobe declined)")
        : "estimate") << "\n";
    o << "measure report\t" << fTarget.measureReport;
    if (fTarget.measureReport.empty() || fTarget.measureReport.back() != '\n') o << "\n";
    o << "quad\t" << fd::Describe(fTarget.quad) << "\n";
    o << "source\t" << (fTarget.sourceIsRectangle ? "rectangle" : "not a rectangle") << "\n";
    o << "quad from\t" << (fTarget.quadFromAdobe ? "Adobe's commit" : "the formula") << "\n";
    if (fTarget.formulaDeviation >= 0.0) o << "formula against Adobe\t" << Num(fTarget.formulaDeviation) << "\n";
    o << "drag\t" << (fDragCorner >= 0 ? "open, corner " + std::to_string(fDragCorner) : std::string("none")) << "\n";
    if (!fPreviewNote.empty()) o << "last preview\t" << fPreviewNote << "\n";
    o << "active corner\t" << fActiveCorner << "\n";
    o << "keyboard increment\t" << Num(KeyboardIncrement()) << "\n";
    o << "nudges\t" << fNudges << (fLastNudge.empty() ? "" : ", last: " + fLastNudge) << "\n";
    if (!fLastSnap.empty()) o << "last snap\t" << fLastSnap << "\n";
    AIDocumentViewHandle firstView = nullptr;
    const bool haveView = !sAIDocumentView->GetNthDocumentView(0, &firstView) && firstView != nullptr;
    o << "smart guides\t" << (sAICursorSnap != nullptr && haveView && sAICursorSnap->UseSmartGuides(firstView) ? "on" : "off") << "\n";
    o << "preview source\t" << (fPreviewSourceArt == fTarget.art && !fPreviewSource.empty()
        ? fPreviewSourceNote : std::string("none for this target")) << "\n";
    return o.str();
}

std::string DistortEditor::Refresh(bool measure)
{
    Invalidate();
    Retarget(measure);
    Invalidate();
    return Status();
}

std::string DistortEditor::SimulateDrag(int corner, const std::vector<fdmath::Pt>& points, Mode mode, int cancelAt, bool snap)
{
    std::ostringstream o;
    if (!BeginDrag(corner))
    {
        o << "could not begin: " << (fTarget.valid ? "bad corner" : fTarget.why) << "\n";
        return o.str();
    }
    o << "begin corner " << corner << " mode " << ModeName(mode) << " start " << fd::Describe(fDragStart) << "\n";
    for (size_t i = 0; i < points.size(); ++i)
    {
        StepDrag(snap ? Snap(points[i], nullptr) : points[i], mode);
        if (static_cast<int>(i) == cancelAt)
        {
            TakeBackDrag();
            fDragCanceled = true;
            o << "escape after step " << i << "\n";
            break;
        }
    }
    if (!fLastWrite.empty()) o << fLastWrite;
    EndDrag(!fDragCanceled);
    o << "end quad " << fd::Describe(fTarget.quad) << "\n";
    return o.str();
}

std::string DistortEditor::PreviewOpen(int corner, fdmath::Pt pointer, Mode mode)
{
    if (fDragCorner >= 0) return "a drag is already open\n";
    if (!BeginDrag(corner)) return "could not begin: " + (fTarget.valid ? std::string("bad corner") : fTarget.why) + "\n";
    StepDrag(pointer, mode);
    return fPreviewNote + "\nquad " + fd::Describe(fTarget.quad) + "\n";
}

std::string DistortEditor::PreviewPoints() const
{
    std::ostringstream o;
    o.precision(12);
    for (const PreviewContour& contour : fPreview)
        for (const fdmath::Pt& uv : contour.points)
        {
            const fdmath::Pt p = fdmath::Bilinear(fTarget.quad, uv.h, uv.v);
            o << p.h << "," << p.v << "\n";
        }
    return o.str();
}

std::string DistortEditor::PreviewClose(bool commit)
{
    if (fDragCorner < 0) return "no drag is open\n";
    // A drag opened by PreviewOpen wrote in an earlier message's undo context,
    // which UndoChanges in this one cannot reach; canceling it is the
    // caller's Undo.
    EndDrag(commit || !fDragWrote);
    return "closed; quad " + fd::Describe(fTarget.quad) + "\n";
}

std::string DistortEditor::HandlesInView() const
{
    std::ostringstream o;
    if (!fTarget.valid) return "none\n";
    for (int i = 0; i < 4; ++i)
    {
        AIPoint v;
        if (ToView(fTarget.quad.c[i], &v))
            o << i << "\t" << v.h << "\t" << v.v << "\t" << Num(fTarget.quad.c[i].h) << "\t" << Num(fTarget.quad.c[i].v) << "\n";
    }
    return o.str();
}
