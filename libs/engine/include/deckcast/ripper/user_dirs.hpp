// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The folders of the user for Ripper files: the settings folder, and the files in it that the
/// window program and the command-line program share (the drive offset list and the CTDB identifier).

#include <filesystem>
#include <string>

namespace dc::ripper {

/// Gives the home folder of the user, or an empty path.
[[nodiscard]] std::filesystem::path home_dir();

/// Gives the settings folder of Ripper: %APPDATA%\DeckCast Ripper on Windows,
/// ~/Library/Application Support/DeckCast Ripper on macOS, and $XDG_CONFIG_HOME/deckcast-ripper
/// (or ~/.config/deckcast-ripper) on other systems.
[[nodiscard]] std::filesystem::path config_dir();

/// Gives the cache file of the AccurateRip drive offset list in the settings folder.
[[nodiscard]] std::filesystem::path drive_offsets_file();

/// Gives the CTDB identifier of this installation from a file. When the file is not there, it
/// makes a random identifier of 32 hexadecimal digits and writes it. The identifier has no personal
/// data. When the file cannot be written, the identifier is used for this run only.
[[nodiscard]] std::string ctdb_user_id(const std::filesystem::path& file);

}  // namespace dc::ripper
