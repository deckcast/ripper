// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/dub/version.hpp"

namespace dc::dub {

/// Gives the version that CMake gives in DUB_VERSION.
std::string_view version() noexcept {
    return DUB_VERSION;
}

/// Gives "DeckCast Dub" and the version.
std::string_view program_name() noexcept {
    return "DeckCast Dub " DUB_VERSION;
}

/// Gives the product name, the version and the project URL.
std::string_view user_agent() noexcept {
    return "DeckCast-Dub/" DUB_VERSION " ( https://github.com/deckcast/dub )";
}

}  // namespace dc::dub
