// SPDX-License-Identifier: Apache-2.0 OR MIT
// SPDX-FileCopyrightText: 2026 Patrick Gaumond
#include "alloc_counter.hpp"

#include <cstdlib>
#include <new>

std::atomic<bool> gCounting{ false };
std::atomic<int> gAllocations{ 0 };

void* operator new (std::size_t n)
{
    if (gCounting.load()) gAllocations.fetch_add (1);
    if (void* p = std::malloc (n)) return p;
    throw std::bad_alloc();
}
void* operator new[] (std::size_t n)
{
    if (gCounting.load()) gAllocations.fetch_add (1);
    if (void* p = std::malloc (n)) return p;
    throw std::bad_alloc();
}
void operator delete (void* p) noexcept { std::free (p); }
void operator delete (void* p, std::size_t) noexcept { std::free (p); }
void operator delete[] (void* p) noexcept { std::free (p); }
void operator delete[] (void* p, std::size_t) noexcept { std::free (p); }
