# The rip engine

The rip engine is the library `ripper_engine` in `libs/engine`, namespace `dc::ripper`. It has no UI. The window program and the command-line program use it on a worker thread.

## Contents

| Header | Contents |
| --- | --- |
| `deckcast/ripper/disc.hpp` | `DiscInfo`, `read_disc`, `identify_disc` and `to_disc_toc`: the TOC, CD-TEXT, pregaps, ISRCs, catalogue number and disc IDs |
| `deckcast/ripper/album.hpp` | `AlbumMetadata`, `TrackMetadata`, `album_from_cd_text`, `album_from_release`, `empty_album` and `track_tags` |
| `deckcast/ripper/accuraterip_db.hpp` | `AccurateRipData` and `fetch_accuraterip` |
| `deckcast/ripper/cover_art.hpp` | `fetch_cover_art`, `embed_cover`, `write_cover_file` and `image_mime_type`: the front cover from the Cover Art Archive |
| `deckcast/ripper/ctdb.hpp` | `fetch_ctdb` (the CTDB lookup), `fetch_ctdb_parity` (the repair data) and `submit_ctdb`. The checksums, the check, the repair and the submission form are in core (`deckcast/cd/ctdb.hpp`) |
| `deckcast/ripper/drive_offset.hpp` | `load_drive_offsets`, `fetch_drive_offsets`, `drive_offset_of`, `detect_offset_with_disc` and `add_key_disc`: the read offset of the drive |
| `deckcast/ripper/user_dirs.hpp` | `config_dir`, `home_dir`, `drive_offsets_file` and `ctdb_user_id`: the settings folder of Ripper |
| `deckcast/ripper/raw_reader.hpp` | `RawSectorReader` and `DriveRawReader`: raw sectors of any type, with the sub-channel |
| `deckcast/ripper/karaoke.hpp` | `CdgFormat`, `detect_cdg`, `rip_cdg`, `CdgReport` and `cdg_file_for` |
| `deckcast/ripper/disc_image.hpp` | `ImageSettings`, `ImageReport`, `rip_image`, `make_image_cue_sheet` and `data_sector_mode` |
| `deckcast/ripper/gap_plan.hpp` | `GapMode`, `TrackFile` and `plan_track_files` |
| `deckcast/ripper/wav_writer.hpp` | `WavWriter` and `cd_wav_header` |
| `deckcast/ripper/cue_sheet.hpp` | `CueTrackFile` and `make_cue_sheet` |
| `deckcast/ripper/rip_session.hpp` | `RipSettings`, `TrackResult`, `RipReport`, `CtdbRepairReport`, `RipEvents`, `rip_album`, `rip_cdg_files` and `image_path` |
| `deckcast/ripper/time_format.hpp` | `format_sector_time` ("m:ss.ff") and `format_size` |
| `deckcast/ripper/version.hpp` | `version` and `program_name` |

## The steps of a rip

1. `read_disc()` reads the drive identity, the TOC, the CD-TEXT, and the Q sub-channel. It finds the pregap of each track, the ISRCs and the catalogue number with `dc::cd::scan_layout()`. When the scan fails, the rip continues with pregaps of 0, and the log tells why. It also looks for CD+G graphics (`detect_cdg()`). A disc with no audio track gets no scan: `DiscInfo::needs_image()` is true, and the program rips a disc image.
2. The program gets the album data: `album_from_release()` for a MusicBrainz release (`dc::net::MusicBrainzClient::lookup_disc()` with `to_disc_toc()`), `album_from_cd_text()`, or the text that the user types.
3. `fetch_accuraterip()` gets the AccurateRip database file of the disc, and `fetch_ctdb()` gets the CTDB entries. A disc that is not in a database is not an error.
4. `rip_album()` rips the tracks, writes the files, repairs them with the CTDB repair data when necessary, waits for the encodes, and checks the tracks against AccurateRip and CTDB. With `ctdb_submit`, it also makes the CTDB submission, which `submit_ctdb()` sends.
5. For a CD+G disc, `rip_cdg_files()` writes a `.cdg` file for each track.

