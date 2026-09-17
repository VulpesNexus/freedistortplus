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

//  FreeDistortEffect.cpp -- see FreeDistortEffect.h.

#include "IllustratorSDK.h"
#include "FreeDistortEffect.h"
#include "FDPSuites.h"
#include "FDPID.h"

#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <sstream>

namespace
{
    /** Owns a style parser for the length of a scope. */
    class ScopedParser
    {
    public:
        ScopedParser() { if (sAIArtStyleParser->NewParser(&fParser)) fParser = nullptr; }
        ~ScopedParser() { if (fParser) sAIArtStyleParser->DisposeParser(fParser); }
        ScopedParser(const ScopedParser&) = delete;
        ScopedParser& operator=(const ScopedParser&) = delete;
        AIStyleParser get() const { return fParser; }
        explicit operator bool() const { return fParser != nullptr; }
    private:
        AIStyleParser fParser = nullptr;
    };

    const char* const kSourceKeys[8] = {
        "src0h", "src0v", "src1h", "src1v", "src2h", "src2v", "src3h", "src3v"
    };
    const char* const kDestinationKeys[8] = {
        "dst0h", "dst0v", "dst1h", "dst1v", "dst2h", "dst2v", "dst3h", "dst3v"
    };

    std::string Num(double v)
    {
        std::ostringstream o;
        o << std::setprecision(12) << v;
        return o.str();
    }

    bool IsFreeDistort(AIParserLiveEffect effect)
    {
        const char* name = nullptr;
        ai::int32 major = 0, minor = 0;
        if (sAIArtStyleParser->GetLiveEffectNameAndVersion(effect, &name, &major, &minor) || name == nullptr)
            return false;
        return std::strcmp(name, kAdobeFreeDistortName) == 0;
    }

    /** The effect at `at` in an already parsed style, whatever it is. */
    ASErr EffectAt(AIStyleParser parser, const fd::Location& at, AIParserLiveEffect* effect)
    {
        *effect = nullptr;
        if (at.index < 0) return kBadParameterErr;
        switch (at.kind)
        {
            case fd::Location::Kind::kPost:
                if (at.index >= sAIArtStyleParser->CountPostEffects(parser)) return kBadParameterErr;
                return sAIArtStyleParser->GetNthPostEffect(parser, at.index, effect);
            case fd::Location::Kind::kPre:
                if (at.index >= sAIArtStyleParser->CountPreEffects(parser)) return kBadParameterErr;
                return sAIArtStyleParser->GetNthPreEffect(parser, at.index, effect);
            case fd::Location::Kind::kPaint:
            {
                if (at.paintField < 0 || at.paintField >= sAIArtStyleParser->CountPaintFields(parser)) return kBadParameterErr;
                AIParserPaintField field = nullptr;
                const ASErr err = sAIArtStyleParser->GetNthPaintField(parser, at.paintField, &field);
                if (err) return err;
                if (field == nullptr || at.index >= sAIArtStyleParser->CountEffectsOfPaintField(field)) return kBadParameterErr;
                return sAIArtStyleParser->GetNthEffectOfPaintField(field, at.index, effect);
            }
        }
        return kBadParameterErr;
    }

    /** Parses the art's style and finds the Free Distort at `at`. */
    ASErr Locate(AIArtHandle art, const fd::Location& at, const ScopedParser& parser,
                 AIArtStyleHandle* style, AIParserLiveEffect* effect)
    {
        *style = nullptr;
        *effect = nullptr;
        if (!parser) return kCantHappenErr;
        ASErr err = sAIArtStyle->GetArtStyle(art, style);
        if (err) return err;
        if (*style == nullptr) return kBadParameterErr;
        err = sAIArtStyleParser->ParseStyle(parser.get(), *style);
        if (err) return err;
        err = EffectAt(parser.get(), at, effect);
        if (err) return err;
        if (*effect == nullptr || !IsFreeDistort(*effect)) return kBadParameterErr;
        return kNoErr;
    }

