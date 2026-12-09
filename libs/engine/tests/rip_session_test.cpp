// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include <deckcast/cd/crc.hpp>

#include <atomic>
#include <string>

#include "deckcast/ripper/rip_session.hpp"
#include "emulated_disc.hpp"
#include "test_dir.hpp"

namespace dc::ripper {
namespace {

using cd::test::EmulatedDisc;
using cd::test::EmulatedReader;

constexpr std::int64_t kSector = 2352;

/// The disc of the tests: three tracks of 400, 500 and 400 sectors. Tracks 2 and 3 have pregaps of 75
/// and 150 sectors.
struct Fixture {
    EmulatedDisc disc{{0, 400, 900}, 1300};
    DiscInfo info;
    AlbumMetadata album;

    /// Identifies the disc and sets the pregaps and the album text.
    Fixture() {
        info = identify_disc(disc.toc, {}, std::nullopt).value();
        info.pregaps = {0, 75, 150};
        album = empty_album(1, 3);
        album.artist = "Ann";
        album.title = "Test Album";
        album.tracks[0].title = "One";
        album.tracks[1].title = "Two";
        album.tracks[2].title = "Three";
    }
};

/// Gives fast rip settings that write WAV files into a folder.
RipSettings wav_settings(const std::filesystem::path& dir) {
    RipSettings s;
    s.output_dir = dir;
    s.codec = std::nullopt;
    s.date = "2026-12-09 00:00:00 UTC";
    s.rip.max_reads = 4;
    s.encode_threads = 2;
    return s;
}

/// Gives the audio bytes of a WAV file, after its 44-byte header.
std::vector<std::uint8_t> wav_audio(const std::filesystem::path& file) {
    auto bytes = test::read_file(file);
    if (bytes.size() < 44) {
        return {};
    }
    return {bytes.begin() + 44, bytes.end()};
}

/// Checks that each gap mode puts the sectors of its plan into each file, with the file CRC.
TEST(RipSession, GapModesWriteThePlannedSectors) {
    for (const GapMode mode : {GapMode::append_to_previous, GapMode::leave_out, GapMode::append_to_next}) {
        SCOPED_TRACE(to_string(mode));
        Fixture f;
        test::TestDir dir;
        EmulatedReader reader(f.disc, true);
        auto settings = wav_settings(dir.path());
        settings.gap_mode = mode;
        auto report = rip_album(reader, f.info, f.album, settings, std::nullopt);
        ASSERT_TRUE(report.ok()) << report.error().message;
        ASSERT_EQ(report.value().tracks.size(), 3U);
        EXPECT_TRUE(report.value().ok());
        const auto plan = plan_track_files(f.disc.toc, f.info.pregaps, mode);
        for (std::size_t i = 0; i < 3; ++i) {
            const auto& t = report.value().tracks[i];
            EXPECT_EQ(t.plan.first, plan[i].first);
            EXPECT_EQ(t.output,
                      dir.path() / "Ann" / "Test Album" /
                          (std::string("0") + std::to_string(i + 1) + " " + f.album.tracks[i].title + ".wav"));
            const auto audio = wav_audio(t.output);
            const auto expected = f.disc.bytes(plan[i].first * kSector, plan[i].sectors() * kSector);
            ASSERT_EQ(audio.size(), expected.size());
            EXPECT_TRUE(audio == expected);
            cd::Crc32 crc;
            crc.update(expected);
            EXPECT_EQ(t.file_crc32, crc.value());
        }
        EXPECT_TRUE(std::filesystem::exists(report.value().cue));
        EXPECT_TRUE(std::filesystem::exists(report.value().log));
        EXPECT_EQ(report.value().cue.filename(), "Test Album.cue");
        EXPECT_NE(report.value().log_text.find(to_string(mode)), std::string::npos);
    }
}

/// Checks the read offset correction: the files hold the audio that many samples later.
TEST(RipSession, ReadOffsetIsCorrected) {
    Fixture f;
    test::TestDir dir;
    EmulatedReader reader(f.disc, false);
    auto settings = wav_settings(dir.path());
    settings.rip.read_offset = 30;
    auto report = rip_album(reader, f.info, f.album, settings, std::nullopt);
    ASSERT_TRUE(report.ok()) << report.error().message;
    const auto& last = report.value().tracks.back();
    const auto audio = wav_audio(last.output);
    // The disc gives zeros after the audio, as the rip gives silence there.
    const auto expected = f.disc.bytes(last.plan.first * kSector + 30 * 4, last.plan.sectors() * kSector);
    EXPECT_TRUE(audio == expected);
}

/// Checks the FLAC encode: the FLAC files exist and the WAV files are removed.
TEST(RipSession, EncodesFlacAndRemovesWav) {
    Fixture f;
    test::TestDir dir;
    EmulatedReader reader(f.disc, true);
    auto settings = wav_settings(dir.path());
    settings.codec = media::Codec::flac;
    std::atomic<int> encodes_done{0};
    RipEvents events;
    events.on_encode = [&](int, double, bool done, const std::string& error) {
        if (done && error.empty()) {
            ++encodes_done;
        }
    };
    auto report = rip_album(reader, f.info, f.album, settings, std::nullopt, events);
    ASSERT_TRUE(report.ok()) << report.error().message;
    EXPECT_EQ(encodes_done.load(), 3);
    for (const auto& t : report.value().tracks) {
        EXPECT_TRUE(t.encoded) << t.encode_error;
        EXPECT_EQ(t.output.extension(), ".flac");
        EXPECT_GT(std::filesystem::file_size(t.output), 1000U);
        EXPECT_FALSE(std::filesystem::exists(t.wav));
    }
    const auto cue = test::read_file(report.value().cue);
    EXPECT_NE(std::string(cue.begin(), cue.end()).find("FILE \"01 One.flac\" WAVE"), std::string::npos);
}

/// Checks the AccurateRip result against a database made from a first rip.
TEST(RipSession, AccurateRipMatch) {
    Fixture f;
    test::TestDir dir;
    EmulatedReader reader(f.disc, true);
    auto settings = wav_settings(dir.path());
    auto first = rip_album(reader, f.info, f.album, settings, std::nullopt);
    ASSERT_TRUE(first.ok());

    AccurateRipData data;
    data.found = true;
    cd::AccurateRipEntry entry;
    entry.id = f.info.accuraterip;
    for (const auto& t : first.value().tracks) {
        entry.tracks.push_back({7, t.rip.accuraterip_v2, 0});
    }
    entry.tracks[2].checksum ^= 1U;  // Track 3 does not match.
    data.entries.push_back(entry);

    settings.overwrite = true;
    settings.gap_mode = GapMode::leave_out;  // The gap mode does not change the result.
    auto second = rip_album(reader, f.info, f.album, settings, data);
    ASSERT_TRUE(second.ok()) << second.error().message;
    const auto& tracks = second.value().tracks;
    ASSERT_TRUE(tracks[0].accurate.has_value());
    EXPECT_TRUE(tracks[0].accurate->accurate());
    EXPECT_EQ(tracks[0].accurate->confidence_v2, 7);
    EXPECT_TRUE(tracks[1].accurate->accurate());
    EXPECT_FALSE(tracks[2].accurate->accurate());
    EXPECT_FALSE(second.value().ok());
}

/// Checks a rip of one track with append to next: its file starts in the track before it.
TEST(RipSession, OneTrackWithItsPregap) {
    Fixture f;
    test::TestDir dir;
    EmulatedReader reader(f.disc, true);
    auto settings = wav_settings(dir.path());
    settings.gap_mode = GapMode::append_to_next;
    settings.tracks = {2};
    auto report = rip_album(reader, f.info, f.album, settings, std::nullopt);
    ASSERT_TRUE(report.ok()) << report.error().message;
    ASSERT_EQ(report.value().tracks.size(), 1U);
    const auto& t = report.value().tracks[0];
    EXPECT_EQ(t.number, 2);
    EXPECT_EQ(t.plan.first, 400 - 75);
    EXPECT_TRUE(wav_audio(t.output) == f.disc.bytes((400 - 75) * kSector, (900 - 150 - 325) * kSector));
    EXPECT_TRUE(report.value().cue.empty());
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "Ann" / "Test Album" / "01 One.wav"));
}