When `AlbumMetadata::cover` has a cover, `rip_album()` puts it into the tags of each encoded file as the front cover (with `dc::tags`), and writes it into the folder of the rip as `cover.jpg` or `cover.png`. `fetch_cover_art()` gets the 500-pixel front cover of a MusicBrainz release from the Cover Art Archive. A cover that fails does not fail the rip: `RipReport::cover_error` and the log tell why.

See [discs.md](discs.md) for CTDB, read offsets, CD+G and disc images.

## Gap modes

A track can have a pregap (index 0) before its start (index 1). `GapMode` sets the file that holds the pregap:

| Mode | The pregap of track N is | CUE sheet |
| --- | --- | --- |
| `append_to_previous` (default) | At the end of the file of track N-1 | The TRACK line and INDEX 00 of track N are in the file of track N-1. INDEX 01 is at 00:00:00 of file N |
| `leave_out` | In no file | A PREGAP line: players add silence |
| `append_to_next` | At the start of the file of track N | INDEX 00 at 00:00:00 and INDEX 01 after the pregap |

The pregap of track 1 and audio before track 1 (a hidden track) are not ripped in this version.

## The rip

For each audio track, `rip_album()` calls `dc::cd::rip_track()` on the TOC range of the track: from its index 1 to the index 1 of the next track. Thus each sector is read once, and the AccurateRip checksums do not change with the gap mode. The engine sends the audio of each sector to the file that the gap plan gives for it, and drops audio that is in no file.

- Each file is first a WAV file. The writer writes to `<name>.wav.part`, and gives the file its name when it is complete.
- When a file is complete, its encode job goes to a `dc::media::EncodeQueue`. Thus the encode of a track runs while the next track rips. After a good encode, the WAV file is removed (`keep_wav` keeps it).
- The CRCs of the log ("copy CRC") cover the audio in the file, so that you can check them against the file. The AccurateRip checksums cover the TOC range.
- A sector that does not give `min_reads` equal reads in `max_reads` reads is suspicious. The track is kept, and the report and the log give the sector.
- `cancel` stops the rip at the next block. The rip then fails with `conflict`, and the files of the track that was ripping are removed. The files of the tracks before it stay.
- A file that exists stops the rip before it reads the disc, with `conflict`, unless `overwrite` is set.

## Output files

The name of each track file comes from `name_pattern` and the tags (see `dc::media::expand_output_template()`). The default is `{album_artist}/{album}/{track:2} {title}`. The CUE sheet and the log are in the folder of the first track file, with the album title as their name. The CUE sheet is written only for a rip of all tracks.

The tags have the FFmpeg names that `dc_media` writes: `artist`, `album_artist`, `album`, `title`, `track` ("3/12"), `disc`, `date`, `genre`, `composer`, and `ISRC`, `BARCODE`, `MUSICBRAINZ_ALBUMID`, `MUSICBRAINZ_TRACKID` and `MUSICBRAINZ_DISCID` when they are known.

## Tests

The tests rip an emulated disc (`external/core/libs/cd/tests/emulated_disc.hpp`) of three tracks with pregaps. They check the sectors of each file in each gap mode, the read offset correction, the FLAC encode, the AccurateRip result, a rip of one track, a suspicious sector, a cancel and a file that exists. A fake HTTP client tests the AccurateRip download, the CTDB lookup, the CTDB repair data, the CTDB submission, the drive offset list and the cover download. The CTDB repair and offset tests are described in [discs.md](discs.md#tests). The FLAC test checks the front cover in the tags and the cover file. The CD+G and image tests use an emulated disc for raw reads (`libs/engine/tests/raw_disc.hpp`) with CD+G packs in each layout, sectors that read wrong once, sectors that always read differently, and sectors that fail. The demo disc has CD+G graphics, so the window tests rip `.cdg` files too.

## Benchmarks

`ripper_engine_bench` measures the time format, the gap plan of 99 tracks, the WAV writer (10 s of audio), and the rip of 10 s from the emulated disc, with WAV output and with the FLAC encode. It also measures the `.cdg` files of one minute and a disc image of one minute. Core measures the CTDB checksums.
