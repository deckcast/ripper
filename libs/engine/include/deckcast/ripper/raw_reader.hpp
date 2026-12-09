// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// Raw reads of a disc: the 2352 bytes of each sector of any type (audio, mode 1, mode 2, CD-i), with
/// the 96 bytes of the sub-channel when they are asked for. The disc image rip and the CD+G rip use them.

#include <deckcast/base/result.hpp>
#include <deckcast/cd/drive.hpp>
#include <deckcast/cd/mmc.hpp>

#include <cstddef>
#include <cstdint>
#include <span>

namespace dc::ripper {

/// The bytes of the sub-channel of one sector, when a raw read asks for them.
inline constexpr std::size_t kSubchannelBytes = 96;

/// Gives the bytes of one sector in a raw read: 2352, and 96 more with the sub-channel.
[[nodiscard]] constexpr std::size_t raw_sector_size(cd::SubchannelMode subchannel) noexcept {
    return cd::sector_bytes + (subchannel == cd::SubchannelMode::none ? 0 : kSubchannelBytes);
}

/// Reads raw sectors from a disc.
class RawSectorReader {
public:
    /// Releases the reader.
    virtual ~RawSectorReader() = default;

    /// Reads count sectors from lba into out: raw_sector_size(subchannel) bytes for each sector. The
    /// sub-channel is SubchannelMode::none, raw (96 bytes of P to W in symbol form) or rw (96 bytes of
    /// R to W that the drive de-interleaved). It fails with io for a read error.
    [[nodiscard]] virtual Result<void> read_raw(std::int32_t lba, std::uint32_t count, cd::SubchannelMode subchannel,
                                                std::span<std::uint8_t> out) = 0;

    /// Makes the next read of lba come from the disc and not from the cache of the drive. The default
    /// does nothing.
    virtual void defeat_raw_cache(std::int32_t lba, std::int32_t disc_end) { (void)lba, (void)disc_end; }
};

/// Reads raw sectors from a drive with READ CD (expected sector type 0, all fields).
class DriveRawReader final : public RawSectorReader {
public:
    /// Makes a reader for a drive. The drive must stay open while the reader is used.
    explicit DriveRawReader(cd::Drive& drive) : drive_(drive) {}

    /// Reads sectors with Drive::read_raw().
    [[nodiscard]] Result<void> read_raw(std::int32_t lba, std::uint32_t count, cd::SubchannelMode subchannel,
                                        std::span<std::uint8_t> out) override;

    /// Reads one sector far from lba, so that the drive fills its cache with other sectors.
    void defeat_raw_cache(std::int32_t lba, std::int32_t disc_end) override;

private:
    cd::Drive& drive_;
};

}  // namespace dc::ripper
