// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The sound board: hits queued with a sample offset inside a block become sound
// at exactly that sample, for the pads that have a voice and route to the
// internal sound. No JUCE; the plug-in only feeds it.

#include "dp_synth/sound_board.hpp"
#include "dp_synth/sound_measure.hpp"
#include "alloc_counter.hpp"
#include "test_voices.hpp"

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <vector>

using namespace dp::synth;

namespace
{
constexpr float kRate = 48000.0f;
constexpr dp::PieceMask kAll = dp::PieceMask::all();

/**
 * The mask of one pad.
 * @param p the pad.
 * @return a mask with only that bit.
 */
dp::PieceMask only (dp::Piece p)
{
    dp::PieceMask m;
    m.set (p);
    return m;
}

using test::TestVoice;

Voicing kitWith (std::initializer_list<std::pair<dp::Piece, TestVoice>> voices)
{
    Voicing v;
    for (const auto& [piece, voice] : voices)
    {
        auto& pad = v.pads[static_cast<std::size_t> (piece)];
        pad.hasVoice = true;
        pad.params = test::testVoice (voice);
    }
    return v;
}

constexpr int pad (dp::Piece p) { return static_cast<int> (p); }

struct Out
{
    std::vector<float> l, r;
    explicit Out (int n) : l (static_cast<std::size_t> (n)), r (static_cast<std::size_t> (n)) {}
};

float peakIn (const std::vector<float>& s, std::size_t from, std::size_t to)
{
    float m = 0;
    for (std::size_t i = from; i < std::min (to, s.size()); ++i) m = std::max (m, std::abs (s[i]));
    return m;
}
} // namespace

TEST_CASE ("a hit sounds at exactly its sample offset, not before", "[board]")
{
    SoundBoard board;
    board.prepare (kRate, 512);
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });

    board.beginBlock();
    board.queue (pad (dp::Piece::Kick), 1.0f, 100);
    Out out (512);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 512);

    CHECK (peakIn (out.l, 0, 100) == 0.0f);
    CHECK (peakIn (out.l, 100, 512) > 0.05f);
    CHECK (out.l == out.r);
}

TEST_CASE ("one block or four small ones: the same samples", "[board]")
{
    const auto voicing = kitWith ({ { dp::Piece::Snare, TestVoice::Snare } });

    SoundBoard a;
    a.prepare (kRate, 512);
    a.beginBlock();
    a.queue (pad (dp::Piece::Snare), 0.8f, 200);
    Out whole (512);
    a.render (voicing, true, kAll, whole.l.data(), whole.r.data(), 512);

    SoundBoard b;
    b.prepare (kRate, 512);
    std::vector<float> parts;
    for (int blockIndex = 0; blockIndex < 4; ++blockIndex)
    {
        b.beginBlock();
        if (blockIndex == 1) b.queue (pad (dp::Piece::Snare), 0.8f, 72); // 128 + 72 = 200
        Out o (128);
        b.render (voicing, true, kAll, o.l.data(), o.r.data(), 128);
        parts.insert (parts.end(), o.l.begin(), o.l.end());
    }
    CHECK (whole.l == parts);
}

TEST_CASE ("hits queued out of order play in offset order", "[board]")
{
    SoundBoard board;
    board.prepare (kRate, 512);
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });
    board.beginBlock();
    board.queue (pad (dp::Piece::Kick), 1.0f, 300);
    board.queue (pad (dp::Piece::Kick), 1.0f, 100);
    Out out (512);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 512);
    CHECK (peakIn (out.l, 0, 100) == 0.0f);
    CHECK (peakIn (out.l, 100, 140) > 0.0f); // the earlier one is the first to sound
}

TEST_CASE ("no internal sound: the switch, the pad's route, or a pad with no voice", "[board]")
{
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });
    auto play = [&] (bool on, dp::PieceMask routes, dp::Piece piece) {
        SoundBoard board;
        board.prepare (kRate, 512);
        board.beginBlock();
        board.queue (pad (piece), 1.0f, 0);
        Out out (512);
        board.render (voicing, on, routes, out.l.data(), out.r.data(), 512);
        return peakIn (out.l, 0, 512);
    };
    CHECK (play (true, kAll, dp::Piece::Kick) > 0.05f);
    CHECK (play (false, kAll, dp::Piece::Kick) == 0.0f);                     // global switch off
    CHECK (play (true, kAll & ~only (dp::Piece::Kick), dp::Piece::Kick) == 0.0f); // this pad MIDI only
    CHECK (play (true, kAll, dp::Piece::Snare) == 0.0f);                     // no voice on this pad
}

