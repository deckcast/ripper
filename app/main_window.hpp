// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

#pragma once

/// @file
/// The main window of DeckCast Ripper: the drive, the album fields, the track table, the rip
/// settings, the Rip button and the progress. The disc reads and the rip run on a worker thread;
/// their results come back to the UI thread through the post function.

#include <deckcast/ripper/album.hpp>
#include <deckcast/ripper/rip_session.hpp>
#include <deckcast/ui/ui.hpp>

#include <atomic>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include "app_settings.hpp"
#include "disc_source.hpp"

namespace dc::ripper::app {

/// Runs a function on the UI thread later. Safe to call from all threads.
using Poster = std::function<void(std::function<void()>)>;

/// The widgets and the logic of the main window.
class MainWindow {
public:
    /// The states of the window.
    enum class State {
        idle,     ///< No disc is loaded.
        reading,  ///< The worker reads a disc.
        ready,    ///< A disc is loaded. The user can rip it.
        ripping,  ///< The worker rips the disc.
    };

    /// Builds the widgets into the root, and reads the disc in the first drive.
    MainWindow(ui::Root& root, Poster post, std::unique_ptr<DiscSource> source, AppSettings settings,
               std::filesystem::path settings_path);

    /// Stops the worker and saves the settings.
    ~MainWindow();

    MainWindow(const MainWindow&) = delete;
    MainWindow& operator=(const MainWindow&) = delete;

    /// Reads the disc in the selected drive again.
    void read_disc();

    /// Rips the disc with the settings of the window.
    void start_rip();

    /// Stops the rip at the next block.
    void cancel();

    /// Waits until the worker stops. The screenshot mode and the tests use it.
    void wait_for_worker();

    /// Gives the state.
    [[nodiscard]] State state() const noexcept { return state_; }

    /// Gives the album data, with the edits of the user.
    [[nodiscard]] const AlbumMetadata& album() const noexcept { return album_; }

    /// Gives the report of the last rip, if there is one.
    [[nodiscard]] const std::optional<RipReport>& last_report() const noexcept { return report_; }

    /// Shows a rip in progress with made-up values, for the screenshot of the documentation.
    void show_sample_progress();

private:
    class TrackModel;

    /// Makes the widgets.
    void build();
    /// Runs a job on the worker thread. The previous job must be finished.
    void run_worker(std::function<void()> job);
    /// Shows the disc that the worker read, or the error.
    void apply_loaded(Result<LoadedDisc> loaded);
    /// Uses the release at an index of the release list, or CD-TEXT for the last item.
    void choose_release(std::size_t index);
    /// Puts the album data into the fields.
    void show_album();
    /// Makes the rows of the track table again.
    void update_rows();
    /// Shows the selected track in the track fields.
    void show_selected_track();
    /// Enables the buttons that fit the state.
    void set_state(State state);
    /// Shows a message above the table.
    void show_notice(ui::NoticeKind kind, const std::string& title, const std::string& detail);
    /// Shows the result of a rip.
    void apply_report(Result<RipReport> report);
    /// Makes the rip settings from the controls, or gives an error for a bad value.
    [[nodiscard]] Result<RipSettings> rip_settings();
    /// Gives the selected drive, or an empty string.
    [[nodiscard]] std::string selected_drive() const;
    /// Asks for a layout and a repaint.
    void relayout();

    ui::Root& root_;
    Poster post_;
    std::unique_ptr<DiscSource> source_;
    AppSettings settings_;
    std::filesystem::path settings_path_;

    State state_{State::idle};
    std::thread worker_;
    std::atomic<bool> cancel_{false};
    std::vector<std::string> drives_;
    std::optional<LoadedDisc> loaded_;
    AlbumMetadata album_;
    std::optional<RipReport> report_;
    std::map<int, std::string> track_status_;  ///< The status text of each track during and after a rip.
    std::map<int, std::string> track_crc_;     ///< The copy CRC of each ripped track.
    int ripped_tracks_{0};
    int rip_track_count_{0};

    std::shared_ptr<TrackModel> model_;
    ui::Dropdown* drive_list_{nullptr};
    ui::Button* read_button_{nullptr};
    ui::Button* eject_button_{nullptr};
    std::vector<ui::Notice*> notices_;
    ui::TextField* artist_{nullptr};
    ui::TextField* title_{nullptr};
    ui::TextField* date_{nullptr};
    ui::TextField* genre_{nullptr};
    ui::Dropdown* release_list_{nullptr};
    ui::Table* table_{nullptr};
    ui::TextField* track_title_{nullptr};
    ui::TextField* track_artist_{nullptr};
    ui::SegmentedControl* format_{nullptr};
    ui::Dropdown* gaps_{nullptr};
    ui::TextField* offset_{nullptr};
    ui::TextField* output_dir_{nullptr};
    ui::Button* rip_button_{nullptr};
    ui::Button* cancel_button_{nullptr};
    ui::ProgressBar* progress_{nullptr};
    ui::Label* progress_text_{nullptr};
    ui::StatusBar* status_{nullptr};
};

}  // namespace dc::ripper::app
