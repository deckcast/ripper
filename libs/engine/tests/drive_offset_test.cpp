// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include <deckcast/cd/accuraterip.hpp>

#include <fstream>
#include <map>

#include "deckcast/ripper/disc.hpp"
#include "deckcast/ripper/drive_offset.hpp"
#include "deckcast/ripper/user_dirs.hpp"
#include "emulated_disc.hpp"
#include "test_dir.hpp"

namespace dc::ripper {
namespace {

/// Makes a drive offset list in the AccurateRip format: 69 bytes for each drive.
std::string make_list(const std::vector<std::pair<std::string, std::int16_t>>& drives) {
    std::string out;
    for (const auto& [name, offset] : drives) {
        std::string record(69, '\0');
        record[0] = static_cast<char>(static_cast<std::uint16_t>(offset) & 0xFFU);
        record[1] = static_cast<char>(static_cast<std::uint16_t>(offset) >> 8U);
        record.replace(2, name.size(), name);
        out += record;
    }
    return out;
}

/// An HTTP client that gives a prepared response and counts the requests.
class FakeHttp final : public net::HttpClient {
public:
    /// Gives the prepared response, or fails with io when fails is true.
    Result<net::HttpResponse> send(const net::HttpRequest& request) override {
        ++requests;
        url = request.url;
        if (fails) {
            return fail(ErrorCode::io, "No network");
        }
        return response;
    }
    net::HttpResponse response;
    std::string url;
    int requests{0};
    bool fails{false};
};

/// Checks the download, the cache file, an old cache when the server fails, and no list at all.
TEST(DriveOffset, ListAndCache) {
    test::TestDir dir;
    const auto cache = dir.path() / "cache" / "DriveOffsets.bin";
    FakeHttp http;
    http.response.status = 200;
    http.response.body = make_list({{"PLEXTOR  - DVDR   PX-716A", 30}, {"HL-DT-ST - DVDRAM GH24NSD1", 6}});

    auto first = load_drive_offsets(&http, cache);
    ASSERT_TRUE(first.ok()) << first.error().message;
    EXPECT_EQ(first.value().size(), 2U);
    EXPECT_EQ(http.url, cd::drive_offsets_url());
    EXPECT_TRUE(std::filesystem::exists(cache));

    // A new cache file needs no request.
    http.fails = true;
    auto cached = load_drive_offsets(&http, cache);
    ASSERT_TRUE(cached.ok());
    EXPECT_EQ(http.requests, 1);
    EXPECT_EQ(cached.value().size(), 2U);

    // An old cache file is used when the server fails.
    auto old = load_drive_offsets(&http, cache, std::chrono::hours(0));
    ASSERT_TRUE(old.ok());
    EXPECT_EQ(http.requests, 2);

    // An old cache file is replaced when the server answers.
    http.fails = false;
    http.response.body = make_list({{"PLEXTOR  - DVDR   PX-716A", 30}});
    auto fresh = load_drive_offsets(&http, cache, std::chrono::hours(0));
    ASSERT_TRUE(fresh.ok());
    EXPECT_EQ(fresh.value().size(), 1U);
    EXPECT_EQ(load_drive_offsets(nullptr, cache).value().size(), 1U);

    // No file and no server.
    EXPECT_EQ(load_drive_offsets(nullptr, dir.path() / "none.bin").error().code, ErrorCode::not_found);
    http.fails = true;
    EXPECT_EQ(load_drive_offsets(&http, dir.path() / "none.bin").error().code, ErrorCode::io);
    http.fails = false;
    http.response.status = 500;
    EXPECT_EQ(fetch_drive_offsets(http).error().code, ErrorCode::io);

    cd::DriveIdentity drive;
    drive.vendor = "plextor";
    drive.product = "DVDR   PX-716A";
    EXPECT_EQ(drive_offset_of(fresh.value(), drive), 30);
    drive.product = "Other";
    EXPECT_FALSE(drive_offset_of(fresh.value(), drive).has_value());
    EXPECT_FALSE(drive_offset_of(fresh.value(), cd::DriveIdentity{}).has_value());
}

/// A reader that reads as a drive that needs a read offset correction: the rip of such a drive uses
/// raw sample j + correction as sample j, so raw byte p is disc byte p - 4 * correction.
class OffsetReader final : public cd::SectorReader {
public:
    /// Takes the disc and the correction that the drive needs.
    OffsetReader(const cd::test::EmulatedDisc& disc, std::int32_t correction) : disc_(disc), correction_(correction) {}

