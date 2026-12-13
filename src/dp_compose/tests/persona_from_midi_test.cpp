// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_compose/persona_from_midi.hpp"

#include <catch2/catch_test_macros.hpp>

using namespace dp;

namespace
{
// Build a clip: a 1-bar 4/4 backbeat repeated `bars` times, with a per-piece
// tick offset (to simulate feel) and snare velocities we control.
MidiClip backbeat (int bars, int ppq, int snareOffTicks, std::uint8_t kickVel, std::uint8_t snareVel,
                   std::uint8_t hatVel)
{
    MidiClip c;
    c.ppq = (std::uint32_t) ppq;
    c.numer = 4;
    c.denom = 4;
    const int q = ppq;             // 1 quarter
    const int cell = ppq / 4;      // 16th
    for (int b = 0; b < bars; ++b)
    {
        const int base = b * 4 * q;
        // Kick on 1 and 3 (GM 36), snare on 2 and 4 (GM 38, offset), hat 8ths (GM 42).
        c.notes.push_back ({ (std::uint32_t) (base + 0 * q), 36, kickVel });
        c.notes.push_back ({ (std::uint32_t) (base + 2 * q), 36, kickVel });
        c.notes.push_back ({ (std::uint32_t) (base + 1 * q + snareOffTicks), 38, snareVel });
        c.notes.push_back ({ (std::uint32_t) (base + 3 * q + snareOffTicks), 38, snareVel });
        for (int h = 0; h < 8; ++h) c.notes.push_back ({ (std::uint32_t) (base + h * 2 * cell), 42, hatVel });
    }
    return c;
}
} // namespace

TEST_CASE ("personaFromMidi: empty input -> error, neutral persona", "[midi2persona]")
{
    auto r = personaFromMidi ({}, "ab12cd34", "Empty");
    REQUIRE (r.error == ImportError::Empty);
    REQUIRE (r.persona.personality.empty());
}

TEST_CASE ("personaFromMidi: measures a laid-back snare pocket", "[midi2persona]")
{
    // Snare pushed +12 ticks at ppq=480 -> cell=120 ticks; 12 ticks ~ +12.5ms
    // at 120bpm (ms/tick = 500/480 ~ 1.04). A positive pocket = behind the beat.
    auto clip = backbeat (/*bars*/ 8, /*ppq*/ 480, /*snareOff*/ 12, 100, 100, 70);
    auto r = personaFromMidi ({ clip }, "ab12cd34", "Laid");
    REQUIRE (r.error == ImportError::None);
    REQUIRE (r.drumNotes > 0);
    // A Feel element exists with a positive snare pocket.
    const FeelElement* feel = nullptr;
    for (const auto& el : r.persona.personality)
        if (const auto* f = std::get_if<FeelElement> (&el.element)) feel = f;
    REQUIRE (feel != nullptr);
    REQUIRE (feel->pocketMsPerPiece.count (Piece::Snare) == 1);
    REQUIRE (feel->pocketMsPerPiece.at (Piece::Snare) > 5.0f); // clearly behind
}

TEST_CASE ("personaFromMidi: flags quantized input", "[midi2persona]")
{
    // Dead-on grid, constant velocity -> quantized, feel under-stated.
    auto clip = backbeat (8, 480, /*snareOff*/ 0, 100, 100, 100);
    auto r = personaFromMidi ({ clip }, "ab12cd34", "Robo");
    REQUIRE (r.quantized == true);
}

TEST_CASE ("personaFromMidi: ghost notes -> GhostLayer element", "[midi2persona]")
{
    // Half the bars have soft (ghost) snares < 55. Build two clips and mix.
    auto loud = backbeat (4, 480, 4, 100, 110, 80);
    auto ghost = backbeat (4, 480, 4, 100, 40, 80);  // snareVel 40 = ghost
    auto r = personaFromMidi ({ loud, ghost }, "ab12cd34", "Ghosty");
    REQUIRE (r.error == ImportError::None);
    const GhostLayerElement* sg = nullptr;
    for (const auto& el : r.persona.personality)
        if (const auto* g = std::get_if<GhostLayerElement> (&el.element)) sg = g;
    REQUIRE (sg != nullptr);
    REQUIRE (sg->density > 0.2f); // ~50% of snares are ghosts
}