TEST_CASE ("a brush or mallet stroke plays the pad's sound for it; with none, the pad's own", "[board][articulation]")
{
    auto voicing = kitWith ({ { dp::Piece::Snare, TestVoice::Snare } });
    auto& brush = voicing.sticks[static_cast<std::size_t> (dp::Piece::Snare)][stickVoice (dp::Articulation::Brush)];
    brush.hasVoice = true;
    brush.params = test::testVoice (TestVoice::Kick); // a sound of its own, told apart from the snare
    const auto play = [] (const Voicing& v, float vel, dp::Articulation art, float rate = kRate) {
        SoundBoard board;
        board.prepare (rate, 512);
        board.beginBlock();
        board.queue (pad (dp::Piece::Snare), vel, 0, {}, art);
        Out out (512);
        board.render (v, true, kAll, out.l.data(), out.r.data(), 512);
        return out.l;
    };
    const auto kickOnSnare = kitWith ({ { dp::Piece::Snare, TestVoice::Kick } });
    CHECK (play (voicing, 0.8f, dp::Articulation::Brush) == play (kickOnSnare, 0.8f, dp::Articulation::Single));
    // Through the conversion to another host rate too (the hit waits in the pending queue).
    CHECK (play (voicing, 0.8f, dp::Articulation::Brush, 44100.0f)
           == play (kickOnSnare, 0.8f, dp::Articulation::Single, 44100.0f));
    CHECK (play (voicing, 0.8f, dp::Articulation::Single) == play (voicing, 0.8f, dp::Articulation::Flam));
    // No mallet sound on this pad: its own, at the stroke's velocity (the style wrote it soft).
    CHECK (play (voicing, 0.8f, dp::Articulation::Mallet) == play (voicing, 0.8f, dp::Articulation::Single));
    CHECK (stickVoice (dp::Articulation::Single) < 0);
}

TEST_CASE ("a choke silences the pads it names, at the hit that chokes", "[board]")
{
    const auto voicing =
        kitWith ({ { dp::Piece::OpenHat, TestVoice::HatOpen }, { dp::Piece::ClosedHat, TestVoice::HatClosed } });
    auto tailEnergy = [&] (bool choke) {
        SoundBoard board;
        board.prepare (kRate, 512);
        board.beginBlock();
        board.queue (pad (dp::Piece::OpenHat), 1.0f, 0);
        // The closed hat has no voice of its own to hear here: use a pad with no voice to choke.
        board.queue (pad (dp::Piece::PedalHat), 1.0f, 2000, choke ? only (dp::Piece::OpenHat) : dp::PieceMask{});
        Out out (8192);
        board.render (voicing, true, kAll, out.l.data(), out.r.data(), 8192);
        return peakIn (out.l, 3000, 8192); // well after the 5 ms fade
    };
    CHECK (tailEnergy (false) > 0.01f);
    CHECK (tailEnergy (true) == 0.0f);
}

namespace
{
/**
 * A kit choke group on a voicing.
 * @param v the voicing.
 * @param pieces the pieces of the group.
 * @param cutsItself whether a hit cuts its own piece too.
 * @param fadeMs how long a cut sound fades.
 */
void addChoke (Voicing& v, std::initializer_list<dp::Piece> pieces, bool cutsItself, float fadeMs)
{
    auto& g = v.chokes[static_cast<std::size_t> (v.chokeCount++)];
    for (const auto p : pieces) g.pieces.set (p);
    g.cutsItself = cutsItself;
    g.fadeMs = fadeMs;
}

/**
 * The open hat rings from sample 0; at sample 2000 a pad with no voice (the pedal hat) hits.
 * @param voicing the kit's voices and choke groups.
 * @param bridgeMask what the bridge's groups make the pedal hat cut.
 * @return the left channel, 8192 samples.
 */
std::vector<float> openHatThenPedal (const Voicing& voicing, dp::PieceMask bridgeMask = {})
{
    SoundBoard board;
    board.prepare (kRate, 8192);
    board.beginBlock();
    board.queue (pad (dp::Piece::OpenHat), 1.0f, 0);
    board.queue (pad (dp::Piece::PedalHat), 1.0f, 2000, bridgeMask);
    Out out (8192);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 8192);
    return out.l;
}
} // namespace