    /// Gives the disc bytes moved by the correction.
    Result<void> read(std::int32_t lba, std::uint32_t count, std::span<std::uint8_t> audio,
                      std::span<std::uint8_t> c2) override {
        const std::int64_t first = std::int64_t{lba} * std::int64_t{cd::sector_bytes} - std::int64_t{correction_} * 4;
        for (std::size_t i = 0; i < std::size_t{count} * cd::sector_bytes; ++i) {
            audio[i] = disc_.byte_at(first + static_cast<std::int64_t>(i));
        }
        if (!c2.empty()) {
            std::fill(c2.begin(), c2.end(), std::uint8_t{0});
        }
        return {};
    }

    /// Gives no C2 pointers.
    [[nodiscard]] bool has_c2() const noexcept override { return false; }

private:
    const cd::test::EmulatedDisc& disc_;
    std::int32_t correction_;
};

/// Checks the key disc search: the vote is at the correction of the drive, and a disc that
/// AccurateRip does not have gives no votes.
TEST(DriveOffset, KeyDisc) {
    const cd::test::EmulatedDisc disc({0, 1000, 2000}, 3000);
    const auto info = identify_disc(disc.toc, {}, std::nullopt).value();
    AccurateRipData data;
    data.found = true;
    cd::AccurateRipEntry entry;
    entry.id = info.accuraterip;
    for (const auto& t : disc.toc.tracks) {
        const auto frame = disc.bytes((std::int64_t{t.lba} + 450) * std::int64_t{cd::sector_bytes}, 588 * 4);
        entry.tracks.push_back({4, 0, cd::frame_checksum(frame)});
    }
    data.entries.push_back(entry);

    for (const std::int32_t correction : {0, 667, -1164}) {
        SCOPED_TRACE(correction);
        OffsetReader reader(disc, correction);
        auto votes = detect_offset_with_disc(reader, disc.toc, data);
        ASSERT_TRUE(votes.ok()) << votes.error().message;
        ASSERT_FALSE(votes.value().empty());
        EXPECT_EQ(votes.value().front().offset, correction);
        EXPECT_EQ(votes.value().front().tracks, 3);
    }
    OffsetReader reader(disc, 0);
    auto none = detect_offset_with_disc(reader, disc.toc, AccurateRipData{});
    ASSERT_TRUE(none.ok());
    EXPECT_TRUE(none.value().empty());
}

/// Checks that the votes of key discs in more than one run give a decision, that a disc again
/// replaces its votes, and that another drive does not count.
TEST(DriveOffset, KeyDiscsInAFile) {
    test::TestDir dir;
    const auto file = dir.path() / "offset-votes.txt";
    auto one = add_key_disc(file, "PLEXTOR  - PX-716A", "disc-a", {{30, 3, 9}, {102, 1, 2}});
    ASSERT_TRUE(one.ok()) << one.error().message;
    EXPECT_FALSE(one.value().decision.found);
    EXPECT_EQ(one.value().discs, 1);
    auto other = add_key_disc(file, "OTHER    - DRIVE", "disc-b", {{6, 5, 5}});
    ASSERT_TRUE(other.ok());
    EXPECT_EQ(other.value().discs, 1);
    auto again = add_key_disc(file, "PLEXTOR  - PX-716A", "disc-a", {{30, 4, 9}});
    ASSERT_TRUE(again.ok());
    EXPECT_EQ(again.value().discs, 1);
    auto two = add_key_disc(file, "PLEXTOR  - PX-716A", "disc-c", {{30, 5, 12}});
    ASSERT_TRUE(two.ok());
    EXPECT_EQ(two.value().discs, 2);
    EXPECT_TRUE(two.value().decision.found);
    EXPECT_EQ(two.value().decision.offset, 30);
    EXPECT_EQ(two.value().decision.discs, 2);
    EXPECT_EQ(two.value().decision.tracks, 9);
    ASSERT_FALSE(two.value().votes.empty());
    EXPECT_EQ(two.value().votes.front().offset, 30);
}

/// Checks that the CTDB identifier is made once and then read from its file.
TEST(UserDirs, CtdbUserId) {
    test::TestDir dir;
    const auto file = dir.path() / "sub" / "ctdb-user-id";
    const auto id = ctdb_user_id(file);
    EXPECT_EQ(id.size(), 32U);
    EXPECT_EQ(ctdb_user_id(file), id);
    EXPECT_EQ(drive_offsets_file().filename(), "DriveOffsets.bin");
    EXPECT_EQ(drive_offsets_file().parent_path(), config_dir());
}

}  // namespace
}  // namespace dc::ripper
