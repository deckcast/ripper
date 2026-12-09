// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include <string>

#include "deckcast/ripper/album.hpp"

namespace dc::ripper {
namespace {

/// Gives the value of a tag, or an empty string.
std::string tag(const std::vector<std::pair<std::string, std::string>>& tags, const std::string& key) {
    for (const auto& [k, v] : tags) {
        if (k == key) {
            return v;
        }
    }
    return {};
}

/// Checks the album and track text from CD-TEXT, and that a performer equal to the album artist is dropped.
TEST(Album, FromCdText) {
    cd::CdText text;
    cd::CdTextBlock block;
    block.album.title = "Night Shift";
    block.album.performer = "Ann";
    block.album.code = "0123456789012";
    block.genre_text = "Electronic";
    cd::CdTextEntry t1;
    t1.title = "Open";
    t1.performer = "Ann";
    cd::CdTextEntry t2;
    t2.title = "Close";
    t2.performer = "Ann and Bo";
    t2.code = "USABC2600001";
    block.tracks = {t1, t2};
    text.blocks.push_back(block);

    const auto album = album_from_cd_text(text, 1, 3);
    EXPECT_EQ(album.artist, "Ann");
    EXPECT_EQ(album.title, "Night Shift");
    EXPECT_EQ(album.genre, "Electronic");
    ASSERT_EQ(album.tracks.size(), 3U);
    EXPECT_EQ(album.tracks[0].title, "Open");
    EXPECT_TRUE(album.tracks[0].artist.empty());
    EXPECT_EQ(album.tracks[1].artist, "Ann and Bo");
    EXPECT_EQ(album.tracks[1].isrc, "USABC2600001");
    EXPECT_TRUE(album.tracks[2].title.empty());
    EXPECT_EQ(album.tracks[2].number, 3);
}

/// Checks the album from a release and its matched medium.
TEST(Album, FromRelease) {
    net::ReleaseInfo release;
    release.source = "musicbrainz";
    release.id = "rel-1";
    release.title = "Two Discs";
    release.artist = "Cy";
    release.date = "2025-04-01";
    release.matched_medium = 1;
    net::MediumInfo m1;
    m1.position = 1;
    net::MediumInfo m2;
    m2.position = 2;
    m2.disc_ids = {"disc-2"};
    net::TrackInfo a;
    a.title = "Second A";
    a.recording_id = "rec-a";
    a.isrcs = {"USABC2600002"};
    net::TrackInfo b;
    b.title = "Second B";
    b.artist = "Cy feat. Di";
    m2.tracks = {a, b};
    release.media = {m1, m2};

    const auto album = album_from_release(release, -1, 1);
    EXPECT_EQ(album.title, "Two Discs");
    EXPECT_EQ(album.release_id, "rel-1");
    EXPECT_EQ(album.disc_id, "disc-2");
    EXPECT_EQ(album.disc_number, 2);
    EXPECT_EQ(album.disc_count, 2);
    ASSERT_EQ(album.tracks.size(), 2U);
    EXPECT_EQ(album.tracks[0].isrc, "USABC2600002");
    EXPECT_EQ(album.tracks[1].artist, "Cy feat. Di");

    const auto tags = track_tags(album, 2, 2);
    EXPECT_EQ(tag(tags, "artist"), "Cy feat. Di");
    EXPECT_EQ(tag(tags, "album_artist"), "Cy");
    EXPECT_EQ(tag(tags, "track"), "2/2");
    EXPECT_EQ(tag(tags, "disc"), "2/2");
    EXPECT_EQ(tag(tags, "date"), "2025-04-01");
    EXPECT_EQ(tag(tags, "MUSICBRAINZ_ALBUMID"), "rel-1");
    const auto first = track_tags(album, 1, 2);
    EXPECT_EQ(tag(first, "artist"), "Cy");
    EXPECT_EQ(tag(first, "MUSICBRAINZ_TRACKID"), "rec-a");
}

/// Checks that empty values give no tag, and that one disc gives no disc tag.
TEST(Album, EmptyValuesGiveNoTags) {
    const auto album = empty_album(1, 4);
    const auto tags = track_tags(album, 3, 4);
    ASSERT_EQ(tags.size(), 1U);
    EXPECT_EQ(tags[0].first, "track");
    EXPECT_EQ(tags[0].second, "3/4");
}

}  // namespace
}  // namespace dc::ripper
