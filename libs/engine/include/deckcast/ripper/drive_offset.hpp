// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The read offset of a drive: the AccurateRip drive offset list, with a cache file, and the key
/// disc search. The methods are in core (deckcast/cd/offset.hpp).

#include <deckcast/base/result.hpp>
#include <deckcast/cd/offset.hpp>
#include <deckcast/cd/ripper.hpp>
#include <deckcast/net/http.hpp>
#include <deckcast/ripper/accuraterip_db.hpp>

#include <chrono>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace dc::ripper {

/// The age after which the cache of the drive offset list is downloaded again.
inline constexpr std::chrono::hours kDriveOffsetsMaxAge{24 * 7};

/// Downloads and reads the AccurateRip drive offset list. It fails with io when the server does not
/// answer or gives an error status, and with parse for data that is not the list.
[[nodiscard]] Result<std::vector<cd::DriveOffset>> fetch_drive_offsets(net::HttpClient& http);

/// Gives the drive offset list from a cache file. When the file is older than max_age or is not
/// there, it downloads the list and writes the file. When the download fails, an old file is used.
/// http can be null: then only the file is used. It fails when there is no list from the file or
/// the server.
[[nodiscard]] Result<std::vector<cd::DriveOffset>> load_drive_offsets(net::HttpClient* http,
                                                                      const std::filesystem::path& cache,
                                                                      std::chrono::hours max_age = kDriveOffsetsMaxAge);

/// Finds the read offset correction of a drive in the list, from its INQUIRY data.
[[nodiscard]] std::optional<std::int32_t> drive_offset_of(const std::vector<cd::DriveOffset>& list,
                                                          const cd::DriveIdentity& drive);

/// Finds the read offset of the drive with a key disc: a disc that AccurateRip has. The reader must
/// not correct the offset. A disc that AccurateRip does not have gives no votes. Add the votes of
/// two or more discs to a cd::OffsetFinder.
[[nodiscard]] Result<std::vector<cd::OffsetVote>> detect_offset_with_disc(cd::SectorReader& reader, const cd::Toc& toc,
                                                                          const AccurateRipData& accuraterip,
                                                                          std::int32_t range = cd::offset_search_range);

/// The result of the key discs of a drive so far.
struct KeyDiscResult {
    cd::OffsetDecision decision;        ///< The decision from all key discs of the drive.
    std::vector<cd::OffsetVote> votes;  ///< All votes of the drive, the best first.
    int discs{0};                       ///< The key discs of the drive in the file.
};

/// Keeps the votes of a key disc in a text file, so that the discs of more than one run count
/// together, then gives the decision for the drive. The votes of the same disc in the same drive
/// replace the old votes. Each line of the file is: drive name, disc ID, offset, tracks and
/// confidence, with a tab between them. It fails with io when the file cannot be written.
[[nodiscard]] Result<KeyDiscResult> add_key_disc(const std::filesystem::path& file, const std::string& drive,
                                                 const std::string& disc_id, const std::vector<cd::OffsetVote>& votes);

}  // namespace dc::ripper
