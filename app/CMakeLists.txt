# SPDX-License-Identifier: GPL-3.0-or-later
# deckcast-ripper: the window program.

add_library(ripper_app STATIC app_settings.cpp disc_source.cpp main_window.cpp)
target_include_directories(ripper_app PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_link_libraries(ripper_app PUBLIC deckcast::ripper_engine deckcast::ripper_catalog deckcast::ui deckcast::net)
dc_set_warnings(ripper_app)

add_executable(deckcast-ripper WIN32 main.cpp)
target_link_libraries(deckcast-ripper PRIVATE ripper_app)
dc_set_warnings(deckcast-ripper)
if(MSVC)
  # The WIN32 program starts at main(), as on the other systems.
  target_link_options(deckcast-ripper PRIVATE /ENTRY:mainCRTStartup)
endif()

if(RIPPER_BUILD_TESTS)
  add_executable(ripper_app_tests tests/main_window_test.cpp)
  target_link_libraries(ripper_app_tests PRIVATE ripper_app GTest::gtest_main)
  dc_set_warnings(ripper_app_tests)
  gtest_discover_tests(ripper_app_tests PROPERTIES LABELS unit)
endif()
