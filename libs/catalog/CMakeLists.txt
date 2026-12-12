# SPDX-License-Identifier: GPL-3.0-or-later
# dub_catalog: Dub's part of the shared DeckCast database. It adds the ripped files to the
# music library and records each rip, so the other DeckCast programs see the new tracks.

dub_add_library(catalog
  SOURCES
    src/catalog_schema.cpp
    src/rip_catalog.cpp
  DEPS
    deckcast::dub_engine
    deckcast::db
    deckcast::library
  TESTS
    tests/rip_catalog_test.cpp
  TEST_DEPS
    dub_test_support
  BENCHMARKS
    bench/catalog_bench.cpp
  BENCH_DEPS
    dub_test_support)
