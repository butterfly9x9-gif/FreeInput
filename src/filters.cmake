# Lua is private to the adapter. Neither SDK exports the Lua API.
enable_language(C)
set(fi_lua "${CMAKE_CURRENT_LIST_DIR}/../third_party/lua")
file(GLOB lua_sources CONFIGURE_DEPENDS "${fi_lua}/*.c")
add_library(fi_lua STATIC ${lua_sources})
target_include_directories(fi_lua PUBLIC "${fi_lua}")
set_target_properties(fi_lua PROPERTIES POSITION_INDEPENDENT_CODE ON C_VISIBILITY_PRESET hidden)
add_library(fi_filters STATIC
    "${CMAKE_CURRENT_LIST_DIR}/app/filters/library.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/app/filters/lua.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/config/filter_package.cpp")
target_link_libraries(fi_filters PRIVATE fi_lua mapper_contracts)
set_target_properties(fi_filters PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden VISIBILITY_INLINES_HIDDEN ON)
if(MSVC)
    target_compile_options(fi_filters PRIVATE /utf-8)
endif()
