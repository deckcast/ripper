// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#include <gtest/gtest.h>

#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <system_error>

#include "main_window.hpp"

namespace dc::ripper::app {
namespace {

/// A queue of posted functions that the test runs on its own thread, as the event loop does.
class PostQueue {
public:
    /// Gives the post function of the queue.
    Poster poster() {
        return [this](std::function<void()> fn) {
            const std::lock_guard lock(mutex_);
            queue_.push_back(std::move(fn));
        };
    }

    /// Runs the posted functions until the queue is empty.
    void drain() {
        for (;;) {
            std::function<void()> fn;
            {
                const std::lock_guard lock(mutex_);
                if (queue_.empty()) {
                    return;
                }
                fn = std::move(queue_.front());
                queue_.pop_front();
            }
            fn();
        }
    }

private:
    std::mutex mutex_;
    std::deque<std::function<void()>> queue_;
};

/// Checks the whole flow with the demo disc: the read, the album from CD-TEXT, and a rip to WAV files.
TEST(MainWindow, ReadsAndRipsTheDemoDisc) {
    const auto dir = std::filesystem::temp_directory_path() / "ripper_test_main_window";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    ui::Root root(ui::Theme::make(ui::Product::ripper, ui::Mode::light));
    PostQueue posts;
    AppSettings settings;
    settings.output_dir = dir;
    settings.format = OutputFormat::wav;
    settings.online = false;
    MainWindow window(root, posts.poster(), make_demo_source(0), settings, {});
    root.layout({1280, 800});
    window.wait_for_worker();
    posts.drain();
    ASSERT_EQ(window.state(), MainWindow::State::ready);
    EXPECT_EQ(window.album().title, "Rip. Tag. Mix. Sing. Cast.");
    EXPECT_EQ(window.album().tracks.size(), 8U);

    window.start_rip();
    EXPECT_EQ(window.state(), MainWindow::State::ripping);
    window.wait_for_worker();
    posts.drain();
    EXPECT_EQ(window.state(), MainWindow::State::ready);
    ASSERT_TRUE(window.last_report().has_value());
    EXPECT_TRUE(window.last_report()->ok());
    ASSERT_EQ(window.last_report()->tracks.size(), 8U);
    for (const auto& t : window.last_report()->tracks) {
        EXPECT_TRUE(std::filesystem::exists(t.output)) << t.output;
    }
    EXPECT_TRUE(std::filesystem::exists(window.last_report()->cue));
    std::filesystem::remove_all(dir, ec);
}

/// Checks that a rip adds the tracks to the library, and that a second read of the disc tells about the rip.
TEST(MainWindow, AddsTheRipToTheLibrary) {
    const auto dir = std::filesystem::temp_directory_path() / "ripper_test_main_window_library";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    ui::Root root(ui::Theme::make(ui::Product::ripper, ui::Mode::light));
    PostQueue posts;
    AppSettings settings;
    settings.output_dir = dir;
    settings.format = OutputFormat::flac;
    settings.online = false;
    MainWindow window(root, posts.poster(), make_demo_source(0), settings, {}, memory_catalog);
    root.layout({1280, 800});
    window.wait_for_worker();
    posts.drain();
    ASSERT_EQ(window.state(), MainWindow::State::ready);
    EXPECT_TRUE(window.database_name().empty());
    window.connect_database(memory_catalog);
    window.wait_for_database();
    posts.drain();
    EXPECT_EQ(window.database_name(), "SQLite");
    EXPECT_TRUE(window.earlier_rips().empty());

    window.start_rip();
    window.wait_for_worker();
    posts.drain();
    ASSERT_TRUE(window.last_report().has_value());
    ASSERT_TRUE(window.last_library().has_value());
    EXPECT_TRUE(window.last_library()->ok) << window.last_library()->text;
    EXPECT_EQ(window.last_library()->text, "Library: 8 new and 0 updated tracks in SQLite.");

    window.read_disc();
    window.wait_for_worker();
    posts.drain();
    EXPECT_EQ(window.earlier_rips().rfind("Last rip: ", 0), 0U) << window.earlier_rips();
    EXPECT_NE(window.earlier_rips().find("8 tracks, no problems."), std::string::npos) << window.earlier_rips();
    std::filesystem::remove_all(dir, ec);
}

/// Checks that the window does not touch a library when it has none or the user turns it off.
TEST(MainWindow, SkipsTheLibraryWhenOff) {
    const auto dir = std::filesystem::temp_directory_path() / "ripper_test_main_window_no_library";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    ui::Root root(ui::Theme::make(ui::Product::ripper, ui::Mode::light));
    PostQueue posts;
    AppSettings settings;
    settings.output_dir = dir;
    settings.format = OutputFormat::wav;
    settings.online = false;
    settings.add_to_library = false;
    MainWindow window(root, posts.poster(), make_demo_source(0), settings, {}, memory_catalog);
    root.layout({1280, 800});
    window.wait_for_worker();
    posts.drain();
    window.connect_database(memory_catalog);
    window.wait_for_database();
    posts.drain();
    window.start_rip();
    window.wait_for_worker();
    posts.drain();
    ASSERT_TRUE(window.last_report().has_value());
    EXPECT_FALSE(window.last_library().has_value());
    std::filesystem::remove_all(dir, ec);
}

/// Checks that the window starts with no database, rips to files only, and says so in the status bar.
TEST(MainWindow, WorksWithoutADatabase) {
    const auto dir = std::filesystem::temp_directory_path() / "ripper_test_main_window_files_only";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    ui::Root root(ui::Theme::make(ui::Product::ripper, ui::Mode::light));
    PostQueue posts;
    AppSettings settings;
    settings.output_dir = dir;
    settings.format = OutputFormat::wav;
    settings.online = false;
    MainWindow window(root, posts.poster(), make_demo_source(0), settings, {});
    root.layout({1280, 800});
    window.wait_for_worker();
    posts.drain();
    EXPECT_TRUE(window.database_name().empty());
    EXPECT_NE(window.status_right().find("No database"), std::string::npos) << window.status_right();
    window.start_rip();
    window.wait_for_worker();
    posts.drain();
    ASSERT_TRUE(window.last_report().has_value());
    EXPECT_TRUE(window.last_report()->ok());
    EXPECT_FALSE(window.last_library().has_value());
    std::filesystem::remove_all(dir, ec);
}

/// Checks a connect to a database file, a failed connect that keeps the old database, and a disconnect.
TEST(MainWindow, ConnectsAndDisconnects) {
    const auto dir = std::filesystem::temp_directory_path() / "ripper_test_main_window_connect";
    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
    std::filesystem::create_directories(dir, ec);
    const auto file = dir / "studio.sqlite";
    {
        db::Config config;
        config.file = file;
        ASSERT_TRUE(RipCatalog::open(db::Connection::open(config).value()).ok());
    }
    ui::Root root(ui::Theme::make(ui::Product::ripper, ui::Mode::light));
    PostQueue posts;
    AppSettings settings;
    settings.output_dir = dir;
    settings.online = false;
    MainWindow window(root, posts.poster(), make_demo_source(0), settings, {});
    root.layout({1280, 800});
    window.wait_for_worker();
    posts.drain();

    window.connect_database([file] { return file_catalog(file); });
    window.wait_for_database();
    posts.drain();
    EXPECT_EQ(window.database_name(), "studio.sqlite");
    EXPECT_NE(window.status_right().find("Database: studio.sqlite"), std::string::npos) << window.status_right();

    window.connect_database([dir] { return file_catalog(dir / "missing.sqlite"); });
    window.wait_for_database();
    posts.drain();
    EXPECT_EQ(window.database_name(), "studio.sqlite");

    window.show_database_dialog();
    window.disconnect_database();

    window.set_output_folder(dir / "Rips");
    window.choose_output_folder();
    root.layout({1280, 800});
    EXPECT_TRUE(window.database_name().empty());
    EXPECT_NE(window.status_right().find("No database"), std::string::npos) << window.status_right();
    std::filesystem::remove_all(dir, ec);
}

}  // namespace
}  // namespace dc::ripper::app
