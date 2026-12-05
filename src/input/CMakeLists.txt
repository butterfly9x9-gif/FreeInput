include(${CMAKE_CURRENT_LIST_DIR}/freehid.cmake)

# A native HID consumer can link this target without any private translator.
add_library(mapper_hid_standard STATIC generic_hid.cpp)
target_link_libraries(mapper_hid_standard PUBLIC mapper_contracts)
add_library(FreeInput::StandardHid ALIAS mapper_hid_standard)

# Host-side discovery, native APIs and multi-device composition.
add_library(mapper_input_portable STATIC native_state.cpp logical_devices.cpp
    joycon_pair.cpp protocols/xbox_native_basic.cpp standard_input_session.cpp input_description.cpp)
target_link_libraries(mapper_input_portable PUBLIC freehid_translator mapper_hid_standard)