TEST_CASE ("a kit's choke group cuts the others at its own fade, without a click", "[board][choke]")
{
    auto voicing = kitWith ({ { dp::Piece::OpenHat, TestVoice::HatOpen } });
    const auto free = openHatThenPedal (voicing);
    addChoke (voicing, { dp::Piece::OpenHat, dp::Piece::PedalHat }, false, 40.0f); // 1920 samples at 48 kHz
    const auto cut = openHatThenPedal (voicing);

    CHECK (peakIn (cut, 0, 2000) == peakIn (free, 0, 2000)); // nothing changes before the hit
    CHECK (peakIn (cut, 2400, 2900) > 0.0f);                 // 10 ms in: still fading (a 5 ms fade is over)
    CHECK (peakIn (cut, 2400, 2900) < peakIn (free, 2400, 2900));
    CHECK (peakIn (cut, 4000, 8192) == 0.0f); // past 40 ms: gone
    CHECK (peakIn (free, 4000, 8192) > 0.01f);
    float step = 0;
    for (std::size_t i = 2001; i < 4000; ++i) step = std::max (step, std::abs (cut[i] - cut[i - 1]));
    float freeStep = 0;
    for (std::size_t i = 2001; i < 4000; ++i) freeStep = std::max (freeStep, std::abs (free[i] - free[i - 1]));
    CHECK (step <= freeStep + 1e-4f); // the fade adds no jump of its own
}

TEST_CASE ("the kit's fade wins over the bridge's for a piece both cut", "[board][choke]")
{
    auto voicing = kitWith ({ { dp::Piece::OpenHat, TestVoice::HatOpen } });
    addChoke (voicing, { dp::Piece::OpenHat, dp::Piece::PedalHat }, false, 40.0f);
    const auto both = openHatThenPedal (voicing, only (dp::Piece::OpenHat)); // the bridge's 5 ms too
    CHECK (peakIn (both, 2400, 2900) > 0.0f);                                // the kit's 40 ms
}

TEST_CASE ("a group's piece cuts its own last hit only when the group says so", "[board][choke]")
{
    // A hit of the open hat, then a second one that plays no sound (the pad routed to MIDI in that
    // block): only the cut, if any, is heard.
    auto ringing = [] (bool cutsItself) {
        auto voicing = kitWith ({ { dp::Piece::OpenHat, TestVoice::HatOpen } });
        addChoke (voicing, { dp::Piece::OpenHat }, cutsItself, 5.0f);
        SoundBoard board;
        board.prepare (kRate, 2048);
        board.beginBlock();
        board.queue (pad (dp::Piece::OpenHat), 1.0f, 0);
        Out first (2048);
        board.render (voicing, true, kAll, first.l.data(), first.r.data(), 2048);
        board.beginBlock();
        board.queue (pad (dp::Piece::OpenHat), 1.0f, 0);
        Out second (2048);
        board.render (voicing, true, kAll & ~only (dp::Piece::OpenHat), second.l.data(), second.r.data(), 2048);
        return peakIn (second.l, 1000, 2048);
    };
    CHECK (ringing (false) > 0.01f); // a group of one that does not cut itself: rings on
    CHECK (ringing (true) == 0.0f);
}

TEST_CASE ("every pad has its own level, the last percussion slots too", "[board][mix]")
{
    const auto last = static_cast<dp::Piece> (dp::kNumPieces - 1);
    const auto before = static_cast<dp::Piece> (63);
    const auto voicing = kitWith ({ { last, TestVoice::Snare } });
    SoundBoard board;
    board.prepare (kRate, 512);
    board.setPadMix (pad (before), 1.0f, 0.5f);
    board.setPadMix (pad (last), 0.0f, 0.5f); // its fader down
    board.beginBlock();
    board.queue (pad (last), 1.0f, 0);
    Out out (512);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 512);
    CHECK (peakIn (out.l, 0, 512) == 0.0f);
}