    /** Whether a fill or stroke puts any paint down: visible, and not None. */
    bool Paints(AIParserPaintField field)
    {
        AIBoolean visible = true;
        if (!sAIArtStyleParser->GetPaintFieldVisible(field, &visible) && !visible) return false;
        AIArtStylePaintData data;
        if (sAIArtStyleParser->IsFill(field))
        {
            AIFillStyle fill;
            fill.Init();
            if (sAIArtStyleParser->GetFill(field, &fill, &data)) return true;
            return fill.color.kind != kNoneColor;
        }
        AIStrokeStyle stroke;
        if (sAIArtStyleParser->GetStroke(field, &stroke, &data)) return true;
        return stroke.color.kind != kNoneColor;
    }

    /** Whether a fill or stroke is drawn by a live effect standing in for
        plain painting -- a brush, an inside or outside aligned stroke -- whose
        output is not a map of the geometry it is given. */
    bool PaintsThroughEffect(AIParserPaintField field)
    {
        AILiveEffectHandle handle = nullptr;
        return !sAIArtStyleParser->GetPaintLiveEffectInfo(field, &handle, nullptr) && handle != nullptr;
    }

    bool ReadEight(ConstAIDictionaryRef dict, const char* const keys[8], fdmath::Quad* quad)
    {
        for (int i = 0; i < 8; ++i)
        {
            const AIDictKey key = sAIDictionary->Key(keys[i]);
            AIEntryType type = UnknownType;
            if (sAIDictionary->GetEntryType(dict, key, &type) || type != RealType) return false;
        }
        for (int corner = 0; corner < 4; ++corner)
        {
            AIReal h = 0, v = 0;
            sAIDictionary->GetRealEntry(dict, sAIDictionary->Key(keys[corner * 2]), &h);
            sAIDictionary->GetRealEntry(dict, sAIDictionary->Key(keys[corner * 2 + 1]), &v);
            quad->c[corner] = fdmath::Make(h, v);
        }
        return true;
    }

    ASErr WriteEight(AIDictionaryRef dict, const char* const keys[8], const fdmath::Quad& quad)
    {
        for (int corner = 0; corner < 4; ++corner)
        {
            ASErr err = sAIDictionary->SetRealEntry(dict, sAIDictionary->Key(keys[corner * 2]),
                                                    static_cast<AIReal>(quad.c[corner].h));
            if (err) return err;
            err = sAIDictionary->SetRealEntry(dict, sAIDictionary->Key(keys[corner * 2 + 1]),
                                              static_cast<AIReal>(quad.c[corner].v));
            if (err) return err;
        }
        return kNoErr;
    }
}

namespace fd
{

std::string LocationText(const Location& at)
{
    switch (at.kind)
    {
        case Location::Kind::kPre:   return "pre:" + std::to_string(at.index);
        case Location::Kind::kPaint: return "paint:" + std::to_string(at.paintField) + ":" + std::to_string(at.index);
        default:                     return std::to_string(at.index);
    }
}

bool ParseLocation(const std::string& text, Location* at)
{
    auto number = [](const std::string& s, ai::int32* out) {
        if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos) return false;
        *out = static_cast<ai::int32>(std::atoi(s.c_str()));
        return true;
    };
    Location l;
    if (text.rfind("pre:", 0) == 0)
    {
        l.kind = Location::Kind::kPre;
        if (!number(text.substr(4), &l.index)) return false;
    }
    else if (text.rfind("paint:", 0) == 0)
    {
        const std::string rest = text.substr(6);
        const size_t colon = rest.find(':');
        l.kind = Location::Kind::kPaint;
        if (colon == std::string::npos || !number(rest.substr(0, colon), &l.paintField) || !number(rest.substr(colon + 1), &l.index))
            return false;
    }
    else if (!number(text, &l.index))
    {
        return false;
    }
    *at = l;
    return true;
}

std::string Describe(const Location& at)
{
    switch (at.kind)
    {
        case Location::Kind::kPre:
            return "pre-effect " + std::to_string(at.index);
        case Location::Kind::kPaint:
            return std::string(at.fill ? "fill " : "stroke ") + std::to_string(at.paintField) + ", effect " + std::to_string(at.index);
        default:
            return "post-effect " + std::to_string(at.index);
    }
}

