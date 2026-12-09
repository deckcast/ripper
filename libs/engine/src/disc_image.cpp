// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/disc_image.hpp"

#include <deckcast/cd/cdg.hpp>
#include <deckcast/formats/cue.hpp>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <system_error>

namespace dc::ripper {

namespace {

/// The sync pattern at the start of each data sector.
constexpr std::uint8_t kSync[12] = {0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00};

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

/// Gives "mm:ss:ff" for sectors.
std::string msf(std::int32_t sectors) {
    return formats::format_msf(static_cast<std::uint32_t>(std::max(sectors, 0)));
}

/// Gives the indexes in Toc::tracks of the tracks of the first session.
std::vector<std::size_t> first_session(const cd::Toc& toc) {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < toc.tracks.size(); ++i) {
        if (toc.tracks[i].session == toc.tracks.front().session) {
            out.push_back(i);
        }
    }
    return out;
}

/// The reads of one sector: each different content and how many reads gave it.
struct SectorVotes {
    std::vector<std::vector<std::uint8_t>> contents;  ///< Each different raw sector (with the sub-channel).
    std::vector<int> counts;                          ///< The reads of each content.
    int reads{0};                                     ///< All reads that gave data.
    bool resolved{false};                             ///< True when a content has enough equal reads.

    /// Adds one read. Only the 2352 bytes of the sector are compared: the sub-channel can differ
    /// between reads of the same sector on some drives.
    void add(std::span<const std::uint8_t> raw, int min_reads) {
        ++reads;
        for (std::size_t i = 0; i < contents.size(); ++i) {
            if (std::memcmp(contents[i].data(), raw.data(), cd::sector_bytes) == 0) {
                if (++counts[i] >= min_reads) {
                    resolved = true;
                }
                return;
            }
        }
        contents.emplace_back(raw.begin(), raw.end());
        counts.push_back(1);
        resolved = resolved || min_reads <= 1;
    }

    /// Gives the content with the most reads, or nullptr when no read gave data.
    [[nodiscard]] const std::vector<std::uint8_t>* best() const {
        if (contents.empty()) {
            return nullptr;
        }
        const auto at = std::max_element(counts.begin(), counts.end()) - counts.begin();
        return &contents[static_cast<std::size_t>(at)];
    }
};

/// Removes the part files of a failed rip.
void remove_parts(const std::vector<std::filesystem::path>& parts) {
    std::error_code ec;
    for (const auto& p : parts) {
        std::filesystem::remove(p, ec);
    }
}

}  // namespace

/// Names the CUE track types of raw sectors.
const char* cue_track_type(ImageTrackMode mode) noexcept {
    switch (mode) {
        case ImageTrackMode::audio: return "AUDIO";
        case ImageTrackMode::mode1: return "MODE1/2352";
        case ImageTrackMode::mode2: return "MODE2/2352";
    }
    return "AUDIO";
}

/// Reads the mode byte (byte 15) after a good sync pattern.
ImageTrackMode data_sector_mode(std::span<const std::uint8_t> sector) noexcept {
    if (sector.size() < 16 || std::memcmp(sector.data(), kSync, sizeof kSync) != 0) {
        return ImageTrackMode::mode1;
    }
    return sector[15] == 2 ? ImageTrackMode::mode2 : ImageTrackMode::mode1;
}