TEST_CASE ("a group cut by other pads: those pads cut it, its own pads do not cut them", "[board][choke]")
{
    // The pedal hat cuts the open hat (its cutter); the open hat is the group's only piece.
    auto voicing = kitWith ({ { dp::Piece::OpenHat, TestVoice::HatOpen } });
    const auto free = openHatThenPedal (voicing);
    auto& g = voicing.chokes[static_cast<std::size_t> (voicing.chokeCount++)];
    g.pieces.set (dp::Piece::OpenHat);
    g.cutters.set (dp::Piece::PedalHat);
    CHECK (peakIn (openHatThenPedal (voicing), 4000, 8192) == 0.0f);

    // Turned around (the open hat cuts the pedal hat): the pedal hat's hit cuts nothing.
    g = ChokeCut{};
    g.pieces.set (dp::Piece::PedalHat);
    g.cutters.set (dp::Piece::OpenHat);
    CHECK (openHatThenPedal (voicing) == free);
}

TEST_CASE ("a hit of a piece outside every group cuts nothing", "[board][choke]")
{
    auto voicing = kitWith ({ { dp::Piece::OpenHat, TestVoice::HatOpen } });
    const auto free = openHatThenPedal (voicing);
    addChoke (voicing, { dp::Piece::OpenHat, dp::Piece::Snare }, true, 5.0f); // the pedal hat is not in it
    CHECK (openHatThenPedal (voicing) == free);
}

TEST_CASE ("a pad's reverb send reaches the reverb; without it the pad stays dry", "[board][mix][reverb]")
{
    const auto voicing = kitWith ({ { dp::Piece::Snare, TestVoice::Snare } });
    auto tail = [&] (float send) {
        SoundBoard board;
        board.prepare (kRate, 512);
        MasterSettings master;
        master.reverbLevel = 1.0f;
        board.setMaster (master);
        board.setPadMix (pad (dp::Piece::Snare), 1.0f, 0.5f, send);
        float late = 0;
        for (int b = 0; b < 200; ++b) // ~2 s: the snare is long gone, a reverb is still ringing
        {
            board.beginBlock();
            if (b == 0) board.queue (pad (dp::Piece::Snare), 1.0f, 0);
            Out out (512);
            board.render (voicing, true, kAll, out.l.data(), out.r.data(), 512);
            if (b > 60) late = std::max (late, peakIn (out.l, 0, 512));
        }
        return late;
    };
    CHECK (tail (0.0f) <= 1e-4f);
    CHECK (tail (1.0f) > 1e-3f);
}

TEST_CASE ("a block longer than prepare promised still plays every sample", "[board][robust]")
{
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });
    SoundBoard board;
    board.prepare (kRate, 128);
    board.beginBlock();
    board.queue (pad (dp::Piece::Kick), 1.0f, 300); // past the first 128-sample piece
    Out out (1024);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 1024);
    CHECK (peakIn (out.l, 0, 300) == 0.0f);
    CHECK (peakIn (out.l, 300, 1024) > 0.05f);
}

TEST_CASE ("an FM pad sounds through the board like any other", "[board][fm]")
{
    Voicing voicing;
    auto& cowbell = voicing.pads[(std::size_t) dp::Piece::Cowbell];
    cowbell.hasVoice = true;
    cowbell.params.engine = dp::EngineKind::Fm;
    dp::PatchDef patch;
    patch.engine = dp::EngineKind::Fm;
    patch.model = "dx7";
    patch.params = { { "algorithm", 32 }, { "op1_output_level", 99 }, { "op1_eg_l3", 0 }, { "op1_eg_r3", 60 } };
    cowbell.params.fm = *fmParamsFromPatch (patch);

    SoundBoard board;
    board.prepare (kRate, 512);
    board.beginBlock();
    board.queue (pad (dp::Piece::Cowbell), 1.0f, 64);
    Out out (512);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 512);
    CHECK (peakIn (out.l, 0, 64) == 0.0f);
    CHECK (peakIn (out.l, 64, 512) > 0.05f);
}

TEST_CASE ("a flood of hits and an offset past the block are survived", "[board][robust]")
{
    SoundBoard board;
    board.prepare (kRate, 512);
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });
    board.beginBlock();
    for (int i = 0; i < 2000; ++i) board.queue (pad (dp::Piece::Kick), 1.0f, (i * 7) % 512);
    board.queue (pad (dp::Piece::Kick), 1.0f, 100000); // past the block: clamped, not out of bounds
    board.queue (-5, 1.0f, 0);                         // not a pad
    board.queue (999, 1.0f, 0);
    Out out (512);
    board.render (voicing, true, kAll, out.l.data(), out.r.data(), 512);
    for (float v : out.l) REQUIRE (std::isfinite (v));
}

