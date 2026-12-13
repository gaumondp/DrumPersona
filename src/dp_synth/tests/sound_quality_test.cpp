// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The shipped sounds, held to numbers (dp_synth/sound_measure.hpp):
//  1. each pad sounds like its piece (a kick is low and tonal, a hi-hat bright and noisy, the
//     toms of a kit go down from high to floor...);
//  2. the settings do what they say (velocity, Tune, Tone), whatever the sample rate, the same
//     every time, and no sound is cut short;
//  4. no sound drifts from its fingerprint (tests/data/sound_fingerprints.tsv).
// The limits are what each piece is, physically (a kick low and tonal, a hat bright and noisy),
// with a margin; they do not say a sound is good, only that it is not another piece.

#include "dp_model/io.hpp"
#include "dp_model/patch.hpp"
#include "dp_synth/pad_mix.hpp"
#include "dp_synth/sound_board.hpp"
#include "dp_synth/sound_measure.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using namespace dp::synth;

namespace
{
constexpr float kRate = 48000.0f;

std::string slurp (const std::filesystem::path& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

std::map<std::string, dp::PatchDef> patches()
{
    std::map<std::string, dp::PatchDef> out;
    for (const auto& e : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/patches"))
        if (auto r = dp::loadPatchXml (slurp (e.path())); std::holds_alternative<dp::PatchDef> (r))
        {
            auto p = std::get<dp::PatchDef> (r);
            out[p.id] = p;
        }
    return out;
}

/** A pad of a shipped kit with a sound, measured at velocity 1, 48 kHz. */
struct Pad
{
    std::string kit;
    dp::Piece piece;
    dp::PatchDef patch;
    SoundMeasure m;
};

/** Every pad of every shipped kit that has a sound, measured once for the whole file. */
const std::vector<Pad>& shippedPads()
{
    static const std::vector<Pad> pads = [] {
        std::vector<Pad> out;
        const auto all = patches();
        std::map<std::pair<std::string, float>, SoundMeasure> measured; // a sound at a kit's tune
        for (const auto& e : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/kits"))
        {
            auto r = dp::loadKitXml (slurp (e.path()));
            if (! std::holds_alternative<dp::KitDef> (r)) continue;
            for (const auto& piece : std::get<dp::KitDef> (r).pieces)
            {
                const auto it = all.find (piece.voicePatch);
                if (it == all.end()) continue;
                // As the kit plays it: its own tune of the pad (a kit of deeper toms) included.
                const auto key = std::make_pair (it->first, piece.tune);
                if (! measured.count (key))
                {
                    auto params = *voiceParamsFromPatch (it->second);
                    params.speed = tuneSpeed (piece.tune);
                    measured[key] = measure (renderHit (params, 1.0f, kRate), kRate);
                }
                out.push_back ({ e.path().stem().string(), piece.piece, it->second, measured[key] });
            }
        }
        return out;
    }();
    return pads;
}

const Pad* padOf (const std::string& kit, dp::Piece piece)
{
    for (const auto& p : shippedPads())
        if (p.kit == kit && p.piece == piece) return &p;
    return nullptr;
}

/** @return the shipped kits that have a sound, by file stem. */
std::vector<std::string> kitsWithSound()
{
    std::vector<std::string> kits;
    for (const auto& p : shippedPads())
        if (std::find (kits.begin(), kits.end(), p.kit) == kits.end()) kits.push_back (p.kit);
    return kits;
}
} // namespace

TEST_CASE ("1. every pad of every shipped kit sounds like its piece", "[quality][shipped]")
{
    using P = dp::Piece;
    REQUIRE (shippedPads().size() >= 2 * 17); // the two FM kits
    for (const auto& pad : shippedPads())
    {
        const auto& m = pad.m;
        INFO ("kit " << pad.kit << ", pad " << dp::toString (pad.piece) << ", sound " << pad.patch.displayName
                     << ": length " << m.length << " s, centroid " << m.centroid << " Hz, low " << m.lowShare
                     << ", high " << m.highShare << ", flatness " << m.flatness << ", pitch " << m.pitch
                     << " Hz, bursts " << m.bursts);
        CHECK (m.attack <= 0.035f); // every drum speaks at once
        switch (pad.piece)
        {
            case P::Kick:
            case P::Kick2: // low, tonal, short to medium
                CHECK (m.lowShare >= 0.9f);
                CHECK (m.highShare <= 0.03f);
                CHECK (m.flatness <= 0.1f);
                CHECK (m.centroid <= 600.0f);
                CHECK (m.pitch >= 40.0f);
                CHECK (m.pitch <= 250.0f);
                CHECK (m.length >= 0.1f);
                CHECK (m.length <= 1.5f);
                break;
            case P::Snare:
            case P::SnareRimshot:
            case P::Snare2: // wires: bright noise over the shell
                CHECK (m.highShare >= 0.1f);
                CHECK (m.flatness >= 0.15f);
                CHECK (m.centroid >= 2500.0f);
                CHECK (m.length >= 0.08f);
                CHECK (m.length <= 0.6f);
                break;
            case P::ClosedHat:
            case P::PedalHat:
                CHECK (m.centroid >= 3200.0f); // the listened kits: 5.4 kHz and up; Chip's 8-bit register: 3.4 kHz
                CHECK (m.highShare >= 0.1f);
                CHECK (m.flatness >= 0.1f);
                CHECK (m.length <= 0.25f);
                break;
            case P::OpenHat:
                CHECK (m.centroid >= 3200.0f);
                CHECK (m.highShare >= 0.1f);
                CHECK (m.flatness >= 0.1f);
                CHECK (m.length >= 0.25f);
                break;
            case P::HighMidTom:
            case P::LowTom:
            case P::FloorTom:
            case P::HighTom:
            case P::LowMidTom:
            case P::LowFloorTom:
                CHECK (m.lowShare >= 0.85f);
                CHECK (m.flatness <= 0.1f);
                CHECK (m.pitch >= 80.0f);
                CHECK (m.pitch <= 400.0f);
                break;
            case P::Ride:
                CHECK (m.centroid >= 3000.0f);
                CHECK (m.highShare >= 0.1f);
                CHECK (m.flatness >= 0.08f);
                CHECK (m.length >= 0.4f);
                break;
            case P::Crash1:
            case P::Crash2:
            case P::China:
            case P::Splash:
                CHECK (m.centroid >= 2700.0f); // the listened kits: 5.9 kHz and up; Chip's 8-bit register: 2.8 kHz
                CHECK (m.highShare >= 0.1f);
                CHECK (m.flatness >= 0.15f);
                CHECK (m.length >= 0.5f);
                break;
            case P::HandClap:
                CHECK (m.length >= 0.05f);
                CHECK (m.length <= 0.6f);
                // Several bursts, as hands that do not clap together. An FM voice has one envelope
                // per operator and no LFO on a hit: it cannot (decision, sound-engine/decisions.md).
                if (pad.patch.engine != dp::EngineKind::Fm) CHECK (m.bursts >= 2);
                break;
            case P::Cowbell:
                CHECK (m.flatness <= 0.1f);
                CHECK (m.lowShare >= 0.4f);
                CHECK (m.pitch >= 250.0f);
                CHECK (m.length <= 0.4f);
                break;
            case P::Claves:
            case P::SideStick:
                CHECK (m.flatness <= 0.1f);
                CHECK (m.length <= 0.25f);
                break;
            default: break;
        }
    }
}

TEST_CASE ("1. within a kit: the toms step down and the open hat outlasts the closed", "[quality][shipped]")
{
    for (const auto& kit : kitsWithSound())
    {
        INFO ("kit " << kit);
        const auto* high = padOf (kit, dp::Piece::HighMidTom);
        const auto* mid = padOf (kit, dp::Piece::LowTom);
        const auto* floor = padOf (kit, dp::Piece::FloorTom);
        if (high && mid && floor)
        {
            INFO ("toms " << high->m.pitch << " / " << mid->m.pitch << " / " << floor->m.pitch << " Hz");
            CHECK (high->m.pitch > 1.1f * mid->m.pitch);
            CHECK (mid->m.pitch > 1.1f * floor->m.pitch);
        }
        const auto* closed = padOf (kit, dp::Piece::ClosedHat);
        const auto* open = padOf (kit, dp::Piece::OpenHat);
        if (closed && open)
        {
            INFO ("hats " << closed->m.length << " / " << open->m.length << " s");
            CHECK (open->m.length >= 2.0f * closed->m.length);
        }
    }
}

TEST_CASE ("1. within a kit: the bell rings purer than the ride", "[quality][shipped]")
{
    for (const auto& kit : kitsWithSound())
    {
        INFO ("kit " << kit);
        const auto* ride = padOf (kit, dp::Piece::Ride);
        const auto* bell = padOf (kit, dp::Piece::RideBell);
        if (ride && bell)
        {
            INFO ("flatness ride " << ride->m.flatness << ", bell " << bell->m.flatness);
            CHECK (bell->m.flatness < ride->m.flatness);
        }
    }
}

TEST_CASE ("1. two shipped kits never play the same sound on a main pad", "[quality][shipped][differ]")
{
    // Two kits worth shipping each give a pad its own sound: longer or shorter by a quarter, a
    // fifth brighter or darker, or (a tonal sound) two semitones apart. Without it the second kit
    // is the first one again (the X7 and Arcade kits were, on every noise pad).
    using P = dp::Piece;
    const P main[] = { P::Kick,   P::Snare,    P::ClosedHat, P::OpenHat, P::HighMidTom,
                       P::LowTom, P::FloorTom, P::Ride,      P::Crash1 };
    const auto kits = kitsWithSound();
    REQUIRE (kits.size() >= 2);
    for (std::size_t a = 0; a < kits.size(); ++a)
        for (std::size_t b = a + 1; b < kits.size(); ++b)
            for (const auto piece : main)
            {
                const auto* x = padOf (kits[a], piece);
                const auto* y = padOf (kits[b], piece);
                // A kit made from another's sounds (a variant: deeper toms, the cymbals on the skins)
                // shares them by design.
                if (x == nullptr || y == nullptr || x->patch.id == y->patch.id) continue;
                const auto ratio = [] (float u, float v) {
                    return std::max (u, v) / std::max (1e-6f, std::min (u, v));
                };
                const bool tonal = x->m.flatness < 0.3f && y->m.flatness < 0.3f;
                const float semitones = 12.0f * std::log2 (ratio (x->m.pitch, y->m.pitch));
                INFO (kits[a] << " / " << kits[b] << ", pad " << dp::toString (piece) << ": length " << x->m.length
                              << " / " << y->m.length << " s, centroid " << x->m.centroid << " / " << y->m.centroid
                              << " Hz, pitch " << x->m.pitch << " / " << y->m.pitch << " Hz");
                CHECK ((ratio (x->m.length, y->m.length) >= 1.25f || ratio (x->m.centroid, y->m.centroid) >= 1.2f
                        || (tonal && semitones >= 2.0f)));
            }
}

TEST_CASE ("2. a harder hit is louder, and no sound is cut short", "[quality][shipped]")
{
    for (const auto& [id, patch] : patches())
    {
        INFO ("sound " << patch.displayName);
        const auto params = *voiceParamsFromPatch (patch);
        const auto hard = measure (renderHit (params, 1.0f, kRate), kRate);
        const auto soft = measure (renderHit (params, 0.3f, kRate), kRate);
        CHECK (soft.peak < 0.8f * hard.peak);
        CHECK (hard.tailEnd <= 0.002f);
        auto shortest = params; // the card's Decay at 0: a quarter as long, still not cut
        setDecayStretch (shortest, decayStretch (0.0f));
        CHECK (measure (renderHit (shortest, 1.0f, kRate), kRate).tailEnd <= 0.002f);
    }
}

// The card's Tune plays every sound faster or slower, its Tone filters it: the same for every engine.
TEST_CASE ("2. the card's Tune raises a sound and its Tone brightens it", "[quality][shipped]")
{
    for (const auto& entry : patches())
    {
        const auto& patch = entry.second;
        INFO ("sound " << patch.displayName);
        const auto with = [&patch] (float tune, float tone) {
            auto params = *voiceParamsFromPatch (patch);
            params.speed = tuneSpeed (tune);
            params.tilt = tone;
            return measure (renderHit (params, 1.0f, kRate), kRate);
        };
        const auto base = with (0.5f, 0.5f);
        const auto low = with (0.0f, 0.5f), high = with (1.0f, 0.5f);
        INFO ("pitch " << low.pitch << " / " << high.pitch << " Hz, centroid " << low.centroid << " / "
                       << high.centroid);
        if (base.flatness < 0.3f && base.pitch > 40.0f && base.pitch < 1400.0f) // a pitch to hear, or a brighter noise
            CHECK ((high.pitch > 1.3f * low.pitch || high.centroid > 1.1f * low.centroid));
        else
            CHECK (high.centroid > 1.1f * low.centroid);
        const auto dark = with (0.5f, 0.0f), bright = with (0.5f, 1.0f);
        INFO ("tone: power over 2 kHz " << dark.upperDb << " / " << bright.upperDb << " dB");
        CHECK (bright.upperDb >= dark.upperDb + 6.0f);
    }
}

TEST_CASE ("2. a sound is the same every time", "[quality][shipped]")
{
    for (const auto& [id, patch] : patches())
    {
        INFO ("sound " << patch.displayName);
        const auto params = *voiceParamsFromPatch (patch);
        CHECK (renderHit (params, 1.0f, kRate, 3) == renderHit (params, 1.0f, kRate, 3));
    }
}

// What the host hears: the whole board (voices at 48 kHz, converted to the host's rate, main output).
TEST_CASE ("2. a sound is the same at 44.1, 48 and 96 kHz", "[quality][shipped]")
{
    const auto onBoard = [] (const VoiceParams& params, float rate, float seconds) {
        Voicing voicing;
        voicing.pads[0].hasVoice = true;
        voicing.pads[0].params = params;
        SoundBoard board;
        board.prepare (rate, 512);
        board.beginBlock();
        board.queue (0, 1.0f, 0);
        const int total = (int) (seconds * rate);
        std::vector<float> l ((std::size_t) total, 0.0f), r ((std::size_t) total, 0.0f);
        for (int from = 0; from < total; from += 512)
        {
            if (from > 0) board.beginBlock();
            board.render (voicing, true, dp::PieceMask::all(), l.data() + from, r.data() + from,
                          std::min (512, total - from));
        }
        return measure (l, rate);
    };
    for (const auto& entry : patches())
    {
        const auto& patch = entry.second;
        INFO ("sound " << patch.displayName);
        const auto params = *voiceParamsFromPatch (patch);
        const auto at48 = onBoard (params, kRate, 3.0f);
        for (const float rate : { 44100.0f, 96000.0f })
        {
            const auto m = onBoard (params, rate, 3.0f);
            INFO (rate << " Hz: length " << at48.length << " / " << m.length << " s, centroid " << at48.centroid
                       << " / " << m.centroid << " Hz, peak " << at48.peak << " / " << m.peak);
            CHECK (std::abs (m.length - at48.length) <= std::max (0.015f, 0.10f * at48.length)); // 5 ms steps
            CHECK (std::abs (m.centroid - at48.centroid) <= std::max (50.0f, 0.10f * at48.centroid));
            CHECK (std::abs (m.rmsDb - at48.rmsDb)
                   <= 1.0f); // an FM noise loses its inaudible part over 20 kHz at 44.1 kHz
        }
    }
}

TEST_CASE ("4. no shipped sound drifts from its fingerprint", "[quality][shipped]")
{
    const auto prints = fingerprintsFromText (slurp (DP_SOUND_FINGERPRINTS));
    INFO (
        "to accept a meant change: dp_synth_measure assets-xml --write src/dp_synth/tests/data/sound_fingerprints.tsv, then review the diff");
    std::map<std::string, SoundMeasure> byId;
    for (const auto& p : prints) byId[p.id] = p.m;
    const auto all = patches();
    for (const auto& [id, patch] : all)
    {
        INFO ("sound " << patch.displayName << " (" << id << ")");
        const auto it = byId.find (id);
        CHECK (it != byId.end()); // a new sound needs its fingerprint
        if (it == byId.end()) continue;
        const auto drift =
            fingerprintDrift (it->second, measure (renderHit (*voiceParamsFromPatch (patch), 1.0f, kRate), kRate));
        std::string what;
        for (const auto& d : drift) what += d + "; ";
        INFO ("drifted: " << what);
        CHECK (drift.empty());
    }
    for (const auto& p : prints)
    {
        INFO ("fingerprint of " << p.name << " (" << p.id << ")");
        CHECK (all.count (p.id) == 1); // a removed sound leaves no line behind
    }
}
