// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/ripper/user_dirs.hpp"

#include <deckcast/base/path.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <system_error>

namespace dc::ripper {

namespace {

/// Gives an environment variable as a path, or an empty path.
std::filesystem::path env_path(const char* name) {
#ifdef _WIN32
    // The wide form keeps names that are not in the code page of the system.
    const std::wstring wide_name(name, name + std::strlen(name));
    wchar_t* buffer = nullptr;
    std::size_t size = 0;
    if (_wdupenv_s(&buffer, &size, wide_name.c_str()) != 0 || buffer == nullptr) {
        return {};
    }
    std::filesystem::path value(buffer);
    std::free(buffer);
    return value;
#else
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0' ? path_from_utf8(value) : std::filesystem::path{};
#endif
}

/// Tells if a text is an identifier of 32 hexadecimal digits.
bool valid_id(const std::string& id) {
    return id.size() == 32 &&
           std::all_of(id.begin(), id.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)) != 0; });
}

}  // namespace

/// Uses USERPROFILE on Windows and HOME on other systems.
std::filesystem::path home_dir() {
#ifdef _WIN32
    return env_path("USERPROFILE");
#else
    return env_path("HOME");
#endif
}

/// Uses the folder of each system for program settings.
std::filesystem::path config_dir() {
#if defined(_WIN32)
    return env_path("APPDATA") / "DeckCast Ripper";
#elif defined(__APPLE__)
    return home_dir() / "Library" / "Application Support" / "DeckCast Ripper";
#else
    auto base = env_path("XDG_CONFIG_HOME");
    if (base.empty()) {
        base = home_dir() / ".config";
    }
    return base / "deckcast-ripper";
#endif
}

/// Puts the list into the settings folder.
std::filesystem::path drive_offsets_file() {
    return config_dir() / "DriveOffsets.bin";
}

/// Reads the identifier, or makes and writes a new one.
std::string ctdb_user_id(const std::filesystem::path& file) {
    {
        std::ifstream in(file);
        std::string id;
        if (in >> id && valid_id(id)) {
            return id;
        }
    }
    static constexpr std::string_view kHex = "0123456789abcdef";
    std::random_device device;
    std::uniform_int_distribution<std::size_t> pick(0, 15);
    std::string id;
    while (id.size() < 32) {
        id += kHex[pick(device)];
    }
    std::error_code ec;
    if (file.has_parent_path()) {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    std::ofstream out(file, std::ios::trunc);
    out << id << "\n";
    return id;
}

}  // namespace dc::ripper
