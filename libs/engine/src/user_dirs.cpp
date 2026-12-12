// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "deckcast/dub/user_dirs.hpp"

#include <deckcast/base/path.hpp>
#include <deckcast/base/types.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <random>
#include <string_view>
#include <system_error>

namespace dc::dub {

namespace {

/// Gives an environment variable as a path, or an empty path.
std::filesystem::path env_path(const char* name) {
#ifdef _WIN32
    // The wide form keeps names that are not in the code page of the system.
    const std::wstring wide_name(name, name + std::strlen(name));
    wchar_t* buffer = nullptr;
    usize size = 0;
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

/// Gives the settings folder of a program: the folder with the title name on Windows and macOS, and
/// the folder with the lower-case name on other systems.
std::filesystem::path settings_dir(std::string_view title_name, std::string_view lower_name) {
#if defined(_WIN32)
    (void)lower_name;
    return env_path("APPDATA") / std::string(title_name);
#elif defined(__APPLE__)
    (void)lower_name;
    return home_dir() / "Library" / "Application Support" / std::string(title_name);
#else
    (void)title_name;
    auto base = env_path("XDG_CONFIG_HOME");
    if (base.empty()) {
        base = home_dir() / ".config";
    }
    return base / std::string(lower_name);
#endif
}

/// Uses the folder of each system for program settings. Dub had the name Ripper before. When the Dub
/// folder is not there and the Ripper folder is there, it moves the Ripper folder to the Dub name, so
/// the settings stay. When the move fails, it gives the Ripper folder.
std::filesystem::path config_dir() {
    auto dir = settings_dir("DeckCast Dub", "deckcast-dub");
    std::error_code ec;
    if (std::filesystem::exists(dir, ec)) {
        return dir;
    }
    auto legacy = settings_dir("DeckCast Ripper", "deckcast-ripper");
    if (!std::filesystem::is_directory(legacy, ec)) {
        return dir;
    }
    std::filesystem::rename(legacy, dir, ec);
    return ec ? legacy : dir;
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
    std::uniform_int_distribution<usize> pick(0, 15);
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

}  // namespace dc::dub
