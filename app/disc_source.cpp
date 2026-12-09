// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "disc_source.hpp"

#include <deckcast/cd/drive.hpp>
#include <deckcast/net/http.hpp>
#include <deckcast/net/musicbrainz.hpp>
#include <deckcast/ripper/demo_disc.hpp>
#include <deckcast/ripper/version.hpp>

namespace dc::ripper::app {

namespace {

/// Rips the album, then the .cdg files of a CD+G disc. A failure of the .cdg files does not fail
/// the rip: the report keeps the error.
Result<RipReport> rip_album_and_cdg(cd::SectorReader& reader, RawSectorReader& raw, const LoadedDisc& disc,
                                    const AlbumMetadata& album, const RipSettings& settings, const RipEvents& events,
                                    const std::atomic<bool>* cancel) {
    auto report = rip_album(reader, disc.disc, album, settings, disc.accuraterip, events, cancel, disc.ctdb);
    if (!report.ok() || !disc.disc.cdg || !settings.write_cdg) {
        return report;
    }
    auto cdg = rip_cdg_files(raw, disc.disc, report.value(), settings, events.on_cdg_progress, cancel);
    if (cdg.ok()) {
        report.value().cdg = std::move(cdg).value();
    } else {
        report.value().cdg_error = cdg.error().message;
    }
    return report;
}

/// The CD drives of the system, with MusicBrainz and AccurateRip over libcurl.
class DriveSource final : public DiscSource {
public:
    /// Lists the drives.
    std::vector<std::string> drives() override { return cd::list_cd_drives(); }

    /// Opens the drive, reads the disc, then asks MusicBrainz and AccurateRip.
    Result<LoadedDisc> load(const std::string& drive, bool online) override {
        auto opened = cd::Drive::open(drive);
        if (!opened.ok()) {
            return opened.error();
        }
        auto disc = read_disc(opened.value());
        if (!disc.ok()) {
            return disc.error();
        }
        LoadedDisc loaded;
        loaded.disc = std::move(disc).value();
        loaded.c2 = drive_has_c2(opened.value(), loaded.disc.toc.tracks.front().lba);
        if (!loaded.disc.gaps_scanned) {
            loaded.notes.push_back(loaded.disc.scan_note);
        }
        if (!online || loaded.disc.toc.audio_tracks().empty()) {
            return loaded;  // A disc with no audio is in none of the databases.
        }
        net::CurlClientOptions http_options;
        http_options.user_agent = std::string(user_agent());
        auto http = net::make_curl_client(http_options);
        net::MusicBrainzOptions mb_options;
        mb_options.user_agent = http_options.user_agent;
        net::MusicBrainzClient mb(*http, mb_options);
        if (auto found = mb.lookup_disc(to_disc_toc(loaded.disc.toc)); found.ok()) {
            loaded.releases = std::move(found).value();
        } else {
            loaded.notes.push_back("MusicBrainz: " + found.error().message);
        }
        if (auto ctdb = fetch_ctdb(*http, loaded.disc.toc); ctdb.ok()) {
            loaded.ctdb = std::move(ctdb).value();
        } else {
            loaded.notes.push_back("CTDB: " + ctdb.error().message);
        }
        if (auto ar = fetch_accuraterip(*http, loaded.disc.accuraterip); ar.ok()) {
            loaded.accuraterip = std::move(ar).value();
        } else {
            loaded.notes.push_back("AccurateRip: " + ar.error().message);
        }
        return loaded;
    }

    /// Opens the drive again and rips with it.
    Result<RipReport> rip(const std::string& drive, const LoadedDisc& disc, const AlbumMetadata& album,
                          const RipSettings& settings, const RipEvents& events,
                          const std::atomic<bool>* cancel) override {
        auto opened = cd::Drive::open(drive);
        if (!opened.ok()) {
            return opened.error();
        }
        cd::DriveSectorReader reader(opened.value(), disc.c2 && settings.rip.use_c2);
        DriveRawReader raw(opened.value());
        return rip_album_and_cdg(reader, raw, disc, album, settings, events, cancel);
    }

    /// Opens the drive again and rips the image.
    Result<ImageReport> rip_image(const std::string& drive, const LoadedDisc& disc, const AlbumMetadata& album,
                                  const ImageSettings& settings, const std::function<void(double)>& progress,
                                  const std::atomic<bool>* cancel) override {
        auto opened = cd::Drive::open(drive);
        if (!opened.ok()) {
            return opened.error();
        }
        DriveRawReader raw(opened.value());
        return ripper::rip_image(raw, disc.disc, album, settings, progress, cancel);
    }

    /// Opens the tray.
    Result<void> eject(const std::string& drive) override {
        auto opened = cd::Drive::open(drive);
        if (!opened.ok()) {
            return opened.error();
        }
        return opened.value().eject(true);
    }
};

/// The demo disc in a demo drive.
class DemoSource final : public DiscSource {
public:
    /// Keeps the delay of each read.
    explicit DemoSource(int delay_us) : delay_us_(delay_us) {}

    /// Gives one demo drive.
    std::vector<std::string> drives() override { return {"Demo drive"}; }

    /// Gives the demo disc. The demo has no AccurateRip data.
    Result<LoadedDisc> load(const std::string& /*drive*/, bool /*online*/) override {
        LoadedDisc loaded;
        loaded.disc = demo_disc_info();
        loaded.c2 = true;
        return loaded;
    }

    /// Rips the demo disc.
    Result<RipReport> rip(const std::string& /*drive*/, const LoadedDisc& disc, const AlbumMetadata& album,
                          const RipSettings& settings, const RipEvents& events,
                          const std::atomic<bool>* cancel) override {
        DemoSectorReader reader(delay_us_);
        return rip_album_and_cdg(reader, reader, disc, album, settings, events, cancel);
    }

    /// Rips an image of the demo disc.
    Result<ImageReport> rip_image(const std::string& /*drive*/, const LoadedDisc& disc, const AlbumMetadata& album,
                                  const ImageSettings& settings, const std::function<void(double)>& progress,
                                  const std::atomic<bool>* cancel) override {
        DemoSectorReader reader(delay_us_);
        return ripper::rip_image(reader, disc.disc, album, settings, progress, cancel);
    }

    /// Does nothing.
    Result<void> eject(const std::string& /*drive*/) override { return {}; }

private:
    int delay_us_;
};

}  // namespace

/// Makes the drive source.
std::unique_ptr<DiscSource> make_drive_source() {
    return std::make_unique<DriveSource>();
}

/// Makes the demo source.
std::unique_ptr<DiscSource> make_demo_source(int delay_us) {
    return std::make_unique<DemoSource>(delay_us);
}

}  // namespace dc::ripper::app
