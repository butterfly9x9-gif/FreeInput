add_library(mapper_input_portable STATIC
    input.cpp
    native_state.cpp
    logical_devices.cpp
    joycon_pair.cpp
    report_router.cpp
    device_runtime.cpp
    generic_hid.cpp
    standard_hid_output.cpp
    protocols/ps4.cpp
    protocols/flydigi.cpp
    protocols/gamesir.cpp
    protocols/sdl_reports.cpp
    protocols/ps5_dse.cpp
    protocols/switch_pro.cpp
    protocols/switch2.cpp
    protocols/xbox_bluetooth.cpp)
target_sources(mapper_input_portable PRIVATE protocols/xbox360_usb.cpp)
target_sources(mapper_input_portable PRIVATE protocols/xbox360_wireless.cpp)
target_sources(mapper_input_portable PRIVATE protocols/xbox_gip_usb.cpp)
target_sources(mapper_input_portable PRIVATE protocols/xbox_native_basic.cpp)
target_link_libraries(mapper_input_portable PUBLIC mapper_contracts)
