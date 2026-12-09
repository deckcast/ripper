# SPDX-License-Identifier: GPL-3.0-or-later
# deckcast-ripper-cli: the command-line program. It needs no window system.

add_library(ripper_cli_options STATIC options.cpp)
target_include_directories(ripper_cli_options PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ripper_cli_options PUBLIC deckcast::ripper_engine deckcast::ripper_catalog)
dc_set_warnings(ripper_cli_options)

add_executable(deckcast-ripper-cli main.cpp)
target_link_libraries(deckcast-ripper-cli PRIVATE ripper_cli_options deckcast::net)
dc_set_warnings(deckcast-ripper-cli)

if(RIPPER_BUILD_TESTS)
  add_executable(ripper_cli_tests tests/options_test.cpp)
  target_link_libraries(ripper_cli_tests PRIVATE ripper_cli_options GTest::gtest_main)
  dc_set_warnings(ripper_cli_tests)
  gtest_discover_tests(ripper_cli_tests PROPERTIES LABELS unit)
endif()
