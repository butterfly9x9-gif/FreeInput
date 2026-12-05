function(mapper_check_core_imports source contents)
    if(source MATCHES "/src/core/")
        set(imports "${contents}")
        if(imports MATCHES "#[ \t]*include[ \t]*[<\"](input|output)/")
            message(FATAL_ERROR "Core imports an Input implementation or Output Adapter: ${source}")
        endif()
    endif()
endfunction()

function(mapper_check_output_imports source contents)
    if(source MATCHES "/src/output/")
        set(imports "${contents}")
        if(imports MATCHES "#[ \t]*include[ \t]*[<\"](input|core)/")
            message(FATAL_ERROR "Output imports Input/Core implementation: ${source}")
        endif()
    endif()
endfunction()

function(mapper_check_dependency_firewall)
    get_target_property(contract_links mapper_contracts INTERFACE_LINK_LIBRARIES)
    if(contract_links)
        message(FATAL_ERROR "Contracts must not link runtime/platform libraries: ${contract_links}")
    endif()
    foreach(target IN ITEMS freehid_translator mapper_hid_standard mapper_input_portable mapper_core mapper_output_portable)
        get_target_property(links ${target} LINK_LIBRARIES)
        if(NOT links)
            set(links "")
        endif()
        if(target STREQUAL "mapper_input_portable" AND NOT links STREQUAL "freehid_translator;mapper_hid_standard")
            message(FATAL_ERROR "Input composition may link only independent input modules: ${links}")
        elseif((target STREQUAL "freehid_translator" OR target STREQUAL "mapper_hid_standard") AND NOT links STREQUAL "mapper_contracts")
            message(FATAL_ERROR "Translator and standard parser must remain independently linkable: ${links}")
        elseif(target STREQUAL "mapper_core" AND NOT links STREQUAL "mapper_contracts")
            message(FATAL_ERROR "Core may link only contracts: ${links}")
        elseif(target STREQUAL "mapper_output_portable" AND NOT links STREQUAL "mapper_contracts")
            message(FATAL_ERROR "Output portable may link only contracts: ${links}")
        endif()
    endforeach()
    file(GLOB_RECURSE portable_sources CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../src/input/*.h"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../src/input/*.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../src/core/*.h"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../src/core/*.cpp"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../src/output/*.h"
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../../src/output/*.cpp")
    foreach(source IN LISTS portable_sources)
        file(READ "${source}" contents)
        mapper_check_core_imports("${source}" "${contents}")
        mapper_check_output_imports("${source}" "${contents}")
        if(contents MATCHES "#[ \t]*include[ \t]*[<\"][^>\"]*(Windows|windows|SDL|HIDMaestro|HidHide|platform)[^>\"]*[>\"]")
            message(FATAL_ERROR "Portable source imports a platform/runtime header: ${source}")
        endif()
    endforeach()
endfunction()

if(DEFINED SOURCE_DIR)
    # CTest's script-mode pass rechecks source imports; target links are
    # enforced during configure above.
    file(GLOB_RECURSE portable_sources
        "${SOURCE_DIR}/src/input/*.h" "${SOURCE_DIR}/src/input/*.cpp"
        "${SOURCE_DIR}/src/core/*.h" "${SOURCE_DIR}/src/core/*.cpp"
        "${SOURCE_DIR}/src/output/*.h" "${SOURCE_DIR}/src/output/*.cpp")
    foreach(source IN LISTS portable_sources)
        file(READ "${source}" contents)
        mapper_check_core_imports("${source}" "${contents}")
        mapper_check_output_imports("${source}" "${contents}")
        if(contents MATCHES "#[ \t]*include[ \t]*[<\"][^>\"]*(Windows|windows|SDL|HIDMaestro|HidHide|platform)[^>\"]*[>\"]")
            message(FATAL_ERROR "Portable source imports a platform/runtime header: ${source}")
        endif()
    endforeach()
endif()
