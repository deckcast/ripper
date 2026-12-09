# CTDB, CD+G and disc images

This document tells how Ripper checks a rip against the CUETools database (CTDB), how it keeps the graphics of a CD+G disc, and how it rips a disc image of a CD-i disc or a data disc.

## CTDB

The CUETools database (CTDB) keeps checksums of rips that other users sent. Ripper uses it as a second check, together with AccurateRip.

1. When the disc is read, Ripper sends the TOC of the disc to the CTDB lookup service (`https://db.cue.tools/lookup2.php`). The TOC is the start sector (LBA) of each track, with `-` before a data track, then the lead-out, with `:` between the values. For example `0:15213:32164:46442`.
2. The service gives an entry for each pressing of the disc. Each entry has a checksum for each audio track and a confidence (the number of rips that gave the entry).
3. During the rip, `dc::cd::CtdbAccumulator` in core calculates the CTDB checksum of each track. It keeps only the checksums and 11760 samples at the edges of each track. Thus it needs little memory.
4. After the rip, Ripper compares the checksums with the entries. A track is accurate when an entry has its checksum.

The checksum of a track is the CRC-32 (the zlib form) of the audio bytes of the track. The first 5880 samples (10 sectors) of the disc are not in the checksum of the first track. The last 5880 + r samples of the disc are not in the checksum of the last track. Here r is the audio length in samples modulo 5880.

A different pressing can have its audio at a different offset. Thus Ripper also calculates the checksum of each track with the audio shifted by -5880 to 5880 samples. A sliding CRC makes each shift cost a few operations. Ripper uses shift 0 when an entry matches at shift 0. Otherwise it uses the shift with the most confidence. The log gives the shift.

Notes:

- The check needs all tracks. A rip of some tracks is not checked.
- Ripper does not send rips to CTDB.
- Ripper does not repair a rip with the parity data of CTDB in this version.

## CD+G

A CD+G (karaoke) disc keeps graphics in the R to W sub-channel of the audio tracks. `dc::cd` in core decodes the graphics packs (see `deckcast/cd/cdg.hpp`).

1. When the disc is read, `detect_cdg()` reads 300 sectors with the sub-channel in up to three audio tracks. It tries the raw sub-channel, then the R to W data of the drive. It finds the form of the data from the Reed-Solomon parity of the packs. When it finds CD+G packs, the disc kind is "CD+G".
2. After the audio rip, `rip_cdg_files()` reads the sub-channel of the sectors of each track file again. It writes a `.cdg` file with the same name as the audio file, for example `01 Song.flac` and `01 Song.cdg`. This is the form of MP3+G and FLAC+G files.
3. A pack with bad parity gets up to 4 new reads. When the new reads do not repair it, the pack becomes zero (a pack with no command), and the report counts it.

The `.cdg` file covers the same sectors as the audio file in each gap mode. Thus the graphics stay in time with the audio.

## Disc images

Ripper rips a disc image when the disc has no audio track, when the disc is a CD-i disc, or when you ask for an image (**Disc image** in the window, `--image` in the command-line program). The TOC of the disc tells if it is a CD-i disc (point A0h of the full TOC).

An image has these files:

| File | Contents |
| --- | --- |
| `.bin` | Each sector of the first session as 2352 raw bytes: audio, mode 1 or mode 2 data |
| `.cue` | A CUE sheet with one `FILE ... BINARY` line and a `TRACK` for each track: `AUDIO`, `MODE1/2352` or `MODE2/2352`. A CD-i disc gets `REM DISCTYPE "CD-i"` |
| `.sub` | The sub-channel of each sector: 96 bytes, 12 bytes for each channel P to W. Turn it off with `--no-sub` |

The image rip reads each block of sectors two times and compares the reads. A sector with different reads gets more reads, up to the maximum. The report gives the sectors that did not get two equal reads, and the sectors that no read gave. The image has zeros for those sectors.

Notes:

- The image has the first session only. The second session of an enhanced CD is not in the image.
- The audio in an image does not have the read offset correction.
- The image name is the album title, in the folder of the name pattern. A disc with no album data gets the disc kind and a number from its TOC, for example `CD-i 1A2B3C4D.bin`.

## Tests

These parts were tested with emulated discs only, because no real CD+G or CD-i disc and drive were available. Core tests the CTDB checksums against a slow CRC of each window, and with the answer format of the live service (see `docs/modules/cd.md` in core).

## Sources

The implementation follows public descriptions. No code was copied.

- CTDB: the lookup and the checksum were found in the public source code of CUETools (https://github.com/gchudov/cuetools.net, GPL 2.0 or later) and of Rip Rip Hooray! and cdtoc by Blobfolio (WTFPL), read for the method only, and checked with the live lookup service.
- CD+G and the disc type: see the Sources of `docs/modules/cd.md` in core.
