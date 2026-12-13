// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// dp::Rng -- a small deterministic PCG (PCG-XSH-RR 64/32) for the compose
// engine: a standard PCG, not a copy
// of any library's stream. Same seed -> same stream here (reproducibility);
// we do NOT reproduce rand's internal float conversion. Header-only: tiny and
// used throughout the engine.

#include <cstdint>

namespace dp
{

class Rng
{
public:
    explicit Rng (std::uint64_t seed) noexcept
    {
        // PCG seeding: a fixed odd increment, then two steps mixing the seed.
        state_ = 0u;
        inc_ = (0x14057b7ef767814fULL << 1) | 1u;
        step();
        state_ += seed;
        step();
    }

    // Uniform 32-bit integer.
    std::uint32_t nextU32() noexcept
    {
        const std::uint64_t old = state_;
        step();
        const std::uint32_t xorshifted = static_cast<std::uint32_t> (((old >> 18u) ^ old) >> 27u);
        const std::uint32_t rot = static_cast<std::uint32_t> (old >> 59u);
        return (xorshifted >> rot) | (xorshifted << ((-rot) & 31u));
    }

    // Uniform float in [0, 1). 24-bit mantissa resolution.
    float nextFloat() noexcept
    {
        return static_cast<float> (nextU32() >> 8) * (1.0f / 16777216.0f); // 2^24
    }

    // Uniform float in [lo, hi).
    float range (float lo, float hi) noexcept { return lo + (hi - lo) * nextFloat(); }

    // Uniform integer in [lo, hi] inclusive (lo <= hi).
    std::uint8_t rangeU8 (std::uint8_t lo, std::uint8_t hi) noexcept
    {
        if (hi <= lo) return lo;
        const std::uint32_t span = static_cast<std::uint32_t> (hi - lo) + 1u;
        return static_cast<std::uint8_t> (lo + (nextU32() % span));
    }

private:
    void step() noexcept { state_ = state_ * 6364136223846793005ULL + inc_; }

    std::uint64_t state_{ 0 };
    std::uint64_t inc_{ 0 };
};

} // namespace dp
