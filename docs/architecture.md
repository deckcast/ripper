# Architecture

Ripper is a C++20 program on DeckCast core. Core is in the `external/core` submodule, and the build adds it with `add_subdirectory`.

## Parts

| Part | Folder | Contents |
| --- | --- | --- |
| Rip engine | `libs/engine` | The target `ripper_engine`, namespace `dc::ripper`. The disc facts, the album data, the gap modes, the rip, the output files and the encode jobs. It has no UI. See [engine.md](engine.md) |
| Command-line program | `cli` | `deckcast-ripper-cli`: rips from the command line. See [cli.md](cli.md) |
| Window program | `app` | `deckcast-ripper`: the main window, with `dc_ui`. See [window.md](window.md) |

The window program and the command-line program use the same engine. Thus the tests of the engine test the rip of both programs.

## Core libraries that Ripper uses

| Library | Use |
| --- | --- |
| `dc_cd` | Drives, TOC, CD-TEXT, disc IDs, secure rip, AccurateRip checksums, rip log, gap scan, disc writing |
| `dc_net` | MusicBrainz, the Cover Art Archive and the AccurateRip database files |
| `dc_media` | The encode queue (FLAC and other formats) |
| `dc_tags` | The tags of the encoded files |
| `dc_formats` | WAV files and CUE sheets |
| `dc_ui` | The windows and the widgets |
| `dc_base` | `Result`, settings, paths, logs and the thread pool |

## Rules

The rules of core apply. See `external/core/docs/architecture.md` and `external/core/docs/contributing.md`. In short:

1. Each function has a `///` summary above it. CI checks this.
2. Functions return `dc::Result<T>` for failures that can occur in normal use.
3. The engine does not use `dc_ui`.
4. Drive access and the rip run on a worker thread, never on the UI thread.
5. Clean-room rule: `deckcast/ripper-re-eac` describes what the program must do. Do not copy code from it or from other rippers.
