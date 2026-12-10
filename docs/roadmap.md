# Roadmap

## Milestone 1: rip a CD to tagged FLAC, verified

| Step | Contents | State |
| --- | --- | --- |
| 1 | Project set-up: the core submodule, the presets, CI with caches and benchmarks | Done |
| 2 | Rip engine: drive, TOC, CD-TEXT, disc IDs, MusicBrainz, gap scan, secure rip with the three gap modes, WAV, CUE sheet, rip log, AccurateRip match, FLAC encode with tags | Done |
| 3 | Command-line program, for tests on real drives | Done |
| 4 | Main window: drive list, album fields, track table with grid lines, progress, Rip button | Done |
| 5 | Shared library: add the ripped files to the shared DeckCast database, record each rip, show the earlier rips of a disc | Done |
| 6 | Optional database: no database by default, the dialog "Connect to a database?" on open, Database... to change or disconnect | Done |
| 7 | CTDB check with the offset search, CD+G `.cdg` files, disc images (BIN, CUE, SUB) for CD-i and data discs | Done |
| 8 | Cover art: the front cover from the Cover Art Archive next to the track table, in the tags of each file and as `cover.jpg` | Done |
| 9 | CTDB repair and submission, the drive offset list and key disc offset detection (engine and command-line program) | Done |

## Later milestones

- Test the rip on real drives (needs hardware), also with CD+G and CD-i discs.
- Test and copy (read each track twice and compare the CRCs).
- CTDB repair, CTDB submission and offset detection in the window program.
- WAV tools and a WAV editor.
- CD writing, CD-RW erase and Copy CD (core has the writer).
- macOS drive access (in core).