ASErr FindAll(AIArtHandle art, std::vector<Location>* found, ai::int32* focus)
{
    found->clear();
    if (focus) *focus = -1;
    AIArtStyleHandle style = nullptr;
    ASErr err = sAIArtStyle->GetArtStyle(art, &style);
    if (err) return err;
    if (style == nullptr) return kNoErr;

    ScopedParser parser;
    if (!parser) return kCantHappenErr;
    err = sAIArtStyleParser->ParseStyle(parser.get(), style);
    if (err) return err;

    AIParserLiveEffect focused = nullptr;
    if (focus && sAIArtStyleParser->GetFocusEffect(parser.get(), &focused)) focused = nullptr;
    auto consider = [&](AIParserLiveEffect effect, const Location& at) {
        if (effect == nullptr || !IsFreeDistort(effect)) return;
        if (focus && focused != nullptr && effect == focused) *focus = static_cast<ai::int32>(found->size());
        found->push_back(at);
    };

    Location at;
    at.kind = Location::Kind::kPre;
    const ai::int32 pre = sAIArtStyleParser->CountPreEffects(parser.get());
    for (at.index = 0; at.index < pre; ++at.index)
    {
        AIParserLiveEffect effect = nullptr;
        if (!sAIArtStyleParser->GetNthPreEffect(parser.get(), at.index, &effect)) consider(effect, at);
    }

    at.kind = Location::Kind::kPaint;
    const ai::int32 fields = sAIArtStyleParser->CountPaintFields(parser.get());
    for (at.paintField = 0; at.paintField < fields; ++at.paintField)
    {
        AIParserPaintField field = nullptr;
        if (sAIArtStyleParser->GetNthPaintField(parser.get(), at.paintField, &field) || field == nullptr) continue;
        at.fill = sAIArtStyleParser->IsFill(field) != 0;
        const ai::int32 n = sAIArtStyleParser->CountEffectsOfPaintField(field);
        for (at.index = 0; at.index < n; ++at.index)
        {
            AIParserLiveEffect effect = nullptr;
            if (!sAIArtStyleParser->GetNthEffectOfPaintField(field, at.index, &effect)) consider(effect, at);
        }
    }

    at = Location();
    const ai::int32 post = sAIArtStyleParser->CountPostEffects(parser.get());
    for (at.index = 0; at.index < post; ++at.index)
    {
        AIParserLiveEffect effect = nullptr;
        if (!sAIArtStyleParser->GetNthPostEffect(parser.get(), at.index, &effect)) consider(effect, at);
    }
    return kNoErr;
}

bool OutputIsWholeResult(AIArtHandle art, const Location& at, std::string* why)
{
    ScopedParser parser;
    AIArtStyleHandle style = nullptr;
    AIParserLiveEffect effect = nullptr;
    if (Locate(art, at, parser, &style, &effect))
    {
        *why = "the effect could not be found";
        return false;
    }
    const ai::int32 post = sAIArtStyleParser->CountPostEffects(parser.get());
    const ai::int32 fields = sAIArtStyleParser->CountPaintFields(parser.get());
    switch (at.kind)
    {
        case Location::Kind::kPost:
            if (at.index != post - 1) { *why = "another effect follows this Free Distort"; return false; }
            return true;

        case Location::Kind::kPre:
            // The fills and strokes paint what it leaves; that is its result
            // only while none of them moves or replaces geometry itself.
            if (at.index != sAIArtStyleParser->CountPreEffects(parser.get()) - 1 || post > 0)
            {
                *why = "another effect follows this Free Distort";
                return false;
            }
            for (ai::int32 i = 0; i < fields; ++i)
            {
                AIParserPaintField field = nullptr;
                if (sAIArtStyleParser->GetNthPaintField(parser.get(), i, &field) || field == nullptr) continue;
                if (sAIArtStyleParser->CountEffectsOfPaintField(field) > 0 || PaintsThroughEffect(field))
                {
                    *why = "a fill or stroke has effects of its own after this Free Distort";
                    return false;
                }
            }
            return true;

        case Location::Kind::kPaint:
        {
            if (post > 0) { *why = "an effect on the whole object follows this Free Distort"; return false; }
            AIParserPaintField own = nullptr;
            sAIArtStyleParser->GetNthPaintField(parser.get(), at.paintField, &own);
            if (own == nullptr || at.index != sAIArtStyleParser->CountEffectsOfPaintField(own) - 1)
            {
                *why = "another effect follows this Free Distort";
                return false;
            }
            if (PaintsThroughEffect(own) && sAIArtStyleParser->GetColorPosn(own) > at.index)
            {
                *why = "this stroke is drawn by an effect, such as a brush, after the Free Distort";
                return false;
            }
            for (ai::int32 i = 0; i < fields; ++i)
            {
                if (i == at.paintField) continue;
                AIParserPaintField field = nullptr;
                if (sAIArtStyleParser->GetNthPaintField(parser.get(), i, &field) || field == nullptr) continue;
                if (Paints(field))
                {
                    *why = "another fill or stroke is drawn beside the one this Free Distort is on";
                    return false;
                }
            }
            return true;
        }
    }
    *why = "unknown location";
    return false;
}

