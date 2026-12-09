// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/rip_session.hpp"

#include <deckcast/cd/crc.hpp>
#include <deckcast/cd/mmc.hpp>
#include <deckcast/cd/rip_log.hpp>
#include <deckcast/media/encode_queue.hpp>
#include <deckcast/ripper/cover_art.hpp>
#include <deckcast/ripper/cue_sheet.hpp>
#include <deckcast/ripper/version.hpp>
#include <deckcast/ripper/wav_writer.hpp>

#include <algorithm>
#include <array>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <map>
#include <mutex>
#include <set>
#include <system_error>
#include <utility>

namespace dc::ripper {

namespace {

constexpr std::int64_t kSectorBytes = static_cast<std::int64_t>(cd::sector_bytes);

/// Gives the time now in UTC as "YYYY-MM-DD HH:MM:SS UTC".
std::string utc_now() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#ifdef _WIN32
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    std::array<char, 32> buffer{};
    std::strftime(buffer.data(), buffer.size(), "%Y-%m-%d %H:%M:%S UTC", &tm);
    return buffer.data();
}

/// Writes text to a file, through a temporary file, so that a failure leaves no part-written file.
Result<void> write_text(const std::filesystem::path& file, const std::string& text) {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    auto tmp = file;
    tmp += ".part";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out) {
            std::filesystem::remove(tmp, ec);
            return fail(ErrorCode::io, "Cannot write the file " + file.string());
        }
    }
    std::filesystem::rename(tmp, file, ec);
    if (ec) {
        std::filesystem::remove(tmp, ec);
        return fail(ErrorCode::io, "Cannot write the file " + file.string());
    }
    return {};
}

/// The output file of one track while the rip runs.
struct FileState {
    TrackResult result;
    std::size_t audio_index{0};  ///< The position of the track in the audio tracks.
    std::optional<WavWriter> writer;
    cd::Crc32 crc;
    cd::Crc32SkipZero crc_skip_zero;
    bool finished{false};
};

/// Sends the audio of the disc stream to the files of the plan, and drops audio that is in no file.
class Router {
public:
    /// Takes the files, in disc order.
    explicit Router(std::vector<FileState>& files) : files_(files) {}

    /// Sets the stream position to the start of a sector.
    void seek(std::int32_t lba) { position_ = std::int64_t{lba} * kSectorBytes; }

    /// Writes the bytes at the stream position to the files that hold them, and finishes each file
    /// whose end the position reaches.
    Result<void> write(std::span<const std::uint8_t> data) {
        while (!data.empty()) {
            FileState* target = nullptr;
            std::int64_t limit = position_ + static_cast<std::int64_t>(data.size());
            for (auto& f : files_) {
                const std::int64_t first = std::int64_t{f.result.plan.first} * kSectorBytes;
                const std::int64_t end = std::int64_t{f.result.plan.end} * kSectorBytes;
                if (position_ >= first && position_ < end) {
                    target = &f;
                    limit = std::min(limit, end);
                    break;
                }
                if (first > position_) {
                    limit = std::min(limit, first);
                }
            }
            const auto count = static_cast<std::size_t>(limit - position_);
            const auto part = data.first(count);
            if (target != nullptr) {
                if (auto ok = append(*target, part); !ok.ok()) {
                    return ok;
                }
                if (limit == std::int64_t{target->result.plan.end} * kSectorBytes) {
                    if (auto ok = finish(*target); !ok.ok()) {
                        return ok;
                    }
                }
            }
            position_ = limit;
            data = data.subspan(count);
        }
        return {};
    }

    /// Opens the WAV file of a track when it is not open, and closes it with its CRCs.
    static Result<void> finish(FileState& f) {
        if (f.finished) {
            return {};
        }
        if (!f.writer) {
            auto made = WavWriter::create(f.result.wav);
            if (!made.ok()) {
                return made.error();
            }
            f.writer.emplace(std::move(made).value());
        }
        if (auto ok = f.writer->finish(); !ok.ok()) {
            return ok;
        }
        f.writer.reset();
        f.result.file_crc32 = f.crc.value();
        f.result.file_crc32_skip_zero = f.crc_skip_zero.value();
        f.finished = true;
        return {};
    }

private:
    /// Adds bytes to the file of a track and to its CRCs.
    static Result<void> append(FileState& f, std::span<const std::uint8_t> data) {
        if (!f.writer) {
            auto made = WavWriter::create(f.result.wav);
            if (!made.ok()) {
                return made.error();
            }
            f.writer.emplace(std::move(made).value());
        }
        f.crc.update(data);
        f.crc_skip_zero.update(data);
        return f.writer->write(data);
    }

