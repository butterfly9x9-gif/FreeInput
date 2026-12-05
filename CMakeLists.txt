cmake_minimum_required(VERSION 3.24)
project(mapper_next LANGUAGES CXX)


add_library(mapper_contracts INTERFACE)
target_include_directories(mapper_contracts INTERFACE src)
target_compile_features(mapper_contracts INTERFACE cxx_std_20)

add_subdirectory(src/input)

add_library(mapper_core STATIC src/core/touch/actions.cpp src/core/state/input_state.cpp src/core/mapping/basic_mapping.cpp src/core/core.cpp src/core/target_composition.cpp src/core/mapping/basic_motion.cpp src/core/mapping/camera_actions.cpp src/core/processing/processing.cpp src/core/state/temporal.cpp src/core/gyro/gyro.cpp src/core/gyro/quaternion_motion/pipeline.cpp src/core/profile/profile.cpp)
target_link_libraries(mapper_core PUBLIC mapper_contracts)
target_sources(mapper_core PRIVATE src/core/mapping/advanced_buttons.cpp)
target_sources(mapper_core PRIVATE src/core/mapping/analog_mapping.cpp)

add_library(mapper_output_portable STATIC src/output/output.cpp src/output/runtime.cpp)
target_link_libraries(mapper_output_portable PUBLIC mapper_contracts)

add_library(mapper_profile_configuration STATIC src/config/json.cpp src/config/profile_document.cpp)
target_link_libraries(mapper_profile_configuration PUBLIC mapper_core)
get_target_property(configuration_links mapper_profile_configuration LINK_LIBRARIES)
if(NOT configuration_links STREQUAL "mapper_core")
    message(FATAL_ERROR "Profile configuration may depend only on the portable Core authoring/compiler API")
endif()
add_library(mapper_app STATIC src/app/orchestrator.cpp src/app/validation.cpp src/app/input_trace.cpp src/app/quaternion_diagnostic_trace.cpp src/app/basic_profile.cpp src/app/session_control.cpp)
target_link_libraries(mapper_app PUBLIC mapper_input_portable mapper_core mapper_output_portable mapper_profile_configuration)
get_target_property(app_links mapper_app LINK_LIBRARIES)
if(NOT app_links STREQUAL "mapper_input_portable;mapper_core;mapper_output_portable;mapper_profile_configuration")
    message(FATAL_ERROR "Portable App composition has an unapproved dependency: ${app_links}")
endif()