ASErr Read(AIArtHandle art, const Location& at, State* state)
{
    *state = State();
    ScopedParser parser;
    AIArtStyleHandle style = nullptr;
    AIParserLiveEffect effect = nullptr;
    ASErr err = Locate(art, at, parser, &style, &effect);
    if (err) return err;

    AILiveEffectParameters params = nullptr;
    err = sAIArtStyleParser->GetLiveEffectParams(effect, &params);
    if (err) return err;
    if (params == nullptr) return kNoErr;   // an empty effect: the identity

    state->entryCount = sAIDictionary->Size(params);
    state->hasSource = ReadEight(params, kSourceKeys, &state->source);
    state->hasDestination = ReadEight(params, kDestinationKeys, &state->destination);
    return kNoErr;
}

ASErr Write(AIArtHandle art, const Location& at, const fdmath::Rect& source,
            const fdmath::Quad& destination, std::string* report)
{
    ScopedParser parser;
    AIArtStyleHandle style = nullptr;
    AIParserLiveEffect effect = nullptr;
    ASErr err = Locate(art, at, parser, &style, &effect);
    if (err) return err;

    // A location read from text does not know whether its paint field is a
    // fill or a stroke; the style does.
    Location described = at;
    if (at.kind == Location::Kind::kPaint)
    {
        AIParserPaintField field = nullptr;
        if (!sAIArtStyleParser->GetNthPaintField(parser.get(), at.paintField, &field) && field != nullptr)
            described.fill = sAIArtStyleParser->IsFill(field) != 0;
    }

    AILiveEffectParameters current = nullptr;
    err = sAIArtStyleParser->GetLiveEffectParams(effect, &current);
    if (err) return err;

    // A fresh dictionary, never the one the parser handed back: that one
    // belongs to the style, and a style is shared by every object wearing it
    // -- an object and its duplicate, for a start -- so writing into it in
    // place would move all of them.
    AILiveEffectParameters fresh = nullptr;
    err = sAILiveEffect->CreateLiveEffectParameters(&fresh);
    if (err) return err;
    if (current != nullptr) err = sAIDictionary->Copy(fresh, current);
    if (!err) err = WriteEight(fresh, kSourceKeys, fdmath::RectQuad(source));
    if (!err) err = WriteEight(fresh, kDestinationKeys, destination);
    if (err)
    {
        sAIDictionary->Release(fresh);
        return err;
    }

    err = sAIArtStyleParser->SetLiveEffectParams(effect, fresh);
    // Whether the parser keeps its own reference is not documented. Ask the
    // dictionary: AddRef returns the new count. With the parser holding one,
    // ours is released; without, it is left for the style to own, which at
    // worst leaks one small dictionary rather than freeing one in use.
    const ai::int32 countWithProbe = sAIDictionary->AddRef(fresh);
    sAIDictionary->Release(fresh);
    const bool parserHoldsReference = countWithProbe >= 3;

    AIArtStyleHandle newStyle = nullptr;
    if (!err) err = sAIArtStyleParser->CreateNewStyle(parser.get(), &newStyle);
    if (!err && newStyle) err = sAIArtStyle->SetArtStyle(art, newStyle);
    if (parserHoldsReference) sAIDictionary->Release(fresh);

    if (report)
    {
        std::ostringstream o;
        o << "write " << Describe(described) << ": source " << Describe(source)
          << " destination " << Describe(destination)
          << " (dictionary refs with probe " << countWithProbe
          << (parserHoldsReference ? ", released ours" : ", kept ours")
          << ", style " << (newStyle == style ? "unchanged" : "replaced")
          << ", result " << err << ")\n";
        *report += o.str();
    }
    return err;
}

