// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// deckcast-ripper-cli: rips an audio CD from the command line with the rip engine of Ripper.
// It is for scripts, for servers without a window system, and for tests on real drives.

#include <deckcast/base/path.hpp>
#include <deckcast/cd/drive.hpp>
#include <deckcast/net/http.hpp>
#include <deckcast/net/musicbrainz.hpp>
#include <deckcast/ripper/accuraterip_db.hpp>
#include <deckcast/ripper/album.hpp>
#include <deckcast/ripper/ctdb.hpp>
#include <deckcast/ripper/disc.hpp>
#include <deckcast/ripper/disc_image.hpp>
#include <deckcast/ripper/drive_offset.hpp>
#include <deckcast/ripper/rip_catalog.hpp>
#include <deckcast/ripper/rip_session.hpp>
#include <deckcast/ripper/time_format.hpp>
#include <deckcast/ripper/user_dirs.hpp>
#include <deckcast/ripper/version.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <csignal>
#include <cstdio>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "about_info.hpp"
#include "options.hpp"

namespace {

namespace ripper = dc::ripper;

/// Set by Ctrl+C: the rip stops at the next block.
std::atomic<bool> g_cancel{false};

/// Asks the rip to stop.
extern "C" void on_interrupt(int /*signal*/) {
    g_cancel = true;
}

/// Writes a line to the standard error stream.
void note(const std::string& text) {
    std::fprintf(stderr, "%s\n", text.c_str());
}

/// Gives the drive of the options, or the first drive.
dc::Result<std::string> pick_drive(const ripper::cli::Options& o) {
    if (!o.drive.empty()) {
        return o.drive;
    }
    const auto drives = dc::cd::list_cd_drives();
    if (drives.empty()) {
        return dc::fail(dc::ErrorCode::not_found, "No CD drive found");
    }
    return drives.front();
}

/// Writes the facts of the disc and the album data.
void print_info(const ripper::DiscInfo& disc, const ripper::AlbumMetadata& album,
                const std::vector<dc::net::ReleaseInfo>& releases) {
    std::printf("Drive: %s %s %s\n", disc.drive.vendor.c_str(), disc.drive.product.c_str(),
                disc.drive.revision.c_str());
    std::printf("Disc: %s (TOC disc type: %s)\n", disc.kind().c_str(), dc::cd::to_string(disc.toc.disc_type));
    if (disc.cdg) {
        std::printf("CD+G: %s, %s\n",
                    disc.cdg->subchannel == dc::cd::SubchannelMode::raw ? "raw sub-channel" : "R-W data",
                    dc::cd::to_string(disc.cdg->layout));
    }
    if (disc.needs_image()) {
        std::printf("This disc needs a disc image rip (BIN, CUE and SUB).\n");
    }
    std::printf("MusicBrainz disc ID: %s\n", disc.musicbrainz_id.c_str());
    std::printf("AccurateRip disc: %s\n", disc.accuraterip.file_name().c_str());
    std::printf("freedb ID: %08x\n", static_cast<unsigned>(disc.freedb_id));
    if (!disc.mcn.empty()) {
        std::printf("Catalogue number: %s\n", disc.mcn.c_str());
    }
    std::printf("Gaps: %s\n", disc.gaps_scanned ? "found from the Q sub-channel" : disc.scan_note.c_str());
    std::printf("Album: %s - %s %s\n", album.artist.c_str(), album.title.c_str(), album.date.c_str());
    std::printf("CTDB TOC: %s\n", dc::cd::ctdb_toc(disc.toc).c_str());
    std::printf("\nTrack  Start      Length     Pregap     ISRC          Title\n");
    const auto audio = disc.toc.audio_tracks();
    for (std::size_t k = 0; k < audio.size(); ++k) {
        const auto& t = disc.toc.tracks[audio[k]];
        const auto* meta = album.track(t.number);
        std::printf("%5d  %-9s  %-9s  %-9s  %-12s  %s\n", t.number, ripper::format_sector_time(t.lba).c_str(),
                    ripper::format_sector_time(disc.toc.track_sectors(audio[k])).c_str(),
                    ripper::format_sector_time(k < disc.pregaps.size() ? disc.pregaps[k] : 0).c_str(),
                    k < disc.isrcs.size() && !disc.isrcs[k].empty() ? disc.isrcs[k].c_str() : "-",
                    meta != nullptr ? meta->title.c_str() : "");
    }
    if (!releases.empty()) {
        std::printf("\nMusicBrainz releases (use --release N):\n");
        for (std::size_t i = 0; i < releases.size(); ++i) {
            const auto& r = releases[i];
            std::printf("%3zu. %s - %s (%s %s, %s) %.0f%%\n", i + 1, r.artist.c_str(), r.title.c_str(), r.date.c_str(),
                        r.country.c_str(), r.label.c_str(), r.score * 100.0);
        }
    }
}

/// Opens the shared DeckCast library, or a SQLite file that exists.
dc::Result<std::unique_ptr<ripper::RipCatalog>> open_database(const std::string& database) {
    if (database == ripper::cli::kSharedLibrary) {
        return ripper::RipCatalog::open_shared();
    }
    dc::db::Config config;
    config.file = dc::path_from_utf8(database);
    config.create = false;
    auto connection = dc::db::Connection::open(config);
    if (!connection.ok()) {
        return connection.error();
    }
    auto catalog = ripper::RipCatalog::open(std::move(connection).value());
    if (catalog.ok()) {
        catalog.value()->set_name(dc::path_to_utf8(config.file.filename()));
    }
    return catalog;
}

/// Adds the files of the rip to the library of the database and records the rip. Gives false when that failed.
bool add_to_library(const std::string& database, const ripper::DiscInfo& disc, const ripper::AlbumMetadata& album,
                    const ripper::RipSettings& settings, const ripper::RipReport& report, bool quiet) {
    auto catalog = open_database(database);
    if (!catalog.ok()) {
        note("Library: cannot open the database: " + catalog.error().message);
        return false;
    }
    auto added = catalog.value()->add_rip(ripper::make_rip_record(disc, album, settings, report, 0));
    if (!added.ok()) {
        note("Library: " + added.error().message);
        return false;
    }
    for (const auto& n : added.value().notes) {
        note("Library: " + n);
    }
    if (!quiet) {
        note("Library: " + std::to_string(added.value().added) + " new, " + std::to_string(added.value().updated) +
             " updated, in " + catalog.value()->name());
    }
    return added.value().notes.empty();
}

/// Rips a disc image of the first session with re-reads. Gives the exit status.
int rip_disc_image(dc::cd::Drive& drive, const ripper::DiscInfo& disc, const ripper::AlbumMetadata& album,
                   const ripper::cli::Options& o) {
    auto bin = ripper::image_path(o.settings, album, disc);
    if (!bin.ok()) {
        note("deckcast-ripper-cli: " + bin.error().message);
        return 1;
    }
    ripper::ImageSettings image;
    image.bin = bin.value();
    image.write_sub = o.image_sub;
    image.min_equal_reads = o.settings.rip.min_reads;
    image.max_reads = o.settings.rip.max_reads;
    image.overwrite = o.settings.overwrite;
    ripper::DriveRawReader reader(drive);
    std::function<void(double)> progress;
    if (!o.quiet) {
        note("Ripping a disc image (" + disc.kind() + ") to " + bin.value().string());
        progress = [](double p) { std::fprintf(stderr, "\rImage: %3.0f%%", p * 100.0); };
    }
    std::signal(SIGINT, on_interrupt);
    auto report = ripper::rip_image(reader, disc, album, image, progress, &g_cancel);
    if (!report.ok()) {
        note("\ndeckcast-ripper-cli: " + report.error().message);
        return 1;
    }
    const auto& r = report.value();
    if (!o.quiet) {
        note("\rImage: " + std::to_string(r.sectors) + " sectors, " +
             (r.secure() ? std::string("secure")
                         : std::to_string(r.suspicious.size()) + " suspicious and " +
                               std::to_string(r.unreadable.size()) + " unreadable sectors"));
        if (r.later_sessions_left_out) {
            note("The image has the first session only. The later sessions are not in it.");
        }
    }
    std::printf("%s\n%s\n", r.bin.string().c_str(), r.cue.string().c_str());
    if (!r.sub.empty()) {
        std::printf("%s\n", r.sub.string().c_str());
    }
    return r.secure() ? 0 : 2;
}

/// Gives the read offset of the drive from the AccurateRip drive offset list (with its cache file),
/// or nothing when the drive is not in the list or there is no list.
std::optional<std::int32_t> listed_offset(dc::net::HttpClient& http, const dc::cd::DriveIdentity& drive, bool quiet) {
    auto list = ripper::load_drive_offsets(&http, ripper::drive_offsets_file());
    if (!list.ok()) {
        if (!quiet) {
            note("Drive offset list: " + list.error().message);
        }
        return std::nullopt;
    }
    return ripper::drive_offset_of(list.value(), drive);
}

/// Writes a signed offset, for example "+30" or "-1164".
std::string signed_text(std::int32_t value) {
    return (value > 0 ? "+" : "") + std::to_string(value);
}

/// Finds the read offset of the drive: the drive offset list, then the frame 450 search with the
/// disc in the drive. The votes of each disc go into a file, so that more discs give a decision.
int run_offset(dc::cd::Drive& drive, const ripper::DiscInfo& disc, dc::net::HttpClient& http) {
    const auto name = dc::cd::accuraterip_drive_name(disc.drive);
    std::printf("Drive: %s\n", name.c_str());
    if (const auto listed = listed_offset(http, disc.drive, false)) {
        std::printf("Drive offset list: %s samples\n", signed_text(*listed).c_str());
    } else {
        std::printf("Drive offset list: the drive is not in the list\n");
    }
    if (disc.audio_track_count() == 0) {
        note("The disc has no audio track, so it cannot check the offset.");
        return 2;
    }
    auto accuraterip = ripper::fetch_accuraterip(http, disc.accuraterip);
    if (!accuraterip.ok()) {
        note("AccurateRip: " + accuraterip.error().message);
        return 1;
    }
    if (!accuraterip.value().found) {
        std::printf("Key disc: AccurateRip does not have this disc. Use a disc that it has.\n");
        return 2;
    }
    dc::cd::DriveSectorReader reader(drive, false);
    auto votes = ripper::detect_offset_with_disc(reader, disc.toc, accuraterip.value());
    if (!votes.ok()) {
        note("deckcast-ripper-cli: " + votes.error().message);
        return 1;
    }
    if (votes.value().empty()) {
        std::printf("Key disc: no offset from %s to %s samples matches this disc\n",
                    signed_text(-dc::cd::offset_search_range).c_str(),
                    signed_text(dc::cd::offset_search_range).c_str());
    }
    for (const auto& v : votes.value()) {
        std::printf("Key disc: %s samples (%d tracks, confidence %d)\n", signed_text(v.offset).c_str(), v.tracks,
                    v.confidence);
    }
    auto all = ripper::add_key_disc(ripper::config_dir() / "offset-votes.txt", name, disc.accuraterip.file_name(),
                                    votes.value());
    if (!all.ok()) {
        note("deckcast-ripper-cli: " + all.error().message);
        return 1;
    }
    const auto& d = all.value().decision;
    if (d.found) {
        std::printf("Read offset: %s samples (%d tracks on %d discs). Rip with --offset %d.\n",
                    signed_text(d.offset).c_str(), d.tracks, d.discs, d.offset);
        return 0;
    }
    std::printf("Read offset: not certain after %d discs. Run this command with another key disc.\n",
                all.value().discs);
    return 2;
}

/// Sends the CTDB submission of a rip, and writes the answer.
void submit_to_ctdb(dc::net::HttpClient& http, const ripper::RipReport& report, bool quiet) {
    if (!report.ctdb_submission) {
        if (!quiet && !report.ctdb_submit_note.empty()) {
            note("CTDB submission: none, " + report.ctdb_submit_note);
        }
        return;
    }
    auto sent = ripper::submit_ctdb(http, *report.ctdb_submission);
    if (!sent.ok()) {
        note("CTDB submission failed: " + sent.error().message);
        return;
    }
    if (!quiet) {
        const auto& r = sent.value().result;
        note("CTDB submission: " + r.status +
             (r.message.empty() || r.message == r.status ? "" : " (" + r.message + ")"));
    }
}

/// Reads the disc, gets the album data and the AccurateRip data, and rips or writes the facts.
int run(const ripper::cli::Options& options) {
    auto o = options;
    auto device = pick_drive(o);
    if (!device.ok()) {
        note("deckcast-ripper-cli: " + device.error().message);
        return 1;
    }
    auto opened = dc::cd::Drive::open(device.value());
    if (!opened.ok()) {
        note("deckcast-ripper-cli: " + device.value() + ": " + opened.error().message);
        return 1;
    }
    auto& drive = opened.value();
    if (o.read_speed) {
        if (auto ok = drive.set_speed(static_cast<std::uint16_t>(*o.read_speed)); !ok.ok()) {
            note("The drive kept its own speed: " + ok.error().message);
        }
    }
    if (!o.quiet) {
        note("Reading the disc in " + device.value() + "...");
    }
    auto disc = ripper::read_disc(drive);
    if (!disc.ok()) {
        note("deckcast-ripper-cli: " + disc.error().message);
        return 1;
    }

    dc::net::CurlClientOptions http_options;
    http_options.user_agent = std::string(ripper::user_agent());
    auto http = dc::net::make_curl_client(http_options);
    if (o.command == ripper::cli::Command::offset) {
        return run_offset(drive, disc.value(), *http);
    }
    if (o.command == ripper::cli::Command::rip && !o.offset_given && o.offset_list) {
        if (const auto listed = listed_offset(*http, disc.value().drive, o.quiet)) {
            o.settings.rip.read_offset = *listed;
            if (!o.quiet) {
                note("Read offset: " + signed_text(*listed) + " samples, from the drive offset list");
            }
        } else if (!o.quiet) {
            note("Read offset: the drive is not in the drive offset list. Run the offset command, then use --offset.");
        }
    }
    std::vector<dc::net::ReleaseInfo> releases;
    const bool has_audio = disc.value().audio_track_count() > 0;
    if (o.musicbrainz && has_audio) {
        dc::net::MusicBrainzOptions mb_options;
        mb_options.user_agent = http_options.user_agent;
        dc::net::MusicBrainzClient mb(*http, mb_options);
        auto found = mb.lookup_disc(ripper::to_disc_toc(disc.value().toc));
        if (found.ok()) {
            releases = std::move(found).value();
        } else if (!o.quiet) {
            note("MusicBrainz: " + found.error().message);
        }
    }
    const auto album = ripper::choose_album(disc.value(), releases, releases.empty() ? -1 : o.release);
    if (o.command == ripper::cli::Command::info) {
        print_info(disc.value(), album, releases);
        return 0;
    }

    if (o.image || disc.value().needs_image()) {
        return rip_disc_image(drive, disc.value(), album, o);
    }

    std::optional<ripper::AccurateRipData> accuraterip;
    if (o.accuraterip) {
        auto data = ripper::fetch_accuraterip(*http, disc.value().accuraterip);
        if (data.ok()) {
            accuraterip = std::move(data).value();
            if (!o.quiet) {
                note(accuraterip->found ? "AccurateRip: the disc is in the database"
                                        : "AccurateRip: the disc is not in the database");
            }
        } else if (!o.quiet) {
            note("AccurateRip: " + data.error().message);
        }
    }

    std::optional<dc::cd::CtdbData> ctdb;
    if (o.ctdb) {
        auto data = ripper::fetch_ctdb(*http, disc.value().toc);
        if (data.ok()) {
            ctdb = std::move(data).value();
            if (!o.quiet) {
                note(ctdb->found
                         ? "CTDB: the disc is in the database (" + std::to_string(ctdb->entries.size()) + " entries)"
                         : "CTDB: the disc is not in the database");
            }
        } else if (!o.quiet) {
            note("CTDB: " + data.error().message);
        }
    }

    auto settings = o.settings;
    if (o.ctdb_repair) {
        settings.ctdb_parity = [&http](const dc::cd::CtdbEntry& entry, int npar) {
            return ripper::fetch_ctdb_parity(*http, entry, npar);
        };
    }
    if (o.ctdb_submit) {
        settings.ctdb_submit = true;
        settings.ctdb_user_id = ripper::ctdb_user_id(ripper::config_dir() / "ctdb-user-id");
    }
    const bool c2 = settings.rip.use_c2 && ripper::drive_has_c2(drive, disc.value().toc.tracks.front().lba);
    if (settings.rip.use_c2 && !c2 && !o.quiet) {
        note("The drive gives no C2 error pointers. The rip uses repeated reads only.");
    }
    dc::cd::DriveSectorReader reader(drive, c2);

    std::mutex print_mutex;
    ripper::RipEvents events;
    if (!o.quiet) {
        events.on_rip_progress = [&](int track, double p) {
            const std::lock_guard lock(print_mutex);
            std::fprintf(stderr, "\rTrack %2d: %3.0f%%", track, p * 100.0);
        };
        events.on_track_ripped = [&](const ripper::TrackResult& t) {
            const std::lock_guard lock(print_mutex);
            std::string state = t.secure() ? "secure" : std::to_string(t.rip.suspicious.size()) + " suspicious sectors";
            if (t.accurate) {
                state += t.accurate->accurate()
                             ? ", accurate (confidence " +
                                   std::to_string(std::max(t.accurate->confidence_v1, t.accurate->confidence_v2)) + ")"
                             : ", not accurate";
            }
            std::array<char, 16> crc{};
            std::snprintf(crc.data(), crc.size(), "%08X", static_cast<unsigned>(t.file_crc32));
            std::fprintf(stderr, "\rTrack %2d: CRC %s, %s\n", t.number, crc.data(), state.c_str());
        };
    }
    std::signal(SIGINT, on_interrupt);
    auto report = ripper::rip_album(reader, disc.value(), album, settings, accuraterip, events, &g_cancel, ctdb);
    if (!report.ok()) {
        note("\ndeckcast-ripper-cli: " + report.error().message);
        return 1;
    }
    if (report.value().ctdb_found && !o.quiet) {
        for (const auto& t : report.value().tracks) {
            if (t.ctdb && t.ctdb->checked) {
                note("Track " + std::to_string(t.number) + ": CTDB " +
                     (t.ctdb->accurate() ? "accurate (confidence " + std::to_string(t.ctdb->confidence) + ")"
                                         : std::string("not accurate")));
            }
        }
    }
    if (report.value().ctdb_repair && !o.quiet) {
        const auto& r = *report.value().ctdb_repair;
        note(r.repaired ? "CTDB repair: " + std::to_string(r.words) + " words in " + std::to_string(r.sectors.size()) +
                              " sectors repaired"
                        : "CTDB repair: not done, " + r.error);
    }
    if (o.ctdb_submit) {
        submit_to_ctdb(*http, report.value(), o.quiet);
    }
    bool cdg_ok = true;
    if (disc.value().cdg && settings.write_cdg) {
        ripper::DriveRawReader raw(drive);
        std::function<void(int, double)> cdg_progress;
        if (!o.quiet) {
            cdg_progress = [](int track, double p) {
                std::fprintf(stderr, "\rCD+G track %2d: %3.0f%%", track, p * 100.0);
            };
        }
        auto cdg = ripper::rip_cdg_files(raw, disc.value(), report.value(), settings, cdg_progress, &g_cancel);
        if (!cdg.ok()) {
            note("\nCD+G: " + cdg.error().message);
            cdg_ok = false;
        } else {
            for (const auto& t : cdg.value().tracks) {
                std::printf("%s\n", t.file.string().c_str());
            }
            if (cdg.value().dropped() > 0) {
                note("\nCD+G: " + std::to_string(cdg.value().dropped()) + " graphics packs could not be read");
                cdg_ok = false;
            }
        }
    }
    for (const auto& t : report.value().tracks) {
        std::printf("%s\n", t.output.string().c_str());
        if (!t.encode_error.empty()) {
            note("Track " + std::to_string(t.number) + ": " + t.encode_error);
        }
    }
    if (!report.value().log.empty()) {
        std::printf("%s\n", report.value().log.string().c_str());
    }
    bool library_ok = true;
    if (o.database) {
        library_ok = add_to_library(*o.database, disc.value(), album, settings, report.value(), o.quiet);
    }
    return report.value().ok() && library_ok && cdg_ok ? 0 : 2;
}

}  // namespace

/// Parses the command line and runs the command.
int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    auto options = ripper::cli::parse_options(args);
    if (!options.ok()) {
        note("deckcast-ripper-cli: " + options.error().message);
        note("Run 'deckcast-ripper-cli help' for the options.");
        return 1;
    }
    switch (options.value().command) {
        case ripper::cli::Command::help: std::printf("%s", ripper::cli::usage().c_str()); return 0;
        case ripper::cli::Command::version: std::printf("%s", dc::format_about(ripper::about_info()).c_str()); return 0;
        case ripper::cli::Command::licenses:
            std::printf("%s", dc::format_notices(ripper::about_info()).c_str());
            return 0;
        case ripper::cli::Command::list_drives:
            for (const auto& d : dc::cd::list_cd_drives()) {
                std::printf("%s\n", d.c_str());
            }
            return 0;
        case ripper::cli::Command::info:
        case ripper::cli::Command::offset:
        case ripper::cli::Command::rip: return run(options.value());
    }
    return 1;
}
