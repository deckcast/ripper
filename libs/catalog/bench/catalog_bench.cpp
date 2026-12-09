// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// Benchmarks of the rip catalog: the write of a 20-track rip into the library and the rip tables
// (the tag reads and the inserts in one transaction), and the look-up of the rips of a disc in a
// catalog with many rips. SQLite in memory, so the numbers show the work of the code, not of a disk.

#include <benchmark/benchmark.h>

#include <deckcast/db/connection.hpp>

#include <cstdint>
#include <filesystem>
#include <memory>
#include <system_error>
#include <vector>

#include "deckcast/ripper/rip_catalog.hpp"
#include "emulated_disc.hpp"

namespace {

namespace ripper = dc::ripper;

/// A temporary folder that is removed at the end.
class BenchDir {
public:
    /// Makes an empty folder with a name.
    explicit BenchDir(const char* name) : path_(std::filesystem::temp_directory_path() / name) {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
        std::filesystem::create_directories(path_, ec);
    }
    /// Removes the folder.
    ~BenchDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    BenchDir(const BenchDir&) = delete;
    BenchDir& operator=(const BenchDir&) = delete;
    /// Gives the folder.
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return path_; }

private:
    std::filesystem::path path_;
};

/// Rips an emulated disc of 20 short tracks into FLAC files once, and gives the record of the rip.
ripper::RipRecord rip_twenty_tracks(const std::filesystem::path& dir, ripper::DiscInfo& info) {
    std::vector<std::int32_t> starts;
    for (std::int32_t i = 0; i < 20; ++i) {
        starts.push_back(i * 75);
    }
    dc::cd::test::EmulatedDisc disc(starts, 20 * 75);
    info = ripper::identify_disc(disc.toc, {}, std::nullopt).value();
    info.musicbrainz_id = "bench-disc";
    auto album = ripper::empty_album(1, 20);
    album.artist = "Bench";
    album.title = "Twenty";
    ripper::RipSettings settings;
    settings.output_dir = dir;
    settings.date = "2026-12-09 00:00:00 UTC";
    settings.rip.max_reads = 2;
    dc::cd::test::EmulatedReader reader(disc, true);
    auto report = ripper::rip_album(reader, info, album, settings, std::nullopt);
    return report.ok() ? ripper::make_rip_record(info, album, settings, report.value(), 1) : ripper::RipRecord{};
}

/// Opens a catalog on SQLite in memory.
std::unique_ptr<ripper::RipCatalog> memory_catalog() {
    auto connection = dc::db::Connection::open(dc::db::Config{});
    auto catalog = ripper::RipCatalog::open(std::move(connection).value());
    return catalog.ok() ? std::move(catalog).value() : nullptr;
}

/// Adds a rip of 20 FLAC files again: 20 library look-ups (the files do not change, so the tags are not read
/// again), 21 rip rows and the change log, in one transaction.
void BM_AddRip20Tracks(benchmark::State& state) {
    BenchDir dir("ripper_bench_catalog_add");
    ripper::DiscInfo info;
    const auto record = rip_twenty_tracks(dir.path(), info);
    auto catalog = memory_catalog();
    if (!catalog || record.tracks.size() != 20) {
        state.SkipWithError("The setup failed");
        return;
    }
    for (auto _ : state) {
        auto added = catalog->add_rip(record);
        benchmark::DoNotOptimize(added);
    }
    state.SetItemsProcessed(state.iterations() * 20);
}
BENCHMARK(BM_AddRip20Tracks)->Unit(benchmark::kMillisecond);

/// Finds the rips of one disc among the rips of 500 discs, with 20 tracks each.
void BM_RipsOfDiscIn500Rips(benchmark::State& state) {
    auto catalog = memory_catalog();
    if (!catalog) {
        state.SkipWithError("The setup failed");
        return;
    }
    ripper::RipRecord record;
    record.tracks.resize(20);
    for (int i = 0; i < 20; ++i) {
        record.tracks[static_cast<std::size_t>(i)].number = i + 1;
    }
    for (int disc = 0; disc < 500; ++disc) {
        record.ripped_at_ms = disc;
        record.musicbrainz_disc_id = "disc-" + std::to_string(disc);
        if (!catalog->add_rip(record).ok()) {
            state.SkipWithError("The setup failed");
            return;
        }
    }
    ripper::DiscInfo wanted;
    wanted.musicbrainz_id = "disc-250";
    for (auto _ : state) {
        auto rips = catalog->rips_of_disc(wanted);
        benchmark::DoNotOptimize(rips);
    }
}
BENCHMARK(BM_RipsOfDiscIn500Rips);

}  // namespace
