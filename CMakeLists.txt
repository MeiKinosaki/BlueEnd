cmake_minimum_required(VERSION 3.20)
project(BlueEnd VERSION 0.0.4 LANGUAGES CXX)
if(NOT WIN32)
  message(FATAL_ERROR "BlueEnd GUI currently targets Windows 10/11 x64.")
endif()
add_executable(BlueEnd WIN32
  src/ui/win32_main.cpp
  src/library/game_library.cpp
)
target_include_directories(BlueEnd PRIVATE src)
target_compile_features(BlueEnd PRIVATE cxx_std_20)
target_compile_definitions(BlueEnd PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
target_link_libraries(BlueEnd PRIVATE user32 gdi32 comctl32)
if(MSVC)
  target_compile_options(BlueEnd PRIVATE /W4 /permissive-)
endif()
