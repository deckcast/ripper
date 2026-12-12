// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The About data of the Dub programs. dc_add_about in the top CMakeLists.txt makes it at build time, from the
/// vcpkg packages of the build. See external/core/docs/about.md.

#include <deckcast/base/about.hpp>

namespace dc::dub {

/// Gives the About data of Dub: the version, the repository, the licence text and the third-party components.
[[nodiscard]] dc::AboutInfo about_info();

}  // namespace dc::dub
