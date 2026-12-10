# The window program

`deckcast-ripper` is the window program of Ripper. It uses the `dc_ui` toolkit and the rip engine.

![The main window during a rip of the demo disc](images/main-window-light.png)

## Use

1. When the window opens, choose a database in the dialog **Connect to a database?**, or click **No database** to work with the files only. **Database...** shows the dialog again. See [library.md](library.md#connect-to-a-database).
2. Put an audio CD in the drive. The program reads the disc when it starts. Click **Read disc** after you change the disc.
3. The program gets the album data from MusicBrainz, and the front cover from the Cover Art Archive. The cover is on the right of the track table. When MusicBrainz has more than one release, select the correct release in the list on the right of the album fields. The last item of the list uses the CD-TEXT of the disc.
4. Change the album artist, the album title, the year and the genre if necessary. Select a track in the table to change its title and its artist.
5. Select the format, the gap mode, the read offset of the drive and the output folder. Type the folder, or click **Browse...** to choose it in the folder dialog. When a database is connected, keep **Add to library** on to add the files to its library. See [library.md](library.md).
6. Click **Start ripping**. The Status column shows the progress of each track as a bar and a percentage. **Cancel** stops the rip.

The status bar shows the kind of the disc: Audio CD, CD+G, CD-i, Enhanced CD, Mixed-mode CD or Data CD. For a CD+G disc, the rip also writes a `.cdg` file next to each audio file. Turn on **Disc image** to rip a disc image (BIN, CUE and SUB) in place of track files. For a CD-i disc or a disc with no audio, **Disc image** is always on, and the button is **Rip disc image**. See [discs.md](discs.md).

## About

Click **About** in the header to show the About box. The About box shows the version, the source code URL, the full licence text and the third-party components with their versions, licences and notices. **Copy all notices** puts all the texts on the clipboard. See `external/core/docs/about.md`.

## Status of a track

| Status | Meaning |
| --- | --- |
| Accurate (AR N, CTDB M) | The checksums match. N and M are the numbers of other rips with the same checksum in AccurateRip and in CTDB. Only the databases that have the disc are shown |
| Not accurate (...) | A database has the disc, but no rip in it has this checksum ("no"). The rip can have errors, or the disc is a different pressing |
| Secure | Each sector gave the same data in two or more reads. The disc is not in AccurateRip or CTDB |
| N suspicious | N sectors did not give the same data twice. Read the log |

## Settings

The program keeps the output folder, the format, the gap mode, the read offset, **Disc image** and **Add to library** in `settings.json`:

| System | Folder |
| --- | --- |
| Windows | `%APPDATA%\DeckCast Ripper` |
| macOS | `~/Library/Application Support/DeckCast Ripper` |
| Linux | `$XDG_CONFIG_HOME/deckcast-ripper` (usually `~/.config/deckcast-ripper`) |

## Options

| Option | Effect |
| --- | --- |
| `--demo` | Uses a demo disc in place of the CD drives, and a library in memory for **Shared DeckCast library**. You can try the program without a drive, and your library does not change |
| `--database-dialog` | With `--screenshot`: draws the database dialog in place of the rip |
| `--dark` | Uses the dark theme |
| `--screenshot FILE` | Draws the window with the demo disc during a rip into a PNG file, and stops. It needs no window system |
| `--version` | Writes the version, the source code URL, the licence and the third-party components, and stops |

## Code

| File | Contents |
| --- | --- |
| `app/main.cpp` | The options, the native window and the screenshot mode |
| `app/main_window.cpp` | The widgets, the states (no disc, reading, ready, ripping) and the worker thread |
| `app/disc_source.cpp` | The drives of the system (with MusicBrainz and AccurateRip) and the demo disc |
| `app/app_settings.cpp` | The settings file |

The disc read and the rip run on a worker thread. The worker sends its results to the UI thread with `App::post`. The test `app/tests/main_window_test.cpp` reads and rips the demo disc through the window.
