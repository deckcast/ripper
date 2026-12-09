# SPDX-License-Identifier: GPL-3.0-or-later
# deckcast-ripper: the window program.

add_executable(deckcast-ripper WIN32 main.cpp)
target_link_libraries(deckcast-ripper PRIVATE deckcast::ripper_engine deckcast::ui)
dc_set_warnings(deckcast-ripper)
if(MSVC)
  # The WIN32 program starts at main(), as on the other systems.
  target_link_options(deckcast-ripper PRIVATE /ENTRY:mainCRTStartup)
endif()
