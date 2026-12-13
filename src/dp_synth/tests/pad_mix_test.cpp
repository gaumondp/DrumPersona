// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// A pad's place in the mix: where its hits go (internal sound, MIDI, or both),
// how loud, where between the speakers, and how much goes to the reverb. Kept
// in the project, so it has to survive a round trip through text and refuse
// what it cannot trust.

#include "dp_synth/pad_mix.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>

using namespace dp::synth;

TEST_CASE ("a fresh mix sends every pad to both, at its default level, in the centre, dry", "[padmix]")
{
    const PadMixState mix;
    for (std::size_t i = 0; i < mix.pads.size(); ++i)
    {
        const auto& pad = mix.pads[i];
        CHECK (pad.internal);
        CHECK (pad.midi);
        CHECK (pad.levelDb == defaultPadLevelDb ((dp::Piece) i));
        CHECK (pad.pan == 0.5f);
        CHECK (pad.reverbSend == 0.0f);
        CHECK (pad.tune == 0.5f); // 0.5: as the patch sounds
        CHECK (pad.decay == 0.5f);
        CHECK (pad.tone == 0.5f);
    }
    CHECK (padMixToString (mix).empty()); // nothing to save when nothing was touched
}

TEST_CASE ("cymbals start 7.5 dB down (a quarter quieter than at -5 dB) and hi-hats 3 dB down; the rest at 0 dB",
           "[padmix]")
{
    using P = dp::Piece;
    for (auto p : { P::Ride, P::Ride2, P::RideBell, P::Crash1, P::Crash2, P::China, P::Splash })
    {
        INFO ("piece " << (int) p);
        CHECK (defaultPadLevelDb (p) == -7.5f);
    }
    for (auto p : { P::ClosedHat, P::HalfOpenHat, P::PedalHat, P::OpenHat })
    {
        INFO ("piece " << (int) p);
        CHECK (defaultPadLevelDb (p) == -3.0f);
    }
    for (auto p : { P::Kick, P::Snare, P::FloorTom, P::Cowbell, P::HandClap }) CHECK (defaultPadLevelDb (p) == 0.0f);

    const PadMixState fresh;
    CHECK (fresh.pads[(std::size_t) P::Crash1].levelDb == -7.5f);
    CHECK (fresh.pads[(std::size_t) P::ClosedHat].levelDb == -3.0f);
    CHECK (fresh.pads[(std::size_t) P::Kick].levelDb == 0.0f);
    CHECK (padMixToString (fresh).empty()); // the defaults are not written

    PadMixState loud;
    loud.pads[(std::size_t) P::Crash1].levelDb = 0.0f; // a crash brought back to 0 dB differs from its default
    const auto back = parsePadMix (padMixToString (loud));
    CHECK (back.pads[(std::size_t) P::Crash1].levelDb == 0.0f);
    CHECK (back.pads[(std::size_t) P::Ride].levelDb == -7.5f); // and the others keep theirs
}

TEST_CASE ("only the pads that differ from the default are written, and they read back", "[padmix]")
{
    PadMixState mix;
    mix.pads[2] = { true, false, -6.5f, 0.2f, 0.0f };  // internal only
    mix.pads[7] = { false, true, 0.0f, 0.5f, 0.0f };   // MIDI only
    mix.pads[11] = { true, true, 3.0f, 1.0f, 0.35f };  // with some reverb
    mix.pads[14] = { true, true, 0.0f, 0.5f, 0.0f, 0.75f, 0.2f, 0.9f }; // only its sound shaped

    const auto text = padMixToString (mix);
    CHECK (std::count (text.begin(), text.end(), ';') == 3); // four entries, three separators
    // Each pad by its piece's name: a piece added before it never moves a project's mix onto another pad.
    CHECK (text.rfind (std::string (dp::toString ((dp::Piece) 2)) + ":", 0) == 0);
    CHECK (padMixToString (parsePadMix ("Gong:1:0:-9:0.5:0:0.5:0.5:0.5")).empty()); // no such piece: nothing

    const auto again = parsePadMix (text);
    for (std::size_t i = 0; i < mix.pads.size(); ++i)
    {
        INFO ("pad " << i);
        CHECK (again.pads[i].internal == mix.pads[i].internal);
        CHECK (again.pads[i].midi == mix.pads[i].midi);
        CHECK (again.pads[i].levelDb == Catch::Approx (mix.pads[i].levelDb));
        CHECK (again.pads[i].pan == Catch::Approx (mix.pads[i].pan));
        CHECK (again.pads[i].reverbSend == Catch::Approx (mix.pads[i].reverbSend));
        CHECK (again.pads[i].tune == Catch::Approx (mix.pads[i].tune));
        CHECK (again.pads[i].decay == Catch::Approx (mix.pads[i].decay));
        CHECK (again.pads[i].tone == Catch::Approx (mix.pads[i].tone));
    }
}