TEST_CASE ("a pad's level scales its sound and its pan places it between the speakers", "[board][mix]")
{
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });
    auto play = [&] (float gain, float pan) {
        SoundBoard board;
        board.prepare (kRate, 512);
        board.setPadMix (pad (dp::Piece::Kick), gain, pan);
        board.beginBlock();
        board.queue (pad (dp::Piece::Kick), 1.0f, 0);
        Out out (2048);
        board.render (voicing, true, kAll, out.l.data(), out.r.data(), 2048);
        return out;
    };
    const auto unity = play (1.0f, 0.5f);
    const auto half = play (0.5f, 0.5f);
    CHECK (peakIn (half.l, 0, 2048) == Catch::Approx (0.5f * peakIn (unity.l, 0, 2048)).epsilon (0.02));

    CHECK (peakIn (unity.l, 0, 2048) == Catch::Approx (peakIn (unity.r, 0, 2048))); // centre: both speakers, same level
    const auto left = play (1.0f, 0.0f);
    CHECK (peakIn (left.l, 0, 2048) > 0.05f);
    CHECK (peakIn (left.r, 0, 2048) <= 0.0f); // hard left: nothing on the right
    const auto right = play (1.0f, 1.0f);
    CHECK (peakIn (right.l, 0, 2048) <= 0.0f);
    CHECK (peakIn (right.r, 0, 2048) > 0.05f);
    CHECK (peakIn (left.l, 0, 2048) == Catch::Approx (peakIn (unity.l, 0, 2048))); // a side keeps its full level
}

TEST_CASE ("a pad's Tune, Decay and Tone shape its next hits, whatever the engine", "[board][mix]")
{
    // Decay makes the kick ring longer or shorter.
    const auto kick = kitWith ({ { dp::Piece::Kick, TestVoice::Kick } });
    auto tailOf = [&] (float decay) {
        SoundBoard board;
        board.prepare (kRate, 512);
        board.setPadShape (pad (dp::Piece::Kick), 0.5f, decay, 0.5f);
        board.beginBlock();
        board.queue (pad (dp::Piece::Kick), 1.0f, 0);
        Out out (24000);
        board.render (kick, true, kAll, out.l.data(), out.r.data(), 24000);
        return peakIn (out.l, 9600, 24000); // 0.2 s .. 0.5 s
    };
    const float centre = tailOf (0.5f);
    CHECK (tailOf (1.0f) > 1.5f * centre);
    CHECK (tailOf (0.0f) < 0.5f * centre);

    // FM: Tune raises the pitch (a lone sine: its zero crossings count its cycles).
    Voicing fm;
    auto& cowbell = fm.pads[(std::size_t) dp::Piece::Cowbell];
    cowbell.hasVoice = true;
    cowbell.params.engine = dp::EngineKind::Fm;
    dp::PatchDef patch;
    patch.engine = dp::EngineKind::Fm;
    patch.model = "dx7";
    patch.params = { { "algorithm", 32 }, { "op1_output_level", 99 } };
    cowbell.params.fm = *fmParamsFromPatch (patch);
    auto crossings = [&] (float tune) {
        SoundBoard board;
        board.prepare (kRate, 512);
        board.setPadShape (pad (dp::Piece::Cowbell), tune, 0.5f, 0.5f);
        board.beginBlock();
        board.queue (pad (dp::Piece::Cowbell), 1.0f, 0);
        Out out (4800);
        board.render (fm, true, kAll, out.l.data(), out.r.data(), 4800);
        int n = 0;
        for (std::size_t i = 1; i < out.l.size(); ++i) n += (out.l[i - 1] < 0.0f) != (out.l[i] < 0.0f);
        return n;
    };
    const int asPatch = crossings (0.5f);
    CHECK (crossings (1.0f) > 1.8 * asPatch); // up to an octave higher
    CHECK (crossings (0.0f) < 0.6 * asPatch);
    // The kit's own tune of the pad (its voice's speed) under the card's: a kit an octave down,
    // the card at its top, plays as the patch.
    cowbell.params.speed = 0.5f;
    CHECK (crossings (0.5f) < 0.6 * asPatch);
    CHECK (std::abs (crossings (1.0f) - asPatch) <= asPatch / 10);
}