option(MAPPER_BUILD_WINDOWS_PLATFORM "Build the Windows platform edge" ${WIN32})
if(MAPPER_BUILD_WINDOWS_PLATFORM)
    if(NOT WIN32)
        message(FATAL_ERROR "The Windows platform edge requires Windows")
    endif()
    add_library(mapper_platform_windows STATIC
        src/platform/windows/platform.cpp
        src/platform/windows/platform_services.cpp)
    target_link_libraries(mapper_platform_windows PUBLIC mapper_input_portable mapper_output_portable)

    add_library(mapper_platform_windows_output STATIC
        src/platform/windows/output/pc_session.cpp
        src/platform/windows/output/hid_mouse_api.cpp
        src/platform/windows/output/precision_wait.cpp
        src/platform/windows/output/win32_desktop_api.cpp)
    target_link_libraries(mapper_platform_windows_output PUBLIC mapper_output_portable PRIVATE user32)

    add_library(mapper_platform_windows_hidhide STATIC
        src/platform/windows/hidhide/hidhide_host.cpp)
    target_link_libraries(mapper_platform_windows_hidhide PUBLIC mapper_contracts PRIVATE advapi32 cfgmgr32)

    # Windows-only virtual gamepad backend. Portable targets never link it.
    add_library(mapper_hidmaestro_owned_swd STATIC
            src/platform/windows/output/hidmaestro_sdk/native/owned_swd.cpp
            src/platform/windows/output/hidmaestro_sdk/native/persona_profile.cpp
            src/platform/windows/output/hidmaestro_sdk/native/gamepad_packet.cpp
            src/platform/windows/output/hidmaestro_sdk/native/deployment_preflight.cpp
            src/platform/windows/output/hidmaestro_sdk/native/controlled_ipc.cpp
            src/platform/windows/output/hidmaestro_sdk/native/gamepad_backend.cpp)
    target_include_directories(mapper_hidmaestro_owned_swd PUBLIC src third_party/hidmaestro/include)
    target_compile_features(mapper_hidmaestro_owned_swd PUBLIC cxx_std_20)
    target_link_libraries(mapper_hidmaestro_owned_swd PRIVATE mapper_platform_windows_output
        swdevice cfgmgr32 setupapi newdev advapi32 bcrypt version)

    # Official 2.0.3 SDK adapter is Windows-only. Its NativeAOT bridge is an
    # explicit release artifact supplied at runtime, never built or launched
    # as part of the portable targets or ordinary CTest.
    add_library(mapper_hidmaestro_official STATIC
        src/platform/windows/output/hidmaestro_official/official_session.cpp
        src/platform/windows/output/hidmaestro_official/mouse_transport.cpp)
    target_link_libraries(mapper_hidmaestro_official PUBLIC mapper_output_portable
        PRIVATE mapper_input_portable mapper_platform_windows_output kernel32)

    add_library(mapper_platform_windows_input STATIC
        src/platform/windows/input/windows_input.cpp
        src/platform/windows/input/hidp_description.cpp
        src/platform/windows/input/usb_companion.cpp
        src/platform/windows/input/win32_usb_companion.cpp
        src/platform/windows/input/win32_hid_api.cpp)
    target_link_libraries(mapper_platform_windows_input PUBLIC mapper_input_portable
        PRIVATE hid setupapi cfgmgr32 winusb ole32 advapi32)
    add_library(mapper_platform_windows_hid_values STATIC
        src/platform/windows/hid_field_values.cpp)
    target_link_libraries(mapper_platform_windows_hid_values PUBLIC mapper_input_portable
        PRIVATE hid)
    add_library(mapper_pc_app STATIC src/app/windows_sources.cpp src/platform/windows/logical_identity.cpp)
    # Keep the static-library compiler PDB distinct from the same-name EXE link PDB.
    set_target_properties(mapper_pc_app PROPERTIES COMPILE_PDB_NAME mapper_pc_app_objects)
    # Build-only Microsoft SDK. The official loader negotiates the installed
    # redistributable at runtime. Configuring portable targets never fetches it.
    include(FetchContent)
    FetchContent_Declare(gameinput_sdk
        URL https://api.nuget.org/v3-flatcontainer/microsoft.gameinput/4.0.306/microsoft.gameinput.4.0.306.nupkg
        DOWNLOAD_NAME gameinput-sdk.zip
        URL_HASH SHA256=B7FACB296FD0EAED20B3D60DCA5345A5FCFA674398B34D6F0DBC2793D502E3C1)
    FetchContent_MakeAvailable(gameinput_sdk)
    if(CMAKE_VS_PLATFORM_NAME MATCHES "^[Aa][Rr][Mm]64$" OR CMAKE_SYSTEM_PROCESSOR MATCHES "^(aarch64|ARM64)$")
        set(gameinput_arch arm64)
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(gameinput_arch x64)
    else()
        set(gameinput_arch x86)
    endif()
    add_library(mapper_platform_windows_xinput STATIC
        src/platform/windows/xinput_source.cpp src/platform/windows/win32_xinput_api.cpp
        src/platform/windows/gameinput_source.cpp)
    target_link_libraries(mapper_platform_windows_xinput PUBLIC mapper_input_portable PRIVATE xinput cfgmgr32 ole32
        "${gameinput_sdk_SOURCE_DIR}/native/lib/${gameinput_arch}/GameInput.lib")
    target_include_directories(mapper_platform_windows_xinput PRIVATE "${gameinput_sdk_SOURCE_DIR}/native/include")
    target_link_libraries(mapper_pc_app PUBLIC mapper_platform_windows_xinput)
    target_link_libraries(mapper_pc_app PRIVATE setupapi hid cfgmgr32)
    target_link_libraries(mapper_pc_app PUBLIC mapper_app mapper_platform_windows_input
        mapper_platform_windows_hid_values mapper_platform_windows mapper_platform_windows_output)
    add_executable(mapper_pc_app_cli src/app/windows_main.cpp)
    set_target_properties(mapper_pc_app_cli PROPERTIES OUTPUT_NAME mapper_pc_app)
    target_link_libraries(mapper_pc_app_cli PRIVATE mapper_pc_app mapper_platform_windows_hidhide
        mapper_hidmaestro_owned_swd mapper_hidmaestro_official)