    std::vector<FileState>& files_;
    std::int64_t position_{0};
};

/// Gives the codec name for the log.
const char* codec_name(const std::optional<media::Codec>& codec) {
    if (!codec) {
        return "WAV";
    }
    switch (*codec) {
        case media::Codec::flac: return "FLAC";
        case media::Codec::alac: return "ALAC";
        case media::Codec::mp3: return "MP3";
        case media::Codec::aac: return "AAC";
        case media::Codec::opus: return "Opus";
        case media::Codec::vorbis: return "Vorbis";
    }
    return "unknown";
}

/// Gives the CTDB lines of the log: the result of each track, or why there is none.
std::string ctdb_log(const std::optional<cd::CtdbData>& ctdb, const RipReport& report) {
    if (!ctdb) {
        return "CTDB: not checked\n";
    }
    if (!ctdb->found) {
        return "CTDB: the disc is not in the database\n";
    }
    if (!report.ctdb_found) {
        return "CTDB: not checked, because the rip does not have all tracks\n";
    }
    std::string out = "CTDB: " + std::to_string(ctdb->entries.size()) + " entries\n";
    for (const auto& t : report.tracks) {
        if (!t.ctdb) {
            continue;
        }
        std::array<char, 16> crc{};
        std::snprintf(crc.data(), crc.size(), "%08X", static_cast<unsigned>(t.ctdb->crc));
        std::string line = "  Track " + std::to_string(t.number) + ": CRC " + crc.data() + ", ";
        if (!t.ctdb->checked) {
            line += "too short to check";
        } else if (t.ctdb->accurate()) {
            line += "accurate (confidence " + std::to_string(t.ctdb->confidence) + " of " +
                    std::to_string(t.ctdb->total) + ")";
            if (t.ctdb->shift != 0) {
                line += " with a shift of " + std::to_string(t.ctdb->shift) + " samples";
            }
        } else {
            line += "not accurate (" + std::to_string(t.ctdb->total) + " rips in the database)";
        }
        out += line + "\n";
    }
    return out;
}

}  // namespace

/// Checks each track.
bool RipReport::ok() const noexcept {
    if (!cdg_error.empty() || (cdg && cdg->dropped() > 0)) {
        return false;
    }
    return std::all_of(tracks.begin(), tracks.end(), [](const TrackResult& t) {
        return t.secure() && t.encoded && (!t.accurate || t.accurate->accurate()) &&
               (!t.ctdb || !t.ctdb->checked || t.ctdb->accurate());
    });
}

