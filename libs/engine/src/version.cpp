// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/version.hpp"

namespace dc::ripper {

/// Gives the version that CMake gives in RIPPER_VERSION.
std::string_view version() noexcept {
    return RIPPER_VERSION;
}

/// Gives "DeckCast Ripper" and the version.
std::string_view program_name() noexcept {
    return "DeckCast Ripper " RIPPER_VERSION;
}

}  // namespace dc::ripper
