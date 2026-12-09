// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include "app_settings.hpp"

#include <deckcast/base/path.hpp>
#include <deckcast/base/settings.hpp>

#include <cstdlib>
#include <cstring>
#include <string>
#include <system_error>

namespace dc::ripper::app {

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

/// Gives the home folder of the user.
std::filesystem::path home_dir() {
#ifdef _WIN32
    return env_path("USERPROFILE");
#else
    return env_path("HOME");
#endif
}

}  // namespace

/// Uses the folder of each system for program settings.
std::filesystem::path settings_file() {
#if defined(_WIN32)
    return env_path("APPDATA") / "DeckCast Ripper" / "settings.json";
#elif defined(__APPLE__)
    return home_dir() / "Library" / "Application Support" / "DeckCast Ripper" / "settings.json";
#else
    auto base = env_path("XDG_CONFIG_HOME");
    if (base.empty()) {
        base = home_dir() / ".config";
    }
    return base / "deckcast-ripper" / "settings.json";
#endif
}

/// Uses the Music folder in the home folder, or the home folder when there is none.
std::filesystem::path default_music_dir() {
    const auto home = home_dir();
    std::error_code ec;
    if (std::filesystem::is_directory(home / "Music", ec)) {
        return home / "Music";
    }
    return home.empty() ? std::filesystem::current_path(ec) : home;
}

/// Reads each value, with the default for a missing or bad value.
AppSettings load_settings(const std::filesystem::path& file) {
    AppSettings s;
    s.output_dir = default_music_dir();
    auto loaded = Settings::load(file);
    if (!loaded.ok()) {
        return s;
    }
    const auto& v = loaded.value();
    const auto dir = v.get_string("output_dir", "");
    if (!dir.empty()) {
        s.output_dir = path_from_utf8(dir);
    }
    const auto format = v.get_int("format", 0);
    if (format >= 0 && format <= static_cast<std::int64_t>(OutputFormat::opus)) {
        s.format = static_cast<OutputFormat>(format);
    }
    if (const auto mode = parse_gap_mode(v.get_string("gap_mode", "previous"))) {
        s.gap_mode = *mode;
    }
    const auto offset = v.get_int("read_offset", 0);
    if (offset >= -5880 && offset <= 5880) {
        s.read_offset = static_cast<int>(offset);
    }
    s.online = v.get_bool("online", true);
    s.add_to_library = v.get_bool("add_to_library", true);
    s.disc_image = v.get_bool("disc_image", false);
    return s;
}

/// Writes each value.
void save_settings(const AppSettings& settings, const std::filesystem::path& file) {
    Settings v;
    v.set("output_dir", path_to_utf8(settings.output_dir));
    v.set("format", static_cast<int>(settings.format));
    switch (settings.gap_mode) {
        case GapMode::append_to_previous: v.set("gap_mode", "previous"); break;
        case GapMode::leave_out: v.set("gap_mode", "leave-out"); break;
        case GapMode::append_to_next: v.set("gap_mode", "next"); break;
    }
    v.set("read_offset", settings.read_offset);
    v.set("online", settings.online);
    v.set("add_to_library", settings.add_to_library);
    v.set("disc_image", settings.disc_image);
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    (void)v.save(file);
}

}  // namespace dc::ripper::app
