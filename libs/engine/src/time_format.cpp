// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/time_format.hpp"

#include <array>
#include <cstdio>

namespace dc::ripper {

/// Splits the sectors into minutes, seconds and sectors, and prints them.
std::string format_sector_time(std::int64_t sectors) {
    const bool negative = sectors < 0;
    // Use an unsigned value so that the smallest int64 does not overflow.
    const std::uint64_t magnitude =
        negative ? 0 - static_cast<std::uint64_t>(sectors) : static_cast<std::uint64_t>(sectors);
    const std::uint64_t frames = magnitude % kSectorsPerSecond;
    const std::uint64_t seconds_total = magnitude / kSectorsPerSecond;
    std::array<char, 48> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%s%llu:%02llu.%02llu", negative ? "-" : "",
                  static_cast<unsigned long long>(seconds_total / 60),
                  static_cast<unsigned long long>(seconds_total % 60), static_cast<unsigned long long>(frames));
    return buffer.data();
}

/// Picks the largest unit that keeps the number at 1 or more, and prints one decimal.
std::string format_size(std::uint64_t bytes) {
    static constexpr std::array<const char*, 5> kUnits{"B", "kB", "MB", "GB", "TB"};
    if (bytes < 1000) {
        return std::to_string(bytes) + " B";
    }
    double value = static_cast<double>(bytes);
    std::size_t unit = 0;
    while (value >= 1000.0 && unit + 1 < kUnits.size()) {
        value /= 1000.0;
        ++unit;
    }
    std::array<char, 32> buffer{};
    std::snprintf(buffer.data(), buffer.size(), "%.1f %s", value, kUnits[unit]);
    return buffer.data();
}

}  // namespace dc::ripper