TEST_CASE ("a card's Tune plays the sound slower or faster, an octave either way; the centre is the patch", "[padmix]")
{
    CHECK (tuneSpeed (0.5f) == 1.0f); // exactly: the patch's own sound, no resampling
    CHECK (tuneSpeed (0.0f) == Catch::Approx (0.5f));
    CHECK (tuneSpeed (1.0f) == Catch::Approx (2.0f));
    CHECK (tuneSpeed (0.75f) == Catch::Approx (1.41421f).epsilon (0.001));
    CHECK (tuneSpeed (9.0f) == Catch::Approx (2.0f)); // held in range
}

TEST_CASE ("a card's Decay stretches the sound: a quarter at 0, as the patch at 0.5, four times at 1", "[padmix]")
{
    CHECK (decayStretch (0.5f) == 1.0f); // exactly: the patch's own sound
    CHECK (decayStretch (0.0f) == Catch::Approx (0.25f));
    CHECK (decayStretch (1.0f) == Catch::Approx (4.0f));
    CHECK (decayStretch (0.75f) == Catch::Approx (2.0f));
    CHECK (decayStretch (-5.0f) == Catch::Approx (0.25f)); // held in range
}

TEST_CASE ("text that cannot be trusted gives the default for that pad, never a crash or a wild value",
           "[padmix][robust]")
{
    // Pads 2 to 8 by name: Snare, SnareRimshot, SideStick, ClosedHat, PedalHat, OpenHat, HighTom.
    const auto mix = parsePadMix ("garbage;Snare:1:0:-6:0.25:0.5:0.5:0.5:0.5;Gong:1:1:0:0.5:0:0.5:0.5:0.5;"
                                  "SnareRimshot:1:1:nan:0.5:0:x:0.5:0.5;SideStick:1:1:500:9:7:9:9:9;;::::::::;"
                                  "ClosedHat:1:1:-500:-9:-1:-9:-9:-9;PedalHat;HighTom:1:1:0:0.5:0.3");
    CHECK (mix.pads[2].internal);
    CHECK_FALSE (mix.pads[2].midi);
    CHECK (mix.pads[2].levelDb == Catch::Approx (-6.0f));
    CHECK (mix.pads[2].pan == Catch::Approx (0.25f));
    CHECK (mix.pads[2].reverbSend == Catch::Approx (0.5f));
    CHECK (mix.pads[3].levelDb == 0.0f);                       // not a number: left at the default
    CHECK (mix.pads[3].tune == 0.5f);
    CHECK (mix.pads[4].levelDb == Catch::Approx (kMaxPadDb));  // too loud: held at the top of the range
    CHECK (mix.pads[4].pan == 1.0f);                           // outside 0..1: held
    CHECK (mix.pads[4].reverbSend == 1.0f);
    CHECK (mix.pads[4].tune == 1.0f);
    CHECK (mix.pads[4].decay == 1.0f);
    CHECK (mix.pads[4].tone == 1.0f);
    CHECK (mix.pads[5].levelDb == Catch::Approx (kMinPadDb));
    CHECK (mix.pads[5].pan == 0.0f);
    CHECK (mix.pads[5].reverbSend == 0.0f);
    CHECK (mix.pads[5].tune == 0.0f);
    CHECK (mix.pads[8].reverbSend == 0.0f); // a short entry is not read at all
}

TEST_CASE ("the level range is the useful part: -30 dB is the bottom, and the bottom is off", "[padmix]")
{
    CHECK (kMinPadDb == -30.0f); // under about -35 dB a pad is not heard in a mix any more
    CHECK (kMaxPadDb == 6.0f);
    CHECK (padGain (-29.0f) > 0.0f);
    CHECK (parsePadMix ("Kick:1:1:-45:0.5:0:0.5:0.5:0.5").pads[0].levelDb
           == kMinPadDb); // a lower value is held at the bottom
}

TEST_CASE ("a level in dB is a linear gain, and the bottom of the range is silence", "[padmix]")
{
    CHECK (padGain (0.0f) == Catch::Approx (1.0f));
    CHECK (padGain (-6.0206f) == Catch::Approx (0.5f).epsilon (0.001));
    CHECK (padGain (6.0206f) == Catch::Approx (2.0f).epsilon (0.001));
    CHECK (padGain (kMinPadDb) <= 0.0f);
}
