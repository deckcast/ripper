// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/karaoke.hpp"

#include <algorithm>
#include <cstring>
#include <fstream>
#include <system_error>

namespace dc::ripper {

namespace {

/// The sectors of each read command.
constexpr std::uint32_t kReadSectors = 26;

/// The sectors after a pack that hold its delayed symbols: 7 packs, rounded up.
constexpr std::int32_t kDelaySectors = 2;

/// The places of the samples: at most this many audio tracks.
constexpr std::size_t kSampleTracks = 3;

/// Reads the sub-channel of count sectors from lba into sub, 96 bytes each. The audio is not kept.
Result<void> read_subchannel(RawSectorReader& reader, cd::SubchannelMode mode, std::int32_t lba, std::uint32_t count,
                             std::span<std::uint8_t> sub) {
    const std::size_t raw = raw_sector_size(mode);
    std::vector<std::uint8_t> buffer(std::size_t{kReadSectors} * raw);
    for (std::uint32_t done = 0; done < count;) {
        const std::uint32_t n = std::min(kReadSectors, count - done);
        const std::span<std::uint8_t> out(buffer.data(), std::size_t{n} * raw);
        if (auto read = reader.read_raw(lba + static_cast<std::int32_t>(done), n, mode, out); !read.ok()) {
            return read.error();
        }
        for (std::uint32_t i = 0; i < n; ++i) {
            std::memcpy(sub.data() + std::size_t{done + i} * kSubchannelBytes,
                        out.data() + std::size_t{i} * raw + cd::sector_bytes, kSubchannelBytes);
        }
        done += n;
    }
    return {};
}

/// Gives pack p of the packs (24 bytes).
std::span<std::uint8_t> pack_at(std::vector<std::uint8_t>& packs, std::size_t p) {
    return std::span<std::uint8_t>(packs).subspan(p * cd::cdg_pack_bytes, cd::cdg_pack_bytes);
}

/// Writes bytes to a file through a part file.
Result<void> write_file(const std::filesystem::path& file, std::span<const std::uint8_t> bytes) {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    auto part = file;
    part += ".part";
    {
        std::ofstream out(part, std::ios::binary | std::ios::trunc);
        out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        out.close();
        if (!out) {
            std::filesystem::remove(part, ec);
            return fail(ErrorCode::io, "Cannot write the file " + file.string());
        }
    }
    std::filesystem::rename(part, file, ec);
    if (ec) {
        std::filesystem::remove(part, ec);
        return fail(ErrorCode::io, "Cannot write the file " + file.string());
    }
    return {};
}

}  // namespace

/// Adds the dropped packs of the tracks.
std::int64_t CdgReport::dropped() const noexcept {
    std::int64_t n = 0;
    for (const auto& t : tracks) {
        n += t.dropped;
    }
    return n;
}

/// Changes the extension to .cdg.
std::filesystem::path cdg_file_for(const std::filesystem::path& audio) {
    auto out = audio;
    out.replace_extension(".cdg");
    return out;
}

/// Reads a sample in up to three audio tracks, 15 seconds after the start (or in the middle of a
/// short track), first with the raw sub-channel and then with the R to W data.
std::optional<CdgFormat> detect_cdg(RawSectorReader& reader, const cd::Toc& toc, std::int32_t sample_sectors) {
    const auto audio = toc.audio_tracks();
    for (const auto mode : {cd::SubchannelMode::raw, cd::SubchannelMode::rw}) {
        bool read_ok = false;
        for (std::size_t k = 0; k < audio.size() && k < kSampleTracks; ++k) {
            const auto index = audio[k];
            const std::int32_t length = toc.track_sectors(index);
            const std::int32_t count = std::min(sample_sectors, length);
            if (count <= 0) {
                continue;
            }
            const std::int32_t lba =
                toc.tracks[index].lba + std::min(15 * cd::sectors_per_second, (length - count) / 2);
            std::vector<std::uint8_t> sub(static_cast<std::size_t>(count) * kSubchannelBytes);
            if (!read_subchannel(reader, mode, lba, static_cast<std::uint32_t>(count), sub).ok()) {
                break;  // The drive cannot read this sub-channel mode.
            }
            read_ok = true;
            if (auto found = cd::detect_rw_layout(sub); found) {
                return CdgFormat{mode, found->layout, found->cdg_packs};
            }
        }
        if (read_ok) {
            return std::nullopt;  // The drive reads the sub-channel, and it has no CD+G.
        }
    }
    return std::nullopt;
}

/// For each track file: reads the sub-channel of its sectors and 2 more, decodes the packs, reads
/// again the sectors of each pack with bad parity, and writes the packs of the file.
Result<CdgReport> rip_cdg(RawSectorReader& reader, const cd::Toc& toc, const CdgFormat& format,
                          std::span<const TrackFile> files, std::span<const std::filesystem::path> outputs,
                          const CdgSettings& settings, const std::function<void(std::size_t, double)>& progress,
                          const std::atomic<bool>* cancel) {
    if (outputs.size() != files.size()) {
        return fail(ErrorCode::invalid_argument, "Each track file needs one .cdg file");
    }
    if (!settings.overwrite) {
        for (const auto& p : outputs) {
            if (std::filesystem::exists(p)) {
                return fail(ErrorCode::conflict, "The file exists: " + p.string());
            }
        }
    }
    const std::int32_t disc_end = toc.leadout;
    CdgReport report;
    for (std::size_t f = 0; f < files.size(); ++f) {
        if (cancel != nullptr && cancel->load()) {
            return fail(ErrorCode::conflict, "The rip was cancelled");
        }
        const auto& file = files[f];
        CdgTrack track;
        track.number = file.number;
        track.file = outputs[f];
        const std::int32_t first = file.first;
        const std::int32_t read_end = std::min(file.end + kDelaySectors, std::max(disc_end, file.end));
        const auto sectors = static_cast<std::uint32_t>(std::max(read_end - first, 0));
        std::vector<std::uint8_t> sub(std::size_t{sectors} * kSubchannelBytes);
        // Read in parts, so that the progress moves and cancel works.
        for (std::uint32_t done = 0; done < sectors;) {
            if (cancel != nullptr && cancel->load()) {
                return fail(ErrorCode::conflict, "The rip was cancelled");
            }
            const std::uint32_t n = std::min<std::uint32_t>(kReadSectors * 8, sectors - done);
            auto part = std::span<std::uint8_t>(sub).subspan(std::size_t{done} * kSubchannelBytes,
                                                             std::size_t{n} * kSubchannelBytes);
            if (auto read =
                    read_subchannel(reader, format.subchannel, first + static_cast<std::int32_t>(done), n, part);
                !read.ok()) {
                return read.error();
            }
            done += n;
            if (progress) {
                progress(f, 0.9 * static_cast<double>(done) / static_cast<double>(sectors));
            }
        }
        auto packs = cd::decode_rw(sub, format.layout);
        const auto pack_count = static_cast<std::size_t>(file.sectors()) * 4;
        packs.resize(pack_count * cd::cdg_pack_bytes);
        // At the end of the disc, the delayed symbols of the last packs are in the lead-out, which
        // has no R to W data. Those packs are zero, and they are not counted as dropped.
        const std::size_t complete =
            std::size_t{sectors} * 4 - std::min<std::size_t>(std::size_t{sectors} * 4, cd::rw_interleave_delay);

        // New reads of the sectors that hold the symbols of each bad pack.
        std::int32_t retried_to = -1;
        for (std::size_t p = 0; p < pack_count; ++p) {
            if (p >= complete || cd::cdg_parity_ok(pack_at(packs, p))) {
                continue;
            }
            const auto s0 = static_cast<std::int32_t>(p / 4);
            const auto s1 = std::min(static_cast<std::int32_t>((p + cd::rw_interleave_delay) / 4),
                                     static_cast<std::int32_t>(sectors) - 1);
            if (s1 <= retried_to) {
                continue;  // These sectors had their new reads already.
            }
            const auto n = static_cast<std::uint32_t>(s1 - s0 + 1);
            std::vector<std::uint8_t> window(std::size_t{n} * kSubchannelBytes);
            bool fixed = false;
            for (int r = 0; r < settings.max_reads && !fixed; ++r) {
                reader.defeat_raw_cache(first + s0, disc_end);
                if (!read_subchannel(reader, format.subchannel, first + s0, n, window).ok()) {
                    continue;
                }
                auto decoded = cd::decode_rw(window, format.layout);
                const std::size_t at = p - std::size_t{static_cast<std::uint32_t>(s0)} * 4;
                if (cd::cdg_parity_ok(pack_at(decoded, at))) {
                    std::memcpy(sub.data() + std::size_t{static_cast<std::uint32_t>(s0)} * kSubchannelBytes,
                                window.data(), window.size());
                    std::memcpy(pack_at(packs, p).data(), pack_at(decoded, at).data(), cd::cdg_pack_bytes);
                    ++track.repaired;
                    fixed = true;
                }
            }
            if (!fixed) {
                retried_to = s1;
            }
        }
        // The new reads can change the symbols of other packs: decode all again, then drop the bad packs.
        if (track.repaired > 0) {
            packs = cd::decode_rw(sub, format.layout);
            packs.resize(pack_count * cd::cdg_pack_bytes);
        }
        for (std::size_t p = 0; p < pack_count; ++p) {
            auto pack = pack_at(packs, p);
            if (!cd::cdg_parity_ok(pack)) {
                std::fill(pack.begin(), pack.end(), std::uint8_t{0});
                track.dropped += p < complete ? 1 : 0;
            } else if (cd::is_cdg_pack(pack)) {
                ++track.cdg_packs;
            }
        }
        track.packs = static_cast<std::int64_t>(pack_count);
        if (auto written = write_file(track.file, packs); !written.ok()) {
            return written.error();
        }
        if (progress) {
            progress(f, 1.0);
        }
        report.tracks.push_back(std::move(track));
    }
    return report;
}

}  // namespace dc::ripper