ASErr GeometricBounds(AIArtHandle art, fdmath::Rect* bounds)
{
    // kControlBounds cannot be combined with the no-stroke flags at all, and
    // kNoExtendedBounds does not imply kNoStrokeBounds whatever the header
    // says; these three together are what the DOM calls geometricBounds.
    AIRealRect r = { 0, 0, 0, 0 };
    const ASErr err = sAIArt->GetArtTransformBounds(art, nullptr,
        kVisibleBounds | kNoStrokeBounds | kNoExtendedBounds, &r);
    if (err) return err;
    *bounds = fdmath::MakeRect(r.left, r.top, r.right, r.bottom);
    return kNoErr;
}

namespace
{
    /** One question to Adobe's edit path; see MeasureInputBounds. Returns
        true when it answered with a rectangle, which is left in `bounds`,
        with the destination it committed in `drawn` when it wrote one, and
        always leaves the art wearing `restore`: the style it had before the
        question, which is the style before an identity was appended to ask
        about when there was no Free Distort to ask about. */
    bool AskAdobe(AIArtHandle art, const Location& at, AIArtStyleHandle restore, fdmath::Rect* bounds,
                  fdmath::Quad* drawn, bool* haveDrawn, std::ostringstream& o)
    {
    *haveDrawn = false;
    const AIArtStyleHandle originalStyle = restore;

    ASErr editErr = kCantHappenErr;
    if (sASUserInteraction != nullptr)
    {
        ScopedParser parser;
        AIArtStyleHandle style = nullptr;
        AIParserLiveEffect effect = nullptr;
        editErr = Locate(art, at, parser, &style, &effect);
        if (!editErr)
        {
            const ASInteractionAllowed previous = sASUserInteraction->GetInteractionAllowed();
            sASUserInteraction->SetInteractionAllowed(kASInteractWithNone);
            editErr = sAIArtStyleParser->EditEffectParameters(style, effect);
            sASUserInteraction->SetInteractionAllowed(previous);
        }
        o << "silent edit returned " << editErr << "; ";
    }
    else
    {
        o << "no user interaction suite; ";
    }

    State committed;
    bool adobeAnswered = false;
    if (!editErr && !fd::Read(art, at, &committed) && committed.hasSource &&
        fdmath::IsAxisAlignedRect(committed.source, 1e-6))
    {
        *bounds = fdmath::BoundingRect(committed.source);
        adobeAnswered = true;
        o << "Adobe chose source " << fd::Describe(*bounds) << "; ";
        if (committed.hasDestination)
        {
            *drawn = committed.destination;
            *haveDrawn = true;
        }
    }

    // Put the document back. UndoChanges discards what this context changed,
    // which is exactly the silent commit when nothing else was written first.
    AIArtStyleHandle afterStyle = nullptr;
    sAIArtStyle->GetArtStyle(art, &afterStyle);
    if (afterStyle != originalStyle)
    {
        const ASErr undoErr = sAIUndo->UndoChanges();
        AIArtStyleHandle restored = nullptr;
        sAIArtStyle->GetArtStyle(art, &restored);
        o << "UndoChanges returned " << undoErr << " and "
          << (restored == originalStyle ? "restored the original style" : "did not restore it");
        if (restored != originalStyle && originalStyle != nullptr)
        {
            const ASErr setErr = sAIArtStyle->SetArtStyle(art, originalStyle);
            o << ", so the style was set back directly (result " << setErr << ")";
        }
        o << "; ";
    }
    else
    {
        o << "style unchanged; ";
    }
    return adobeAnswered;
    }

    /** The box Adobe's edit path reports when its effect has not rendered
        the art it is asked about: 100 pt square at the origin. Seen for
        embedded images, which the effect never processes, and now and then
        for art whose Free Distort was added a moment before. */
    bool IsUnrenderedAnswer(const fdmath::Rect& r)
    {
        return r.left == 0.0 && r.top == 100.0 && r.right == 100.0 && r.bottom == 0.0;
    }
}

