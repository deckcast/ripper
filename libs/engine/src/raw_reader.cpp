// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/raw_reader.hpp"

#include <vector>

namespace dc::ripper {

namespace {

/// The distance of the cache defeat read, in sectors. It is larger than the cache of most drives
/// (about 2 MB, or 900 sectors).
constexpr std::int32_t kCacheDistance = 2000;

}  // namespace

/// Sends READ CD for raw sectors.
Result<void> DriveRawReader::read_raw(std::int32_t lba, std::uint32_t count, cd::SubchannelMode subchannel,
                                      std::span<std::uint8_t> out) {
    return drive_.read_raw(lba, count, subchannel, out);
}

/// Reads one sector at a distance from lba, or at the other end of a short disc.
void DriveRawReader::defeat_raw_cache(std::int32_t lba, std::int32_t disc_end) {
    std::int32_t far = lba + kCacheDistance;
    if (far >= disc_end) {
        far = lba - kCacheDistance;
    }
    if (far < 0) {
        far = lba < disc_end / 2 ? disc_end - 1 : 0;
    }
    std::vector<std::uint8_t> sector(cd::sector_bytes);
    (void)drive_.read_raw(far, 1, cd::SubchannelMode::none, sector);
}

}  // namespace dc::ripper
