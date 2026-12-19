cmake_minimum_required(VERSION 3.21)
project(GTA6MapBlips LANGUAGES CXX)

if(NOT WIN32)
    message(FATAL_ERROR "GTA6MapBlips is a Windows x64 plugin.")
endif()
if(NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "GTA6MapBlips requires a 64-bit build.")
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

set(VICEHOOK_SDK "${CMAKE_SOURCE_DIR}/SDK" CACHE PATH "ViceHook SDK root (contains inc/ and lib/)")
if(NOT EXISTS "${VICEHOOK_SDK}/inc/main.h" OR NOT EXISTS "${VICEHOOK_SDK}/lib/ViceHook.lib")
    message(FATAL_ERROR "Invalid VICEHOOK_SDK: expected inc/main.h and lib/ViceHook.lib")
endif()

add_library(GTA6MapBlips SHARED src/plugin.cpp)
set_target_properties(GTA6MapBlips PROPERTIES
    PREFIX ""
    OUTPUT_NAME "GTA6MapBlips"
    SUFFIX ".asi"
)
target_include_directories(GTA6MapBlips PRIVATE "${VICEHOOK_SDK}/inc")
target_link_libraries(GTA6MapBlips PRIVATE "${VICEHOOK_SDK}/lib/ViceHook.lib")
target_compile_definitions(GTA6MapBlips PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
if(MSVC)
    target_compile_options(GTA6MapBlips PRIVATE /W4 /utf-8)
endif()
