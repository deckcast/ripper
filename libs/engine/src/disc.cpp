// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/disc.hpp"

#include <algorithm>

namespace dc::ripper {

namespace {

/// The sectors of the lead-in before LBA 0, which MusicBrainz offsets include.
constexpr std::int32_t kLeadIn = 150;

}  // namespace

/// Gives the number of the first audio track.
int DiscInfo::first_audio_track() const {
    const auto audio = toc.audio_tracks();
    return audio.empty() ? 0 : toc.tracks[audio.front()].number;
}

/// Counts the audio tracks.
int DiscInfo::audio_track_count() const {
    return static_cast<int>(toc.audio_tracks().size());
}

/// Uses the audio tracks and the audio lead-out, so that an enhanced CD gives the TOC of its audio session.
net::DiscToc to_disc_toc(const cd::Toc& toc) {
    net::DiscToc out;
    const auto audio = toc.audio_tracks();
    if (audio.empty()) {
        return out;
    }
    out.first_track = toc.tracks[audio.front()].number;
    for (const auto index : audio) {
        out.offsets.push_back(toc.tracks[index].lba + kLeadIn);
    }
    out.leadout = toc.audio_leadout() + kLeadIn;
    return out;
}

/// Calculates the disc IDs, then scans the layout for the pregaps, ISRCs and catalogue number.
Result<DiscInfo> identify_disc(const cd::Toc& toc, const cd::QSource& q, std::optional<cd::CdText> cd_text,
                               const cd::ScanOptions& scan, const cd::CopyProgress& progress) {
    if (!toc.valid()) {
        return fail(ErrorCode::invalid_argument, "The TOC of the disc is not valid");
    }
    const auto audio = toc.audio_tracks();
    if (audio.empty()) {
        return fail(ErrorCode::invalid_argument, "The disc has no audio track");
    }
    DiscInfo info;
    info.toc = toc;
    info.cd_text = std::move(cd_text);
    info.pregaps.assign(audio.size(), 0);
    info.isrcs.assign(audio.size(), std::string{});
    info.freedb_id = cd::freedb_disc_id(toc);
    auto ar = cd::accuraterip_disc_id(toc);
    if (!ar.ok()) {
        return ar.error();
    }
    info.accuraterip = ar.value();
    auto mb = net::musicbrainz_disc_id(to_disc_toc(toc));
    if (mb.ok()) {
        info.musicbrainz_id = mb.value();
    }

    if (!q) {
        info.scan_note = "The Q sub-channel was not read";
        return info;
    }
    auto layout = cd::scan_layout(toc, q, scan, progress);
    if (!layout.ok()) {
        if (layout.error().code == ErrorCode::conflict) {
            return layout.error();
        }
        info.scan_note = "The gap scan failed: " + layout.error().message;
        return info;
    }
    // scan_layout gives the audio tracks of the first session in order.
    const auto& tracks = layout.value().tracks;
    for (std::size_t i = 0; i < tracks.size() && i < audio.size(); ++i) {
        info.pregaps[i] = tracks[i].pregap;
        info.isrcs[i] = tracks[i].isrc;
    }
    info.mcn = layout.value().mcn;
    info.gaps_scanned = true;
    return info;
}

/// Asks the drive for its identity, the TOC and the CD-TEXT, then identifies the disc.
Result<DiscInfo> read_disc(cd::Drive& drive, const cd::ScanOptions& scan, const cd::CopyProgress& progress) {
    auto identity = drive.identity();
    if (!identity.ok()) {
        return identity.error();
    }
    if (auto ready = drive.ready(); !ready.ok()) {
        return ready.error();
    }
    auto toc = drive.read_best_toc();
    if (!toc.ok()) {
        return toc.error();
    }
    // Many discs have no CD-TEXT, and some drives cannot read it. Both are normal.
    std::optional<cd::CdText> text;
    if (auto read = drive.read_cd_text(); read.ok() && !read.value().blocks.empty()) {
        text = std::move(read).value();
    }
    auto info = identify_disc(toc.value(), cd::drive_q_source(drive), std::move(text), scan, progress);
    if (!info.ok()) {
        return info.error();
    }
    info.value().drive = identity.value();
    return info;
}

/// Sends one READ CD with C2 pointers and checks that it succeeds.
bool drive_has_c2(cd::Drive& drive, std::int32_t lba) {
    std::vector<std::uint8_t> buffer(cd::read_cd_sector_size(cd::C2Mode::pointers, cd::SubchannelMode::none));
    return drive.read_audio(lba, 1, cd::C2Mode::pointers, cd::SubchannelMode::none, buffer).ok();
}

}  // namespace dc::ripper