endif()


# Configure fails if a portable source imports a platform/runtime header or
# its target gains an unapproved link edge. The same check is repeatable by CTest.
include("${CMAKE_CURRENT_SOURCE_DIR}/tools/upstream/check_dependencies.cmake")
mapper_check_dependency_firewall()

option(MAPPER_TEST_SPACE_AIM "Build the deterministic spatial aim regression" OFF)
option(MAPPER_TEST_BASIC_ADVANCED "Build deterministic advanced basic mapping regressions" OFF)
if(MAPPER_TEST_BASIC_ADVANCED)
    enable_testing()
    foreach(check IN ITEMS hid_units hid_report_decoder hid_conformance)
        add_executable(${check}_tests tests/${check}_tests.cpp)
        target_link_libraries(${check}_tests PRIVATE FreeInput::StandardHid)
        add_test(NAME ${check} COMMAND ${check}_tests)
    endforeach()
    add_executable(translator_session_example sdk/examples/translator_session.cpp)
    target_link_libraries(translator_session_example PRIVATE FreeHid::Translator)
    add_test(NAME translator_public_session COMMAND translator_session_example)
    if(MAPPER_BUILD_WINDOWS_PLATFORM)
        add_executable(windows_hid_description_tests tests/windows_hid_description_tests.cpp)
        target_link_libraries(windows_hid_description_tests PRIVATE mapper_platform_windows_input mapper_platform_windows_hid_values)
        add_test(NAME windows_hid_description COMMAND windows_hid_description_tests)
        add_executable(windows_output_clock_tests tests/windows_output_clock_tests.cpp)
        target_link_libraries(windows_output_clock_tests PRIVATE mapper_platform_windows_output)
        add_test(NAME windows_output_sample_clock COMMAND windows_output_clock_tests)
        add_executable(windows_hid_mouse_tests tests/windows_hid_mouse_tests.cpp)
        target_link_libraries(windows_hid_mouse_tests PRIVATE mapper_platform_windows_output)
        add_test(NAME windows_hid_mouse COMMAND windows_hid_mouse_tests)
    endif()
    add_executable(mapper_synthetic_hold_tests tests/synthetic_hold_tests.cpp)
    target_link_libraries(mapper_synthetic_hold_tests PRIVATE mapper_output_portable mapper_core)
    add_test(NAME synthetic_hold_ownership COMMAND mapper_synthetic_hold_tests)
    add_executable(mapper_basic_button_tests tests/basic_button_behavior_tests.cpp)
    target_link_libraries(mapper_basic_button_tests PRIVATE mapper_core)
    add_test(NAME basic_button_behavior COMMAND mapper_basic_button_tests)
    add_executable(mapper_button_timeline_tests tests/button_arbitration_timeline_tests.cpp)
    target_link_libraries(mapper_button_timeline_tests PRIVATE mapper_core)
    add_test(NAME basic_button_timelines COMMAND mapper_button_timeline_tests)
    add_executable(mapper_basic_analog_tests tests/basic_analog_tests.cpp)
    target_link_libraries(mapper_basic_analog_tests PRIVATE mapper_core)
    add_test(NAME basic_analog_mapping COMMAND mapper_basic_analog_tests)
    add_executable(mapper_ui_snapshot_tests tests/ui_snapshot_tests.cpp)
    target_link_libraries(mapper_ui_snapshot_tests PRIVATE mapper_app)
    add_test(NAME ui_snapshot_contract COMMAND mapper_ui_snapshot_tests)
    add_executable(mapper_basic_app_tests tests/basic_app_tests.cpp)
    target_link_libraries(mapper_basic_app_tests PRIVATE mapper_app)
    add_test(NAME basic_app_delivery COMMAND mapper_basic_app_tests)
    add_executable(mapper_basic_profile_tests tests/basic_profile_tests.cpp)
    target_link_libraries(mapper_basic_profile_tests PRIVATE mapper_profile_configuration)
    set(basic_app_argument)
    if(MAPPER_BUILD_WINDOWS_PLATFORM)
        add_executable(mapper_visibility_probe tests/windows_visibility_probe.cpp)
        target_link_libraries(mapper_visibility_probe PRIVATE mapper_platform_windows_output mapper_hidmaestro_official mapper_core xinput user32)
        add_executable(mapper_button_profile_probe tests/windows_button_profile_probe.cpp)
        target_link_libraries(mapper_button_profile_probe PRIVATE mapper_app mapper_profile_configuration mapper_platform_windows_output mapper_hidmaestro_official xinput user32)
        add_executable(mapper_button_sequence_probe tests/windows_button_sequence_probe.cpp)
        target_link_libraries(mapper_button_sequence_probe PRIVATE mapper_app mapper_profile_configuration mapper_hidmaestro_official xinput user32)
        add_executable(mapper_ds4_feedback_probe tests/windows_ds4_feedback_probe.cpp)
        target_link_libraries(mapper_ds4_feedback_probe PRIVATE hid setupapi)
        add_executable(mapper_feedback_router_tests tests/feedback_router_tests.cpp)
        target_link_libraries(mapper_feedback_router_tests PRIVATE mapper_contracts)
        add_test(NAME feedback_router_lifecycle COMMAND mapper_feedback_router_tests)
        set(basic_app_argument -AppExecutable $<TARGET_FILE:mapper_pc_app_cli>)
    endif()
    add_test(NAME basic_profile_roundtrip COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
        "${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_basic_advanced.ps1"
        -Inspector "$<TARGET_FILE:mapper_basic_profile_tests>" ${basic_app_argument}
        -OutputDirectory "${CMAKE_CURRENT_BINARY_DIR}/basic-profile-evidence-$<CONFIG>")