namespace
{
/** One hit of a pad through a whole board at a host rate, the left channel, `seconds` long. */
std::vector<float> boardHit (const Voicing& voicing, dp::Piece piece, float rate, float seconds, int offset = 0)
{
    SoundBoard board;
    board.prepare (rate, 512);
    board.beginBlock();
    board.queue (pad (piece), 1.0f, offset);
    const int total = (int) (seconds * rate);
    std::vector<float> out ((std::size_t) total, 0.0f), right ((std::size_t) total, 0.0f);
    for (int from = 0; from < total; from += 512)
    {
        const int n = std::min (512, total - from);
        if (from > 0) board.beginBlock();
        board.render (voicing, true, kAll, out.data() + from, right.data() + from, n);
    }
    return out;
}

/** The first sample over a tenth of the peak. */
std::size_t onsetOf (const std::vector<float>& s)
{
    float peak = 0.0f;
    for (const float v : s) peak = std::max (peak, std::abs (v));
    for (std::size_t i = 0; i < s.size(); ++i)
        if (std::abs (s[i]) > 0.1f * peak) return i;
    return s.size();
}
} // namespace

TEST_CASE ("at 44.1 or 96 kHz a pad sounds as at 48 kHz: the voices run at 48 kHz and are converted", "[board][rate]")
{
    for (const auto model : { TestVoice::Kick, TestVoice::HatOpen, TestVoice::Snare })
    {
        INFO ("model " << (int) model);
        const auto voicing = kitWith ({ { dp::Piece::Kick, model } });
        const auto ref = measure (boardHit (voicing, dp::Piece::Kick, 48000.0f, 1.5f), 48000.0f);
        for (const float rate : { 44100.0f, 96000.0f })
        {
            const auto m = measure (boardHit (voicing, dp::Piece::Kick, rate, 1.5f), rate);
            INFO (rate << " Hz: length " << ref.length << " / " << m.length << ", centroid " << ref.centroid << " / "
                       << m.centroid << ", level " << ref.rmsDb << " / " << m.rmsDb << " dB");
            CHECK (std::abs (m.length - ref.length) <= std::max (0.01f, 0.03f * ref.length));
            CHECK (std::abs (m.centroid - ref.centroid) <= 0.1f * ref.centroid);
            CHECK (std::abs (m.rmsDb - ref.rmsDb) <= 0.5f);
        }
    }
}

TEST_CASE ("a converted hit lands at its sample plus the board's latency", "[board][rate]")
{
    // Measured against the same voice at offset 0: an FM voice takes a few samples to rise.
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Snare } });
    const auto own = onsetOf (boardHit (voicing, dp::Piece::Kick, 48000.0f, 0.2f, 0));
    const auto at48 = boardHit (voicing, dp::Piece::Kick, 48000.0f, 0.2f, 300);
    CHECK (onsetOf (at48) == 300 + own); // 48 kHz: no conversion, no latency
    for (const float rate : { 44100.0f, 96000.0f })
    {
        INFO (rate << " Hz");
        SoundBoard probe;
        probe.prepare (rate, 512);
        const auto expected = (std::size_t) (300 + probe.latency() + std::lround ((double) own * rate / 48000.0));
        const auto onset = onsetOf (boardHit (voicing, dp::Piece::Kick, rate, 0.2f, 300));
        CHECK (onset + 2 >= expected);
        CHECK (onset <= expected + 2);
        CHECK (probe.latency() < (int) (0.001f * rate)); // under 1 ms
    }
    SoundBoard plain;
    plain.prepare (48000.0f, 512);
    CHECK (plain.latency() == 0);
}

TEST_CASE ("the converted board does not allocate on the audio path", "[board][rate][rt]")
{
    const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick }, { dp::Piece::OpenHat, TestVoice::HatOpen } });
    SoundBoard board;
    board.prepare (44100.0f, 512);
    std::vector<float> l (512), r (512);
    gAllocations = 0;
    gCounting = true;
    for (int b = 0; b < 50; ++b)
    {
        board.beginBlock();
        board.queue (pad (dp::Piece::Kick), 1.0f, b * 7 % 512);
        board.queue (pad (dp::Piece::OpenHat), 0.7f, b * 13 % 512);
        std::fill (l.begin(), l.end(), 0.0f);
        std::fill (r.begin(), r.end(), 0.0f);
        board.render (voicing, true, kAll, l.data(), r.data(), 512);
    }
    gCounting = false;
    CHECK (gAllocations == 0);
}