/// Plans the files, rips the TOC tracks that the files need in order, queues each encode when its
/// track is ripped, then waits for the encodes and writes the CUE sheet and the log.
Result<RipReport> rip_album(cd::SectorReader& reader, const DiscInfo& disc, const AlbumMetadata& album,
                            const RipSettings& settings, const std::optional<AccurateRipData>& accuraterip,
                            const RipEvents& events, const std::atomic<bool>* cancel,
                            const std::optional<cd::CtdbData>& ctdb) {
    const auto& toc = disc.toc;
    const auto audio = toc.audio_tracks();
    if (audio.empty()) {
        return fail(ErrorCode::invalid_argument, "The disc has no audio track");
    }
    const int track_total = static_cast<int>(audio.size());
    const media::Codec name_codec = settings.codec.value_or(media::Codec::flac);

    // The files of the selected tracks.
    const auto plan = plan_track_files(toc, disc.pregaps, settings.gap_mode);
    std::vector<FileState> files;
    for (std::size_t k = 0; k < plan.size(); ++k) {
        const int number = plan[k].number;
        if (!settings.tracks.empty() &&
            std::find(settings.tracks.begin(), settings.tracks.end(), number) == settings.tracks.end()) {
            continue;
        }
        FileState f;
        f.audio_index = k;
        f.result.number = number;
        f.result.plan = plan[k];
        auto relative =
            media::expand_output_template(settings.name_pattern, track_tags(album, number, track_total), name_codec);
        if (!relative.ok()) {
            return relative.error();
        }
        const auto output = settings.output_dir / relative.value();
        f.result.wav = output;
        f.result.wav.replace_extension(".wav");
        f.result.output = settings.codec ? output : f.result.wav;
        if (!settings.overwrite) {
            for (const auto& p : {f.result.output, f.result.wav}) {
                if (std::filesystem::exists(p)) {
                    return fail(ErrorCode::conflict, "The file exists: " + p.string());
                }
            }
        }
        files.push_back(std::move(f));
    }
    if (files.empty()) {
        return fail(ErrorCode::invalid_argument, "No selected track is an audio track of the disc");
    }

    // The TOC tracks whose sectors the files need. The TOC range of a track ends at the next track,
    // or at the end of the audio for the last audio track.
    std::set<std::size_t> needed;
    for (std::size_t k = 0; k < plan.size(); ++k) {
        const std::size_t index = plan[k].toc_index;
        const std::int32_t first = toc.tracks[index].lba;
        const std::int32_t end =
            k + 1 == plan.size() ? std::min(toc.track_end(index), toc.audio_leadout()) : toc.track_end(index);
        for (const auto& f : files) {
            if (first < f.result.plan.end && f.result.plan.first < end) {
                needed.insert(k);
            }
        }
    }

    // The encode queue. Its callback finds the track of a job from the output file.
    std::map<std::filesystem::path, int> number_of_output;
    for (const auto& f : files) {
        number_of_output[f.result.output] = f.result.number;
    }
    std::mutex encode_mutex;
    std::map<int, std::string> encode_errors;
    media::EncodeQueue queue(settings.encode_threads, [&](const media::JobStatus& status) {
        const auto it = number_of_output.find(status.output);
        if (it == number_of_output.end()) {
            return;
        }
        const bool done = media::is_finished(status.state);
        std::string error;
        if (status.state == media::JobState::failed) {
            error = status.error.empty() ? "The encode failed" : status.error;
        } else if (status.state == media::JobState::cancelled) {
            error = "The encode was cancelled";
        }
        if (done) {
            const std::lock_guard lock(encode_mutex);
            encode_errors[it->second] = error;
        }
        if (events.on_encode) {
            events.on_encode(it->second, status.progress, done, error);
        }
    });

    // The CTDB check needs the audio of all tracks, in order.
    std::optional<cd::CtdbAccumulator> ctdb_sum;
    if (ctdb && ctdb->found && needed.size() == plan.size()) {
        ctdb_sum.emplace(toc);
    }

    Router router(files);
    for (const std::size_t k : needed) {
        const std::size_t toc_index = plan[k].toc_index;
        const int number = plan[k].number;
        router.seek(toc.tracks[toc_index].lba);
        auto progress = [&](double p) {
            if (cancel != nullptr && cancel->load()) {
                return false;
            }
            if (events.on_rip_progress) {
                events.on_rip_progress(number, p);
            }
            return true;
        };
        auto ripped = cd::rip_track(
            reader, toc, toc_index, settings.rip,
            [&](std::span<const std::uint8_t> data) {
                if (ctdb_sum) {
                    ctdb_sum->add(data);
                }
                return router.write(data);
            },
            progress);
        if (!ripped.ok()) {
            return ripped.error();
        }
        // The file of this TOC track is complete now: its end is in the TOC range of the track.
        for (auto& f : files) {
            if (f.audio_index != k) {
                continue;
            }
            if (auto ok = Router::finish(f); !ok.ok()) {
                return ok.error();
            }
            f.result.rip = ripped.value();
            if (accuraterip && accuraterip->found) {
                f.result.accurate = cd::match_accuraterip(accuraterip->entries, disc.accuraterip, k,
                                                          f.result.rip.accuraterip_v1, f.result.rip.accuraterip_v2);
            }
            if (settings.codec) {
                media::EncodeJob job;
                job.input = f.result.wav;
                job.output = f.result.output;
                job.overwrite = settings.overwrite;
                job.options.codec = *settings.codec;
                job.options.compression_level = settings.compression_level;
                job.options.bit_rate = settings.bit_rate;
                job.options.tags = track_tags(album, f.result.number, track_total);
                queue.submit(std::move(job));
            } else {
                f.result.encoded = true;
            }
            if (events.on_track_ripped) {
                events.on_track_ripped(f.result);
            }
        }
    }
    queue.wait_all();

    RipReport report;
    for (auto& f : files) {
        if (settings.codec) {
            const std::lock_guard lock(encode_mutex);
            const auto it = encode_errors.find(f.result.number);
            f.result.encode_error = it == encode_errors.end() ? "The encode did not run" : it->second;
            f.result.encoded = f.result.encode_error.empty();
            if (f.result.encoded && !settings.keep_wav) {
                std::error_code ignored;
                std::filesystem::remove(f.result.wav, ignored);
            }
        }
        report.tracks.push_back(std::move(f.result));
    }

    if (ctdb_sum && ctdb_sum->complete()) {
        report.ctdb_found = true;
        for (const auto& m : ctdb_sum->match(*ctdb)) {
            for (auto& t : report.tracks) {
                if (t.number == m.number) {
                    t.ctdb = m;
                }
            }
        }
    }

    // The CUE sheet and the log go into the folder of the first file, named after the album.
    const auto folder = report.tracks.front().output.parent_path();
    auto stem = media::expand_output_template("{album}", track_tags(album, report.tracks.front().number, track_total),
                                              name_codec);
    const std::string base = stem.ok() ? stem.value().stem().string() : std::string("Rip");

    // The cover: in the tags of each encoded file, and as a file in the folder.
    if (album.cover && !album.cover->data.empty()) {
        if (settings.codec) {
            for (const auto& t : report.tracks) {
                if (!t.encoded || !t.encode_error.empty()) {
                    continue;
                }
                if (auto ok = embed_cover(t.output, *album.cover); !ok.ok() && report.cover_error.empty()) {
                    report.cover_error = ok.error().message;
                }
            }
        }
        if (auto file = write_cover_file(folder, *album.cover, settings.overwrite); file.ok()) {
            report.cover = file.value();
        } else if (report.cover_error.empty()) {
            report.cover_error = file.error().message;
        }
    }
    const bool all_tracks = static_cast<int>(report.tracks.size()) == track_total;

    if (settings.write_cue && all_tracks) {
        std::vector<CueTrackFile> cue_files;
        for (const auto& t : report.tracks) {
            CueTrackFile c;
            c.plan = t.plan;
            c.file_name = t.output.lexically_relative(folder).generic_string();
            c.isrc = t.plan.toc_index < toc.tracks.size() && t.plan.number - disc.first_audio_track() >= 0 &&
                             static_cast<std::size_t>(t.plan.number - disc.first_audio_track()) < disc.isrcs.size()
                         ? disc.isrcs[static_cast<std::size_t>(t.plan.number - disc.first_audio_track())]
                         : std::string{};
            c.pre_emphasis = toc.tracks[t.plan.toc_index].pre_emphasis;
            c.copy_permitted = toc.tracks[t.plan.toc_index].copy_permitted;
            cue_files.push_back(std::move(c));
        }
        report.cue = folder / (base + ".cue");
        const auto text = make_cue_sheet(album, cue_files, settings.gap_mode, disc.mcn, std::string(program_name()));
        if (auto ok = write_text(report.cue, text); !ok.ok()) {
            return ok.error();
        }
    }

    cd::RipLog log;
    log.program = std::string(program_name());
    log.date = settings.date.empty() ? utc_now() : settings.date;
    log.artist = album.artist;
    log.album = album.title;
    log.drive = disc.drive;
    log.options = settings.rip;
    log.c2_used = settings.rip.use_c2 && reader.has_c2();
    log.toc = toc;
    log.accuraterip = disc.accuraterip;
    log.accuraterip_found = accuraterip && accuraterip->found;
    for (const auto& t : report.tracks) {
        cd::RipLogTrack lt;
        lt.rip = t.rip;
        // The CRCs of the log cover the audio in the file, so that they can be checked against the file.
        lt.rip.crc32 = t.file_crc32;
        lt.rip.crc32_skip_zero = t.file_crc32_skip_zero;
        lt.accuraterip = t.accurate;
        lt.file = t.output.lexically_relative(folder).generic_string();
        log.tracks.push_back(std::move(lt));
    }
    report.log_text = cd::format_rip_log(log);
    report.log_text += "\nGap handling: " + std::string(to_string(settings.gap_mode)) + "\n";
    report.log_text +=
        std::string("Gaps: ") + (disc.gaps_scanned ? "found from the Q sub-channel" : disc.scan_note) + "\n";
    if (!disc.mcn.empty()) {
        report.log_text += "Catalogue number: " + disc.mcn + "\n";
    }
    report.log_text += "Output format: " + std::string(codec_name(settings.codec)) + "\n";
    report.log_text += ctdb_log(ctdb, report);
    if (!report.cover.empty()) {
        report.log_text += "Cover: " + report.cover.filename().string() + "\n";
    }
    if (!report.cover_error.empty()) {
        report.log_text += "Cover failed: " + report.cover_error + "\n";
    }
    for (const auto& t : report.tracks) {
        if (!t.encode_error.empty()) {
            report.log_text += "Track " + std::to_string(t.number) + " encode failed: " + t.encode_error + "\n";
        }
    }
    if (settings.write_log) {
        report.log = folder / (base + ".log");
        if (auto ok = write_text(report.log, report.log_text); !ok.ok()) {
            return ok.error();
        }
    }
    return report;
}