endif()
if(MAPPER_TEST_SPACE_AIM)
    enable_testing()
    add_executable(mapper_space_aim_tests tests/space_aim_tests.cpp)
    target_link_libraries(mapper_space_aim_tests PRIVATE mapper_contracts)
    add_test(NAME space_aim_angles COMMAND mapper_space_aim_tests)
    add_executable(mapper_aim_output_tests tests/aim_output_tests.cpp)
    target_link_libraries(mapper_aim_output_tests PRIVATE mapper_core mapper_output_portable)
    add_test(NAME aim_output_contract COMMAND mapper_aim_output_tests)
endif()

if(MAPPER_TEST_SPACE_AIM)
    add_executable(mapper_filter_dual_version_tests tests/filter_dual_version_tests.cpp)
    target_link_libraries(mapper_filter_dual_version_tests PRIVATE mapper_contracts)
    add_test(NAME filter_dual_versions COMMAND mapper_filter_dual_version_tests)
    add_executable(mapper_filter_statistics_tests tests/filter_statistics_tests.cpp)
    target_link_libraries(mapper_filter_statistics_tests PRIVATE mapper_contracts)
    add_test(NAME filter_statistics_contract COMMAND mapper_filter_statistics_tests)
    add_executable(mapper_filter_reversal_tests tests/filter_reversal_tests.cpp)
    target_link_libraries(mapper_filter_reversal_tests PRIVATE mapper_contracts)
    add_test(NAME filter_reversal_contract COMMAND mapper_filter_reversal_tests)
    add_test(NAME geometric_reversal_contract COMMAND mapper_filter_reversal_tests 3)
