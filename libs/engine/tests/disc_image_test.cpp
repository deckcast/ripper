// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include "deckcast/ripper/disc_image.hpp"
#include "raw_disc.hpp"
#include "test_dir.hpp"

#include <atomic>

namespace dc::ripper {
namespace {

using test::RawDisc;
using test::TestDir;

/// Gives the sync pattern and the header of a data sector with a mode.
std::vector<std::uint8_t> data_header(std::uint8_t mode) {
    std::vector<std::uint8_t> h(16, 0xFF);
    h[0] = 0;
    h[11] = 0;
    h[12] = 0;
    h[13] = 2;
    h[14] = 0;
    h[15] = mode;
    return h;
}

/// Makes the disc facts of one CD-i data track of sectors sectors.
DiscInfo cd_i_disc(std::int32_t sectors) {
    DiscInfo disc;
    cd::TocTrack t;
    t.number = 1;
    t.audio = false;
    disc.toc.tracks.push_back(t);
    disc.toc.leadout = sectors;
    disc.toc.disc_type = cd::DiscType::cd_i;
    return disc;
}

/// Checks the bytes of the BIN file against the disc.
void expect_image(const std::filesystem::path& bin, const RawDisc& disc, std::int32_t sectors) {
    const auto bytes = test::read_file(bin);
    ASSERT_EQ(bytes.size(), static_cast<std::size_t>(sectors) * cd::sector_bytes);
    for (std::int32_t s = 0; s < sectors; ++s) {
        const auto expected = disc.sector(s);
        ASSERT_EQ(std::memcmp(bytes.data() + static_cast<std::size_t>(s) * cd::sector_bytes, expected.data(),
                              expected.size()),
                  0)
            << "sector " << s;
    }
}

/// Checks the names of the track types and the mode of a data sector.
TEST(DiscImage, FindsTheSectorMode) {
    EXPECT_STREQ(cue_track_type(ImageTrackMode::audio), "AUDIO");
    EXPECT_STREQ(cue_track_type(ImageTrackMode::mode1), "MODE1/2352");
    EXPECT_STREQ(cue_track_type(ImageTrackMode::mode2), "MODE2/2352");
    EXPECT_EQ(data_sector_mode(data_header(2)), ImageTrackMode::mode2);
    EXPECT_EQ(data_sector_mode(data_header(1)), ImageTrackMode::mode1);
    std::vector<std::uint8_t> no_sync(16, 0);
    no_sync[15] = 2;
    EXPECT_EQ(data_sector_mode(no_sync), ImageTrackMode::mode1);
}

/// Checks the image of a CD-i disc: the BIN, the SUB in channel form and the CUE sheet.
TEST(DiscImage, RipsACdiDisc) {
    TestDir dir;
    constexpr std::int32_t kSectors = 200;
    RawDisc raw(kSectors);
    raw.set_header(0, data_header(2));
    std::vector<std::uint8_t> sub(kSectors * 96);
    for (std::size_t i = 0; i < sub.size(); ++i) {
        sub[i] = static_cast<std::uint8_t>(i * 31U);
    }
    raw.set_subchannel(sub);
    ImageSettings settings;
    settings.bin = dir.path() / "disc.bin";
    std::vector<double> steps;
    auto report = rip_image(raw, cd_i_disc(kSectors), {}, settings, [&](double p) { steps.push_back(p); });
    ASSERT_TRUE(report.ok()) << report.error().message;
    const auto& r = report.value();
    EXPECT_TRUE(r.secure());
    EXPECT_EQ(r.sectors, kSectors);
    EXPECT_EQ(r.extra_reads, 0);
    ASSERT_EQ(r.modes.size(), 1U);
    EXPECT_EQ(r.modes[0], ImageTrackMode::mode2);
    expect_image(r.bin, raw, kSectors);
    const auto sub_file = test::read_file(r.sub);
    ASSERT_EQ(sub_file.size(), sub.size());
    std::vector<std::uint8_t> channels(96);
    cd::symbols_to_channels(std::span<const std::uint8_t>(sub).first(96), channels);
    EXPECT_TRUE(std::equal(channels.begin(), channels.end(), sub_file.begin()));
    const auto cue = test::read_file(r.cue);
    EXPECT_EQ(std::string(cue.begin(), cue.end()), r.cue_text);
    EXPECT_NE(r.cue_text.find("REM DISCTYPE \"CD-i\"\r\n"), std::string::npos);
    EXPECT_NE(r.cue_text.find("FILE \"disc.bin\" BINARY\r\n  TRACK 01 MODE2/2352\r\n    INDEX 01 00:00:00\r\n"),
              std::string::npos);
    ASSERT_FALSE(steps.empty());
    EXPECT_DOUBLE_EQ(steps.back(), 1.0);
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "disc.bin.part"));
}

