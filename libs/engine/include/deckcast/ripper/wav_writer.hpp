// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// Writes CD audio (44.1 kHz, 16-bit, stereo) to a WAV file while a rip runs, without the whole
/// track in memory.

#include <deckcast/base/result.hpp>

#include <array>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <span>

namespace dc::ripper {

/// Writes one WAV file of CD audio. It writes to "<file>.part" and gives the file its name only in
/// finish(), so a rip that stops leaves no file that looks complete.
class WavWriter {
public:
    /// Makes the folders of the file, opens "<file>.part" and writes the header. It fails with io when
    /// the file cannot be made.
    [[nodiscard]] static Result<WavWriter> create(const std::filesystem::path& file);

    /// Removes the part file when finish() did not succeed.
    ~WavWriter();
    /// Takes the open file of another writer.
    WavWriter(WavWriter&& other) noexcept;
    /// Abandons the file of this writer and takes the open file of another writer.
    WavWriter& operator=(WavWriter&& other) noexcept;
    WavWriter(const WavWriter&) = delete;
    WavWriter& operator=(const WavWriter&) = delete;

    /// Adds audio bytes: 16-bit little-endian stereo samples, as the CD gives them. It fails with io
    /// for a write error, and with invalid_argument when the file would become larger than 4 GiB.
    [[nodiscard]] Result<void> write(std::span<const std::uint8_t> audio);

    /// Writes the sizes into the header, closes the file and gives it its name. A file with the same
    /// name is replaced. An odd number of bytes or a part of a sample frame gives invalid_argument.
    [[nodiscard]] Result<void> finish();

    /// Gives the number of audio bytes so far.
    [[nodiscard]] std::uint64_t bytes() const noexcept { return bytes_; }

    /// Gives the final name of the file.
    [[nodiscard]] const std::filesystem::path& path() const noexcept { return file_; }

private:
    /// Takes an open part file.
    WavWriter(std::filesystem::path file, std::FILE* handle) : file_(std::move(file)), handle_(handle) {}

    /// Closes the part file and removes it.
    void abandon() noexcept;

    std::filesystem::path file_;
    std::FILE* handle_{nullptr};
    std::uint64_t bytes_{0};
};

/// Makes the 44-byte header of a WAV file of CD audio with data_bytes of audio.
[[nodiscard]] std::array<std::uint8_t, 44> cd_wav_header(std::uint32_t data_bytes) noexcept;

}  // namespace dc::ripper