/// Checks that a sector that never reads the same is suspicious, and that the log names it.
TEST(RipSession, SuspiciousSector) {
    Fixture f;
    f.disc.faults[500].bad_reads = 1000;
    test::TestDir dir;
    EmulatedReader reader(f.disc, false);
    auto report = rip_album(reader, f.info, f.album, wav_settings(dir.path()), std::nullopt);
    ASSERT_TRUE(report.ok()) << report.error().message;
    const auto& tracks = report.value().tracks;
    EXPECT_TRUE(tracks[0].secure());
    EXPECT_FALSE(tracks[1].secure());
    EXPECT_EQ(tracks[1].rip.suspicious, std::vector<std::int32_t>{500});
    EXPECT_FALSE(report.value().ok());
}

/// Checks that a cancel stops the rip and leaves no file of the track that was ripping.
TEST(RipSession, CancelStops) {
    Fixture f;
    test::TestDir dir;
    EmulatedReader reader(f.disc, true);
    std::atomic<bool> cancel{false};
    RipEvents events;
    events.on_rip_progress = [&](int track, double p) {
        if (track == 2 && p > 0.3) {
            cancel = true;
        }
    };
    auto report = rip_album(reader, f.info, f.album, wav_settings(dir.path()), std::nullopt, events, &cancel);
    ASSERT_FALSE(report.ok());
    EXPECT_EQ(report.error().code, ErrorCode::conflict);
    const auto folder = dir.path() / "Ann" / "Test Album";
    EXPECT_TRUE(std::filesystem::exists(folder / "01 One.wav"));
    EXPECT_FALSE(std::filesystem::exists(folder / "02 Two.wav"));
    EXPECT_FALSE(std::filesystem::exists(folder / "02 Two.wav.part"));
}

