// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/dub/raw_reader.hpp"

#include <deckcast/base/types.hpp>

#include <vector>

namespace dc::dub {

namespace {

/// The distance of the cache defeat read, in sectors. It is larger than the cache of most drives
/// (about 2 MB, or 900 sectors).
constexpr s32 kCacheDistance = 2000;

}  // namespace

/// Sends READ CD for raw sectors.
Result<void> DriveRawReader::read_raw(s32 lba, u32 count, cd::SubchannelMode subchannel, std::span<u8> out) {
    return drive_.read_raw(lba, count, subchannel, out);
}

/// Reads one sector at a distance from lba, or at the other end of a short disc.
void DriveRawReader::defeat_raw_cache(s32 lba, s32 disc_end) {
    s32 far = lba + kCacheDistance;
    if (far >= disc_end) {
        far = lba - kCacheDistance;
    }
    if (far < 0) {
        far = lba < disc_end / 2 ? disc_end - 1 : 0;
    }
    std::vector<u8> sector(cd::sector_bytes);
    (void)drive_.read_raw(far, 1, cd::SubchannelMode::none, sector);
}

}  // namespace dc::dub
