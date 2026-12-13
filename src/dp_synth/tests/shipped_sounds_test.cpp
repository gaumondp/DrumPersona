// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
// The shipped library holds together: every voice of every kit names a patch
// that exists, loads, and is a sound the engine can play; and every shipped
// sound is audible, under -1 dBFS and ends (the SE-13.5 checks, per pad).

#include "dp_model/io.hpp"
#include "dp_model/patch.hpp"
#include "dp_synth/pad_mix.hpp"
#include "dp_synth/voice.hpp"

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cmath>
#include <complex>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <vector>

namespace
{
std::string slurp (const std::filesystem::path& p)
{
    std::ifstream f (p);
    std::ostringstream s;
    s << f.rdbuf();
    return s.str();
}

std::map<std::string, dp::PatchDef> shippedPatches()
{
    std::map<std::string, dp::PatchDef> out;
    for (const auto& e : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/patches"))
    {
        auto r = dp::loadPatchXml (slurp (e.path()));
        INFO ("patch file " << e.path().filename().string());
        REQUIRE (std::holds_alternative<dp::PatchDef> (r));
        auto& p = std::get<dp::PatchDef> (r);
        CHECK (p.origin == dp::PatchOrigin::Shipped);
        REQUIRE_FALSE (out.count (p.id)); // an id names one patch
        out[p.id] = p;
    }
    return out;
}

/**
 * In-place radix-2 FFT.
 * @param a the samples; its size is a power of two.
 */
void fft (std::vector<std::complex<double>>& a)
{
    const std::size_t n = a.size();
    for (std::size_t i = 1, j = 0; i < n; ++i)
    {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap (a[i], a[j]);
    }
    for (std::size_t len = 2; len <= n; len <<= 1)
    {
        const double ang = -2.0 * 3.14159265358979 / (double) len;
        const std::complex<double> step (std::cos (ang), std::sin (ang));
        for (std::size_t i = 0; i < n; i += len)
        {
            std::complex<double> w (1.0);
            for (std::size_t k = 0; k < len / 2; ++k)
            {
                const auto u = a[i + k], v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= step;
            }
        }
    }
}

/**
 * Spectral flatness (geometric over arithmetic mean of the power) of the start of a hit,
 * 200 Hz to 16 kHz: near 0 for a few sine partials (a bell), well above 0.05 for noise.
 * @param x the hit at 48 kHz.
 * @return the flatness of the first six 2048-sample frames, or 0 when the hit is shorter.
 */
double flatness (const std::vector<float>& x)
{
    constexpr std::size_t kN = 2048;
    std::vector<double> power (kN / 2, 0.0);
    int frames = 0;
    for (std::size_t start = 0; start + kN <= x.size() && frames < 6; start += kN, ++frames)
    {
        std::vector<std::complex<double>> a (kN);
        for (std::size_t i = 0; i < kN; ++i)
            a[i] = x[start + i] * (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * (double) i / (kN - 1)));
        fft (a);
        for (std::size_t k = 0; k < kN / 2; ++k) power[k] += std::norm (a[k]);
    }
    if (frames == 0) return 0.0;
    const std::size_t lo = 200 * kN / 48000, hi = 16000 * kN / 48000;
    double logSum = 0.0, sum = 0.0;
    for (std::size_t k = lo; k < hi; ++k)
    {
        logSum += std::log (power[k] + 1e-20);
        sum += power[k];
    }
    const double n = (double) (hi - lo);
    return std::exp (logSum / n) / (sum / n);
}
} // namespace

