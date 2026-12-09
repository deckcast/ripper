// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The disc image rip: all sectors of the first session as raw 2352-byte sectors in a BIN file, a
/// CUE sheet for the BIN file, and an optional SUB file with the sub-channel. It is for discs that
/// the audio rip cannot keep: CD-i, mixed-mode and other data discs. Run it on a worker thread.

#include <deckcast/base/result.hpp>
#include <deckcast/ripper/album.hpp>
#include <deckcast/ripper/disc.hpp>
#include <deckcast/ripper/raw_reader.hpp>

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace dc::ripper {

/// The kind of the sectors of a track in an image.
enum class ImageTrackMode {
    audio,  ///< CD-DA audio.
    mode1,  ///< Mode 1 data (CD-ROM).
    mode2,  ///< Mode 2 data (CD-ROM XA, CD-i, Video CD).
};

/// Gives the CUE sheet name of a track mode with raw sectors: "AUDIO", "MODE1/2352" or "MODE2/2352".
[[nodiscard]] const char* cue_track_type(ImageTrackMode mode) noexcept;

/// Finds the mode of a data sector from its sync pattern and its mode byte. A sector with no sync
/// pattern, or with another mode, gives mode1.
[[nodiscard]] ImageTrackMode data_sector_mode(std::span<const std::uint8_t> sector) noexcept;

/// The settings of an image rip.
struct ImageSettings {
    std::filesystem::path bin;  ///< The BIN file. The CUE and SUB files get the same name with their extension.
    bool write_sub{true};    ///< Also read the raw sub-channel and write it as a SUB file (12 bytes for each channel).
    int min_equal_reads{2};  ///< Equal reads that make a sector good. 1 reads each sector once.
    int max_reads{8};        ///< The most reads of a sector that does not get enough equal reads.
    std::uint32_t block_sectors{16};  ///< The sectors of each read command.
    bool defeat_cache{true};          ///< Read far from a sector before each new read of it.
    bool overwrite{false};            ///< Replace files that exist.
};

/// The result of an image rip.
struct ImageReport {
    std::filesystem::path bin;             ///< The BIN file.
    std::filesystem::path cue;             ///< The CUE sheet.
    std::filesystem::path sub;             ///< The SUB file, or empty.
    std::string cue_text;                  ///< The text of the CUE sheet.
    std::int32_t first{0};                 ///< The first sector in the image.
    std::int32_t sectors{0};               ///< The sectors in the image.
    std::vector<ImageTrackMode> modes;     ///< The mode of each track in the image, in TOC order.
    std::vector<std::int32_t> suspicious;  ///< Sectors that did not get enough equal reads.
    std::vector<std::int32_t> unreadable;  ///< Sectors that no read gave. The image has zeros there.
    std::int64_t extra_reads{0};           ///< Sector reads after the first min_equal_reads.
    bool later_sessions_left_out{
        false};  ///< True when the disc has sessions after the first, which are not in the image.

    /// Tells if each sector had enough equal reads.
    [[nodiscard]] bool secure() const noexcept { return suspicious.empty() && unreadable.empty(); }
};

/// Makes the CUE sheet of an image with one BIN file: a TRACK for each track of the first session,
/// with its mode, INDEX 00 for the pregap of an audio track (from DiscInfo::pregaps) and INDEX 01. The
/// album text, the ISRCs, the catalogue number and the flags come from the arguments. A CD-i disc
/// gets a REM line with its disc type. The text has CRLF line ends.
[[nodiscard]] std::string make_image_cue_sheet(const DiscInfo& disc, const AlbumMetadata& album,
                                               const std::vector<ImageTrackMode>& modes, const std::string& bin_name);

/// Rips the first session of the disc to an image. The progress is 0 to 1. When cancel becomes true,
/// the rip stops at the next block, removes its files, and fails with conflict. It fails with
/// conflict when a file exists and overwrite is false, and with io when it cannot write a file. A
/// sector that no read gives does not stop the rip: it is zero in the image and the report names it.
[[nodiscard]] Result<ImageReport> rip_image(RawSectorReader& reader, const DiscInfo& disc, const AlbumMetadata& album,
                                            const ImageSettings& settings,
                                            const std::function<void(double)>& progress = {},
                                            const std::atomic<bool>* cancel = nullptr);

}  // namespace dc::ripper
