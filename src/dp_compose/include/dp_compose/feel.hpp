// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Human micro-timing feel: 1/f (pink) noise via Voss-McCartney.
// Long-range
// correlation is what makes timing feel human.

#include "dp_compose/rng.hpp"

#include <cstddef>
#include <vector>

namespace dp
{

// Produce `n` micro-timing offsets (ms) with 1/f character, std ~ stdMs, plus a
// constant pocketMs bias. stdMs <= 0 -> grid-perfect (pocket only).
std::vector<float> microTimingSeries (std::size_t n, float stdMs, float pocketMs, Rng& rng);

// Lag-1 autocorrelation (used to tell pink from white noise in tests).
float autocorrelationLag1 (const std::vector<float>& series);

} // namespace dp
