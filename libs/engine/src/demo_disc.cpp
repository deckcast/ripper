// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/dub/demo_disc.hpp"

#include <deckcast/base/types.hpp>
#include <deckcast/cd/cdg.hpp>
#include <deckcast/cd/mmc.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <thread>

namespace dc::dub {

namespace {

/// The start sectors of the eight tracks and the lead-out.
constexpr std::array<s32, 9> kStarts{0, 1500, 3075, 4500, 6150, 7650, 9300, 10800, 12450};

/// The pregaps of the eight tracks.
constexpr std::array<s32, 8> kPregaps{0, 75, 0, 150, 32, 0, 75, 0};

/// The titles of the eight tracks.
constexpr std::array<const char*, 8> kTitles{"Signal Orange", "Laser Blue", "Stage Mint", "On-Air Red",
                                             "Tag Amber",     "Neon",       "Lead-Out",   "Index Zero"};

/// The layout of the R to W data in a raw read of the demo drive.
constexpr cd::RwLayout kDemoLayout = cd::RwLayout::swap_delay;

/// Gives the CD+G packs of the demo for sectors first to first + count: each sector starts with a
/// Border Preset of the colour of its second, and the other packs are tile blocks.
std::vector<u8> demo_packs(s32 first, u32 count) {
    std::vector<u8> packs(usize{count} * cd::subchannel_sector_bytes, 0);
    for (usize p = 0; p < usize{count} * 4; ++p) {
        const auto sector = first + static_cast<s32>(p / 4);
        if (sector < 0) {
            continue;
        }
        auto pack = std::span<u8>(packs).subspan(p * cd::cdg_pack_bytes, cd::cdg_pack_bytes);
        pack[0] = cd::cdg_command;
        pack[1] = p % 4 == 0 ? 2 : 6;  // Border Preset, or Tile Block (normal).
        for (usize i = 4; i < 20; ++i) {
            pack[i] = static_cast<u8>((static_cast<usize>(sector / cd::sectors_per_second) + i) & 0x0FU);
        }
        cd::cdg_add_parity(pack);
    }
    return packs;
}

}  // namespace

/// Makes the TOC and fills the facts that a scan would give.
DiscInfo demo_disc_info() {
    cd::Toc toc;
    for (usize i = 0; i + 1 < kStarts.size(); ++i) {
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
    for (usize i = 0; i < info.isrcs.size(); ++i) {
        const std::string serial = std::to_string(i + 1);
        info.isrcs[i] = "ZZDC026" + std::string(5 - serial.size(), '0') + serial;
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
    info.cdg = CdgFormat{cd::SubchannelMode::raw, kDemoLayout, 0};
    return info;
}

/// Gives the artist, the title and the track titles.
AlbumMetadata demo_album() {
    auto album = empty_album(1, static_cast<int>(kTitles.size()));
    album.artist = "The DeckCast Band";
    album.title = "Rip. Tag. Mix. Sing. Cast.";
    album.date = "2026";
    album.genre = "Electronic";
    for (usize i = 0; i < kTitles.size(); ++i) {
        album.tracks[i].title = kTitles[i];
    }
    album.tracks[5].artist = "The DeckCast Band feat. Vox";
    return album;
}

/// Makes a sine tone whose pitch depends on the track of each sector. Silence in the pregaps.
Result<void> DemoSectorReader::read(s32 lba, u32 count, std::span<u8> audio, std::span<u8> c2) {
    if (delay_us_ > 0) {
        std::this_thread::sleep_for(std::chrono::microseconds(delay_us_));
    }
    std::fill(c2.begin(), c2.end(), u8{0});
    for (u32 s = 0; s < count; ++s) {
        const s32 sector = lba + static_cast<s32>(s);
        usize track = 0;
        while (track + 2 < kStarts.size() && sector >= kStarts[track + 1]) {
            ++track;
        }
        const bool in_pregap = track + 2 < kStarts.size() && sector >= kStarts[track + 1] - kPregaps[track + 1];
        const f64 frequency = 220.0 * std::pow(2.0, static_cast<f64>(track) / 12.0);
        for (usize i = 0; i < cd::samples_per_sector; ++i) {
            const f64 t = static_cast<f64>(s64{sector} * 588 + static_cast<s64>(i)) / 44100.0;
            const f64 v =
                in_pregap || sector < 0 || sector >= kStarts.back() ? 0.0 : 0.2 * std::sin(6.283185307 * frequency * t);
            const auto sample = static_cast<s16>(std::lround(v * 32767.0));
            const auto u = static_cast<u16>(sample);
            const usize at = usize{s} * cd::sector_bytes + i * 4;
            audio[at] = static_cast<u8>(u & 0xFFU);
            audio[at + 1] = static_cast<u8>(u >> 8U);
            audio[at + 2] = audio[at];
            audio[at + 3] = audio[at + 1];
        }
    }
    return {};
}

/// Gives the tone through read(), then adds the sub-channel. The interleave delays symbols by up to
/// 7 packs, so the packs of 2 sectors before lba are encoded too.
Result<void> DemoSectorReader::read_raw(s32 lba, u32 count, cd::SubchannelMode subchannel, std::span<u8> out) {
    const usize size = raw_sector_size(subchannel);
    std::vector<u8> audio(usize{count} * cd::sector_bytes);
    if (auto ok = read(lba, count, audio, {}); !ok.ok()) {
        return ok;
    }
    std::vector<u8> sub;
    if (subchannel == cd::SubchannelMode::rw) {
        sub = demo_packs(lba, count);
    } else if (subchannel == cd::SubchannelMode::raw) {
        constexpr u32 kBefore = 2;
        const auto packs = demo_packs(lba - static_cast<s32>(kBefore), count + kBefore);
        const auto raw = cd::encode_rw(packs, kDemoLayout);
        sub.assign(raw.begin() + kBefore * cd::subchannel_sector_bytes, raw.end());
    }
    for (u32 s = 0; s < count; ++s) {
        std::copy_n(audio.begin() + static_cast<ssize>(usize{s} * cd::sector_bytes), cd::sector_bytes,
                    out.begin() + static_cast<ssize>(usize{s} * size));
        if (!sub.empty()) {
            std::copy_n(sub.begin() + static_cast<ssize>(usize{s} * kSubchannelBytes), kSubchannelBytes,
                        out.begin() + static_cast<ssize>(usize{s} * size + cd::sector_bytes));
        }
    }
    return {};
}

}  // namespace dc::dub
