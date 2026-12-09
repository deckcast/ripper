// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include "deckcast/ripper/karaoke.hpp"
#include "raw_disc.hpp"
#include "test_dir.hpp"

#include <atomic>

namespace dc::ripper {
namespace {

using test::RawDisc;
using test::TestDir;

constexpr std::int32_t kSectors = 3000;

/// Makes a TOC of two audio tracks: 0 to 1500 and 1500 to the end.
cd::Toc two_tracks() {
    cd::Toc toc;
    cd::TocTrack t1;
    t1.number = 1;
    cd::TocTrack t2;
    t2.number = 2;
    t2.lba = 1500;
    toc.tracks = {t1, t2};
    toc.leadout = kSectors;
    return toc;
}

/// Gives the packs of sectors first to end of all packs.
std::vector<std::uint8_t> packs_of(const std::vector<std::uint8_t>& packs, std::int32_t first, std::int32_t end) {
    return {packs.begin() + first * 96, packs.begin() + end * 96};
}

/// Checks the detection in the raw sub-channel, the fallback to R-W data, and a disc with no CD+G.
TEST(Karaoke, DetectsCdg) {
    const auto packs = test::make_cdg_packs(kSectors);
    RawDisc raw(kSectors);
    raw.set_subchannel(cd::encode_rw(packs, cd::RwLayout::swap_delay));
    auto found = detect_cdg(raw, two_tracks());
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->subchannel, cd::SubchannelMode::raw);
    EXPECT_EQ(found->layout, cd::RwLayout::swap_delay);
    EXPECT_GT(found->cdg_packs, 100U);

    RawDisc rw_only(kSectors);
    rw_only.refuse_raw_subchannel();
    rw_only.set_subchannel({}, packs);
    found = detect_cdg(rw_only, two_tracks());
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->subchannel, cd::SubchannelMode::rw);
    EXPECT_EQ(found->layout, cd::RwLayout::packs);

    RawDisc plain(kSectors);
    EXPECT_FALSE(detect_cdg(plain, two_tracks()).has_value());
    RawDisc no_sub(kSectors);
    no_sub.refuse_raw_subchannel();
    EXPECT_FALSE(detect_cdg(no_sub, two_tracks()).has_value());
}

/// Checks that the .cdg file of each track holds the packs of its sectors.
TEST(Karaoke, WritesACdgFileForEachTrack) {
    TestDir dir;
    const auto packs = test::make_cdg_packs(kSectors);
    RawDisc raw(kSectors);
    raw.set_subchannel(cd::encode_rw(packs, cd::RwLayout::channel_delay_swap));
    const auto format = detect_cdg(raw, two_tracks());
    ASSERT_TRUE(format.has_value());
    EXPECT_EQ(format->layout, cd::RwLayout::channel_delay_swap);
    // Track 2 has a pregap of 100 sectors at the end of the file of track 1.
    const std::vector<TrackFile> files{{0, 1, 0, 1400, 0, 0}, {1, 2, 1400, kSectors, 1500, 100}};
    const std::vector<std::filesystem::path> outputs{cdg_file_for(dir.path() / "01 One.flac"),
                                                     cdg_file_for(dir.path() / "02 Two.flac")};
    EXPECT_EQ(outputs[0].filename(), "01 One.cdg");
    std::vector<double> last(2, 0.0);
    auto report =
        rip_cdg(raw, two_tracks(), *format, files, outputs, {}, [&](std::size_t f, double p) { last[f] = p; });
    ASSERT_TRUE(report.ok()) << report.error().message;
    ASSERT_EQ(report.value().tracks.size(), 2U);
    EXPECT_EQ(report.value().dropped(), 0);
    EXPECT_EQ(report.value().tracks[0].packs, 1400 * 4);
    EXPECT_GT(report.value().tracks[0].cdg_packs, 1000);
    EXPECT_EQ(test::read_file(outputs[0]), packs_of(packs, 0, 1400));
    // The last 7 packs of the disc have their delayed symbols in the lead-out, so they are zero.
    auto expected = packs_of(packs, 1400, kSectors);
    std::fill(expected.end() - 7 * 24, expected.end(), std::uint8_t{0});
    EXPECT_EQ(test::read_file(outputs[1]), expected);
    EXPECT_DOUBLE_EQ(last[0], 1.0);
    EXPECT_DOUBLE_EQ(last[1], 1.0);
}

/// Checks that a bad read of the sub-channel is repaired by a new read, and that a sub-channel that
/// is always bad gives zero packs.
TEST(Karaoke, RepairsAndDropsBadPacks) {
    TestDir dir;
    const auto packs = test::make_cdg_packs(kSectors);
    RawDisc raw(kSectors);
    raw.set_subchannel(cd::encode_rw(packs, cd::RwLayout::packs));
    const CdgFormat format{cd::SubchannelMode::raw, cd::RwLayout::packs, 0};
    raw.wrong_subchannel(100, 1);
    raw.wrong_subchannel(800, -1);
    const std::vector<TrackFile> files{{0, 1, 0, 1500, 0, 0}};
    const std::vector<std::filesystem::path> outputs{dir.path() / "01.cdg"};
    auto report = rip_cdg(raw, two_tracks(), format, files, outputs);
    ASSERT_TRUE(report.ok()) << report.error().message;
    const auto& t = report.value().tracks[0];
    EXPECT_EQ(t.repaired, 1);
    EXPECT_EQ(t.dropped, 1);
    const auto file = test::read_file(outputs[0]);
    ASSERT_EQ(file.size(), 1500U * 96);
    EXPECT_TRUE(std::equal(file.begin(), file.begin() + 800 * 96, packs.begin()));
    // Byte 30 of the sector is in pack 1 of sector 800.
    const std::size_t bad = (800 * 4 + 1) * 24;
    EXPECT_TRUE(std::all_of(file.begin() + static_cast<std::ptrdiff_t>(bad),
                            file.begin() + static_cast<std::ptrdiff_t>(bad + 24),
                            [](std::uint8_t b) { return b == 0; }));
}

/// Checks the errors: files that exist, a wrong number of outputs, a read error, and cancel.
TEST(Karaoke, Errors) {
    TestDir dir;
    RawDisc raw(kSectors);
    const CdgFormat format{};
    const std::vector<TrackFile> files{{0, 1, 0, 1500, 0, 0}};
    const std::vector<std::filesystem::path> outputs{dir.path() / "01.cdg"};
    EXPECT_EQ(rip_cdg(raw, two_tracks(), format, files, {}).error().code, ErrorCode::invalid_argument);
    std::ofstream(outputs[0]) << "old";
    EXPECT_EQ(rip_cdg(raw, two_tracks(), format, files, outputs).error().code, ErrorCode::conflict);
    CdgSettings overwrite;
    overwrite.overwrite = true;
    raw.fail_always(10);
    EXPECT_EQ(rip_cdg(raw, two_tracks(), format, files, outputs, overwrite).error().code, ErrorCode::io);
    std::atomic<bool> cancel{true};
    EXPECT_EQ(rip_cdg(raw, two_tracks(), format, files, outputs, overwrite, {}, &cancel).error().code,
              ErrorCode::conflict);
}

}  // namespace
}  // namespace dc::ripper
