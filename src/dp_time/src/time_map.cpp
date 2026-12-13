// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "dp_time/time_map.hpp"

#include <algorithm>
#include <cmath>

namespace dp
{

const MeterSpan* TimeMap::spanAtPpq (double ppq, std::size_t count) const noexcept
{
    const MeterSpan* best = nullptr;
    for (std::size_t i = 0; i < count; ++i)
        if (meters_[i].ppq <= ppq + 1e-6 && (best == nullptr || meters_[i].ppq >= best->ppq - 1e-6))
            best = &meters_[i]; // >= : a later entry at the same position wins
    return best;
}

const TempoPoint* TimeMap::tempoAtPpq (double ppq, std::size_t count) const noexcept
{
    const TempoPoint* best = nullptr;
    for (std::size_t i = 0; i < count; ++i)
        if (tempos_[i].ppq <= ppq + 1e-6 && (best == nullptr || tempos_[i].ppq >= best->ppq - 1e-6)) best = &tempos_[i];
    return best;
}

std::int64_t TimeMap::observe (double barStartPpq, std::optional<std::int64_t> hostBar, std::uint8_t num,
                               std::uint8_t den, double ppq, double bpm, double blockQuarters) noexcept
{
    // --- Meter: which bar this is, and whether the map must learn something.
    const std::size_t mc = meterCount_.load (std::memory_order_relaxed); // the only writer
    const MeterSpan* span = spanAtPpq (barStartPpq, mc);
    const double q = den > 0 ? num * 4.0 / den : 4.0;
    // Counted from the span the bar lies in (its meter held up to this bar start);
    // with nothing learned yet, as if the whole song were in the current meter.
    const std::int64_t counted = span != nullptr
        ? span->bar + std::llround ((barStartPpq - span->ppq) / span->quartersPerBar())
        : std::llround (barStartPpq / q);
    const std::int64_t bar = hostBar.value_or (counted);
    const bool learn = span == nullptr || span->num != num || span->den != den || bar != counted;
    if (learn && mc < kMaxMeters)
    {
        meters_[mc] = MeterSpan{ bar, barStartPpq, num, den };
        meterCount_.store (mc + 1, std::memory_order_release);
    }

    // --- Tempo: a change heard within one block of a bar start belongs to it.
    const double at = ppq - barStartPpq < blockQuarters ? barStartPpq : ppq;
    const std::size_t tc = tempoCount_.load (std::memory_order_relaxed);
    const TempoPoint* t = tempoAtPpq (at, tc);
    if ((t == nullptr || std::abs (t->bpm - bpm) > 1e-3) && tc < kMaxTempos && bpm > 0.0)
    {
        tempos_[tc] = TempoPoint{ at, bpm };
        tempoCount_.store (tc + 1, std::memory_order_release);
    }
    return bar;
}

std::optional<TimeSignature> TimeMap::meterOfBar (std::int64_t bar) const noexcept
{
    const std::size_t mc = meterCount_.load (std::memory_order_acquire);
    const MeterSpan* best = nullptr;
    for (std::size_t i = 0; i < mc; ++i)
        if (meters_[i].bar <= bar && (best == nullptr || meters_[i].bar >= best->bar)) best = &meters_[i];
    if (best == nullptr) return std::nullopt;
    return TimeSignature{ best->num, best->den };
}

std::optional<double> TimeMap::ppqOfBar (std::int64_t bar) const noexcept
{
    const std::size_t mc = meterCount_.load (std::memory_order_acquire);
    const MeterSpan* best = nullptr;
    for (std::size_t i = 0; i < mc; ++i)
        if (meters_[i].bar <= bar && (best == nullptr || meters_[i].bar >= best->bar)) best = &meters_[i];
    if (best == nullptr) return std::nullopt;
    return best->ppq + (double) (bar - best->bar) * best->quartersPerBar();
}

std::optional<double> TimeMap::bpmAt (double ppq) const noexcept
{
    const TempoPoint* t = tempoAtPpq (ppq, tempoCount_.load (std::memory_order_acquire));
    if (t == nullptr) return std::nullopt;
    return t->bpm;
}

std::vector<MeterSpan> TimeMap::meters() const
{
    const std::size_t mc = meterCount_.load (std::memory_order_acquire);
    // Latest entry per bar wins: walk newest first, keep the first seen per bar.
    std::vector<MeterSpan> out;
    for (std::size_t i = mc; i-- > 0;)
        if (std::none_of (out.begin(), out.end(), [&] (const MeterSpan& s) { return s.bar == meters_[i].bar; }))
            out.push_back (meters_[i]);
    std::sort (out.begin(), out.end(), [] (const MeterSpan& a, const MeterSpan& b) { return a.bar < b.bar; });
    // Drop a span that only repeats the meter before it.
    out.erase (std::unique (out.begin(), out.end(),
                            [] (const MeterSpan& a, const MeterSpan& b) { return a.num == b.num && a.den == b.den; }),
               out.end());
    return out;
}

std::vector<TempoPoint> TimeMap::tempos() const
{
    const std::size_t tc = tempoCount_.load (std::memory_order_acquire);
    std::vector<TempoPoint> out;
    for (std::size_t i = tc; i-- > 0;)
        if (std::none_of (out.begin(), out.end(),
                          [&] (const TempoPoint& p) { return std::abs (p.ppq - tempos_[i].ppq) < 1e-6; }))
            out.push_back (tempos_[i]);
    std::sort (out.begin(), out.end(), [] (const TempoPoint& a, const TempoPoint& b) { return a.ppq < b.ppq; });
    out.erase (std::unique (out.begin(), out.end(),
                            [] (const TempoPoint& a, const TempoPoint& b) { return std::abs (a.bpm - b.bpm) <= 1e-3; }),
               out.end());
    return out;
}

std::size_t TimeMap::meterVersion() const noexcept { return meterCount_.load (std::memory_order_acquire); }

} // namespace dp
