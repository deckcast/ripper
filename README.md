# DeckCast Ripper

DeckCast Ripper is the secure audio CD ripper of the DeckCast suite. It reads each sector until the reads agree, corrects the read offset of the drive, and checks the result against AccurateRip. It writes tagged FLAC files, a CUE sheet and a rip log, and adds the tracks to the shared DeckCast library. It runs on Windows, Linux and macOS, and it uses the shared DeckCast core libraries and the `dc_ui` toolkit.

Ripper is free software under the [GNU GPL, version 3 or later](LICENSE).

![The main window](docs/images/main-window-light.png)

For the details, read [docs/](docs/README.md).
