include("${CMAKE_CURRENT_LIST_DIR}/filters.cmake")
# The behavior runtime accepts compiled routes, independently of Profile V1.
add_library(mapper_signal_primitives STATIC
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/digital.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/effects.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/response.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/source.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/motion_pipeline.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/touch/contact.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/surface.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/output.cpp)
target_link_libraries(mapper_signal_primitives PUBLIC mapper_contracts)
target_link_libraries(fi_filters PRIVATE mapper_signal_primitives)
set_target_properties(mapper_signal_primitives PROPERTIES POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
add_library(mapper_behavior STATIC EXCLUDE_FROM_ALL
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/signals.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/motion.cpp
    ${CMAKE_CURRENT_LIST_DIR}/core/behavior/session.cpp)
target_link_libraries(mapper_behavior PUBLIC mapper_signal_primitives)
set_target_properties(mapper_behavior PROPERTIES POSITION_INDEPENDENT_CODE ON)
# All plan compilers use exactly the same JSON decoder. Keep their model
# dependencies separate, including when only one frontend is built.
add_library(mapper_config_json OBJECT ${CMAKE_CURRENT_LIST_DIR}/config/json.cpp)
target_link_libraries(mapper_config_json PRIVATE mapper_contracts)
set_target_properties(mapper_config_json PROPERTIES POSITION_INDEPENDENT_CODE ON)
add_library(mapper_behavior_config STATIC ${CMAKE_CURRENT_LIST_DIR}/config/behavior_plan.cpp $<TARGET_OBJECTS:mapper_config_json>)
target_link_libraries(mapper_behavior_config PUBLIC mapper_signal_primitives)
set_target_properties(mapper_behavior_config PROPERTIES POSITION_INDEPENDENT_CODE ON)
if(MSVC)
    target_compile_options(mapper_behavior_config PRIVATE /utf-8)
endif()

# The offline planner depends on Core types only. The legacy document reader
# supplies device and parameter descriptions without any desktop dependency.
add_library(mapper_planning STATIC EXCLUDE_FROM_ALL "${CMAKE_CURRENT_LIST_DIR}/core/planning/graph.cpp")
target_link_libraries(mapper_planning PUBLIC mapper_contracts)
add_library(mapper_execution STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/core/execution/program.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/core/execution/inputs.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/core/execution/transforms.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/core/execution/outputs.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/core/execution/session.cpp")
target_link_libraries(mapper_execution PUBLIC mapper_signal_primitives mapper_planning)
add_library(mapper_orbit_import STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/catalog.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/physical.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/inputs.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/surface.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/outputs.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/layers.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/import.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/pad_defaults.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/orbit/explain.cpp")
target_link_libraries(mapper_orbit_import PUBLIC mapper_planning mapper_behavior_config)
set_target_properties(mapper_planning mapper_execution mapper_orbit_import PROPERTIES
    POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(MSVC)
    target_compile_options(mapper_orbit_import PRIVATE /utf-8)
endif()

add_library(mapper_editor_policy STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/core/workspace/resolver.cpp")
target_link_libraries(mapper_editor_policy PUBLIC mapper_contracts)
add_library(mapper_workspace STATIC EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/codec.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/migration.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/projection.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/catalog.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/assignment.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/profiles.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/history.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/surface_recall.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/completion.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/layer_edit.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/commands.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/pad_edit.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/quick.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/table.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/pages.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/device.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/transaction.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/workspace/journal.cpp")
target_link_libraries(mapper_workspace PUBLIC mapper_editor_policy mapper_orbit_import)
set_target_properties(mapper_editor_policy mapper_workspace PROPERTIES
    POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN YES)
if(MSVC)
    target_compile_options(mapper_workspace PRIVATE /utf-8)
endif()