TEST_CASE ("personaFromMidi: velocity spread -> powerVary", "[midi2persona]")
{
    // Wide velocity spread across hits -> non-trivial powerVary.
    MidiClip c;
    c.ppq = 480;
    for (int b = 0; b < 8; ++b)
    {
        int base = b * 4 * 480;
        c.notes.push_back ({ (std::uint32_t) base, 36, (std::uint8_t) (60 + 10 * b) });
        c.notes.push_back ({ (std::uint32_t) (base + 480), 38, (std::uint8_t) (127 - 8 * b) });
    }
    auto r = personaFromMidi ({ c }, "ab12cd34", "Dyn");
    const FeelElement* feel = nullptr;
    for (const auto& el : r.persona.personality)
        if (const auto* f = std::get_if<FeelElement> (&el.element)) feel = f;
    REQUIRE (feel != nullptr);
    REQUIRE (feel->powerVary > 0.05f);
}

TEST_CASE ("personaFromMidi: ride-heavy right hand -> LeadHand(Ride)", "[midi2persona]")
{
    // 8 bars: right hand mostly on RIDE (GM 51), little hat -> LeadHand added.
    MidiClip c;
    c.ppq = 480;
    for (int b = 0; b < 8; ++b)
    {
        int base = b * 4 * 480;
        for (int h = 0; h < 8; ++h) c.notes.push_back ({ (std::uint32_t) (base + h * 240), 51, 90 }); // ride 8ths
        c.notes.push_back ({ (std::uint32_t) base, 36, 100 });
        c.notes.push_back ({ (std::uint32_t) (base + 2 * 480), 38, 100 });
    }
    auto r = personaFromMidi ({ c }, "ab12cd34", "Rider");
    const LeadHandElement* ph = nullptr;
    for (const auto& el : r.persona.personality)
        if (const auto* p = std::get_if<LeadHandElement> (&el.element)) ph = p;
    REQUIRE (ph != nullptr);
    REQUIRE (ph->routeTo == Piece::Ride);
    // "At energy" means above the default playing power (0.7): an imported
    // drummer must still play its hi-hat right after loading, not only the ride
    // (or an open-hat wash on a style without a ride).
    REQUIRE (ph->threshold > 0.7f);
}

TEST_CASE ("personaFromMidi: lots of side-stick -> AutoCrossStick", "[midi2persona]")
{
    // Backbeat played mostly as side-stick (GM 37) instead of snare.
    MidiClip c;
    c.ppq = 480;
    for (int b = 0; b < 8; ++b)
    {
        int base = b * 4 * 480;
        c.notes.push_back ({ (std::uint32_t) base, 36, 100 });
        c.notes.push_back ({ (std::uint32_t) (base + 1 * 480), 37, 70 }); // side-stick
        c.notes.push_back ({ (std::uint32_t) (base + 3 * 480), 37, 70 });
    }
    auto r = personaFromMidi ({ c }, "ab12cd34", "Sticky");
    bool hasCross = false;
    for (const auto& el : r.persona.personality)
        if (std::holds_alternative<AutoCrossStickElement> (el.element)) hasCross = true;
    REQUIRE (hasCross);
}

TEST_CASE ("personaFromMidi: shuffled off-beats -> fillDefaults.shuffle > 0", "[midi2persona]")
{
    // Hat on the "e/a" 16ths pushed toward the triplet (late) -> shuffle feel.
    MidiClip c;
    c.ppq = 480;
    const int cell = 120;
    for (int b = 0; b < 8; ++b)
    {
        int base = b * 4 * 480;
        for (int s = 0; s < 16; ++s)
        {
            int push = (s % 2 == 1) ? 36 : 0; // odd 16ths late ~ +37ms
            c.notes.push_back ({ (std::uint32_t) (base + s * cell + push), 42, 70 });
        }
        c.notes.push_back ({ (std::uint32_t) base, 36, 100 });
    }
    auto r = personaFromMidi ({ c }, "ab12cd34", "Shuf");
    REQUIRE (r.persona.fillDefaults.shuffle > 0.1f);
}

TEST_CASE ("personaFromMidi: straight but human off-beats -> no shuffle", "[midi2persona]")
{
    // Odd 16ths with symmetric human jitter (as many early as late, the same
    // amount) and no swing: the jitter must not read as a shuffle. Only the
    // late half counted would report a large shuffle from noise alone.
    MidiClip c;
    c.ppq = 480;
    const int cell = 120;
    for (int b = 0; b < 8; ++b)
    {
        int base = b * 4 * 480;
        for (int s = 0; s < 16; ++s)
        {
            const int jitter = (s % 2 == 1) ? ((s / 2 + b) % 2 == 0 ? 20 : -20) : 0; // +-~21 ms
            c.notes.push_back ({ (std::uint32_t) (base + s * cell + jitter), 42, 70 });
        }
        c.notes.push_back ({ (std::uint32_t) base, 36, 100 });
    }
    auto r = personaFromMidi ({ c }, "ab12cd34", "Straight");
    REQUIRE (r.persona.fillDefaults.shuffle < 0.1f);
}
