// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// An emulated disc for raw reads: sectors with a known content, a sub-channel with CD+G packs, and
/// sectors that read wrong or fail. The image and CD+G tests and benchmarks use it.

#include <deckcast/cd/cdg.hpp>
#include <deckcast/ripper/raw_reader.hpp>

#include <cstring>
#include <map>
#include <vector>

namespace dc::ripper::test {

/// Gives byte i of the emulated sector lba: a pattern that differs for each sector.
inline std::uint8_t sector_byte(std::int32_t lba, std::size_t i) {
    return static_cast<std::uint8_t>((static_cast<std::size_t>(lba) * 7U + i * 13U + (i >> 8U)) & 0xFFU);
}

/// Makes CD+G packs for sectors sectors: each pack is a graphics pack with a counter in its data and
/// good parity, or (each fifth pack) an empty pack of zeros.
inline std::vector<std::uint8_t> make_cdg_packs(std::int32_t sectors) {
    std::vector<std::uint8_t> packs(static_cast<std::size_t>(sectors) * cd::subchannel_sector_bytes, 0);
    for (std::size_t p = 0; p < packs.size() / cd::cdg_pack_bytes; ++p) {
        if (p % 5 == 4) {
            continue;
        }
        auto pack = std::span<std::uint8_t>(packs).subspan(p * cd::cdg_pack_bytes, cd::cdg_pack_bytes);
        pack[0] = cd::cdg_command;
        pack[1] = 6;  // Tile block.
        for (std::size_t i = 4; i < 20; ++i) {
            pack[i] = static_cast<std::uint8_t>((p * 3 + i) & 0x3FU);
        }
        cd::cdg_add_parity(pack);
    }
    return packs;
}

/// An emulated disc for raw reads.
class RawDisc final : public RawSectorReader {
public:
    /// Makes a disc of sectors sectors from LBA 0. The main data of each sector is sector_byte().
    explicit RawDisc(std::int32_t sectors) : sectors_(sectors), sub_(static_cast<std::size_t>(sectors) * 96, 0) {}

    /// Sets the first bytes of a sector, for example a sync pattern and a mode byte.
    void set_header(std::int32_t lba, std::vector<std::uint8_t> header) { headers_[lba] = std::move(header); }

    /// Sets the raw sub-channel of all sectors (96 bytes each). raw reads give it; rw reads give rw.
    void set_subchannel(std::vector<std::uint8_t> raw, std::vector<std::uint8_t> rw = {}) {
        sub_ = std::move(raw);
        rw_ = std::move(rw);
    }

    /// Makes the next times reads of lba give wrong main data.
    void wrong_reads(std::int32_t lba, int times) { wrong_[lba] = times; }

    /// Makes the next times reads of lba give a wrong sub-channel.
    void wrong_subchannel(std::int32_t lba, int times) { wrong_sub_[lba] = times; }

    /// Makes each read that includes lba fail.
    void fail_always(std::int32_t lba) { failing_[lba] = true; }

    /// Makes reads with the raw sub-channel fail, as on a drive that does not support them.
    void refuse_raw_subchannel() { refuse_raw_ = true; }

    /// Gives the number of read commands.
    [[nodiscard]] int reads() const noexcept { return reads_; }

    /// Gives the main data of a sector as it is on the disc.
    [[nodiscard]] std::vector<std::uint8_t> sector(std::int32_t lba) const {
        std::vector<std::uint8_t> out(cd::sector_bytes);
        for (std::size_t i = 0; i < out.size(); ++i) {
            out[i] = sector_byte(lba, i);
        }
        if (auto h = headers_.find(lba); h != headers_.end()) {
            std::memcpy(out.data(), h->second.data(), std::min(h->second.size(), out.size()));
        }
        return out;
    }

    /// Fills the sectors, and applies the wrong reads and the failures.
    Result<void> read_raw(std::int32_t lba, std::uint32_t count, cd::SubchannelMode subchannel,
                          std::span<std::uint8_t> out) override {
        ++reads_;
        if (refuse_raw_ && subchannel == cd::SubchannelMode::raw) {
            return fail(ErrorCode::io, "Invalid field in CDB");
        }
        if (subchannel == cd::SubchannelMode::rw && rw_.empty()) {
            return fail(ErrorCode::io, "Invalid field in CDB");
        }
        const std::size_t size = raw_sector_size(subchannel);
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::int32_t s = lba + static_cast<std::int32_t>(i);
            if (s < 0 || s >= sectors_ || failing_.count(s) != 0) {
                return fail(ErrorCode::io, "Unrecovered read error");
            }
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            const std::int32_t s = lba + static_cast<std::int32_t>(i);
            auto main = sector(s);
            if (auto w = wrong_.find(s); w != wrong_.end() && w->second != 0) {
                main[100] ^= 0x55U;
                main[200] = static_cast<std::uint8_t>(reads_);
                if (w->second > 0) {
                    --w->second;
                }
            }
            std::uint8_t* at = out.data() + std::size_t{i} * size;
            std::memcpy(at, main.data(), main.size());
            if (subchannel != cd::SubchannelMode::none) {
                const auto& source = subchannel == cd::SubchannelMode::rw ? rw_ : sub_;
                std::memcpy(at + cd::sector_bytes, source.data() + static_cast<std::size_t>(s) * 96, 96);
                if (auto w = wrong_sub_.find(s); w != wrong_sub_.end() && w->second != 0) {
                    at[cd::sector_bytes + 30] ^= 0x15U;
                    if (w->second > 0) {
                        --w->second;
                    }
                }
            }
        }
        return {};
    }

private:
    std::int32_t sectors_;
    std::vector<std::uint8_t> sub_;
    std::vector<std::uint8_t> rw_;
    std::map<std::int32_t, std::vector<std::uint8_t>> headers_;
    std::map<std::int32_t, int> wrong_;
    std::map<std::int32_t, int> wrong_sub_;
    std::map<std::int32_t, bool> failing_;
    bool refuse_raw_{false};
    int reads_{0};
};

}  // namespace dc::ripper::test
