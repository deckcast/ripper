// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The command line of deckcast-ripper-cli.

#include <deckcast/base/result.hpp>
#include <deckcast/ripper/rip_session.hpp>

#include <optional>
#include <string>
#include <vector>

namespace dc::ripper::cli {

/// What the program does.
enum class Command {
    help,         ///< Write the usage text.
    version,      ///< Write the version.
    list_drives,  ///< Write the CD drives.
    info,         ///< Write the facts of the disc and the album data.
    rip,          ///< Rip the disc.
};

/// The parsed command line.
struct Options {
    Command command{Command::help};
    std::string drive;              ///< The drive. Empty uses the first drive.
    RipSettings settings;           ///< The rip settings.
    bool musicbrainz{true};         ///< Look up the album at MusicBrainz.
    bool accuraterip{true};         ///< Get the AccurateRip database file.
    bool library{true};             ///< Add the files to the library and record the rip in the shared database.
    int release{0};                 ///< The MusicBrainz release to use, from 0, in the order of the match.
    std::optional<int> read_speed;  ///< The read speed in kB/s, or nothing for the drive default.
    bool quiet{false};              ///< Write no progress.
};

/// Gives the usage text.
[[nodiscard]] std::string usage();

/// Parses the arguments after the program name. It fails with invalid_argument and a message that
/// names the bad argument.
[[nodiscard]] Result<Options> parse_options(const std::vector<std::string>& args);

}  // namespace dc::ripper::cli