endif()
if(MAPPER_TEST_SPACE_AIM)
    add_executable(mapper_filter_replay tools/filter-replay.cpp)
    target_link_libraries(mapper_filter_replay PRIVATE mapper_profile_configuration)
endif()
if(MAPPER_TEST_SPACE_AIM)
    add_executable(mapper_aim_filter_tests tests/aim_filter_tests.cpp)
    target_link_libraries(mapper_aim_filter_tests PRIVATE mapper_contracts)
    add_test(NAME aim_filter_contract COMMAND mapper_aim_filter_tests)
    add_test(NAME shared_window_filter_contract COMMAND mapper_aim_filter_tests 2 extended)
    add_test(NAME frozen_filter_contract COMMAND mapper_aim_filter_tests 3 freeze)
endif()
if(MAPPER_TEST_SPACE_AIM AND WIN32)
    find_program(MAPPER_POWERSHELL powershell REQUIRED)
    set(filter_app_argument)
    if(MAPPER_BUILD_WINDOWS_PLATFORM)
        set(filter_app_argument -AppExecutable $<TARGET_FILE:mapper_pc_app_cli>)
    endif()
    add_test(NAME filter_parameter_roundtrip COMMAND ${MAPPER_POWERSHELL} -NoProfile -ExecutionPolicy Bypass
        -File ${CMAKE_CURRENT_SOURCE_DIR}/tests/ui_filter_parameters.ps1
        -ReplayExecutable $<TARGET_FILE:mapper_filter_replay> ${filter_app_argument}
        -OutputDirectory ${CMAKE_CURRENT_BINARY_DIR}/filter-parameter-evidence/$<CONFIG>)
endif()
if(MAPPER_TEST_SPACE_AIM)
    add_executable(mapper_filter_frozen_tests tests/filter_frozen_tests.cpp)
    target_link_libraries(mapper_filter_frozen_tests PRIVATE mapper_contracts)
    add_test(NAME frozen_parameter_contract COMMAND mapper_filter_frozen_tests)
endif()

if(MAPPER_TEST_SPACE_AIM)
    add_executable(mapper_filter_optimize tools/filter-optimize.cpp)
    target_link_libraries(mapper_filter_optimize PRIVATE mapper_contracts)
endif()

if(MAPPER_TEST_SPACE_AIM)
 add_executable(mapper_filter_product_tests tests/filter_product_tests.cpp)
 target_link_libraries(mapper_filter_product_tests PRIVATE mapper_contracts)
 add_test(NAME filter_product_modes COMMAND mapper_filter_product_tests)
 add_executable(mapper_filter_strength_tests tests/filter_strength_tests.cpp)
 target_link_libraries(mapper_filter_strength_tests PRIVATE mapper_profile_configuration)
 add_test(NAME filter_strength_extension COMMAND mapper_filter_strength_tests
     "${CMAKE_CURRENT_SOURCE_DIR}/frontend/service/filter-strength-families-v3.json" --extension)
 add_test(NAME expanded_filter_strength COMMAND mapper_filter_strength_tests
     "${CMAKE_CURRENT_SOURCE_DIR}/frontend/service/filter-strength-families-v2.json"
     "${CMAKE_CURRENT_SOURCE_DIR}/frontend/service/filter-strength-families-v1.json")
endif()

if(MAPPER_TEST_BASIC_ADVANCED)
 add_executable(mapper_touch_motion_tests tests/touch_motion_tests.cpp)
 target_link_libraries(mapper_touch_motion_tests PRIVATE mapper_core)
 add_test(NAME touch_motion_contract COMMAND mapper_touch_motion_tests)
 include(tests/contracts.cmake)
endif()
