# SPDX-License-Identifier: GPL-3.0-or-later
# ripper_engine: the rip engine of Ripper. It has no UI, so the window program and the
# command-line program use the same code.

ripper_add_library(engine
  SOURCES
    src/time_format.cpp
    src/version.cpp
  DEPS
    deckcast::base
    deckcast::cd
  TESTS
    tests/time_format_test.cpp
  BENCHMARKS
    bench/engine_bench.cpp)

target_compile_definitions(ripper_engine PRIVATE RIPPER_VERSION="${PROJECT_VERSION}")
