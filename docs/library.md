# The shared library

After a rip, Ripper adds the files to the music library of the shared DeckCast database, and records the rip. Floor, Air, Label and Vox use the same database, so they show the new tracks.

## What Ripper writes

| Data | Where | Contents |
| --- | --- | --- |
| Tracks | The library tables of core (`dc_library`) | One track for each output file, with the tags of the file. A second rip of the same files reads the tags again and keeps the rating, the colour and the plays |
| Rips | The table `ripper_rip` | One row for each rip: the time, the MusicBrainz disc ID, the AccurateRip disc identity, the release, the album, the drive, the read offset, the gap mode, the CUE sheet, the log and the result |
| Rip tracks | The table `ripper_rip_track` | One row for each track of a rip: the library track, the file, the copy CRC, the file CRC, the AccurateRip checksums and confidence, the suspicious sectors, the extra reads, the peak and the encode error |
| Changes | The change log of core (`dc_change`) | A change for each library track and for each rip, with the origin `ripper` |

All writes of one rip are in one transaction. Thus the other programs see the complete rip or nothing.

A track that has no file (for example after a failed encode) gets no library track and a note. The rip is still recorded.

The Ripper tables are the schema module `ripper` (version 1). There is a schema for each back end of core: SQLite, MySQL and MariaDB, PostgreSQL, SQL Server and Firebird. The tests of Ripper use SQLite. The rip tracks refer to the library tracks by ID, without a foreign key, because the library is a different schema module.

## Which database

Ripper uses the profile that core finds. See `external/core/docs/modules/db.md`, section "Shared database". In short, the first of these that exists:

1. The connection string in the environment variable `DECKCAST_DATABASE`.
2. The profile file in the environment variable `DECKCAST_DATABASE_PROFILE`.
3. `database.json` in the settings folder of the user.
4. `database.json` in the settings folder for all users.
5. The SQLite file `deckcast.sqlite` in the data folder of the user.

## In the programs

| Program | Behaviour |
| --- | --- |
| Window | The **Add to library** box in the rip row turns the step on or off (default on). The result notice tells how many tracks are new or updated. When you read a disc that was ripped before, a notice tells the date and the result of the last rip. The `--demo` mode uses a database in memory, so it does not change your library |
| Command line | The step is on by default. `--no-library` turns it off. A failure of the step gives the exit status 2 |

## Code

| File | Contents |
| --- | --- |
| `libs/catalog/include/deckcast/ripper/rip_catalog.hpp` | `RipCatalog`, `RipRecord`, `make_rip_record` and `catalog_schema` |
| `libs/catalog/src/rip_catalog.cpp` | The open, the add and the queries |
| `libs/catalog/src/catalog_schema.cpp` | The SQL of each back end |
| `libs/catalog/tests/rip_catalog_test.cpp` | Tests with a rip of an emulated disc into FLAC files |
| `libs/catalog/bench/catalog_bench.cpp` | Benchmarks of the add of a 20-track rip and of the look-up of the rips of a disc |