ASErr MeasureInputBounds(AIArtHandle art, const Location* at, fdmath::Rect* bounds,
                         BoundsSource* how, std::string* report,
                         fdmath::Quad* drawnQuad, bool* haveDrawnQuad)
{
    std::ostringstream o;
    ASErr err = kNoErr;
    if (at != nullptr)
    {
        State before;
        err = Read(art, *at, &before);
        if (err) return err;
    }
    if (haveDrawnQuad) *haveDrawnQuad = false;

    fdmath::Rect geometry;
    const bool haveGeometry = GeometricBounds(art, &geometry) == kNoErr;

    AIArtStyleHandle restore = nullptr;
    sAIArtStyle->GetArtStyle(art, &restore);

    // With no Free Distort yet, the question is about the one an edit would
    // add, so one is added to ask about. Each question's UndoChanges takes it
    // away again along with Adobe's commit, so a second question adds it anew.
    Location asked;
    auto prepare = [&]() -> bool {
        if (at != nullptr) { asked = *at; return true; }
        // AppendIdentity leaves the style as it found it when it fails.
        const ASErr appendErr = AppendIdentity(art, &asked);
        if (appendErr) o << "could not add a Free Distort to ask about (" << appendErr << "); ";
        else o << "added a Free Distort to ask about; ";
        return appendErr == kNoErr;
    };

    fdmath::Quad drawn;
    bool haveDrawn = false;
    bool adobeAnswered = false;
    if (prepare())
    {
        // Adobe's edit path answers from what its effect last rendered, so
        // make sure the effect has run on this art before asking.
        AIArtHandle styled = nullptr;
        sAIArtStyle->GetStyledArt(art, &styled);
        adobeAnswered = AskAdobe(art, asked, restore, bounds, &drawn, &haveDrawn, o);
    }
    if (adobeAnswered && IsUnrenderedAnswer(*bounds) && !(haveGeometry && IsUnrenderedAnswer(geometry)))
    {
        o << "that is the box Adobe reports before its effect has rendered; redrawing and asking again; ";
        adobeAnswered = false;
        if (prepare())
        {
            sAIDocument->RedrawDocument();
            AIArtHandle styled = nullptr;
            sAIArtStyle->GetStyledArt(art, &styled);
            adobeAnswered = AskAdobe(art, asked, restore, bounds, &drawn, &haveDrawn, o);
        }
        if (adobeAnswered && IsUnrenderedAnswer(*bounds))
        {
            o << "the same box again; ";
            adobeAnswered = false;
        }
    }

    if (adobeAnswered)
    {
        *how = BoundsSource::kAdobe;
        // With no Free Distort yet, what Adobe drew is only the identity it
        // was asked about.
        if (at != nullptr && haveDrawn && drawnQuad && haveDrawnQuad)
        {
            *drawnQuad = drawn;
            *haveDrawnQuad = true;
        }
    }
    else
    {
        err = GeometricBounds(art, bounds);
        if (err) return err;
        *how = BoundsSource::kGeometric;
        o << "fell back to geometric bounds " << Describe(*bounds) << "; ";
    }

    if (report) *report += o.str() + "\n";
    return kNoErr;
}

namespace
{
    /** Live effects in one art object's own appearance, not counting the
        Free Distort at `skip`; a brush or aligned stroke counts as one. An
        appearance that cannot be read counts as having one. */
    int OtherLiveEffects(AIArtHandle art, const Location* skip)
    {
        AIArtStyleHandle style = nullptr;
        if (sAIArtStyle->GetArtStyle(art, &style) || style == nullptr) return 0;
        ScopedParser parser;
        if (!parser || sAIArtStyleParser->ParseStyle(parser.get(), style)) return 1;
        int n = sAIArtStyleParser->CountPreEffects(parser.get()) + sAIArtStyleParser->CountPostEffects(parser.get());
        const ai::int32 fields = sAIArtStyleParser->CountPaintFields(parser.get());
        for (ai::int32 i = 0; i < fields; ++i)
        {
            AIParserPaintField field = nullptr;
            if (sAIArtStyleParser->GetNthPaintField(parser.get(), i, &field) || field == nullptr) continue;
            n += sAIArtStyleParser->CountEffectsOfPaintField(field);
            if (PaintsThroughEffect(field)) ++n;
        }
        return skip != nullptr ? n - 1 : n;
    }
}

