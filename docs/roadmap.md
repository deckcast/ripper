# Roadmap

## Milestone 1: rip a CD to tagged FLAC, verified

| Step | Contents | State |
| --- | --- | --- |
| 1 | Project set-up: the core submodule, the presets, CI with caches and benchmarks | Done |
| 2 | Rip engine: drive, TOC, CD-TEXT, disc IDs, MusicBrainz, gap scan, secure rip with the three gap modes, WAV, CUE sheet, rip log, AccurateRip match, FLAC encode with tags | Done |
| 3 | Command-line program, for tests on real drives | Done |
| 4 | Main window: drive list, album fields, track table, progress, Rip button | Next |

## Later milestones

- Read offset detection from AccurateRip, and a drive database.
- WAV tools and a WAV editor.
- CD writing, CD-RW erase and Copy CD (core has the writer).
- macOS drive access (in core).
