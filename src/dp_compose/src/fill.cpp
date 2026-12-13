// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/fill.hpp"
#include "dp_compose/compose.hpp" // limbDefault, barTicks, styleCapacity
#include "dp_compose/meter_fit.hpp"   // meterGrouping
#include "dp_compose/playability.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace dp
{

float profileGain (FillPowerProfile profile, float progress, std::uint16_t step) noexcept
{
    constexpr float U20 = 24.0f; // ~20% of the 0..127 range
    const float p = std::clamp (progress, 0.0f, 1.0f);
    switch (profile)
    {
        case FillPowerProfile::Constant:     return 0.0f;
        case FillPowerProfile::Straight:     return -U20;
        case FillPowerProfile::RampDown:     return -U20 * p;
        case FillPowerProfile::RampDownHard: return -2.0f * U20 * p;
        case FillPowerProfile::RampUp:       return -3.0f * U20 * (1.0f - p);
        case FillPowerProfile::Accented:     return (step % 2 == 0) ? U20 * 0.5f : 0.0f;
    }
    return 0.0f;
}

// Insert a pedal-hat chick pattern under the fill.
void applyHihatFoot (std::vector<Event>& events, HihatFoot foot, std::uint16_t ticks, const StyleDef& style,
                     float velBase)
{
    const std::uint8_t beatsPerBar = style.timeSignature.first, den = style.timeSignature.second;
    if (foot == HihatFoot::Off || beatsPerBar == 0) return;
    // Where the foot falls: on each beat (x/4), or on each group the bar is
    // felt in (x/8, x/16: 6/8 = 3+3 counts two), never on every short pulse.
    // Eighth adds the eighths between; Backbeat keeps the 2nd, 4th... ones.
    std::vector<std::uint16_t> at;
    const float pulse = static_cast<float> (ticks) / static_cast<float> (beatsPerBar);
    if (den >= 8)
    {
        const auto own = style.beatGrouping ? &*style.beatGrouping : nullptr;
        const int perEighth = std::max (1, den / 8); // pulses in an eighth
        int p = 0, g = 0;
        for (const auto size : meterGrouping (beatsPerBar, den, own))
        {
            for (int k = 0; k < size; ++k)
                if (k == 0 ? (foot != HihatFoot::Backbeat || g % 2 == 1)
                           : (foot == HihatFoot::Eighth && k % perEighth == 0))
                    at.push_back (static_cast<std::uint16_t> (std::lround ((float) (p + k) * pulse)));
            p += size;
            ++g;
        }
    }
    else
    {
        const float stepF = foot == HihatFoot::Eighth ? pulse * 0.5f : pulse;
        const auto step = static_cast<std::uint16_t> (std::max (1.0f, std::round (stepF)));
        int n = 0;
        for (std::uint16_t t = 0; t < ticks; t = static_cast<std::uint16_t> (t + step), ++n)
            if (foot != HihatFoot::Backbeat || n % 2 == 1) at.push_back (t); // beats 2 and 4, not 1 and 3
    }
    for (const std::uint16_t t : at)
    {
        Event e;
        e.tick = t;
        e.limb = Limb::LeftFoot;
        e.piece = Piece::PedalHat;
        e.velocity = static_cast<std::uint8_t> (std::clamp (velBase * 0.55f, 1.0f, 100.0f));
        e.articulation = Articulation::Single;
        e.microTimingMs = 0.0f;
        e.priority = 2;
        events.push_back (e);
    }
}

namespace
{
struct RudimentProfile
{
    float density;
    std::uint16_t stride;
    std::uint16_t accentEvery;
    Articulation articulation;
};

// One coarse profile per rudiment family.
RudimentProfile rudimentProfile (bool has, RudimentKind kind)
{
    using RK = RudimentKind;
    if (! has) return { 0.9f, 1, 0, Articulation::Single };
    switch (kind)
    {
        case RK::SingleStrokeRoll:       return { 1.0f, 1, 0, Articulation::Single };
        case RK::TripleStrokeRoll:
        case RK::SixStrokeRoll:
        case RK::MultipleBounceRoll:     return { 1.0f, 1, 3, Articulation::Single };
        case RK::DoubleStrokeOpenRoll:
        case RK::FiveStrokeRoll:
        case RK::SevenStrokeRoll:
        case RK::NineStrokeRoll:         return { 0.85f, 2, 4, Articulation::Single };
        case RK::SingleParadiddle:
        case RK::DoubleParadiddle:
        case RK::ParadiddleDiddle:
        case RK::TripleParadiddle:
        case RK::SingleParadiddleDiddle:
        case RK::DragParadiddle1:
        case RK::DragParadiddle2:        return { 0.8f, 1, 4, Articulation::Single };
        case RK::Flam:
        case RK::FlamTap:
        case RK::FlamAccent:
        case RK::Flamacue:
        case RK::FlamParadiddle:
        case RK::Pataflafla:
        case RK::SwissArmyTriplet:
        case RK::InvertedFlamTap:
        case RK::SingleFlammedMill:
        case RK::FlamParadiddleDiddle:
        case RK::FlamDrag:               return { 0.6f, 2, 2, Articulation::Flam };
        case RK::Drag:
        case RK::SingleDragTap:
        case RK::DoubleDragTap:
        case RK::SingleDragadiddle:
        case RK::SingleRatamacue:
        case RK::DoubleRatamacue:
        case RK::TripleRatamacue:
        case RK::Lesson25:               return { 0.55f, 2, 3, Articulation::Bounce };
        default:                         return { 0.9f, 1, 0, Articulation::Single };
    }
}

bool isTom (Piece p)
{
    switch (p)
    {
        case Piece::HighTom:
        case Piece::HighMidTom:
        case Piece::LowMidTom:
        case Piece::LowTom:
        case Piece::FloorTom:
        case Piece::LowFloorTom:
        case Piece::Rototom1:
        case Piece::Rototom2:
        case Piece::Rototom3:
        case Piece::Rototom4:    return true;
        default:                 return false;
    }
}

// Progressive 8th-note build-up filling the whole bar. Walks the
// available toms low->high; optionally doubles each step with a kick or snare.
std::vector<Event> buildUpFill (const std::vector<Piece>& toms, FillType type, std::uint16_t ticks,
                                std::uint8_t beatsPerBar, float velBase, Rng& rng)
{
    std::vector<Event> out;
    if (toms.empty() || beatsPerBar == 0) return out;
    const float eighth = static_cast<float> (ticks) / (2.0f * static_cast<float> (beatsPerBar));
    const auto step = static_cast<std::uint16_t> (std::max (1.0f, std::round (eighth)));
    std::size_t vi = 0;
    for (std::uint16_t t = 0, n = 0; t < ticks; t = static_cast<std::uint16_t> (t + step), ++n)
    {
        const float progress = static_cast<float> (t) / static_cast<float> (ticks);
        const std::uint8_t vel = static_cast<std::uint8_t> (
            std::clamp (velBase - 15.0f + 30.0f * progress + rng.range (0.0f, 6.0f), 1.0f, 127.0f));
        Piece tom = toms[vi % toms.size()];
        ++vi;
        Event e;
        e.tick = t;
        e.limb = limbDefault (tom);
        e.piece = tom;
        e.velocity = vel;
        e.articulation = Articulation::Single;
        e.microTimingMs = 0.0f;
        e.priority = 6;
        out.push_back (e);
        if (type == FillType::BuildTomKick)
        {
            Event k;
            k.tick = t;
            k.limb = Limb::RightFoot;
            k.piece = Piece::Kick;
            k.velocity = vel;
            k.articulation = Articulation::Single;
            k.microTimingMs = 0.0f;
            k.priority = 5;
            out.push_back (k);
        }
        else if (type == FillType::BuildSnareTom && (n % 2 == 0))
        {
            Event s;
            s.tick = t;
            s.limb = Limb::LeftHand;
            s.piece = Piece::Snare;
            s.velocity = vel;
            s.articulation = Articulation::Single;
            s.microTimingMs = 0.0f;
            s.priority = 5;
            out.push_back (s);
        }
    }
    return out;
}

void applyStop (std::vector<Event>& events, std::uint16_t ticks, float stop)
{
    stop = std::clamp (stop, 0.0f, 0.5f);
    if (stop <= 0.0f) return;
    const std::uint16_t keepUntil =
        static_cast<std::uint16_t> (std::round (static_cast<float> (ticks) * (1.0f - stop)));
    events.erase (
        std::remove_if (events.begin(), events.end(), [keepUntil] (const Event& e) { return e.tick >= keepUntil; }),
        events.end());
}

// Stop modes. Downbeat: clear the fill's opening (gap after the
// downbeat). LastBeat/LastTwoBeats: clear from the last / second-to-last beat tick.
void applyStopMode (std::vector<Event>& events, StopMode mode, std::uint16_t ticks, std::uint8_t beatsPerBar,
                    float fraction)
{
    if (mode == StopMode::None || beatsPerBar == 0) return;
    const float beat = static_cast<float> (ticks) / static_cast<float> (beatsPerBar);
    if (mode == StopMode::Downbeat)
    {
        // Silence between the downbeat and the fill: clear a leading fraction
        // of the bar (keep tick 0 itself as the entry accent).
        const float f = fraction > 0.0f ? std::clamp (fraction, 0.0f, 0.5f) : 0.25f;
        const auto until = static_cast<std::uint16_t> (std::round (static_cast<float> (ticks) * f));
        events.erase (std::remove_if (events.begin(), events.end(),
                                      [until] (const Event& e) { return e.tick != 0 && e.tick < until; }),
                      events.end());
        return;
    }
    // LastBeat = last beat tick, LastTwoBeats = second-to-last.
    const int beatsBack = mode == StopMode::LastTwoBeats ? 2 : 1;
    const auto cut =
        static_cast<std::uint16_t> (std::max (0.0f, std::round (static_cast<float> (ticks) - beatsBack * beat)));
    events.erase (
        std::remove_if (events.begin(), events.end(), [cut] (const Event& e) { return e.tick >= cut && e.tick != 0; }),
        events.end());
}

// Modulation: a periodic velocity wobble across the bar.
void applyModulation (std::vector<Event>& events, float amount, std::uint16_t ticks)
{
    if (amount <= 0.0f || ticks == 0) return;
    const float amt = std::clamp (amount, 0.0f, 1.0f);
    for (auto& e : events)
    {
        const float phase = static_cast<float> (e.tick) / static_cast<float> (ticks);
        const float wobble = std::sin (phase * 6.2831853f * 2.0f) * 18.0f * amt;
        e.velocity = static_cast<std::uint8_t> (std::clamp (static_cast<float> (e.velocity) + wobble, 1.0f, 127.0f));
    }
}

// Length: keep only the last `beats` beats of the bar (the fill
// leads into the downbeat). 0 beats = whole bar. `vary` jitters the length by
// up to one beat. `beatsPerBar`/`ticks` set the grid.
// Keep the last `beats` beats of the fill; returns the tick the fill starts on
// (0 = the whole bar), so the caller lets the groove play the beats before it.
std::uint16_t applyLength (std::vector<Event>& events, std::uint16_t ticks, const StyleDef& style, std::uint8_t beats,
                           float vary, Rng& rng)
{
    const std::uint8_t beatsPerBar = style.timeSignature.first;
    if (beats == 0 || beatsPerBar == 0) return 0;
    float b = static_cast<float> (beats);
    if (vary > 0.0f) b += rng.range (-1.0f, 1.0f) * std::clamp (vary, 0.0f, 1.0f);
    std::uint16_t startTick = 0;
    if (style.timeSignature.second >= 8)
    {
        // In x/8 and x/16 the fill covers whole groups (6/8 = two of three
        // eighths), never a lone short pulse: the last groups that span at
        // least `beats` quarter notes' worth (one x/8 group, two x/16 ones).
        const auto own = style.beatGrouping ? &*style.beatGrouping : nullptr;
        const auto groups = meterGrouping (beatsPerBar, style.timeSignature.second, own);
        const float need = std::max (b, 1.0f) * (float) style.timeSignature.second / 4.0f; // in pulses
        int covered = 0, g = (int) groups.size();
        while (g > 0 && (float) covered < need) covered += groups[(std::size_t) --g];
        if (g == 0) return 0;
        const std::uint16_t perPulse = ticks / beatsPerBar;
        startTick = static_cast<std::uint16_t> ((beatsPerBar - covered) * perPulse);
    }
    else
    {
        if (beats >= beatsPerBar) return 0;
        b = std::clamp (b, 1.0f, static_cast<float> (beatsPerBar));
        const float ticksPerBeat = static_cast<float> (ticks) / static_cast<float> (beatsPerBar);
        startTick = static_cast<std::uint16_t> (std::round (static_cast<float> (ticks) - b * ticksPerBeat));
    }
    events.erase (
        std::remove_if (events.begin(), events.end(), [startTick] (const Event& e) { return e.tick < startTick; }),
        events.end());
    return startTick;
}
std::vector<Event> rawFill (const StyleDef& style, const PersonaDef& persona, float power, std::uint64_t seed,
                            FillPowerProfile profile, const FillDials& dials, std::uint16_t& startTick,
                            std::optional<Event>& landing, bool& openHatLead)
{
    startTick = 0; // whole bar unless a Length shortens it
    landing.reset();
    openHatLead = false;
    const auto& rules = style.fillRules;
    if (rules.pieces.empty()) return {};
    const std::uint16_t ticks = barTicks (style); // the bar of the style's meter, not a whole note
    Rng rng (seed ^ 0xF1170000F1170000ULL);
    const float fillPower = std::clamp (power + 0.20f, 0.0f, 1.0f);
    const float velBase = 60.0f + 60.0f * fillPower;

    // --- Persona colour: first enabled rudiment + tom-groove toms -----------
    bool hasRudiment = false;
    RudimentKind rudiment{};
    std::vector<Piece> personaToms;
    for (const auto& el : persona.personality)
    {
        if (! el.enabled) continue;
        if (auto* r = std::get_if<RudimentElement> (&el.element))
        {
            if (! hasRudiment && ! r->preferred.empty())
            {
                hasRudiment = true;
                rudiment = r->preferred.front();
            }
        }
        else if (auto* tg = std::get_if<TomPatternElement> (&el.element))
        {
            for (const auto& [t, piece] : tg->pattern)
                if (std::find (personaToms.begin(), personaToms.end(), piece) == personaToms.end())
                    personaToms.push_back (piece);
        }
    }
    const RudimentProfile prof = rudimentProfile (hasRudiment, rudiment);

    // Roll voices.
    std::vector<Piece> styleRoll;
    for (Piece p : rules.pieces)
        if (! (p == Piece::Crash1 || p == Piece::Crash2 || p == Piece::Splash || p == Piece::China))
            styleRoll.push_back (p);
    // Only voices the style can play, chosen up front so the fill has
    // no holes (its first beat included): the drummer's tom colour lands on
    // the style's nearest toms; none -> the style's own roll.
    const auto cap = styleCapacity (style);
    const auto unplayable = [&] (Piece p) {
        return cap.count (p) == 0;
    };
    {
        std::vector<Piece> mapped;
        for (Piece p : personaToms)
            if (auto q = nearestInFamily (p, cap); q && std::find (mapped.begin(), mapped.end(), *q) == mapped.end())
                mapped.push_back (*q);
        personaToms = std::move (mapped);
        // Past a full groove a tom drummer reaches for the rest of the toms the
        // style tolerates (its lanes, fills, reach), all of them at full power;
        // the kit pass then lands them on the kit's own toms.
        if (! personaToms.empty() && power > kFullGroove)
        {
            std::vector<Piece> extra;
            for (Piece p : familyOf (Piece::HighTom))
                if (cap.count (p) && std::find (personaToms.begin(), personaToms.end(), p) == personaToms.end())
                    extra.push_back (p);
            const float t = (power - kFullGroove) / (1.0f - kFullGroove);
            const auto n = static_cast<std::size_t> (std::lround (static_cast<float> (extra.size()) * t));
            personaToms.insert (personaToms.end(), extra.begin(), extra.begin() + static_cast<long> (n));
            // Keep the ladder high -> low, the order a tom run reads.
            const auto ladder = familyOf (Piece::HighTom);
            std::sort (personaToms.begin(), personaToms.end(), [&] (Piece a, Piece b) {
                return std::find (ladder.begin(), ladder.end(), a) < std::find (ladder.begin(), ladder.end(), b);
            });
        }
    }
    std::vector<Piece> roll;
    if (! personaToms.empty())
    {
        roll = personaToms;
        for (Piece p : styleRoll)
            if ((p == Piece::Snare || p == Piece::SnareRimshot)
                && std::find (roll.begin(), roll.end(), p) == roll.end())
                roll.push_back (p);
    }
    else
        roll = styleRoll;
    roll.erase (std::remove_if (roll.begin(), roll.end(), unplayable), roll.end());

    // The crash: the style's own, else the one every kit has (: the
    // start and end crash are the drummer's dials), unless the style avoids it.
    std::optional<Piece> crash;
    for (Piece p : rules.pieces)
        if (p == Piece::Crash1 || p == Piece::Crash2)
        {
            crash = p;
            break;
        }
    if (! crash && gestureCapacity (style).count (Piece::Crash1)) crash = Piece::Crash1;
    // The end crash: the drummer's cymbal when it may sound here, else the style's crash.
    std::optional<Piece> endCrash = crash;
    if (dials.endCymbal != EndCymbal::Any && crash)
    {
        const Piece want = dials.endCymbal == EndCymbal::Crash1 ? Piece::Crash1
            : dials.endCymbal == EndCymbal::Crash2              ? Piece::Crash2
            : dials.endCymbal == EndCymbal::China               ? Piece::China
                                                                : Piece::Splash;
        if (playerCapacity (style, persona).count (want)) endCrash = want;
    }

    // Build-up fills short-circuit the normal roll: a progressive
    // 8th-note sequence over the whole bar. A style without toms cannot build
    // up: it plays the normal roll instead of a fill with no hands.
    std::vector<Piece> toms;
    for (Piece p : roll)
        if (isTom (p)) toms.push_back (p);
    if (toms.empty())
        for (Piece p : rules.pieces)
            if (isTom (p)) toms.push_back (p);
    if ((dials.fillType == FillType::BuildTom || dials.fillType == FillType::BuildTomKick
         || dials.fillType == FillType::BuildSnareTom)
        && ! toms.empty())
    {
        std::sort (toms.begin(), toms.end()); // low->high by enum order
        auto bu = buildUpFill (toms, dials.fillType, ticks, style.timeSignature.first, velBase, rng);
        applyHihatFoot (bu, dials.hihatFoot, ticks, style, velBase);
        if (crash && rng.nextFloat() < dials.endCrash)
        {
            Event e;
            e.tick = 0;
            e.limb = Limb::RightHand;
            e.piece = *endCrash;
            e.velocity = static_cast<std::uint8_t> (std::clamp (velBase + 15.0f, 1.0f, 127.0f));
            e.articulation = Articulation::Single;
            e.microTimingMs = 0.0f;
            e.priority = 7;
            landing = e; // on the next bar's downbeat, as every fill's end crash
        }
        std::stable_sort (bu.begin(), bu.end(), [] (const Event& a, const Event& b) { return a.tick < b.tick; });
        return bu;
    }

    // Groove fill type: use only kick/snare/toms, drop hats from the
    // roll (the groove's own hat keeps playing in the merge).
    const bool grooveFill = dials.fillType == FillType::Groove;
    if (grooveFill)
        roll.erase (std::remove_if (roll.begin(), roll.end(),
                                    [] (Piece p) {
                                        return p == Piece::ClosedHat || p == Piece::HalfOpenHat || p == Piece::OpenHat
                                            || p == Piece::PedalHat;
                                    }),
                    roll.end());

    // One roll stroke at tick t. A Groove fill plays it with the left hand:
    // the right hand keeps the groove's hat throughout.
    const auto rollStroke = [&] (std::uint16_t t, Piece piece, float jitter, float micro) {
        const bool accented = prof.accentEvery > 0 && (t % prof.accentEvery) == 0;
        const float progress = static_cast<float> (t) / static_cast<float> (std::max<std::uint16_t> (ticks, 1));
        Event e;
        e.tick = t;
        e.limb = grooveFill ? Limb::LeftHand : limbDefault (piece);
        e.piece = piece;
        e.velocity = static_cast<std::uint8_t> (std::clamp (
            velBase + jitter + (accented ? 18.0f : 0.0f) + profileGain (profile, progress, t), 1.0f, 127.0f));
        e.articulation = prof.articulation;
        e.microTimingMs = micro;
        e.priority = 6;
        return e;
    };

    std::vector<Event> out;
    bool plays = false; // the roll has a chance to sound (density above 0)
    if (! roll.empty())
    {
        // Simplify thins the fill: half its strokes at 50 %, toward none at the top (the
        // fill still plays its first beat).
        const float simpleScale = std::max (0.05f, 1.0f - std::clamp (dials.simplify, 0.0f, 1.0f));
        // Style/Drummer balance: drummer side (1.0) is busier, style
        // side (0.0) sparser; +/-25% around centre.
        const float balanceScale = 0.75f + 0.5f * std::clamp (dials.styleDrummerBalance, 0.0f, 1.0f);
        const float density =
            std::clamp (rules.density * prof.density * std::max (dials.densityScale, 0.0f) * simpleScale * balanceScale,
                        0.0f, 1.0f);
        plays = density > 0.0f;

        std::vector<Piece> tomVoices;
        for (Piece p : roll)
            if (isTom (p)) tomVoices.push_back (p);
        if (! tomVoices.empty())
        {
            const std::size_t keep = std::max<std::size_t> (
                1,
                static_cast<std::size_t> (
                    std::round (static_cast<float> (tomVoices.size()) * std::clamp (dials.tomRange, 0.0f, 1.0f))));
            const std::size_t start = tomVoices.size() > keep ? tomVoices.size() - keep : 0;
            tomVoices = std::vector<Piece> (tomVoices.begin() + static_cast<long> (start), tomVoices.end());
            bool descending;
            switch (dials.tomDirection)
            {
                case TomDirection::Down: descending = true; break;
                case TomDirection::Up:   descending = false; break;
                default:                 descending = (rng.nextU32() & 1u) != 0; break; // Random
            }
            if (descending) std::reverse (tomVoices.begin(), tomVoices.end());
        }

        // Uniformity + Simplify: truncate the roll's distinct
        // voices toward 1. The two combine (Simplify also forces fewer voices).
        {
            const std::size_t full = roll.size();
            const float collapse = std::clamp (std::max (dials.uniformity, dials.simplify * 0.7f), 0.0f, 1.0f);
            const std::size_t keep = std::max<std::size_t> (
                1, static_cast<std::size_t> (std::round (static_cast<float> (full) * (1.0f - collapse))));
            roll.resize (std::min (keep, full));
        }

        for (std::uint16_t t = 0; t < ticks; ++t)
        {
            if (prof.stride > 1 && (t % prof.stride) != 0) continue;
            if (rng.nextFloat() >= density) continue;
            std::size_t idx = (static_cast<std::size_t> (t) * roll.size()) / ticks;
            Piece piece = roll[std::min (idx, roll.size() - 1)];
            if (! tomVoices.empty() && rng.nextFloat() < dials.tomFocus)
            {
                std::size_t ti = (static_cast<std::size_t> (t) * tomVoices.size()) / ticks;
                piece = tomVoices[std::min (ti, tomVoices.size() - 1)];
            }
            else if (rng.nextFloat() < dials.snareFocus)
                piece = substitutePiece (Piece::Snare, cap).value_or (piece); // snare's stand-in
            else if (dials.hatFocus > 0.0f && rng.nextFloat() < dials.hatFocus)
                piece = substitutePiece (Piece::ClosedHat, cap).value_or (piece); // the hat (or its stand-in)

            const float jitter = rng.range (0.0f, 10.0f);
            const float micro = (t % 2 == 1 && rng.nextFloat() < dials.shuffle) ? 12.0f : 0.0f;
            out.push_back (rollStroke (t, piece, jitter, micro));
        }

        // S/T emphasis: a second hand on the same tick -- not in a Groove fill,
        // whose other hand keeps the hat.
        if (dials.stEmph > 0.0f && ! grooveFill)
        {
            Piece lowTom = Piece::FloorTom;
            for (Piece p : roll)
                if (p == Piece::FloorTom || p == Piece::LowFloorTom || p == Piece::LowTom)
                {
                    lowTom = p;
                    break;
                }
            std::vector<Event> doubles;
            for (const auto& e : out)
            {
                if (rng.nextFloat() >= dials.stEmph) continue;
                std::optional<Piece> add;
                if (e.piece == Piece::FloorTom || e.piece == Piece::LowFloorTom || e.piece == Piece::LowTom)
                    add = Piece::Snare;
                else if (e.piece == Piece::Snare || e.piece == Piece::SnareRimshot)
                    add = lowTom;
                if (add)
                {
                    Event d;
                    d.tick = e.tick;
                    d.limb = limbDefault (*add);
                    d.piece = *add;
                    d.velocity = static_cast<std::uint8_t> (std::max (1, e.velocity - 10));
                    d.articulation = Articulation::Single;
                    d.microTimingMs = e.microTimingMs;
                    d.priority = 5;
                    doubles.push_back (d);
                }
            }
            out.insert (out.end(), doubles.begin(), doubles.end());
        }

        // Snare crash.
        if (dials.snareCrash > 0.0f)
        {
            const Piece cr = crash.value_or (Piece::Crash1);
            std::vector<Event> adds;
            for (const auto& e : out)
                if ((e.piece == Piece::Snare || e.piece == Piece::SnareRimshot) && rng.nextFloat() < dials.snareCrash)
                {
                    Event a;
                    a.tick = e.tick;
                    a.limb = Limb::RightHand;
                    a.piece = cr;
                    a.velocity = e.velocity;
                    a.articulation = Articulation::Single;
                    a.microTimingMs = e.microTimingMs;
                    a.priority = 6;
                    adds.push_back (a);
                }
            out.insert (out.end(), adds.begin(), adds.end());
        }

        // Ghost notes on empty ticks.
        if (dials.ghosts > 0.0f)
        {
            std::unordered_set<std::uint16_t> occupied;
            for (const auto& e : out) occupied.insert (e.tick);
            for (std::uint16_t t = 0; t < ticks; ++t)
            {
                if (occupied.count (t)) continue;
                if (rng.nextFloat() >= dials.ghosts) continue;
                const std::uint8_t vel =
                    static_cast<std::uint8_t> (std::clamp (velBase * 0.35f + rng.range (0.0f, 6.0f), 1.0f, 60.0f));
                Event e;
                e.tick = t;
                e.limb = Limb::LeftHand;
                e.piece = Piece::Snare;
                e.velocity = vel;
                e.articulation = Articulation::Single;
                e.microTimingMs = 0.0f;
                e.priority = 3;
                out.push_back (e);
            }
        }

        // Double strokes: a quieter same-hand echo a 32nd note
        // later. A 32nd is half a 16th-grid tick, so place it on the next tick
        // with a negative micro-offset when the echo would land mid-tick.
        if (dials.doubleStrokes > 0.0f)
        {
            std::vector<Event> echoes;
            for (const auto& e : out)
            {
                if (e.tick + 1 >= ticks) continue;
                if (rng.nextFloat() >= dials.doubleStrokes) continue;
                Event d = e;
                d.tick = static_cast<std::uint16_t> (e.tick + 1);
                d.velocity = static_cast<std::uint8_t> (std::max (1, e.velocity - 18));
                d.articulation = Articulation::Single;
                d.microTimingMs = e.microTimingMs - 20.0f; // pull back ~half a tick
                d.priority = static_cast<std::uint8_t> (std::max (1, e.priority - 1));
                echoes.push_back (d);
            }
            out.insert (out.end(), echoes.begin(), echoes.end());
        }

        // Kick: single kicks on empty ticks, optional 32nd doubles,
        // optional cymbal topping.
        if (dials.kickSingles > 0.0f)
        {
            const Piece cymb = crash.value_or (Piece::Crash1);
            std::unordered_set<std::uint16_t> occupied;
            for (const auto& e : out) occupied.insert (e.tick);
            std::vector<Event> kicks;
            for (std::uint16_t t = 0; t < ticks; ++t)
            {
                if (occupied.count (t)) continue;
                if (rng.nextFloat() >= dials.kickSingles) continue;
                const std::uint8_t vel =
                    static_cast<std::uint8_t> (std::clamp (velBase + rng.range (0.0f, 8.0f), 1.0f, 127.0f));
                Event k;
                k.tick = t;
                k.limb = Limb::RightFoot;
                k.piece = Piece::Kick;
                k.velocity = vel;
                k.articulation = Articulation::Single;
                k.microTimingMs = 0.0f;
                k.priority = 5;
                kicks.push_back (k);
                if (t + 1 < ticks && ! occupied.count (static_cast<std::uint16_t> (t + 1))
                    && rng.nextFloat() < dials.kickDoubles)
                {
                    Event k2 = k;
                    k2.tick = static_cast<std::uint16_t> (t + 1);
                    k2.velocity = static_cast<std::uint8_t> (std::max (1, vel - 12));
                    k2.microTimingMs = -20.0f;
                    kicks.push_back (k2);
                }
                if (rng.nextFloat() < dials.kickCymbal)
                {
                    Event c;
                    c.tick = t;
                    c.limb = Limb::RightHand;
                    c.piece = cymb;
                    c.velocity = vel;
                    c.articulation = Articulation::Single;
                    c.microTimingMs = 0.0f;
                    c.priority = 6;
                    kicks.push_back (c);
                }
            }
            out.insert (out.end(), kicks.begin(), kicks.end());
        }
    }

    // --- Set B: fill-ending ornaments -------------
    const float eighth = static_cast<float> (ticks)
        / (2.0f * static_cast<float> (std::max<std::uint8_t> (style.timeSignature.first, 1)));
    const auto eighthTicks = static_cast<std::uint16_t> (std::max (1.0f, std::round (eighth)));

    // Early: end on the "4+", an eighth before the last beat. Drop
    // everything after that tick (the downbeat crash at 0 is added later).
    if (dials.early > 0.0f && rng.nextFloat() < dials.early)
    {
        const float ticksPerBeat =
            static_cast<float> (ticks) / static_cast<float> (std::max<std::uint8_t> (style.timeSignature.first, 1));
        const auto cut = static_cast<std::uint16_t> (std::round (static_cast<float> (ticks) - ticksPerBeat - eighth));
        out.erase (
            std::remove_if (out.begin(), out.end(), [cut] (const Event& e) { return e.tick > cut && e.tick != 0; }),
            out.end());
    }

    // The fill's span (first/last occupied tick) for the ornaments below.
    std::uint16_t firstTick = ticks, lastTick = 0;
    for (const auto& e : out)
    {
        if (e.tick != 0)
        {
            firstTick = std::min (firstTick, e.tick);
            lastTick = std::max (lastTick, e.tick);
        }
    }

    // Chimes: a triangle right before the bar end.
    if (dials.chimes > 0.0f && rng.nextFloat() < dials.chimes && ticks >= 2)
    {
        Event c;
        c.tick = static_cast<std::uint16_t> (ticks - 1);
        c.limb = Limb::RightHand;
        c.piece = Piece::Triangle;
        c.velocity = static_cast<std::uint8_t> (std::clamp (velBase - 10.0f, 1.0f, 127.0f));
        c.articulation = Articulation::Single;
        c.microTimingMs = 0.0f;
        c.priority = 4;
        out.push_back (c);
    }

    // Hat ending: an open hat an eighth before the end.
    if (dials.hatEnding > 0.0f && rng.nextFloat() < dials.hatEnding && ticks > eighthTicks)
    {
        Event h;
        h.tick = static_cast<std::uint16_t> (ticks - eighthTicks);
        h.limb = Limb::RightHand;
        h.piece = Piece::OpenHat;
        h.velocity = static_cast<std::uint8_t> (std::clamp (velBase, 1.0f, 127.0f));
        h.articulation = Articulation::Single;
        h.microTimingMs = 0.0f;
        h.priority = 7; // the ending lands on the hat: it wins the hand over a roll stroke (6)
        out.push_back (h);
    }

    // Start crash: a crash on the fill's first occupied tick.
    if (dials.startCrash > 0.0f && crash && firstTick < ticks && rng.nextFloat() < dials.startCrash)
    {
        Event s;
        s.tick = firstTick;
        s.limb = Limb::RightHand;
        s.piece = *crash;
        s.velocity = static_cast<std::uint8_t> (std::clamp (velBase + 10.0f, 1.0f, 127.0f));
        s.articulation = Articulation::Single;
        s.microTimingMs = 0.0f;
        s.priority = 7;
        out.push_back (s);
    }

    // Open-hat lead-in: an open hat an eighth before the fill starts.
    // The caller's lead-in into a shorter fill: its own draw, so the fill's other choices stay as they were.
    if (dials.openHatIntro > 0.0f)
    {
        Rng lead (seed ^ 0x0BE41EADULL);
        openHatLead = lead.nextFloat() < dials.openHatIntro;
    }
    if (dials.openHatIntro > 0.0f && firstTick < ticks && firstTick >= eighthTicks
        && rng.nextFloat() < dials.openHatIntro)
    {
        Event o;
        o.tick = static_cast<std::uint16_t> (firstTick - eighthTicks);
        o.limb = Limb::RightHand;
        o.piece = Piece::OpenHat;
        o.velocity = static_cast<std::uint8_t> (std::clamp (velBase - 6.0f, 1.0f, 127.0f));
        o.articulation = Articulation::Single;
        o.microTimingMs = 0.0f;
        o.priority = 4;
        out.push_back (o);
    }

    // End crash: the fill resolves on a crash, louder, on the NEXT bar's downbeat (the caller
    // lands it there). Conditional on endCrash (default 1.0 = always).
    if (crash && rng.nextFloat() < dials.endCrash)
    {
        const std::uint8_t vel = static_cast<std::uint8_t> (std::clamp (velBase + 15.0f, 1.0f, 127.0f));
        Event e;
        e.tick = 0;
        e.limb = Limb::RightHand;
        e.piece = *endCrash;
        e.velocity = vel;
        e.articulation = Articulation::Single;
        e.microTimingMs = 0.0f;
        e.priority = 7;
        landing = e;
    }

    applyModulation (out, dials.modulation, ticks);
    applyHihatFoot (out, dials.hihatFoot, ticks, style, velBase);
    startTick = applyLength (out, ticks, style, dials.lengthBeats, dials.lengthVary, rng);
    // A fill lasts whole beats: it starts ON its first beat. The
    // random roll may have skipped that tick -- then the fill sounds like a
    // late, misplaced stroke -- so the beat gets the roll voice it would play,
    // even when a sparse roll drew nothing in the fill's beats (a fill is never
    // silence). A fill that plays nothing (density 0, Soundless) stays empty. Voices the
    // style lacks (a snare ghost in a toms-only fill) go first, so they cannot
    // hide an empty first beat.
    const auto gestures = gestureCapacity (style); // + the crash and hat foot every kit has
    out.erase (std::remove_if (out.begin(), out.end(), [&] (const Event& e) { return ! gestures.count (e.piece); }),
               out.end());
    if (plays && std::none_of (out.begin(), out.end(), [&] (const Event& e) {
            return e.tick == startTick && (e.limb == Limb::LeftHand || e.limb == Limb::RightHand);
        }))
    {
        const std::size_t idx = (static_cast<std::size_t> (startTick) * roll.size()) / ticks;
        out.push_back (rollStroke (startTick, roll[std::min (idx, roll.size() - 1)], 5.0f, 0.0f));
    }
    applyStop (out, ticks, dials.stop);
    applyStopMode (out, dials.stopMode, ticks, style.timeSignature.first, dials.stop);
    std::stable_sort (out.begin(), out.end(), [] (const Event& a, const Event& b) { return a.tick < b.tick; });
    return out;
}
} // namespace

ComposedFill composeFill (const StyleDef& style, const PersonaDef& persona, float power, std::uint64_t seed,
                          FillPowerProfile profile, const FillDials& dials)
{
    // An escalating drummer fills harder as it plays out: half its groove
    // escalation (at most x2.5) goes to the fill's density, tom travel, added
    // kicks, double strokes and ghosts. Multiplicative, so a dial at 0 stays
    // "never"; crashes and stops are left to their own dials; Simplify still
    // thins on top. Same rng draws, so the fill's shape stays seed-stable.
    FillDials d = dials;
    if (const float esc = escalation (power, persona.energy); esc > 1.0f)
    {
        const float f = 1.0f + 0.5f * (esc - 1.0f);
        d.densityScale *= f;
        for (float* x : { &d.tomRange, &d.kickSingles, &d.doubleStrokes, &d.ghosts }) *x = std::min (1.0f, *x * f);
    }
    // Simplify steps the fill down: two beats from 25 %, one from 50 % (a percussionist keeps its
    // whole figure), fewer toms (the snare takes their strokes), a single tom from 50 %. Its
    // density thins in rawFill.
    if (const float s = std::clamp (d.simplify, 0.0f, 1.0f); s > 0.0f)
    {
        const std::uint8_t most = s >= 0.5f ? 1 : s >= 0.25f ? 2 : 0;
        if (most > 0 && ! persona.percussionist && (d.lengthBeats == 0 || d.lengthBeats > most))
        {
            d.lengthBeats = most;
            d.lengthVary = 0.0f;
        }
        d.tomFocus *= 1.0f - s;
        d.snareFocus = std::max (d.snareFocus, s); // the strokes the toms leave go to the snare
        if (s >= 0.5f)
        {
            d.tomRange = 0.0f; // one tom
            d.stEmph = 0.0f;   // and one hand at a time (no floor-tom doubling)
        }
    }
    std::uint16_t startTick = 0;
    std::optional<Event> landing;
    bool openHatLead = false;
    auto out = rawFill (style, persona, power, seed, profile, d, startTick, landing, openHatLead);
    if (d.simplify >= 0.5f) // a simple fill keeps to one tom: its first
        if (const auto first = std::find_if (out.begin(), out.end(), [] (const Event& e) { return isTom (e.piece); });
            first != out.end())
        {
            const Piece tom = first->piece;
            for (auto& e : out)
                if (isTom (e.piece)) e.piece = tom;
        }
    // A percussionist fills with its own fill lanes from the fill's start, or not at all (the
    // drum fill is the drummer's; its groove then plays the whole bar).
    if (persona.percussionist)
    {
        if (persona.percussion.fill.empty()) return {};
        landing.reset(); // a percussionist ends on its own figure, not on the drums' crash
        Rng rng (seed ^ 0x9E3C1F11ULL);
        out = percussionHits (persona.percussion.fill, persona, style, power, 1.0f, rng);
        out.erase (std::remove_if (out.begin(), out.end(), [startTick] (const Event& e) { return e.tick < startTick; }),
                   out.end());
        for (auto& e : out) // Power, as a groove bar (composeBar step 3)
            e.velocity =
                (std::uint8_t) std::clamp (std::round ((float) e.velocity * (0.5f + 0.5f * power)), 1.0f, 127.0f);
    }
    // The same gates as a groove bar (composeBar steps 5-6), so a fill can
    // never break what a groove guarantees: nothing past the bar line, no
    // voice the drummer may not play here (a drummer's tom colour does
    // not widen a bossa kit; the crash and hat foot every kit has may play),
    // one stroke per limb per tick.
    const auto ticks = barTicks (style);
    const auto cap = playerCapacity (style, persona);
    out.erase (std::remove_if (out.begin(), out.end(),
                               [&] (const Event& e) { return e.tick >= ticks || cap.find (e.piece) == cap.end(); }),
               out.end());
    resolvePlayability (out);
    if (landing && cap.find (landing->piece) == cap.end()) landing.reset();
    return { std::move (out), startTick, landing, openHatLead && ! persona.percussionist };
}

} // namespace dp