/// Writes the disc lines, then one FILE with a TRACK for each track of the first session.
std::string make_image_cue_sheet(const DiscInfo& disc, const AlbumMetadata& album,
                                 const std::vector<ImageTrackMode>& modes, const std::string& bin_name) {
    std::string out;
    if (disc.toc.disc_type == cd::DiscType::cd_i || disc.toc.disc_type == cd::DiscType::cd_rom_xa) {
        line(out, std::string("REM DISCTYPE ") + quoted(cd::to_string(disc.toc.disc_type)));
    }
    if (!album.disc_id.empty()) {
        line(out, "REM MUSICBRAINZ_DISCID " + album.disc_id);
    }
    if (!disc.mcn.empty()) {
        line(out, "CATALOG " + disc.mcn);
    }
    if (!album.artist.empty()) {
        line(out, "PERFORMER " + quoted(album.artist));
    }
    if (!album.title.empty()) {
        line(out, "TITLE " + quoted(album.title));
    }
    line(out, "FILE " + quoted(bin_name) + " BINARY");
    const auto tracks = first_session(disc.toc);
    if (tracks.empty()) {
        return out;
    }
    const std::int32_t start = disc.toc.tracks[tracks.front()].lba;
    std::size_t audio_index = 0;
    for (std::size_t k = 0; k < tracks.size(); ++k) {
        const auto& t = disc.toc.tracks[tracks[k]];
        const auto mode = k < modes.size() ? modes[k] : (t.audio ? ImageTrackMode::audio : ImageTrackMode::mode1);
        char number[8];
        std::snprintf(number, sizeof number, "%02d", t.number);
        line(out, std::string("  TRACK ") + number + " " + cue_track_type(mode));
        std::int32_t pregap = 0;
        if (t.audio) {
            if (const auto* m = album.track(t.number); m != nullptr) {
                if (!m->title.empty()) {
                    line(out, "    TITLE " + quoted(m->title));
                }
                if (!m->artist.empty()) {
                    line(out, "    PERFORMER " + quoted(m->artist));
                }
            }
            if (audio_index < disc.isrcs.size() && !disc.isrcs[audio_index].empty()) {
                line(out, "    ISRC " + disc.isrcs[audio_index]);
            }
            if (t.copy_permitted || t.pre_emphasis) {
                line(out, std::string("    FLAGS") + (t.copy_permitted ? " DCP" : "") + (t.pre_emphasis ? " PRE" : ""));
            }
            if (k > 0 && audio_index < disc.pregaps.size()) {
                pregap = std::clamp(disc.pregaps[audio_index], 0, t.lba - start);
            }
            ++audio_index;
        }
        if (pregap > 0) {
            line(out, "    INDEX 00 " + msf(t.lba - pregap - start));
        }
        line(out, "    INDEX 01 " + msf(t.lba - start));
    }
    return out;
}

