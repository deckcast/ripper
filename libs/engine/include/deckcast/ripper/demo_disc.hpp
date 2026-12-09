// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// A demo disc with made-up audio: the window program shows it with --demo, so that people can try
/// the program and make screenshots without a CD drive. The UI tests use it too.

#include <deckcast/cd/ripper.hpp>
#include <deckcast/ripper/album.hpp>
#include <deckcast/ripper/disc.hpp>

#include <atomic>
#include <cstdint>

namespace dc::ripper {

/// Gives the facts of the demo disc: eight tracks of about 20 seconds with pregaps of 0 to 2
/// seconds, and an ISRC on each track.
[[nodiscard]] DiscInfo demo_disc_info();

/// Gives the album data of the demo disc.
[[nodiscard]] AlbumMetadata demo_album();

/// Reads the demo disc: a quiet tone with a different pitch on each track. Each read takes
/// delay_us microseconds, so that a demo rip shows the progress.
class DemoSectorReader final : public cd::SectorReader {
public:
    /// Makes a reader with a delay for each read command.
    explicit DemoSectorReader(int delay_us = 0) : delay_us_(delay_us) {}

    /// Fills the sectors with the tone of their track.
    [[nodiscard]] Result<void> read(std::int32_t lba, std::uint32_t count, std::span<std::uint8_t> audio,
                                    std::span<std::uint8_t> c2) override;

    /// Tells that the demo disc gives C2 pointers (always zero).
    [[nodiscard]] bool has_c2() const noexcept override { return true; }

private:
    int delay_us_;
};

}  // namespace dc::ripper
