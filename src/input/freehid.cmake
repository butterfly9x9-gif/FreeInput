add_library(freehid_translator STATIC
    ${CMAKE_CURRENT_LIST_DIR}/input.cpp
    ${CMAKE_CURRENT_LIST_DIR}/report_router.cpp
    ${CMAKE_CURRENT_LIST_DIR}/device_runtime.cpp
    ${CMAKE_CURRENT_LIST_DIR}/translator_catalog.cpp
    ${CMAKE_CURRENT_LIST_DIR}/translator.cpp
    ${CMAKE_CURRENT_LIST_DIR}/standard_hid_output.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/ps4.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/flydigi.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/gamesir.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/sdl_reports.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/ps5_dse.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/switch_pro.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/switch2.cpp
    ${CMAKE_CURRENT_LIST_DIR}/protocols/xbox_bluetooth.cpp)
target_sources(freehid_translator PRIVATE ${CMAKE_CURRENT_LIST_DIR}/protocols/xbox360_usb.cpp)
target_sources(freehid_translator PRIVATE ${CMAKE_CURRENT_LIST_DIR}/protocols/xbox360_wireless.cpp)
target_sources(freehid_translator PRIVATE ${CMAKE_CURRENT_LIST_DIR}/protocols/xbox_gip_usb.cpp)

# FreeHid does not depend on the consumer parser, presentation or timelines.
target_link_libraries(freehid_translator PUBLIC mapper_contracts)
add_library(FreeHid::Translator ALIAS freehid_translator)