bool AskAdobeForBounds(AIArtHandle art, const Location* at, std::string* why)
{
    bool text = false, image = false, unknown = false;
    bool effects = OtherLiveEffects(art, at) > 0;
    std::vector<AIArtHandle> stack(1, art);
    bool top = true;
    while (!stack.empty() && !image)
    {
        const AIArtHandle a = stack.back();
        stack.pop_back();
        if (!top && OtherLiveEffects(a, nullptr) > 0) effects = true;
        top = false;
        short type = kUnknownArt;
        sAIArt->GetArtType(a, &type);
        switch (type)
        {
            case kPathArt:
                break;
            case kGroupArt:
            case kCompoundPathArt:
            {
                AIArtHandle child = nullptr;
                if (sAIArt->GetArtFirstChild(a, &child)) break;
                while (child != nullptr)
                {
                    stack.push_back(child);
                    AIArtHandle next = nullptr;
                    if (sAIArt->GetArtSibling(child, &next)) break;
                    child = next;
                }
                break;
            }
            case kTextFrameArt:
                text = true;
                break;
            case kRasterArt:
            case kPlacedArt:
            case kForeignArt:
                image = true;
                break;
            default:
                unknown = true;
                break;
        }
    }
    if (image) { *why = "it holds an image, and Adobe's edit path is not asked about images"; return false; }
    if (text) { *why = "it holds text, which Adobe measures by its glyphs"; return true; }
    if (effects) { *why = "another live effect can change the geometry the Free Distort receives"; return true; }
    if (unknown) { *why = "it holds a kind of art whose inside is not walked"; return true; }
    *why = "paths only, and no other live effect: Adobe's answer is their geometric bounds";
    return false;
}

ASErr AppendIdentity(AIArtHandle art, Location* at)
{
    AILiveEffectHandle effect = nullptr;
    ASErr err = sAILiveEffect->GetLiveEffectHandleByName(kAdobeFreeDistortName, &effect);
    if (err) return err;
    if (effect == nullptr) return kBadParameterErr;

    std::vector<Location> before;
    err = FindAll(art, &before);
    if (err) return err;

    AIArtStyleHandle style = nullptr;
    err = sAIArtStyle->GetArtStyle(art, &style);
    if (err) return err;
    const AIArtStyleHandle original = style;
    if (style == nullptr)
    {
        // Groups and other containers often have no style at all until one is
        // given to them.
        ScopedParser empty;
        if (!empty) return kCantHappenErr;
        err = sAIArtStyleParser->CreateNewStyle(empty.get(), &style);
        if (err) return err;
    }

    // An empty dictionary renders as the identity, which is also what the
    // effect holds between being added from the menu and its dialog closing.
    AILiveEffectParameters params = nullptr;
    err = sAILiveEffect->CreateLiveEffectParameters(&params);
    if (err) return err;
    AIArtStyleHandle merged = nullptr;
    err = sAILiveEffect->NewArtStyleByMergingLiveEffect(style, effect, params, kAppendLiveEffectToStyle, &merged);
    sAIDictionary->Release(params);
    if (err) return err;
    err = sAIArtStyle->SetArtStyle(art, merged);
    if (err) return err;

    // Appended, so normally the last post-effect; found as the one that was
    // not there before, wherever the merge put it. If it cannot be found,
    // the style goes back as it was: nothing may be left behind.
    std::vector<Location> after;
    err = FindAll(art, &after);
    ai::int32 added = -1;
    if (!err && after.size() == before.size() + 1)
    {
        for (size_t i = 0; i < after.size() && added < 0; ++i)
        {
            bool old = false;
            for (const Location& b : before) old = old || b.Same(after[i]);
            if (!old) added = static_cast<ai::int32>(i);
        }
    }
    if (added < 0)
    {
        if (original != nullptr) sAIArtStyle->SetArtStyle(art, original);
        else sAIUndo->UndoChanges();
        return err ? err : kCantHappenErr;
    }
    *at = after[static_cast<size_t>(added)];
    return kNoErr;
}

