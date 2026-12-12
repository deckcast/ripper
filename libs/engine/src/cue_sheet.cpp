// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/dub/cue_sheet.hpp"

#include <deckcast/base/types.hpp>
#include <deckcast/formats/cue.hpp>

#include <algorithm>
#include <cstdio>

namespace dc::dub {

namespace {

/// Gives text in double quotes, with double quotes in the text changed to single quotes.
std::string quoted(std::string text) {
    std::replace(text.begin(), text.end(), '"', '\'');
    return "\"" + text + "\"";
}

/// Adds one line with a CRLF line end.
void line(std::string& out, const std::string& text) {
    out += text;
    out += "\r\n";
}

/// Adds the TRACK line and the text, ISRC and flags of a track.
void track_header(std::string& out, const AlbumMetadata& album, const CueTrackFile& file) {
    char number[8];
    std::snprintf(number, sizeof number, "%02d", file.plan.number);
    line(out, std::string("  TRACK ") + number + " AUDIO");
    if (const auto* t = album.track(file.plan.number); t != nullptr) {
        if (!t->title.empty()) {
            line(out, "    TITLE " + quoted(t->title));
        }
        const std::string& performer = t->artist.empty() ? album.artist : t->artist;
        if (!performer.empty()) {
            line(out, "    PERFORMER " + quoted(performer));
        }
        if (!t->composer.empty()) {
            line(out, "    SONGWRITER " + quoted(t->composer));
        }
    }
    if (!file.isrc.empty()) {
        line(out, "    ISRC " + file.isrc);
    }
    if (file.pre_emphasis || file.copy_permitted) {
        std::string flags = "    FLAGS";
        if (file.copy_permitted) {
            flags += " DCP";
        }
        if (file.pre_emphasis) {
            flags += " PRE";
        }
        line(out, flags);
    }
}

/// Gives "mm:ss:ff" for sectors.
std::string msf(s32 sectors) {
    return formats::format_msf(static_cast<u32>(std::max(sectors, 0)));
}

}  // namespace

/// Writes the album lines, then a FILE block for each file, with the index lines of the gap mode.
std::string make_cue_sheet(const AlbumMetadata& album, const std::vector<CueTrackFile>& files, GapMode mode,
                           const std::string& catalog, const std::string& comment) {
    std::string out;
    if (!album.genre.empty()) {
        line(out, "REM GENRE " + quoted(album.genre));
    }
    if (!album.date.empty()) {
        line(out, "REM DATE " + album.date);
    }
    if (!album.disc_id.empty()) {
        line(out, "REM MUSICBRAINZ_DISCID " + album.disc_id);
    }
    if (!comment.empty()) {
        line(out, "REM COMMENT " + quoted(comment));
    }
    if (!catalog.empty()) {
        line(out, "CATALOG " + catalog);
    }
    if (!album.artist.empty()) {
        line(out, "PERFORMER " + quoted(album.artist));
    }
    if (!album.title.empty()) {
        line(out, "TITLE " + quoted(album.title));
    }
    for (usize i = 0; i < files.size(); ++i) {
        const auto& file = files[i];
        const bool header_done = mode == GapMode::append_to_previous && file.plan.pregap > 0 && i > 0;
        line(out, "FILE " + quoted(file.file_name) + " WAVE");
        if (!header_done) {
            track_header(out, album, file);
        }
        switch (mode) {
            case GapMode::append_to_previous: line(out, "    INDEX 01 00:00:00"); break;
            case GapMode::leave_out:
                if (file.plan.pregap > 0 && i > 0) {
                    line(out, "    PREGAP " + msf(file.plan.pregap));
                }
                line(out, "    INDEX 01 00:00:00");
                break;
            case GapMode::append_to_next:
                if (file.plan.index1 > file.plan.first) {
                    line(out, "    INDEX 00 00:00:00");
                }
                line(out, "    INDEX 01 " + msf(file.plan.index1 - file.plan.first));
                break;
        }
        // In append_to_previous, the next track starts with its pregap in this file.
        if (mode == GapMode::append_to_previous && i + 1 < files.size() && files[i + 1].plan.pregap > 0) {
            const auto& next = files[i + 1];
            track_header(out, album, next);
            line(out, "    INDEX 00 " + msf(next.plan.index1 - next.plan.pregap - file.plan.first));
        }
    }
    return out;
}

}  // namespace dc::dub
