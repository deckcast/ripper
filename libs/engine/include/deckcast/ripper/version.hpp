// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

#include <string_view>

namespace dc::ripper {

/// Gives the version of Ripper, for example "0.1.0".
[[nodiscard]] std::string_view version() noexcept;

/// Gives the name of the program and its version, for example "DeckCast Ripper 0.1.0".
/// The rip log and the window title use it.
[[nodiscard]] std::string_view program_name() noexcept;

/// Gives the User-Agent of the HTTP requests, which MusicBrainz requires:
/// "DeckCast-Ripper/<version> ( https://github.com/deckcast/ripper )".
[[nodiscard]] std::string_view user_agent() noexcept;

}  // namespace dc::ripper
