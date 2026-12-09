# SPDX-License-Identifier: GPL-3.0-or-later
# Top-level build file for DeckCast Ripper, the secure audio CD ripper of the DeckCast suite.
cmake_minimum_required(VERSION 3.25)

project(deckcast-ripper
  VERSION 0.1.0
  DESCRIPTION "DeckCast Ripper: secure audio CD ripper"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(RIPPER_BUILD_TESTS "Build the GoogleTest executables of Ripper" ON)
option(RIPPER_BUILD_BENCHMARKS "Build the Google Benchmark executables of Ripper" OFF)
option(RIPPER_BUILD_APP "Build the Ripper window program" ON)

# Core is a git submodule. Its own tests, benchmarks and examples are not built here: core's CI
# runs them. Its options are set as normal variables, which its option() calls keep (CMP0077).
if(NOT EXISTS "${PROJECT_SOURCE_DIR}/external/core/CMakeLists.txt")
  message(FATAL_ERROR "external/core is empty. Run: git submodule update --init --recursive")
endif()
set(DC_BUILD_TESTS OFF)
set(DC_BUILD_BENCHMARKS OFF)
set(DC_BUILD_EXAMPLES OFF)
set(DC_BUILD_UI ${RIPPER_BUILD_APP})
add_subdirectory(external/core EXCLUDE_FROM_ALL)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake" "${PROJECT_SOURCE_DIR}/external/core/cmake")
include(RipperDependencies)
include(RipperLibrary)

if(RIPPER_BUILD_TESTS)
  enable_testing()
  include(GoogleTest)
endif()

add_subdirectory(libs/engine)
if(RIPPER_BUILD_APP)
  add_subdirectory(app)
endif()
