// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/wav_writer.hpp"

#include <cstring>
#include <limits>
#include <system_error>
#include <utility>

namespace dc::ripper {

namespace {

/// The sample frame of CD audio: 2 channels of 2 bytes.
constexpr std::uint32_t kFrameBytes = 4;

/// Gives the name of the part file.
std::filesystem::path part_path(const std::filesystem::path& file) {
    auto part = file;
    part += ".part";
    return part;
}

/// Puts a 16-bit value in little-endian order.
void put16(std::uint8_t* out, std::uint16_t value) noexcept {
    out[0] = static_cast<std::uint8_t>(value & 0xFFU);
    out[1] = static_cast<std::uint8_t>(value >> 8U);
}

/// Puts a 32-bit value in little-endian order.
void put32(std::uint8_t* out, std::uint32_t value) noexcept {
    for (int i = 0; i < 4; ++i) {
        out[i] = static_cast<std::uint8_t>((value >> (8U * static_cast<unsigned>(i))) & 0xFFU);
    }
}

/// Opens a file for binary writing, with a UTF-8 path on all systems.
std::FILE* open_for_write(const std::filesystem::path& file) {
#ifdef _WIN32
    std::FILE* handle = nullptr;
    return _wfopen_s(&handle, file.c_str(), L"wb") == 0 ? handle : nullptr;
#else
    return std::fopen(file.c_str(), "wb");
#endif
}

}  // namespace

/// Fills the RIFF, fmt and data chunk headers for 44100 Hz, 2 channels, 16 bits.
std::array<std::uint8_t, 44> cd_wav_header(std::uint32_t data_bytes) noexcept {
    std::array<std::uint8_t, 44> h{};
    std::memcpy(h.data(), "RIFF", 4);
    put32(h.data() + 4, 36U + data_bytes);
    std::memcpy(h.data() + 8, "WAVEfmt ", 8);
    put32(h.data() + 16, 16);           // The size of the fmt chunk.
    put16(h.data() + 20, 1);            // PCM.
    put16(h.data() + 22, 2);            // Channels.
    put32(h.data() + 24, 44100);        // Sample rate.
    put32(h.data() + 28, 44100 * 4);    // Bytes per second.
    put16(h.data() + 32, kFrameBytes);  // Block align.
    put16(h.data() + 34, 16);           // Bits per sample.
    std::memcpy(h.data() + 36, "data", 4);
    put32(h.data() + 40, data_bytes);
    return h;
}

/// Makes the folders, opens the part file and writes a header with a data size of 0.
Result<WavWriter> WavWriter::create(const std::filesystem::path& file) {
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
        if (ec) {
            return fail(ErrorCode::io, "Cannot make the folder " + file.parent_path().string() + ": " + ec.message());
        }
    }
    std::FILE* handle = open_for_write(part_path(file));
    if (handle == nullptr) {
        return fail(ErrorCode::io, "Cannot make the file " + part_path(file).string());
    }
    // A large buffer: the rip gives blocks of about 37 kB.
    std::setvbuf(handle, nullptr, _IOFBF, std::size_t{1} << 20U);
    WavWriter writer(file, handle);
    const auto header = cd_wav_header(0);
    if (std::fwrite(header.data(), 1, header.size(), handle) != header.size()) {
        return fail(ErrorCode::io, "Cannot write the file " + part_path(file).string());
    }
    return writer;
}

/// Removes the part file when the writer was not finished.
WavWriter::~WavWriter() {
    abandon();
}

/// Takes the file of the other writer.
WavWriter::WavWriter(WavWriter&& other) noexcept
    : file_(std::move(other.file_)), handle_(std::exchange(other.handle_, nullptr)), bytes_(other.bytes_) {}

/// Abandons this file and takes the file of the other writer.
WavWriter& WavWriter::operator=(WavWriter&& other) noexcept {
    if (this != &other) {
        this->abandon();
        file_ = std::move(other.file_);
        handle_ = std::exchange(other.handle_, nullptr);
        bytes_ = other.bytes_;
    }
    return *this;
}

/// Writes the bytes after the header.
Result<void> WavWriter::write(std::span<const std::uint8_t> audio) {
    if (handle_ == nullptr) {
        return fail(ErrorCode::invalid_argument, "The WAV file is closed");
    }
    if (bytes_ + audio.size() > std::numeric_limits<std::uint32_t>::max() - 36U) {
        return fail(ErrorCode::invalid_argument, "A WAV file cannot be larger than 4 GiB");
    }
    if (!audio.empty() && std::fwrite(audio.data(), 1, audio.size(), handle_) != audio.size()) {
        return fail(ErrorCode::io, "Cannot write the file " + part_path(file_).string());
    }
    bytes_ += audio.size();
    return {};
}

/// Writes the header again with the sizes, and renames the part file.
Result<void> WavWriter::finish() {
    if (handle_ == nullptr) {
        return fail(ErrorCode::invalid_argument, "The WAV file is closed");
    }
    if (bytes_ % kFrameBytes != 0) {
        return fail(ErrorCode::invalid_argument, "The audio does not end at a whole sample frame");
    }
    const auto header = cd_wav_header(static_cast<std::uint32_t>(bytes_));
    const bool written =
        std::fseek(handle_, 0, SEEK_SET) == 0 && std::fwrite(header.data(), 1, header.size(), handle_) == header.size();
    const bool closed = std::fclose(std::exchange(handle_, nullptr)) == 0;
    const auto part = part_path(file_);
    if (!written || !closed) {
        std::error_code ignored;
        std::filesystem::remove(part, ignored);
        return fail(ErrorCode::io, "Cannot write the file " + part.string());
    }
    std::error_code ec;
    std::filesystem::rename(part, file_, ec);
    if (ec) {
        std::filesystem::remove(part, ec);
        return fail(ErrorCode::io, "Cannot rename the file to " + file_.string());
    }
    return {};
}

/// Closes and removes the part file, when it is open.
void WavWriter::abandon() noexcept {
    if (handle_ != nullptr) {
        std::fclose(std::exchange(handle_, nullptr));
        std::error_code ignored;
        std::filesystem::remove(part_path(file_), ignored);
    }
}

}  // namespace dc::ripper
