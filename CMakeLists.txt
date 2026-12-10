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
# Only the core libraries that Ripper uses. CMake adds the libraries that they need (dc_library adds
# dc_db and dc_tags). Thus Ripper does not need the third-party libraries of the other core libraries.
set(DC_LIBRARIES "cd;media;net;library")
if(RIPPER_BUILD_APP)
  list(APPEND DC_LIBRARIES ui)
endif()
# The engine needs dc_media (FFmpeg) for the encode and dc_net (libcurl) for the online data.
set(DC_WITH_FFMPEG ON)
set(DC_WITH_NET ON)
add_subdirectory(external/core EXCLUDE_FROM_ALL)

list(APPEND CMAKE_MODULE_PATH "${PROJECT_SOURCE_DIR}/cmake" "${PROJECT_SOURCE_DIR}/external/core/cmake")
include(RipperDependencies)
include(RipperLibrary)

if(RIPPER_BUILD_TESTS)
  enable_testing()
  include(GoogleTest)
endif()

# The emulated disc of the core tests and the test folder of the engine tests: the tests and the
# benchmarks of the Ripper libraries use them.
add_library(ripper_test_support INTERFACE)
target_include_directories(ripper_test_support INTERFACE
  "${PROJECT_SOURCE_DIR}/external/core/libs/cd/tests"
  "${PROJECT_SOURCE_DIR}/libs/engine/tests")

add_subdirectory(libs/engine)
add_subdirectory(libs/catalog)
add_subdirectory(cli)
if(RIPPER_BUILD_APP)
  add_subdirectory(app)
endif()

# The About data: the version, the repository, the licence text and the third-party components with their notices.
# See external/core/docs/about.md.
set(_ripper_about_targets deckcast-ripper-cli)
if(RIPPER_BUILD_APP)
  list(APPEND _ripper_about_targets deckcast-ripper)
endif()
foreach(_target IN LISTS _ripper_about_targets)
  dc_add_about(${_target}
    FUNCTION dc::ripper::about_info
    PRODUCT "DeckCast Ripper"
    VERSION ${PROJECT_VERSION}
    DESCRIPTION "Secure audio CD ripper"
    REPOSITORY https://github.com/deckcast/ripper
    LICENSE GPL-3.0-or-later
    LICENSE_FILE ${PROJECT_SOURCE_DIR}/LICENSE)
endforeach()