TEST_CASE ("every voice of every shipped kit names a patch the engine can play", "[shipped]")
{
    const auto patches = shippedPatches();
    int voices = 0;
    for (const auto& e : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/kits"))
    {
        auto r = dp::loadKitXml (slurp (e.path()));
        REQUIRE (std::holds_alternative<dp::KitDef> (r));
        for (const auto& pad : std::get<dp::KitDef> (r).pieces)
        {
            if (pad.voicePatch.empty()) continue;
            ++voices;
            INFO ("kit " << e.path().filename().string() << " pad " << dp::toString (pad.piece) << " patch "
                         << pad.voicePatch);
            REQUIRE (patches.count (pad.voicePatch) == 1);
            const auto& patch = patches.at (pad.voicePatch);
            CHECK (dp::synth::voiceParamsFromPatch (patch)
                       .has_value()); // an engine that is built, and a valid patch for it
        }
    }
    CHECK (voices > 0);
}

TEST_CASE ("every shipped patch is audible, under -1 dBFS and ends", "[shipped]")
{
    dp::synth::prepareFmTables (48000.0f);
    for (const auto& [id, patch] : shippedPatches())
    {
        INFO ("patch " << patch.displayName);
        dp::synth::Voice engine;
        const auto params = dp::synth::voiceParamsFromPatch (patch);
        REQUIRE (params.has_value());
        engine.start (1.0f, 48000.0f, 1, *params);
        float peak = 0;
        double sum = 0;
        int n = 0;
        while (! engine.done() && n < 10 * 48000)
        {
            const float s = engine.next();
            peak = std::max (peak, std::abs (s));
            sum += s;
            ++n;
        }
        CHECK (peak > 0.1f);
        CHECK (peak <= 0.89f);
        CHECK (std::abs (sum / n) <= 0.001);
        CHECK (n < 10 * 48000); // it ended by itself
    }
}

TEST_CASE ("the snare, clap, hats and cymbals of every shipped kit are noise, not bells", "[shipped]")
{
    // Heard: the first X7 kit played sine partials on these pads and sounded like bells.
    dp::synth::prepareFmTables (48000.0f);
    const auto patches = shippedPatches();
    for (const auto& e : std::filesystem::directory_iterator (std::string (DP_ASSETS_XML_DIR) + "/kits"))
    {
        auto r = dp::loadKitXml (slurp (e.path()));
        REQUIRE (std::holds_alternative<dp::KitDef> (r));
        for (const auto& pad : std::get<dp::KitDef> (r).pieces)
        {
            using P = dp::Piece;
            const bool noisy = pad.piece == P::Snare || pad.piece == P::HandClap || pad.piece == P::ClosedHat
                || pad.piece == P::OpenHat || pad.piece == P::Ride || pad.piece == P::Crash1;
            if (! noisy || pad.voicePatch.empty()) continue;
            INFO ("kit " << e.path().filename().string() << " pad " << dp::toString (pad.piece));
            const auto params = dp::synth::voiceParamsFromPatch (patches.at (pad.voicePatch));
            REQUIRE (params.has_value());
            dp::synth::Voice engine;
            engine.start (1.0f, 48000.0f, 1, *params);
            std::vector<float> hit;
            while (! engine.done() && hit.size() < 6 * 2048) hit.push_back (engine.next());
            CHECK (flatness (hit) > 0.08);
        }
    }
}

TEST_CASE ("a card's Decay is heard on every shipped sound: at 100 it rings at least four times as long as at 0",
           "[shipped]")
{
    // Heard: Decay barely moved the sounds (an FM hit not at all: it only moved the tail guard).
    dp::synth::prepareFmTables (48000.0f);
    // How long a hit stays within 40 dB of its peak, in 5 ms steps.
    auto ring = [] (dp::synth::VoiceParams p, float card) {
        dp::synth::setDecayStretch (p, dp::synth::decayStretch (card));
        dp::synth::Voice v;
        v.start (1.0f, 48000.0f, 1, p);
        std::vector<float> env;
        float peak = 0.0f, window = 0.0f;
        for (int n = 1; ! v.done() && n < 10 * 48000; ++n)
        {
            window = std::max (window, std::abs (v.next()));
            if (n % 240 == 0)
            {
                env.push_back (window);
                peak = std::max (peak, window);
                window = 0.0f;
            }
        }
        std::size_t last = 0;
        for (std::size_t i = 0; i < env.size(); ++i)
            if (env[i] > 0.01f * peak) last = i;
        return (double) (last + 1) * 240.0 / 48000.0;
    };
    for (const auto& [id, patch] : shippedPatches())
    {
        INFO ("patch " << patch.displayName);
        const auto params = dp::synth::voiceParamsFromPatch (patch);
        REQUIRE (params.has_value());
        CHECK (ring (*params, 1.0f) >= 4.0 * ring (*params, 0.0f));
    }
}
