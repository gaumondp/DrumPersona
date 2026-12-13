// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include <catch2/catch_test_macros.hpp>

#include "dp_time/time_map.hpp"

#include <memory>
#include <thread>

using namespace dp;

namespace
{
// A song: 8 bars 4/4 at 120, 4 bars 7/8, then 3/4 at 90 from bar 12.
struct Seg
{
    std::int64_t bar;
    std::uint8_t num, den;
    double bpm;
};
const Seg kSong[] = { { 0, 4, 4, 120.0 }, { 8, 7, 8, 120.0 }, { 12, 3, 4, 90.0 } };

const Seg& segOf (std::int64_t bar)
{
    const Seg* s = &kSong[0];
    for (const auto& k : kSong)
        if (k.bar <= bar) s = &k;
    return *s;
}
double barStart (std::int64_t bar)
{
    double ppq = 0.0;
    for (std::int64_t b = 0; b < bar; ++b) ppq += segOf (b).num * 4.0 / segOf (b).den;
    return ppq;
}

/**
 * Play bars [from, to) as a host would: 4 blocks per bar.
 * @param map the map learning.
 * @param withBarNumber true = CLAP (sends the bar number), false = VST3.
 * @return the bars the map reported, one per block.
 */
std::vector<std::int64_t> play (TimeMap& map, std::int64_t from, std::int64_t to, bool withBarNumber)
{
    std::vector<std::int64_t> seen;
    for (std::int64_t b = from; b < to; ++b)
    {
        const auto& s = segOf (b);
        const double q = s.num * 4.0 / s.den;
        for (int k = 0; k < 4; ++k)
        {
            const double ppq = barStart (b) + q * k / 4.0;
            seen.push_back (map.observe (barStart (b), withBarNumber ? std::optional<std::int64_t> (b) : std::nullopt,
                                         s.num, s.den, ppq, s.bpm, q / 4.0));
        }
    }
    return seen;
}
bool countsBars (const std::vector<std::int64_t>& seen, std::int64_t from)
{
    for (std::size_t i = 0; i < seen.size(); ++i)
        if (seen[i] != from + (std::int64_t) (i / 4)) return false;
    return true;
}
} // namespace

TEST_CASE ("TimeMap learns three meter changes, with or without a host bar number", "[timemap]")
{
    for (const bool clap : { true, false })
    {
        INFO ((clap ? "CLAP (bar number sent)" : "VST3 (bar start only)"));
        auto map = std::make_unique<TimeMap>();
        CHECK (countsBars (play (*map, 0, 16, clap), 0));
        CHECK (map->meterOfBar (0) == TimeSignature{ 4, 4 });
        CHECK (map->meterOfBar (7) == TimeSignature{ 4, 4 });
        CHECK (map->meterOfBar (8) == TimeSignature{ 7, 8 });
        CHECK (map->meterOfBar (11) == TimeSignature{ 7, 8 });
        CHECK (map->meterOfBar (12) == TimeSignature{ 3, 4 });
        const auto spans = map->meters();
        REQUIRE (spans.size() == 3);
        CHECK (spans[1].bar == 8);
        CHECK (spans[1].ppq == 32.0);
        CHECK (spans[2].ppq == 32.0 + 4 * 3.5);
        // Tempo: 120, then 90 placed on the bar start it was heard at.
        const auto t = map->tempos();
        REQUIRE (t.size() == 2);
        CHECK (t[0].bpm == 120.0);
        CHECK (t[1].ppq == spans[2].ppq);
        CHECK (t[1].bpm == 90.0);
        // The export's readings: where a bar starts, the tempo there.
        CHECK (map->ppqOfBar (10) == barStart (10));
        CHECK (map->ppqOfBar (20) == barStart (12) + 8 * 3.0); // counted on in the last meter
        CHECK (map->bpmAt (barStart (5)) == 120.0);
        CHECK (map->bpmAt (barStart (13)) == 90.0);
    }
}

TEST_CASE ("TimeMap under VST3: a locate past a meter change counts right once learned", "[timemap]")
{
    auto map = std::make_unique<TimeMap>();
    // Before any play-through: the bar is counted in the current meter -- the
    // documented VST3 limit (the host sends no bar number). 3/4 bar 13 starts
    // at ppq 49; 49 / 3 = 16.33 -> counted as bar 16, not 13.
    CHECK (map->observe (barStart (13), std::nullopt, 3, 4, barStart (13), 90.0, 0.75) != 13);
    // After the song has played through its changes, a locate counts right.
    auto learned = std::make_unique<TimeMap>();
    play (*learned, 0, 14, false);
    CHECK (countsBars (play (*learned, 13, 15, false), 13));
    CHECK (countsBars (play (*learned, 9, 10, false), 9));
    // CLAP corrects a miscounted map at once.
    play (*map, 13, 14, true);
    CHECK (map->observe (barStart (13), std::nullopt, 3, 4, barStart (13), 90.0, 0.75) == 13);
}

TEST_CASE ("TimeMap: an edited song wins over what was learned before", "[timemap]")
{
    auto map = std::make_unique<TimeMap>();
    play (*map, 0, 12, true);
    // The user removes the 7/8: bar 8 is 4/4 again (CLAP reports it).
    map->observe (32.0, 8, 4, 4, 32.0, 120.0, 1.0);
    CHECK (map->meterOfBar (8) == TimeSignature{ 4, 4 });
}

TEST_CASE ("TimeMap stays bounded and readable while the audio thread writes", "[timemap][rt]")
{
    auto map = std::make_unique<TimeMap>();
    std::atomic<bool> done{ false };
    std::atomic<int> torn{ 0 }; // Catch2 assertions are main-thread only: count, check after join
    std::thread reader ([&] {
        while (! done.load())
        {
            for (const auto& s : map->meters())
                if (s.den == 0 || (s.num != 4 && s.num != 7)) ++torn;
            (void) map->meterOfBar (5);
        }
    });
    // Far more changes than the capacity: the map keeps what fits, never overflows.
    for (int i = 0; i < 3 * (int) TimeMap::kMaxTempos; ++i)
        map->observe (i * 4.0, i, (std::uint8_t) (i % 2 ? 7 : 4), (std::uint8_t) (i % 2 ? 8 : 4), i * 4.0,
                      100.0 + (i % 50), 1.0);
    done = true;
    reader.join();
    CHECK (torn == 0); // never a half-written entry
    CHECK (map->meters().size() <= TimeMap::kMaxMeters);
    CHECK (map->tempos().size() <= TimeMap::kMaxTempos);
}
