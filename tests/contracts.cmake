# Existing regression fixtures are kept executable against the CURRENT production
# libraries. They are not historical evidence or alternate algorithm copies.
set(contract_sources
    hid_timeline_boundary_tests
    input_timeline_tests
    core/core_posture_tests
    core/game_response_tests
    portable_input_tests owner_input_tests fake_vertical_slice
    core/core_basic_mapping_tests core/core_basic_processing_tests
    core/core_temporal_mapping_tests core/core_quaternion_motion_tests
    core/core_gyro_motion_processing_tests core/core_gyro_target_mapping_tests
    core/core_gyro_tests core/core_gyro_calibration_tests core/core_profile_tests
    output/output_runtime_tests output/event_delivery_policy_tests
    config/profile_document_tests
    app/hid_boundary_tests app/app_composition_tests app/app_validation_tests app/basic_controls_tests
    app/basic_serve_tests app/dse_sensor_batch_tests app/logical_devices_tests
    app/native_state_tests app/ps4_tests app/sdl_family_tests app/sdl_slice_tests
    app/source_follow_tests app/switch2_app_tests app/switch_app_tests
    app/xbox360_usb_tests app/xbox360_wireless_tests app/xbox_bluetooth_tests app/xbox_gip_usb_tests)
foreach(source IN LISTS contract_sources)
    string(REPLACE "/" "_" target "contract_${source}")
    add_executable(${target} "${CMAKE_CURRENT_LIST_DIR}/${source}.cpp")
    target_link_libraries(${target} PRIVATE mapper_app)
    target_compile_definitions(${target} PRIVATE MAPPER_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
    add_test(NAME ${target} COMMAND ${target})
endforeach()
# This fixture deliberately exercises real 8 ms event deadlines. Concurrent
# CPU-heavy replays can expire valid events through scheduler starvation; keep
# the production deadline and assertions intact, and isolate its measurement.
set_tests_properties(contract_app_source_follow_tests PROPERTIES RUN_SERIAL TRUE)
add_executable(contract_app_controller_family_tests "${CMAKE_CURRENT_LIST_DIR}/app/controller_family_tests.cpp")
# Prove the new translators and HID descriptor/report serializer need no Core,
# App, Windows or SDL link dependency.
target_link_libraries(contract_app_controller_family_tests PRIVATE mapper_input_portable)
add_test(NAME contract_app_controller_family_tests COMMAND contract_app_controller_family_tests)
find_package(Python3 COMPONENTS Interpreter REQUIRED)
add_test(NAME recursive_architecture COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/check-architecture.py")
add_test(NAME portable_dependency_firewall COMMAND "${CMAKE_COMMAND}" -DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR} -P "${CMAKE_CURRENT_SOURCE_DIR}/tools/upstream/check_dependencies.cmake")

if(MAPPER_BUILD_WINDOWS_PLATFORM)
 add_executable(windows_hidhide_identity_tests "${CMAKE_CURRENT_LIST_DIR}/windows_hidhide_identity_tests.cpp")
 target_link_libraries(windows_hidhide_identity_tests PRIVATE mapper_platform_windows_hidhide cfgmgr32)
 add_test(NAME windows_hidhide_identity COMMAND windows_hidhide_identity_tests)
 add_test(NAME frontend_controller_families COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/frontend_controller_families.ps1" -App "$<TARGET_FILE:mapper_pc_app_cli>" -DescriptorTool "$<TARGET_FILE:contract_app_controller_family_tests>")
 foreach(script frontend_input_contract frontend_curved_stick frontend_acceleration_curve frontend_output_controls frontend_filter_strength)
  add_test(NAME ${script} COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
   "${CMAKE_CURRENT_SOURCE_DIR}/tests/${script}.ps1" -App "$<TARGET_FILE:mapper_pc_app_cli>")
 endforeach()
endif()

add_executable(input_editor_descriptors "${CMAKE_CURRENT_LIST_DIR}/input_editor_descriptors.cpp")
target_link_libraries(input_editor_descriptors PRIVATE mapper_app)
add_executable(curve_backend_probe "${CMAKE_CURRENT_LIST_DIR}/curve_backend_probe.cpp")
target_link_libraries(curve_backend_probe PRIVATE mapper_app)
if(WIN32)
 add_test(NAME production_input_editor_contract COMMAND powershell -NoProfile -ExecutionPolicy Bypass -File
  "${CMAKE_CURRENT_SOURCE_DIR}/tests/frontend_input_contract.ps1" -DescriptorTool "$<TARGET_FILE:input_editor_descriptors>")
endif()

if(WIN32)
 add_executable(mapper_control_pipe_tests "${CMAKE_CURRENT_LIST_DIR}/windows_control_pipe_tests.cpp")
 target_link_libraries(mapper_control_pipe_tests PRIVATE mapper_contracts)
 add_test(NAME redirected_calibration_control COMMAND mapper_control_pipe_tests)
endif()
