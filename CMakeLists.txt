cmake_minimum_required(VERSION 3.21)
project(GTA6MapBlips LANGUAGES CXX)

if(NOT WIN32)
  message(FATAL_ERROR "GTA6MapBlips is a Windows x64 VISE/ViceHook plugin.")
endif()

add_library(GTA6MapBlips MODULE src/plugin.cpp)
target_compile_features(GTA6MapBlips PRIVATE cxx_std_17)
target_compile_definitions(GTA6MapBlips PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX _CRT_SECURE_NO_WARNINGS)
set_target_properties(GTA6MapBlips PROPERTIES
  PREFIX ""
  OUTPUT_NAME "GTA6MapBlips"
  SUFFIX ".asi"
  RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out"
  LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/out"
)
if(MSVC)
  target_compile_options(GTA6MapBlips PRIVATE /W4 /permissive- /EHsc /utf-8)
  set_property(TARGET GTA6MapBlips PROPERTY MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
endif()
