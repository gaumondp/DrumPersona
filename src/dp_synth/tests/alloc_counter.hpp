// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#pragma once

// Counts heap allocations while a test asks for it (alloc_counter.cpp replaces
// the global operator new for the test executable). A real-time path must not
// allocate: set gCounting, run it, check gAllocations stayed 0.

#include <atomic>

extern std::atomic<bool> gCounting;
extern std::atomic<int> gAllocations;