/// Maps each track of the rip to its .cdg file, then rips the packs of the sectors of its file.
Result<CdgReport> rip_cdg_files(RawSectorReader& reader, const DiscInfo& disc, const RipReport& rip,
                                const RipSettings& settings, const std::function<void(int, double)>& progress,
                                const std::atomic<bool>* cancel) {
    if (!disc.cdg) {
        return fail(ErrorCode::invalid_argument, "The disc has no CD+G graphics");
    }
    if (rip.tracks.empty()) {
        return fail(ErrorCode::invalid_argument, "The rip has no track");
    }
    std::vector<TrackFile> files;
    std::vector<std::filesystem::path> outputs;
    for (const auto& t : rip.tracks) {
        files.push_back(t.plan);
        outputs.push_back(cdg_file_for(t.output));
    }
    CdgSettings cdg;
    cdg.overwrite = settings.overwrite;
    std::function<void(std::size_t, double)> each;
    if (progress) {
        each = [&](std::size_t f, double p) { progress(files[f].number, p); };
    }
    return rip_cdg(reader, disc.toc, *disc.cdg, files, outputs, cdg, each, cancel);
}

/// Expands the folder part of the name pattern, then adds the album title (or the disc kind and a
/// TOC number) as the name.
Result<std::filesystem::path> image_path(const RipSettings& settings, const AlbumMetadata& album,
                                         const DiscInfo& disc) {
    AlbumMetadata named = album;
    if (named.title.empty()) {
        std::uint32_t id = 2166136261U;  // FNV-1a of the track starts and the lead-out.
        auto mix = [&id](std::int32_t v) {
            for (int b = 0; b < 4; ++b) {
                id = (id ^ ((static_cast<std::uint32_t>(v) >> (8 * b)) & 0xFFU)) * 16777619U;
            }
        };
        for (const auto& t : disc.toc.tracks) {
            mix(t.lba);
        }
        mix(disc.toc.leadout);
        std::array<char, 16> hex{};
        std::snprintf(hex.data(), hex.size(), "%08X", static_cast<unsigned>(id));
        named.title = disc.kind() + " " + hex.data();
    }
    const int first = disc.toc.tracks.empty() ? 1 : disc.toc.tracks.front().number;
    const auto tags = track_tags(named, first, static_cast<int>(disc.toc.tracks.size()));
    const auto pattern = std::filesystem::path(settings.name_pattern).parent_path();
    std::filesystem::path folder = settings.output_dir;
    if (!pattern.empty()) {
        auto expanded = media::expand_output_template(pattern.generic_string() + "/x", tags, media::Codec::flac);
        if (!expanded.ok()) {
            return expanded.error();
        }
        folder /= expanded.value().parent_path();
    }
    auto name = media::expand_output_template("{album}", tags, media::Codec::flac);
    if (!name.ok()) {
        return name.error();
    }
    return folder / (name.value().stem().string() + ".bin");
}

}  // namespace dc::ripper
