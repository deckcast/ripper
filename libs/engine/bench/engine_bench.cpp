// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// Benchmarks of the rip engine: the WAV writer, the gap plan, the rip of an album from an emulated
// disc (the rip itself, the routing into the files and the CRCs), and the rip with the FLAC encode.
// The track table formats the time of each row on each repaint, so the formatting is measured too.
// The CTDB checksums, the CD+G rip and the disc image rip are measured on one minute of an emulated disc.

#include <benchmark/benchmark.h>

#include <cstdint>
#include <filesystem>
#include <system_error>
#include <vector>

#include "deckcast/ripper/ctdb.hpp"
#include "deckcast/ripper/disc_image.hpp"
#include "deckcast/ripper/gap_plan.hpp"
#include "deckcast/ripper/karaoke.hpp"
#include "deckcast/ripper/rip_session.hpp"
#include "deckcast/ripper/time_format.hpp"
#include "deckcast/ripper/wav_writer.hpp"
#include "emulated_disc.hpp"
#include "raw_disc.hpp"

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

/// Formats the times of a full 99-track table.
void BM_FormatSectorTime99Tracks(benchmark::State& state) {
    for (auto _ : state) {
        for (std::int64_t track = 0; track < 99; ++track) {
            benchmark::DoNotOptimize(ripper::format_sector_time(track * 3'333 + 17));
        }
    }
    state.SetItemsProcessed(state.iterations() * 99);
}
BENCHMARK(BM_FormatSectorTime99Tracks);

/// Plans the files of a 99-track disc.
void BM_PlanTrackFiles99Tracks(benchmark::State& state) {
    dc::cd::Toc toc;
    std::vector<std::int32_t> pregaps;
    for (int i = 0; i < 99; ++i) {
        dc::cd::TocTrack t;
        t.number = i + 1;
        t.lba = i * 3000;
        toc.tracks.push_back(t);
        pregaps.push_back(i == 0 ? 0 : 150);
    }
    toc.leadout = 99 * 3000;
    for (auto _ : state) {
        benchmark::DoNotOptimize(ripper::plan_track_files(toc, pregaps, ripper::GapMode::append_to_next));
    }
}
BENCHMARK(BM_PlanTrackFiles99Tracks);

/// Writes 10 s of CD audio to a WAV file, in blocks of 16 sectors as the rip gives them.
void BM_WavWriter10Seconds(benchmark::State& state) {
    BenchDir dir("ripper_bench_wav");
    const std::vector<std::uint8_t> block(16 * 2352, 0x5A);
    const int blocks = 10 * 75 / 16;
    for (auto _ : state) {
        auto writer = ripper::WavWriter::create(dir.path() / "bench.wav");
        for (int i = 0; i < blocks; ++i) {
            benchmark::DoNotOptimize(writer.value().write(block).ok());
        }
        benchmark::DoNotOptimize(writer.value().finish().ok());
    }
    state.SetBytesProcessed(state.iterations() * blocks * static_cast<std::int64_t>(block.size()));
}
BENCHMARK(BM_WavWriter10Seconds)->Unit(benchmark::kMillisecond);

/// Rips an album of 10 s (three tracks) from an emulated disc. Argument 0 keeps WAV files, 1 encodes FLAC.
void BM_RipAlbum10Seconds(benchmark::State& state) {
    BenchDir dir("ripper_bench_rip");
    dc::cd::test::EmulatedDisc disc({0, 250, 500}, 750);
    auto info = ripper::identify_disc(disc.toc, {}, std::nullopt).value();
    info.pregaps = {0, 75, 75};
    const auto album = ripper::empty_album(1, 3);
    ripper::RipSettings settings;
    settings.output_dir = dir.path();
    settings.overwrite = true;
    settings.write_cue = false;
    settings.write_log = false;
    settings.date = "bench";
    if (state.range(0) == 0) {
        settings.codec = std::nullopt;
    }
    for (auto _ : state) {
        dc::cd::test::EmulatedReader reader(disc, true);
        auto report = ripper::rip_album(reader, info, album, settings, std::nullopt);
        benchmark::DoNotOptimize(report.ok());
    }
    state.SetBytesProcessed(state.iterations() * 750 * 2352);
}
BENCHMARK(BM_RipAlbum10Seconds)->Arg(0)->Arg(1)->Unit(benchmark::kMillisecond);

/// The sectors of one minute.
constexpr std::int32_t kMinute = 60 * 75;

/// Makes a TOC of one minute with three audio tracks.
dc::cd::Toc minute_toc(bool audio) {
    dc::cd::Toc toc;
    for (const std::int32_t lba : {0, 1500, 3000}) {
        dc::cd::TocTrack t;
        t.number = static_cast<int>(toc.tracks.size()) + 1;
        t.lba = lba;
        t.audio = audio;
        toc.tracks.push_back(t);
    }
    toc.leadout = kMinute;
    return toc;
}

/// Measures the CTDB checksums of one minute of audio, added in blocks of 26 sectors as a rip does.
void BM_CtdbAccumulateMinute(benchmark::State& state) {
    const auto toc = minute_toc(true);
    std::vector<std::uint8_t> block(26 * 2352);
    for (std::size_t i = 0; i < block.size(); ++i) {
        block[i] = static_cast<std::uint8_t>(i * 7U);
    }
    for (auto _ : state) {
        ripper::CtdbAccumulator acc(toc);
        while (!acc.complete()) {
            acc.add(block);
        }
        benchmark::DoNotOptimize(acc.complete());
    }
    state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * kMinute * 2352);
}
BENCHMARK(BM_CtdbAccumulateMinute)->Unit(benchmark::kMillisecond);

/// Measures the CTDB check of three tracks: the checksum at each of the 11761 shifts of each track.
void BM_CtdbMatchThreeTracks(benchmark::State& state) {
    const auto toc = minute_toc(true);
    ripper::CtdbAccumulator acc(toc);
    std::vector<std::uint8_t> block(26 * 2352, 3);
    while (!acc.complete()) {
        acc.add(block);
    }
    ripper::CtdbData data;
    data.found = true;
    ripper::CtdbEntry entry;
    entry.toc = "x";
    entry.confidence = 1;
    entry.track_crcs = {1, 2, 3};
    data.entries = {entry};
    for (auto _ : state) {
        benchmark::DoNotOptimize(acc.match(data));
    }
}
BENCHMARK(BM_CtdbMatchThreeTracks)->Unit(benchmark::kMillisecond);

/// Measures the .cdg files of one minute of an emulated CD+G disc: the reads, the decode and the writes.
void BM_RipCdgMinute(benchmark::State& state) {
    BenchDir dir("ripper_bench_cdg");
    ripper::test::RawDisc disc(kMinute);
    disc.set_subchannel(dc::cd::encode_rw(ripper::test::make_cdg_packs(kMinute), dc::cd::RwLayout::swap_delay));
    const auto toc = minute_toc(true);
    const ripper::CdgFormat format{dc::cd::SubchannelMode::raw, dc::cd::RwLayout::swap_delay, 0};
    const std::vector<ripper::TrackFile> files{
        {0, 1, 0, 1500, 0, 0}, {1, 2, 1500, 3000, 1500, 0}, {2, 3, 3000, kMinute, 3000, 0}};
    const std::vector<std::filesystem::path> outputs{dir.path() / "1.cdg", dir.path() / "2.cdg", dir.path() / "3.cdg"};
    ripper::CdgSettings settings;
    settings.overwrite = true;
    for (auto _ : state) {
        benchmark::DoNotOptimize(ripper::rip_cdg(disc, toc, format, files, outputs, settings));
    }
    state.SetItemsProcessed(static_cast<std::int64_t>(state.iterations()) * kMinute);
}
BENCHMARK(BM_RipCdgMinute)->Unit(benchmark::kMillisecond);

/// Measures a disc image of one minute with two reads of each sector and the SUB file.
void BM_RipImageMinute(benchmark::State& state) {
    BenchDir dir("ripper_bench_image");
    ripper::test::RawDisc disc(kMinute);
    ripper::DiscInfo info;
    info.toc = minute_toc(false);
    ripper::ImageSettings settings;
    settings.bin = dir.path() / "disc.bin";
    settings.overwrite = true;
    for (auto _ : state) {
        benchmark::DoNotOptimize(ripper::rip_image(disc, info, {}, settings));
    }
    state.SetBytesProcessed(static_cast<std::int64_t>(state.iterations()) * kMinute * 2352);
}
BENCHMARK(BM_RipImageMinute)->Unit(benchmark::kMillisecond);

}  // namespace