ASErr AppendIdentityToPaintField(AIArtHandle art, ai::int32 paintField, Location* at)
{
    AILiveEffectHandle handle = nullptr;
    ASErr err = sAILiveEffect->GetLiveEffectHandleByName(kAdobeFreeDistortName, &handle);
    if (err) return err;
    if (handle == nullptr) return kBadParameterErr;

    AIArtStyleHandle style = nullptr;
    err = sAIArtStyle->GetArtStyle(art, &style);
    if (err) return err;
    if (style == nullptr) return kBadParameterErr;
    ScopedParser parser;
    if (!parser) return kCantHappenErr;
    err = sAIArtStyleParser->ParseStyle(parser.get(), style);
    if (err) return err;
    if (paintField < 0 || paintField >= sAIArtStyleParser->CountPaintFields(parser.get())) return kBadParameterErr;
    AIParserPaintField field = nullptr;
    err = sAIArtStyleParser->GetNthPaintField(parser.get(), paintField, &field);
    if (err) return err;
    if (field == nullptr) return kBadParameterErr;

    AILiveEffectParameters params = nullptr;
    err = sAILiveEffect->CreateLiveEffectParameters(&params);
    if (err) return err;
    AIParserLiveEffect effect = nullptr;
    err = sAIArtStyleParser->NewParserLiveEffect(handle, params, &effect);
    sAIDictionary->Release(params);
    if (err) return err;
    const ai::int32 count = sAIArtStyleParser->CountEffectsOfPaintField(field);
    err = sAIArtStyleParser->InsertNthEffectOfPaintField(parser.get(), field, -1, effect);
    if (err)
    {
        sAIArtStyleParser->DisposeParserLiveEffect(effect);
        return err;
    }
    AIArtStyleHandle rebuilt = nullptr;
    err = sAIArtStyleParser->CreateNewStyle(parser.get(), &rebuilt);
    if (err) return err;
    err = sAIArtStyle->SetArtStyle(art, rebuilt);
    if (err) return err;

    Location l;
    l.kind = Location::Kind::kPaint;
    l.paintField = paintField;
    l.index = count;
    l.fill = sAIArtStyleParser->IsFill(field) != 0;
    State check;
    err = Read(art, l, &check);
    if (err) return err;
    *at = l;
    return kNoErr;
}

ASErr AppendIdentityAsPreEffect(AIArtHandle art, Location* at)
{
    AILiveEffectHandle handle = nullptr;
    ASErr err = sAILiveEffect->GetLiveEffectHandleByName(kAdobeFreeDistortName, &handle);
    if (err) return err;
    if (handle == nullptr) return kBadParameterErr;

    AIArtStyleHandle style = nullptr;
    err = sAIArtStyle->GetArtStyle(art, &style);
    if (err) return err;
    if (style == nullptr) return kBadParameterErr;
    ScopedParser parser;
    if (!parser) return kCantHappenErr;
    err = sAIArtStyleParser->ParseStyle(parser.get(), style);
    if (err) return err;

    AILiveEffectParameters params = nullptr;
    err = sAILiveEffect->CreateLiveEffectParameters(&params);
    if (err) return err;
    AIParserLiveEffect effect = nullptr;
    err = sAIArtStyleParser->NewParserLiveEffect(handle, params, &effect);
    sAIDictionary->Release(params);
    if (err) return err;
    const ai::int32 count = sAIArtStyleParser->CountPreEffects(parser.get());
    err = sAIArtStyleParser->InsertNthPreEffect(parser.get(), -1, effect);
    if (err)
    {
        sAIArtStyleParser->DisposeParserLiveEffect(effect);
        return err;
    }
    AIArtStyleHandle rebuilt = nullptr;
    err = sAIArtStyleParser->CreateNewStyle(parser.get(), &rebuilt);
    if (err) return err;
    err = sAIArtStyle->SetArtStyle(art, rebuilt);
    if (err) return err;

    Location l;
    l.kind = Location::Kind::kPre;
    l.index = count;
    State check;
    err = Read(art, l, &check);
    if (err) return err;
    *at = l;
    return kNoErr;
}

std::string Describe(const fdmath::Rect& r)
{
    return "[" + Num(r.left) + " " + Num(r.top) + " " + Num(r.right) + " " + Num(r.bottom) + "]";
}

std::string Describe(const fdmath::Quad& q)
{
    std::string s = "(";
    for (int i = 0; i < 4; ++i)
        s += (i ? " " : "") + Num(q.c[i].h) + "," + Num(q.c[i].v);
    return s + ")";
}

std::string Describe(const State& s)
{
    std::string out = "entries " + std::to_string(s.entryCount);
    out += s.hasSource ? " src " + Describe(s.source) : " src (absent)";
    out += s.hasDestination ? " dst " + Describe(s.destination) : " dst (absent)";
    return out;
}

} // namespace fd
