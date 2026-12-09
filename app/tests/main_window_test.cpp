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

}  // namespace
}  // namespace dc::ripper::app
