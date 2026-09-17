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

//  FreeDistortEffect.h -- reading and writing Adobe's own Free Distort.
//
//  The document state this plugin edits is exactly and only the parameter
//  dictionary of Adobe's "Adobe Free Distort" live effect: sixteen reals,
//  src0h..src3v and dst0h..dst3v. Nothing is added to it. Every write replaces
//  those sixteen values in a fresh copy of the dictionary, carries every other
//  entry across untouched, and puts the rebuilt style back on the art, which
//  is what makes Adobe's effect run again.

#ifndef __FREEDISTORTEFFECT_H__
#define __FREEDISTORTEFFECT_H__

#include "IllustratorSDK.h"
#include "QuadMath.h"

#include <string>
#include <vector>

namespace fd
{
    /** One Free Distort as stored. */
    struct State
    {
        /** All eight src keys were present and real. */
        bool hasSource = false;
        /** All eight dst keys were present and real. */
        bool hasDestination = false;
        fdmath::Quad source;
        fdmath::Quad destination;
        ai::uint32 entryCount = 0;
    };

    /** Where one Free Distort sits in an appearance. Illustrator accepts the
        effect in three places, and the Appearance panel shows all three: on
        the whole object below every fill and stroke (a post-effect, what
        Effect > Distort & Transform adds by default), inside one fill or
        stroke (with that row targeted), and on the whole object above every
        fill and stroke (a pre-effect, dragged there). */
    struct Location
    {
        enum class Kind { kPost, kPre, kPaint };
        Kind kind = Kind::kPost;
        /** kPaint: the fill or stroke, by its position among the style's
            paint fields. */
        ai::int32 paintField = -1;
        /** The position among post-effects, pre-effects, or that fill's or
            stroke's own effects. */
        ai::int32 index = -1;
        /** kPaint: a fill rather than a stroke. Only for describing it. */
        bool fill = false;

        bool Same(const Location& other) const
        {
            return kind == other.kind && index == other.index &&
                   (kind != Kind::kPaint || paintField == other.paintField);
        }
    };

    inline Location PostEffect(ai::int32 index)
    {
        Location at;
        at.index = index;
        return at;
    }

    /** The test bridge's spelling: "2" for post-effect 2, "pre:0" for
        pre-effect 0, "paint:1:0" for effect 0 of paint field 1. */
    std::string LocationText(const Location& at);
    bool ParseLocation(const std::string& text, Location* at);

    /** Every Adobe Free Distort in the art's appearance: pre-effects, then
        each fill's and stroke's own, then post-effects. `focus`, when given,
        receives the position in that list of the one the Appearance panel
        has in focus, or -1. */
    ASErr FindAll(AIArtHandle art, std::vector<Location>* found, ai::int32* focus = nullptr);

    /** Reads the Free Distort at `at`. Fails with kBadParameterErr if the
        effect there is not Adobe Free Distort. */
    ASErr Read(AIArtHandle art, const Location& at, State* state);

    /** Writes a source rectangle and destination quad. `report`, when given,
        receives a line describing what was done. */
    ASErr Write(AIArtHandle art, const Location& at, const fdmath::Rect& source,
                const fdmath::Quad& destination, std::string* report = nullptr);

    /** How MeasureInputBounds arrived at its answer. */
    enum class BoundsSource
    {
        /** Adobe's own edit path chose the source rectangle. */
        kAdobe,
        /** Adobe's edit path could not be used, and the art's geometric
            bounds were taken instead. Right whenever nothing ahead of the
            Free Distort in the appearance changes geometry. */
        kGeometric,
        /** The art's geometric bounds, taken without asking Adobe, for art
            whose input bounds Adobe's edit path gives as exactly those; see
            AskAdobeForBounds. */
        kGeometry
    };

    /** Whether the editor has to ask Adobe's edit path for the input bounds
        of the Free Distort at `at` (null: the one an edit would add), or can
        take the art's geometric bounds, which are Adobe's answer for it.
        Adobe is asked as rarely as that allows, because undoing its silent
        commit is what now and then corrupts Illustrator's heap, and most
        often on art holding an image
        (docs/evidence/history/heap-corruption-2026-09-17.txt).

        Asked for: text anywhere in the art, which Adobe measures by its
        glyphs; symbol instances and any other kind of art whose inside is
        not walked here; and any other live effect in the appearance, the
        art's own or a child's, which can change the geometry the Free
        Distort receives. Never asked when the art holds an image, whatever
        else is true: the geometric bounds are taken, and are right unless an
        effect or text is involved as well. `why` says which rule decided. */
    bool AskAdobeForBounds(AIArtHandle art, const Location* at, std::string* why);

    /** The geometric bounds of the art this Free Distort receives as input:
        the rectangle the renderer lays the destination quad onto.

        Asked of Adobe rather than computed. With user interaction switched
        off, asking the effect to edit its parameters does not show its dialog;
        it commits the dictionary its dialog would commit on an untouched OK,
        whose source rectangle is the input bounds by construction -- whatever
        sits ahead of the effect, whatever kind of art it is. That commit is
        render-invariant, and it is undone again here before returning, so the
        document is left as it was found. `report` says what happened.

        The same commit's destination is the quad Adobe draws into, whatever
        shape the stored source had. When Adobe answered and wrote one, it is
        left in `drawnQuad` and `haveDrawnQuad` is set.

        With `at` null the art has no Free Distort yet, and the question is
        about the one the editor would add: an identity is appended for the
        question and taken away again with everything else. */
    ASErr MeasureInputBounds(AIArtHandle art, const Location* at, fdmath::Rect* bounds,
                             BoundsSource* how, std::string* report = nullptr,
                             fdmath::Quad* drawnQuad = nullptr, bool* haveDrawnQuad = nullptr);

    /** Appends an empty Free Distort, which draws the art unchanged, to the
        art's appearance as its last post-effect: where Effect > Distort &
        Transform > Free Distort puts it when no fill or stroke is targeted.
        Returns where it went. */
    ASErr AppendIdentity(AIArtHandle art, Location* at);

    /** The same, as the last effect of one fill or stroke. For the test bridge,
        which needs such an effect without Illustrator's Appearance panel. */
    ASErr AppendIdentityToPaintField(AIArtHandle art, ai::int32 paintField, Location* at);

    /** The same, as the last pre-effect, above every fill and stroke. */
    ASErr AppendIdentityAsPreEffect(AIArtHandle art, Location* at);

    /** Whether the styled result of this Free Distort is the whole of the
        art's styled result: nothing after it in its list, no post-effect
        after it, and for one inside a fill or stroke, no other fill or stroke
        that paints anything. Only then can a drag's outline be read off the
        styled art. `why` says which condition failed. */
    bool OutputIsWholeResult(AIArtHandle art, const Location& at, std::string* why);

    /** Geometric bounds of an art object: the Bezier outline, without strokes
        or the glyph extents of area text. */
    ASErr GeometricBounds(AIArtHandle art, fdmath::Rect* bounds);

    /** As the Appearance panel would place it: "post-effect 0", "fill 1,
        effect 0", "pre-effect 0". */
    std::string Describe(const Location& at);
    std::string Describe(const State& state);
    std::string Describe(const fdmath::Rect& rect);
    std::string Describe(const fdmath::Quad& quad);
}

#endif // __FREEDISTORTEFFECT_H__