/// Checks a mixed-mode disc: a data track, then audio tracks with a pregap, ISRCs and flags.
TEST(DiscImage, MixedModeCueSheet) {
    DiscInfo disc;
    cd::TocTrack data;
    data.number = 1;
    data.audio = false;
    cd::TocTrack a2;
    a2.number = 2;
    a2.lba = 1000;
    a2.copy_permitted = true;
    cd::TocTrack a3;
    a3.number = 3;
    a3.lba = 2000;
    disc.toc.tracks = {data, a2, a3};
    disc.toc.leadout = 3000;
    disc.pregaps = {150, 75};
    disc.isrcs = {"USAAA0000001", ""};
    disc.mcn = "0123456789012";
    AlbumMetadata album = empty_album(2, 2);
    album.title = "A \"Game\"";
    album.tracks[0].title = "Song";
    const auto cue = make_image_cue_sheet(
        disc, album, {ImageTrackMode::mode1, ImageTrackMode::audio, ImageTrackMode::audio}, "game.bin");
    EXPECT_EQ(cue,
              "CATALOG 0123456789012\r\n"
              "TITLE \"A 'Game'\"\r\n"
              "FILE \"game.bin\" BINARY\r\n"
              "  TRACK 01 MODE1/2352\r\n"
              "    INDEX 01 00:00:00\r\n"
              "  TRACK 02 AUDIO\r\n"
              "    TITLE \"Song\"\r\n"
              "    ISRC USAAA0000001\r\n"
              "    FLAGS DCP\r\n"
              "    INDEX 00 00:11:25\r\n"
              "    INDEX 01 00:13:25\r\n"
              "  TRACK 03 AUDIO\r\n"
              "    INDEX 00 00:25:50\r\n"
              "    INDEX 01 00:26:50\r\n");
}

/// Checks the re-reads: a sector that reads wrong once is good, a sector that reads different each
/// time is suspicious, and a sector that fails is zero.
TEST(DiscImage, ReReadsBadSectors) {
    TestDir dir;
    constexpr std::int32_t kSectors = 64;
    RawDisc raw(kSectors);
    raw.wrong_reads(5, 1);
    raw.wrong_reads(20, -1);
    raw.fail_always(40);
    ImageSettings settings;
    settings.bin = dir.path() / "bad.bin";
    settings.write_sub = false;
    settings.max_reads = 4;
    auto report = rip_image(raw, cd_i_disc(kSectors), {}, settings);
    ASSERT_TRUE(report.ok()) << report.error().message;
    const auto& r = report.value();
    EXPECT_FALSE(r.secure());
    EXPECT_EQ(r.suspicious, (std::vector<std::int32_t>{20}));
    EXPECT_EQ(r.unreadable, (std::vector<std::int32_t>{40}));
    EXPECT_GT(r.extra_reads, 0);
    EXPECT_TRUE(r.sub.empty());
    EXPECT_FALSE(std::filesystem::exists(dir.path() / "bad.sub"));
    const auto bytes = test::read_file(r.bin);
    ASSERT_EQ(bytes.size(), static_cast<std::size_t>(kSectors) * cd::sector_bytes);
    const auto good = raw.sector(5);
    EXPECT_EQ(std::memcmp(bytes.data() + 5 * cd::sector_bytes, good.data(), good.size()), 0);
    for (std::size_t i = 0; i < cd::sector_bytes; ++i) {
        ASSERT_EQ(bytes[40 * cd::sector_bytes + i], 0);
    }
}

/// Checks that one read is enough when min_equal_reads is 1.
TEST(DiscImage, OneReadMode) {
    TestDir dir;
    RawDisc raw(100);
    ImageSettings settings;
    settings.bin = dir.path() / "fast.bin";
    settings.min_equal_reads = 1;
    settings.block_sectors = 25;
    auto report = rip_image(raw, cd_i_disc(100), {}, settings);
    ASSERT_TRUE(report.ok());
    EXPECT_EQ(raw.reads(), 4);
    expect_image(report.value().bin, raw, 100);
}

/// Checks that an enhanced CD gives the first session only.
TEST(DiscImage, LeavesOutLaterSessions) {
    TestDir dir;
    DiscInfo disc;
    cd::TocTrack a1;
    a1.number = 1;
    cd::TocTrack d2;
    d2.number = 2;
    d2.session = 2;
    d2.audio = false;
    d2.lba = 12000;
    disc.toc.tracks = {a1, d2};
    disc.toc.leadout = 13000;
    disc.toc.session_leadouts = {300, 13000};
    RawDisc raw(13000);
    ImageSettings settings;
    settings.bin = dir.path() / "enhanced.bin";
    settings.write_sub = false;
    auto report = rip_image(raw, disc, {}, settings);
    ASSERT_TRUE(report.ok());
    EXPECT_TRUE(report.value().later_sessions_left_out);
    EXPECT_EQ(report.value().sectors, 300);
    EXPECT_EQ(report.value().cue_text.find("TRACK 02"), std::string::npos);
}

/// Checks that files that exist stop the rip, and that cancel removes the part files.
TEST(DiscImage, ExistingFilesAndCancel) {
    TestDir dir;
    RawDisc raw(100);
    ImageSettings settings;
    settings.bin = dir.path() / "disc.bin";
    std::ofstream(dir.path() / "disc.cue") << "old";
    EXPECT_EQ(rip_image(raw, cd_i_disc(100), {}, settings).error().code, ErrorCode::conflict);
    std::filesystem::remove(dir.path() / "disc.cue");
    std::atomic<bool> cancel{false};
    auto report = rip_image(raw, cd_i_disc(100), {}, settings, [&](double) { cancel = true; }, &cancel);
    EXPECT_EQ(report.error().code, ErrorCode::conflict);
    EXPECT_TRUE(std::filesystem::is_empty(dir.path()));
}

}  // namespace
}  // namespace dc::ripper