namespace
{
/** 16 stereo outputs of n samples, cleared. */
struct Outs
{
    std::vector<std::vector<float>> l, r;
    float* pl[SoundBoard::kOutputs];
    float* pr[SoundBoard::kOutputs];
    explicit Outs (int n)
        : l (SoundBoard::kOutputs, std::vector<float> ((std::size_t) n)),
          r (SoundBoard::kOutputs, std::vector<float> ((std::size_t) n))
    {
        for (int o = 0; o < SoundBoard::kOutputs; ++o)
        {
            pl[o] = l[(std::size_t) o].data();
            pr[o] = r[(std::size_t) o].data();
        }
    }
    float peak (int o) const { return peakIn (l[(std::size_t) o], 0, l[(std::size_t) o].size()); }
};
} // namespace

TEST_CASE ("each pad plays on its own output, through that output's effects; the unused ones cost nothing",
           "[board][outputs]")
{
    for (const float rate : { 48000.0f, 44100.0f })
    {
        INFO ("rate " << rate);
        const auto voicing = kitWith ({ { dp::Piece::Kick, TestVoice::Kick }, { dp::Piece::Snare, TestVoice::Snare } });
        SoundBoard board;
        board.prepare (rate, 512);
        board.setPadOutput (pad (dp::Piece::Snare), 3, 0.0f);
        MasterSettings quiet;
        quiet.volumeDb = -30.0f; // the fader's bottom: silence
        board.setOutput (3, quiet);
        CHECK (board.outputInUse (0));
        CHECK (board.outputInUse (3));
        CHECK_FALSE (board.outputInUse (5));

        Outs o (2048);
        o.l[5][7] = 0.5f; // an output in no use is left as it was
        board.beginBlock();
        board.queue (pad (dp::Piece::Kick), 1.0f, 0);
        board.queue (pad (dp::Piece::Snare), 1.0f, 0);
        for (int b = 0; b < 4; ++b) // four blocks of 512: past the conversion's latency
        {
            float* l[SoundBoard::kOutputs];
            float* r[SoundBoard::kOutputs];
            for (int k = 0; k < SoundBoard::kOutputs; ++k)
            {
                l[k] = o.pl[k] + b * 512;
                r[k] = o.pr[k] + b * 512;
            }
            board.render (voicing, true, kAll, l, r, 512);
            board.beginBlock();
        }
        CHECK (o.peak (0) > 0.05f); // the kick
        CHECK (o.peak (3) < 0.002f); // the snare, its output at the bottom
        board.setOutput (3, MasterSettings{});
        CHECK (o.l[5][7] == 0.5f);

        // The single-pair render keeps every pad together, whatever its output.
        SoundBoard one;
        one.prepare (rate, 512);
        one.setPadOutput (pad (dp::Piece::Snare), 3, 0.0f);
        Out out (2048);
        one.beginBlock();
        one.queue (pad (dp::Piece::Snare), 1.0f, 0);
        for (int b = 0; b < 4; ++b)
        {
            one.render (voicing, true, kAll, out.l.data() + b * 512, out.r.data() + b * 512, 512);
            one.beginBlock();
        }
        CHECK (peakIn (out.l, 0, 2048) > 0.05f);
    }
}

TEST_CASE ("the shared reverb takes each pad's send and returns on its output", "[board][outputs][reverb]")
{
    const auto voicing = kitWith ({ { dp::Piece::Snare, TestVoice::Snare } });
    SoundBoard board;
    board.prepare (kRate, 512);
    board.setPadOutput (pad (dp::Piece::Snare), 0, 1.0f);
    SoundBoard::SharedReverb room;
    room.on = true;
    room.output = 6;
    board.setSharedReverb (room);
    CHECK (board.outputInUse (6));
    Outs o (48000);
    board.beginBlock();
    board.queue (pad (dp::Piece::Snare), 1.0f, 0);
    gAllocations = 0;
    gCounting = true;
    for (int b = 0; b < 48000 / 512; ++b)
    {
        float* l[SoundBoard::kOutputs];
        float* r[SoundBoard::kOutputs];
        for (int k = 0; k < SoundBoard::kOutputs; ++k)
        {
            l[k] = o.pl[k] + b * 512;
            r[k] = o.pr[k] + b * 512;
        }
        board.render (voicing, true, kAll, l, r, 512);
        board.beginBlock();
    }
    gCounting = false;
    CHECK (gAllocations == 0);
    CHECK (o.peak (0) > 0.05f); // the dry snare
    CHECK (o.peak (6) > 0.01f); // its room
    CHECK (o.peak (1) == 0.0f);
}