/// Checks that a file that exists stops the rip before it starts, unless overwrite is set.
TEST(RipSession, ExistingFileIsAConflict) {
    Fixture f;
    test::TestDir dir;
    EmulatedReader reader(f.disc, true);
    auto settings = wav_settings(dir.path());
    std::filesystem::create_directories(dir.path() / "Ann" / "Test Album");
    { std::ofstream(dir.path() / "Ann" / "Test Album" / "03 Three.wav") << "x"; }
    auto report = rip_album(reader, f.info, f.album, settings, std::nullopt);
    ASSERT_FALSE(report.ok());
    EXPECT_EQ(report.error().code, ErrorCode::conflict);
    EXPECT_EQ(reader.commands, 0);
    settings.overwrite = true;
    EXPECT_TRUE(rip_album(reader, f.info, f.album, settings, std::nullopt).ok());
}

}  // namespace
}  // namespace dc::ripper

#include "deckcast/ripper/demo_disc.hpp"

namespace dc::ripper {
namespace {

/// Checks that the demo disc rips securely to WAV files with the gaps of its plan.
TEST(DemoDisc, RipsSecurely) {
    test::TestDir dir;
    DemoSectorReader reader;
    const auto info = demo_disc_info();
    EXPECT_EQ(info.isrcs[0], "ZZDC02600001");
    auto settings = wav_settings(dir.path());
    settings.tracks = {1, 2};
    auto report = rip_album(reader, info, demo_album(), settings, std::nullopt);
    ASSERT_TRUE(report.ok()) << report.error().message;
    ASSERT_EQ(report.value().tracks.size(), 2U);
    EXPECT_TRUE(report.value().ok());
    EXPECT_EQ(report.value().tracks[0].output.filename(), "01 Signal Orange.wav");
    // The pregap of track 2 is silence at the end of track 1.
    const auto audio = wav_audio(report.value().tracks[0].output);
    ASSERT_EQ(audio.size(), 1500U * 2352U);
    EXPECT_TRUE(std::all_of(audio.end() - 75 * 2352, audio.end(), [](std::uint8_t b) { return b == 0; }));
    EXPECT_FALSE(std::all_of(audio.begin(), audio.begin() + 2352, [](std::uint8_t b) { return b == 0; }));
}

}  // namespace
}  // namespace dc::ripper
