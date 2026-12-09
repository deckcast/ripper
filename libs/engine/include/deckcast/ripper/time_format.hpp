// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

#include <cstdint>
#include <string>

namespace dc::ripper {

/// The number of CD sectors (frames) in one second.
inline constexpr std::int64_t kSectorsPerSecond = 75;

/// Formats a length or a position in sectors as "m:ss.ff", the form of the track table.
/// The minutes have no limit, "ff" is the sector in the second (00 to 74).
/// A negative value gets a minus sign, for example "-0:02.00" for a position before LBA 0.
[[nodiscard]] std::string format_sector_time(std::int64_t sectors);

/// Formats a size in bytes for people, for example "41.2 MB". It uses units of 1000 bytes.
[[nodiscard]] std::string format_size(std::uint64_t bytes);

/// Formats a time in milliseconds since 1970 as the UTC date "YYYY-MM-DD", for example the date of a
/// recorded rip.
[[nodiscard]] std::string format_date_utc(std::int64_t ms_since_1970);

}  // namespace dc::ripper