/// Reads each block of sectors until each sector has enough equal reads, then writes the best read
/// of each sector to the BIN file and its sub-channel, in channel form, to the SUB file.
Result<ImageReport> rip_image(RawSectorReader& reader, const DiscInfo& disc, const AlbumMetadata& album,
                              const ImageSettings& settings, const std::function<void(double)>& progress,
                              const std::atomic<bool>* cancel) {
    const auto& toc = disc.toc;
    if (!toc.valid()) {
        return fail(ErrorCode::invalid_argument, "The TOC of the disc is not valid");
    }
    if (settings.bin.empty()) {
        return fail(ErrorCode::invalid_argument, "The image has no file name");
    }
    const auto tracks = first_session(toc);
    ImageReport report;
    report.bin = settings.bin;
    report.cue = settings.bin;
    report.cue.replace_extension(".cue");
    if (settings.write_sub) {
        report.sub = settings.bin;
        report.sub.replace_extension(".sub");
    }
    report.first = toc.tracks[tracks.front()].lba;
    const std::int32_t end = toc.track_end(tracks.back());
    report.sectors = end - report.first;
    report.later_sessions_left_out = tracks.size() < toc.tracks.size();
    if (report.sectors <= 0) {
        return fail(ErrorCode::invalid_argument, "The first session has no sectors");
    }
    for (const auto& p : {report.bin, report.cue, report.sub}) {
        if (!p.empty() && !settings.overwrite && std::filesystem::exists(p)) {
            return fail(ErrorCode::conflict, "The file exists: " + p.string());
        }
    }

    std::error_code ec;
    if (report.bin.has_parent_path()) {
        std::filesystem::create_directories(report.bin.parent_path(), ec);
    }
    auto bin_part = report.bin;
    bin_part += ".part";
    auto sub_part = report.sub;
    if (!sub_part.empty()) {
        sub_part += ".part";
    }
    const std::vector<std::filesystem::path> parts{bin_part, sub_part};
    std::ofstream bin(bin_part, std::ios::binary | std::ios::trunc);
    std::ofstream sub;
    if (!sub_part.empty()) {
        sub.open(sub_part, std::ios::binary | std::ios::trunc);
    }
    if (!bin || (!sub_part.empty() && !sub)) {
        remove_parts(parts);
        return fail(ErrorCode::io, "Cannot write the file " + report.bin.string());
    }

    report.modes.resize(tracks.size(), ImageTrackMode::audio);
    const auto mode = settings.write_sub ? cd::SubchannelMode::raw : cd::SubchannelMode::none;
    const std::size_t raw_bytes = raw_sector_size(mode);
    const int min_reads = std::max(settings.min_equal_reads, 1);
    const int max_reads = std::max(settings.max_reads, min_reads);
    const std::uint32_t block = std::max<std::uint32_t>(settings.block_sectors, 1);
    std::vector<std::uint8_t> buffer(std::size_t{block} * raw_bytes);
    std::vector<std::uint8_t> zeros(raw_bytes, 0);
    std::vector<std::uint8_t> channels(kSubchannelBytes);

    for (std::int32_t lba = report.first; lba < end; lba += static_cast<std::int32_t>(block)) {
        if (cancel != nullptr && cancel->load()) {
            bin.close();
            sub.close();
            remove_parts(parts);
            return fail(ErrorCode::conflict, "The rip was cancelled");
        }
        const auto count =
            static_cast<std::uint32_t>(std::min<std::int32_t>(static_cast<std::int32_t>(block), end - lba));
        std::vector<SectorVotes> votes(count);
        for (int pass = 0; pass < max_reads; ++pass) {
            // The range from the first to the last sector that needs more reads.
            std::uint32_t first = count;
            std::uint32_t last = 0;
            for (std::uint32_t i = 0; i < count; ++i) {
                if (!votes[i].resolved) {
                    first = std::min(first, i);
                    last = i;
                }
            }
            if (first == count) {
                break;
            }
            if (pass > 0 && settings.defeat_cache) {
                reader.defeat_raw_cache(lba + static_cast<std::int32_t>(first), end);
            }
            const std::uint32_t n = last - first + 1;
            const std::span<std::uint8_t> out(buffer.data(), std::size_t{n} * raw_bytes);
            if (reader.read_raw(lba + static_cast<std::int32_t>(first), n, mode, out).ok()) {
                for (std::uint32_t i = first; i <= last; ++i) {
                    if (!votes[i].resolved) {
                        votes[i].add(out.subspan(std::size_t{i - first} * raw_bytes, raw_bytes), min_reads);
                    }
                }
                continue;
            }
            // The range read failed: read each sector alone.
            for (std::uint32_t i = first; i <= last; ++i) {
                if (votes[i].resolved) {
                    continue;
                }
                const std::span<std::uint8_t> one(buffer.data(), raw_bytes);
                if (reader.read_raw(lba + static_cast<std::int32_t>(i), 1, mode, one).ok()) {
                    votes[i].add(one, min_reads);
                }
            }
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::int32_t s = lba + static_cast<std::int32_t>(i);
            const auto& v = votes[i];
            report.extra_reads += std::max(v.reads - min_reads, 0);
            const auto* best = v.best();
            if (best == nullptr) {
                report.unreadable.push_back(s);
            } else if (!v.resolved) {
                report.suspicious.push_back(s);
            }
            const std::uint8_t* raw = best != nullptr ? best->data() : zeros.data();
            bin.write(reinterpret_cast<const char*>(raw), static_cast<std::streamsize>(cd::sector_bytes));
            if (sub.is_open()) {
                cd::symbols_to_channels(std::span<const std::uint8_t>(raw + cd::sector_bytes, kSubchannelBytes),
                                        channels);
                sub.write(reinterpret_cast<const char*>(channels.data()),
                          static_cast<std::streamsize>(channels.size()));
            }
            // The mode of a data track comes from its first sector.
            for (std::size_t k = 0; k < tracks.size(); ++k) {
                const auto& t = toc.tracks[tracks[k]];
                if (!t.audio && t.lba == s) {
                    report.modes[k] = best != nullptr ? data_sector_mode(*best) : ImageTrackMode::mode1;
                }
            }
        }
        if (progress) {
            progress(static_cast<double>(lba + static_cast<std::int32_t>(count) - report.first) /
                     static_cast<double>(report.sectors));
        }
    }
    bin.close();
    sub.close();
    if (!bin || (sub_part.empty() ? false : !sub)) {
        remove_parts(parts);
        return fail(ErrorCode::io, "Cannot write the file " + report.bin.string());
    }

    report.cue_text = make_image_cue_sheet(disc, album, report.modes, report.bin.filename().string());
    {
        auto cue_part = report.cue;
        cue_part += ".part";
        std::ofstream cue(cue_part, std::ios::binary | std::ios::trunc);
        cue.write(report.cue_text.data(), static_cast<std::streamsize>(report.cue_text.size()));
        cue.close();
        if (!cue) {
            remove_parts({bin_part, sub_part, cue_part});
            return fail(ErrorCode::io, "Cannot write the file " + report.cue.string());
        }
        std::filesystem::rename(cue_part, report.cue, ec);
    }
    std::filesystem::rename(bin_part, report.bin, ec);
    if (!ec && !sub_part.empty()) {
        std::filesystem::rename(sub_part, report.sub, ec);
    }
    if (ec) {
        return fail(ErrorCode::io, "Cannot rename the image files: " + ec.message());
    }
    return report;
}

}  // namespace dc::ripper
