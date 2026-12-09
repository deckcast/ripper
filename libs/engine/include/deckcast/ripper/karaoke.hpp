// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// CD+G karaoke rips: finds the CD+G graphics in the R to W sub-channel of an audio CD, and writes a
/// .cdg file next to the audio file of each track (the MP3+G and FLAC+G form). Run it on a worker thread.

#include <deckcast/base/result.hpp>
#include <deckcast/cd/cdg.hpp>
#include <deckcast/cd/toc.hpp>
#include <deckcast/ripper/gap_plan.hpp>
#include <deckcast/ripper/raw_reader.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <vector>

namespace dc::ripper {

/// How the drive gives the CD+G data of a disc.
struct CdgFormat {
    cd::SubchannelMode subchannel{cd::SubchannelMode::raw};  ///< The sub-channel of the reads: raw or rw.
    cd::RwLayout layout{cd::RwLayout::packs};                ///< The form of the R to W data.
    std::size_t cdg_packs{0};                                ///< The CD+G packs with good parity in the sample.
};

/// Looks for CD+G graphics: it reads sample_sectors sectors with the sub-channel at some places in
/// the audio tracks, and finds the layout with detect_rw_layout(). It tries the raw sub-channel
/// first, then the R to W data of the drive. It gives nothing when the disc has no CD+G graphics, or
/// the drive cannot read the sub-channel.
[[nodiscard]] std::optional<CdgFormat> detect_cdg(RawSectorReader& reader, const cd::Toc& toc,
                                                  std::int32_t sample_sectors = 300);

/// The settings of a CD+G rip.
struct CdgSettings {
    int max_reads{4};       ///< The most new reads of the sectors of a pack with bad parity.
    bool overwrite{false};  ///< Replace files that exist.
};

/// The result of the .cdg file of one track.
struct CdgTrack {
    int number{0};               ///< The track number.
    std::filesystem::path file;  ///< The .cdg file.
    std::int64_t packs{0};       ///< All packs in the file: 4 for each sector of the track file.
    std::int64_t cdg_packs{0};   ///< The CD+G graphics packs.
    std::int64_t repaired{0};    ///< Packs with bad parity that a new read made good.
    std::int64_t dropped{0};     ///< Packs with bad parity after all reads. The file has zeros there.
};

/// The result of a CD+G rip.
struct CdgReport {
    std::vector<CdgTrack> tracks;  ///< One for each track file, in order.

    /// Gives the packs with bad parity of all tracks.
    [[nodiscard]] std::int64_t dropped() const noexcept;
};

/// Gives the .cdg file of an audio file: the same name with the extension .cdg.
[[nodiscard]] std::filesystem::path cdg_file_for(const std::filesystem::path& audio);

/// Writes a .cdg file for each track file of a rip: the packs of the sectors of the plan, so that
/// the graphics stay in time with the audio file of the same gap mode. outputs has the .cdg file of
/// each track file. A pack with bad parity gets new reads; when they do not repair it, it becomes
/// zero (a pack with no command) and the report counts it. The progress gives the index of the track
/// file and 0 to 1. When cancel becomes true, it removes the file of the track and fails with
/// conflict. It fails with conflict when a file exists and overwrite is false, with io for a read or
/// write error.
[[nodiscard]] Result<CdgReport> rip_cdg(RawSectorReader& reader, const cd::Toc& toc, const CdgFormat& format,
                                        std::span<const TrackFile> files,
                                        std::span<const std::filesystem::path> outputs,
                                        const CdgSettings& settings = {},
                                        const std::function<void(std::size_t, double)>& progress = {},
                                        const std::atomic<bool>* cancel = nullptr);

}  // namespace dc::ripper
