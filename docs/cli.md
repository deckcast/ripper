# The command-line program

`deckcast-ripper-cli` rips an audio CD without a window. It uses the same rip engine as the window program. Use it in scripts, on computers with no window system, and to test a drive.

## Commands

| Command | Effect |
| --- | --- |
| `rip` | Rips the disc. This is the command when you give only options |
| `info` | Shows the disc: the kind (audio, CD+G, CD-i, data), the TOC, the pregaps, the ISRCs, the disc IDs, the album data and the MusicBrainz releases |
| `drives` | Lists the CD drives |
| `version` | Shows the version, the source code URL, the licence and the third-party components. `--version` does the same |
| `licenses` | Shows the full licence text and the notice of each third-party component. `--licenses` does the same |
| `help` | Shows the options |

## Options

Run `deckcast-ripper-cli help` for the full list. The most important options are:

| Option | Effect |
| --- | --- |
| `--drive DEV` | The drive: `/dev/sr0` on Linux, `D:` on Windows. The default is the first drive |
| `--out DIR` | The output folder. The default is the current folder |
| `--format F` | `flac` (default), `wav`, `alac`, `mp3`, `aac`, `opus` or `vorbis` |
| `--gaps M` | `previous` (default), `leave-out` or `next`. See [engine.md](engine.md#gap-modes) |
| `--offset N` | The read offset correction of the drive, in samples. Find the value of your drive in the AccurateRip drive offset list |
| `--tracks LIST` | The tracks to rip, for example `1,3-5` |
| `--release N` | The MusicBrainz release to use, as `info` numbers them |
| `--library` | Add the files to the shared DeckCast library and record the rip. Without this option or `--database`, the program uses no database. See [library.md](library.md) |
| `--database FILE` | Add the files to the library in a SQLite database file that exists, and record the rip |
| `--no-ctdb` | Do not check the rip against the CUETools database (CTDB) |
| `--no-cdg` | Do not write `.cdg` files for a CD+G disc |
| `--image` | Rip a disc image (BIN, CUE and SUB) and no track files. A CD-i disc or a disc with no audio always gets an image. See [discs.md](discs.md) |
| `--no-sub` | Do not write the SUB file of a disc image |

Ctrl+C stops the rip at the next block. The files of the track that was ripping are removed.

## Exit status

| Value | Meaning |
| --- | --- |
| 0 | All tracks are secure. Each track is accurate, or the disc is not in AccurateRip or CTDB. For a disc image: each sector is secure |
| 1 | An error stopped the program. The message tells why |
| 2 | The rip is complete, but a track has suspicious sectors, is not accurate, or did not encode, or a `.cdg` file lost graphics packs. Or the library step failed. Read the log and the messages |

## Test a real drive

Until now, the rip engine is tested with an emulated disc only. Do these steps to test it with a real drive:

1. On Linux, make sure that your user can read the drive: `ls -l /dev/sr0`. Add your user to the `cdrom` or `optical` group if necessary.
2. Put in a popular commercial CD, because AccurateRip is more likely to have it.
3. Run `deckcast-ripper-cli info`. Check the track times and the pregaps against the times on the case or in another program.
4. Find the read offset of your drive in the AccurateRip drive offset list.
5. Run `deckcast-ripper-cli rip --offset <offset> --out ~/ripper-test`.
6. Each track must show "secure" and "accurate". Keep the log (`.log`) and the CUE sheet (`.cue`) for the report.
