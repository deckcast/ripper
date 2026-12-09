# SPDX-License-Identifier: GPL-3.0-or-later
# ripper_catalog: Ripper's part of the shared DeckCast database. It adds the ripped files to the
# music library and records each rip, so the other DeckCast programs see the new tracks.

ripper_add_library(catalog
  SOURCES
    src/catalog_schema.cpp
    src/rip_catalog.cpp
  DEPS
    deckcast::ripper_engine
    deckcast::db
    deckcast::library
  TESTS
    tests/rip_catalog_test.cpp
  TEST_DEPS
    ripper_test_support
  BENCHMARKS
    bench/catalog_bench.cpp
  BENCH_DEPS
    ripper_test_support)
