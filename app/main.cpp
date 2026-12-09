// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 The DeckCast authors

// deckcast-ripper: the window program of DeckCast Ripper.
// This first version opens the main window and shows the CD drives that the system has.
// The rip controls come with the main window milestone.

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <utility>

#include <deckcast/cd/drive.hpp>
#include <deckcast/ripper/version.hpp>
#include <deckcast/ui/ui.hpp>
#include <deckcast/ui/window.hpp>

namespace {

namespace ui = dc::ui;

/// Gives the text of the drive notice: the drive names, or why there are none.
std::pair<std::string, std::string> drive_text() {
    const auto drives = dc::cd::list_cd_drives();
    if (drives.empty()) {
        return {"No CD drive found",
                "Connect a drive. On Linux, your user needs read access to /dev/sr*, usually through the cdrom "
                "or optical group."};
    }
    std::string names;
    for (const auto& name : drives) {
        names += names.empty() ? name : ", " + name;
    }
    return {drives.size() == 1 ? "1 CD drive found" : std::to_string(drives.size()) + " CD drives found", names};
}

}  // namespace

/// Prints the version for --version, or opens the main window and runs the event loop.
int main(int argc, char** argv) {
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--version") == 0) {
            std::printf("%s\n", std::string(dc::ripper::program_name()).c_str());
            return 0;
        }
    }

    auto created = ui::App::create();
    if (!created.ok()) {
        std::fprintf(stderr, "deckcast-ripper: %s\n", created.error().message.c_str());
        return 1;
    }
    auto app = std::move(created).value();
    auto opened = app->open_window({std::string(dc::ripper::program_name()), {1100, 720}, {640, 400}},
                                   ui::Theme::make(ui::Product::ripper, ui::Mode::light));
    if (!opened.ok()) {
        std::fprintf(stderr, "deckcast-ripper: %s\n", opened.error().message.c_str());
        return 1;
    }
    ui::Window& window = *opened.value();

    auto& page = window.root().set_content(std::make_unique<ui::Stack>(ui::Axis::vertical, 16.0f));
    page.set_padding(ui::Insets::all(24)).set_align(ui::Align::stretch);
    page.emplace<ui::Label>("DeckCast Ripper", ui::TextRole::display);
    page.emplace<ui::Label>("Rip. Tag. Mix. Sing. Cast.", ui::TextRole::caption);
    auto [title, detail] = drive_text();
    page.emplace<ui::Notice>(ui::NoticeKind::info, std::move(title), std::move(detail));

    window.set_on_key([&](const ui::KeyEvent& e) {
        if (e.type == ui::KeyType::down && e.key == ui::Key::escape) {
            window.close();
        }
    });
    return app->run();
}
