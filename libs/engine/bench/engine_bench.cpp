// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// Benchmarks of the rip engine. The track table formats the time of each row on each repaint,
// so the formatting must stay cheap. The rip itself gets its benchmarks with the rip session.

#include <benchmark/benchmark.h>

#include <cstdint>

#include "deckcast/ripper/time_format.hpp"

namespace {

/// Formats the times of a full 99-track table.
void BM_FormatSectorTime99Tracks(benchmark::State& state) {
    for (auto _ : state) {
        for (std::int64_t track = 0; track < 99; ++track) {
            benchmark::DoNotOptimize(dc::ripper::format_sector_time(track * 3'333 + 17));
        }
    }
    state.SetItemsProcessed(state.iterations() * 99);
}
BENCHMARK(BM_FormatSectorTime99Tracks);

}  // namespace
