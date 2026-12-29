cmake_minimum_required(VERSION 3.24)
set(mapping_src "${CMAKE_CURRENT_LIST_DIR}/../../src")
if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    project(freeinput_mapping_sdk LANGUAGES CXX)
    include(CTest)
    add_library(mapper_contracts INTERFACE)
    target_include_directories(mapper_contracts INTERFACE "${mapping_src}")
    target_compile_features(mapper_contracts INTERFACE cxx_std_20)
    include("${mapping_src}/behavior_targets.cmake")
    set_target_properties(mapper_behavior mapper_config_json mapper_behavior_config PROPERTIES
        CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
endif()

add_library(freeinput_mapping SHARED
    "${mapping_src}/platform/workspace/files.cpp"
    "${mapping_src}/app/mapping_trace.cpp"
    "${mapping_src}/app/mapping_api.cpp" "${mapping_src}/config/button_document.cpp")
target_link_libraries(freeinput_mapping PRIVATE mapper_workspace mapper_execution fi_filters)
target_compile_definitions(freeinput_mapping PRIVATE FI_MAPPING_BUILD)
target_include_directories(freeinput_mapping PUBLIC include)
set_target_properties(freeinput_mapping PROPERTIES CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)

# This client can see the installed API only, never internal source headers.
add_executable(freeinput_replay examples/replay.cpp)
target_link_libraries(freeinput_replay PRIVATE freeinput_mapping)
target_compile_features(freeinput_replay PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(freeinput_replay PRIVATE /utf-8)
    target_compile_options(freeinput_mapping PRIVATE /utf-8)
endif()

if(BUILD_TESTING OR MAPPER_TEST_BASIC_ADVANCED)
    add_executable(mapping_filter_cost tests/filter_cost.cpp $<TARGET_OBJECTS:mapper_config_json>)
    target_link_libraries(mapping_filter_cost PRIVATE mapper_contracts fi_filters)
    add_test(NAME mapping_filter_cost COMMAND mapping_filter_cost "${CMAKE_CURRENT_SOURCE_DIR}/examples/low-speed.fifilter")
    add_test(NAME mapping_public_replay COMMAND freeinput_replay)
    add_executable(mapping_regions tests/regions.cpp)
    target_compile_features(mapping_regions PRIVATE cxx_std_20)
    target_include_directories(mapping_regions PRIVATE "${mapping_src}")
    add_test(NAME independent_region_math COMMAND mapping_regions)
    add_executable(mapping_stick tests/stick.cpp)
    target_compile_features(mapping_stick PRIVATE cxx_std_20)
    target_include_directories(mapping_stick PRIVATE "${mapping_src}")
    add_test(NAME independent_stick_transform COMMAND mapping_stick)

    add_executable(mapping_touch_input tests/touch_input.cpp "${mapping_src}/core/touch/contact.cpp")
    target_compile_features(mapping_touch_input PRIVATE cxx_std_20)
    target_include_directories(mapping_touch_input PRIVATE "${mapping_src}")
    add_test(NAME independent_touch_input COMMAND mapping_touch_input)
    add_executable(mapping_execution tests/execution.cpp)
    target_link_libraries(mapping_execution PRIVATE mapper_execution)
    add_test(NAME independent_mapping_execution COMMAND mapping_execution)

    add_executable(mapping_workspace_policy tests/workspace_policy.cpp)
    target_link_libraries(mapping_workspace_policy PRIVATE mapper_editor_policy)
    add_test(NAME independent_workspace_policy COMMAND mapping_workspace_policy)
    add_executable(mapping_plan_contract tests/plan_contract.cpp)
    target_link_libraries(mapping_plan_contract PRIVATE mapper_orbit_import mapper_behavior)
    if(MSVC)
        target_compile_options(mapping_plan_contract PRIVATE /utf-8)
    endif()
    add_test(NAME mapping_plan_ownership COMMAND mapping_plan_contract)

    set(FI_TEST_DOTNET "" CACHE FILEPATH "Optional .NET 10 client test executable")
    if(FI_TEST_DOTNET)
        if(NOT CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR AND EXISTS "${CMAKE_SOURCE_DIR}/frontend/BehaviorMapping")
            add_test(NAME mapping_workspace_parity COMMAND "${FI_TEST_DOTNET}" run
                --project "${CMAKE_SOURCE_DIR}/tests/BehaviorMapping" -c Release
                --artifacts-path "${CMAKE_CURRENT_BINARY_DIR}/workspace-parity"
                -- --compare-workspace "$<TARGET_FILE:freeinput_mapping>")
            add_test(NAME mapping_orbit_parity COMMAND "${FI_TEST_DOTNET}" run
                --project "${CMAKE_SOURCE_DIR}/tests/BehaviorMapping" -c Release
                --artifacts-path "${CMAKE_CURRENT_BINARY_DIR}/parity"
                -- --compare-orbit "$<TARGET_FILE:freeinput_mapping>")
        endif()
        add_test(NAME mapping_dotnet_client COMMAND "${FI_TEST_DOTNET}" run
            --project "${CMAKE_CURRENT_SOURCE_DIR}/tests/csharp" -c Release
            --artifacts-path "${CMAKE_CURRENT_BINARY_DIR}/dotnet"
            -- "$<TARGET_FILE:freeinput_mapping>")
    endif()
    find_package(Python3 QUIET COMPONENTS Interpreter)
    if(Python3_Interpreter_FOUND)
        add_test(NAME mapping_editor_client COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/client.py"
            "$<TARGET_FILE:freeinput_mapping>" "$<TARGET_FILE:freeinput_replay>")
        add_test(NAME mapping_mixed_boundaries COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/boundaries.py"
            "$<TARGET_FILE:freeinput_mapping>" "$<TARGET_FILE:freeinput_replay>")
        add_test(NAME mapping_filter_contract COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/custom_filters.py" "$<TARGET_FILE:freeinput_mapping>")
        add_test(NAME mapping_execution_contract COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/execution.py"
            "$<TARGET_FILE:freeinput_mapping>" "$<TARGET_FILE:freeinput_replay>")
        add_test(NAME mapping_workspace_contract COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/workspace.py" "$<TARGET_FILE:freeinput_mapping>")
        add_test(NAME mapping_orbit_reader COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/orbit_review.py"
            "$<TARGET_FILE:freeinput_mapping>" "$<TARGET_FILE:freeinput_replay>")
        add_test(NAME mapping_python_client COMMAND "${Python3_EXECUTABLE}" -B
            "${CMAKE_CURRENT_SOURCE_DIR}/tests/public_api.py" "$<TARGET_FILE:freeinput_mapping>")
    endif()
endif()
install(TARGETS freeinput_mapping freeinput_replay)
install(DIRECTORY include/ DESTINATION include)
install(FILES "${mapping_src}/../third_party/lua/LICENSE.txt" DESTINATION licenses/lua)
install(DIRECTORY examples/ DESTINATION examples FILES_MATCHING PATTERN "*.fifilter")
install(FILES "${mapping_src}/../docs/CUSTOM_FILTERS.zh-CN.md" DESTINATION docs)
