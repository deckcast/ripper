// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/demo_disc.hpp"

#include <deckcast/cd/mmc.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <thread>

namespace dc::ripper {

namespace {

/// The start sectors of the eight tracks and the lead-out.
constexpr std::array<std::int32_t, 9> kStarts{0, 1500, 3075, 4500, 6150, 7650, 9300, 10800, 12450};

/// The pregaps of the eight tracks.
constexpr std::array<std::int32_t, 8> kPregaps{0, 75, 0, 150, 32, 0, 75, 0};

/// The titles of the eight tracks.
constexpr std::array<const char*, 8> kTitles{"Signal Orange", "Laser Blue", "Stage Mint", "On-Air Red",
                                             "Tag Amber",     "Neon",       "Lead-Out",   "Index Zero"};

}  // namespace

/// Makes the TOC and fills the facts that a scan would give.
DiscInfo demo_disc_info() {
    cd::Toc toc;
    for (std::size_t i = 0; i + 1 < kStarts.size(); ++i) {
        cd::TocTrack t;
        t.number = static_cast<int>(i) + 1;
        t.lba = kStarts[i];
        toc.tracks.push_back(t);
    }
    toc.leadout = kStarts.back();
    auto info = identify_disc(toc, {}, std::nullopt).value();
    info.drive.vendor = "DeckCast";
    info.drive.product = "Demo drive";
    info.drive.revision = "1.0";
    info.pregaps.assign(kPregaps.begin(), kPregaps.end());
    for (std::size_t i = 0; i < info.isrcs.size(); ++i) {
        std::array<char, 16> isrc{};
        std::snprintf(isrc.data(), isrc.size(), "ZZDC026%05zu", i + 1);
        info.isrcs[i] = isrc.data();
    }
    info.gaps_scanned = true;
    info.scan_note.clear();
    // The demo disc has CD-TEXT with the album data.
    const auto album = demo_album();
    cd::CdTextBlock block;
    block.album.title = album.title;
    block.album.performer = album.artist;
    block.genre_text = album.genre;
    for (const auto& t : album.tracks) {
        cd::CdTextEntry e;
        e.title = t.title;
        e.performer = t.artist.empty() ? album.artist : t.artist;
        block.tracks.push_back(e);
    }
    info.cd_text = cd::CdText{};
    info.cd_text->blocks.push_back(block);
    return info;
}

/// Gives the artist, the title and the track titles.
AlbumMetadata demo_album() {
    auto album = empty_album(1, static_cast<int>(kTitles.size()));
    album.artist = "The DeckCast Band";
    album.title = "Rip. Tag. Mix. Sing. Cast.";
    album.date = "2026";
    album.genre = "Electronic";
    for (std::size_t i = 0; i < kTitles.size(); ++i) {
        album.tracks[i].title = kTitles[i];
    }
    album.tracks[5].artist = "The DeckCast Band feat. Vox";
    return album;
}

/// Makes a sine tone whose pitch depends on the track of each sector. Silence in the pregaps.
Result<void> DemoSectorReader::read(std::int32_t lba, std::uint32_t count, std::span<std::uint8_t> audio,
                                    std::span<std::uint8_t> c2) {
    if (delay_us_ > 0) {
        std::this_thread::sleep_for(std::chrono::microseconds(delay_us_));
    }
    std::fill(c2.begin(), c2.end(), std::uint8_t{0});
    for (std::uint32_t s = 0; s < count; ++s) {
        const std::int32_t sector = lba + static_cast<std::int32_t>(s);
        std::size_t track = 0;
        while (track + 2 < kStarts.size() && sector >= kStarts[track + 1]) {
            ++track;
        }
        const bool in_pregap = track + 2 < kStarts.size() && sector >= kStarts[track + 1] - kPregaps[track + 1];
        const double frequency = 220.0 * std::pow(2.0, static_cast<double>(track) / 12.0);
        for (std::size_t i = 0; i < cd::samples_per_sector; ++i) {
            const double t = static_cast<double>(std::int64_t{sector} * 588 + static_cast<std::int64_t>(i)) / 44100.0;
            const double v =
                in_pregap || sector < 0 || sector >= kStarts.back() ? 0.0 : 0.2 * std::sin(6.283185307 * frequency * t);
            const auto sample = static_cast<std::int16_t>(std::lround(v * 32767.0));
            const auto u = static_cast<std::uint16_t>(sample);
            const std::size_t at = std::size_t{s} * cd::sector_bytes + i * 4;
            audio[at] = static_cast<std::uint8_t>(u & 0xFFU);
            audio[at + 1] = static_cast<std::uint8_t>(u >> 8U);
            audio[at + 2] = audio[at];
            audio[at + 3] = audio[at + 1];
        }
    }
    return {};
}

}  // namespace dc::ripper
