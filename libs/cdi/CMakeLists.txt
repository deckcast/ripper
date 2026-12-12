# SPDX-License-Identifier: GPL-3.0-or-later
# dub_cdi: CD-i authoring (roadmap milestone 9). The project model, its JSON file, and the
# compiler that writes a CD-i disc track. It has no UI, so the window program and the tests use
# the same code.

dub_add_library(cdi
  SOURCES
    src/cdi_compile.cpp
    src/cdi_preview.cpp
    src/cdi_project.cpp
  DEPS
    deckcast::base
    deckcast::formats
    deckcast::fs
  PRIVATE_DEPS
    nlohmann_json::nlohmann_json
  TESTS
    tests/cdi_compile_test.cpp
    tests/cdi_project_test.cpp
  BENCHMARKS
    bench/cdi_bench.cpp)
