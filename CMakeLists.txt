cmake_minimum_required(VERSION 3.20)
project(BlueEnd VERSION 0.0.34 LANGUAGES CXX)

include(CTest)
add_library(blueend_library STATIC src/library/game_library.cpp src/loader/rpx_inspector.cpp src/memory/address_space.cpp src/cpu/espresso_state.cpp src/cpu/espresso_decoder.cpp src/cpu/espresso_executor.cpp)
target_include_directories(blueend_library PUBLIC src)
target_compile_features(blueend_library PUBLIC cxx_std_20)

# Keep x86-64 builds on the baseline ISA: AVX/AVX2 must never be required.
# MSVC x64 uses its SSE2 baseline unless an /arch:AVX* option is explicitly added.
if(MSVC)
  if(CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(STATUS "BlueEnd x64 ISA: baseline x86-64/SSE2; AVX and AVX2 are not enabled")
  endif()
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang" AND
       CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64)$")
  target_compile_options(blueend_library PUBLIC
    -march=x86-64 -mtune=generic -mno-avx -mno-avx2 -mno-fma -mno-avx512f)
endif()

if(BUILD_TESTING)
  add_executable(BlueEndLibraryTests tests/library_tests.cpp)
  target_link_libraries(BlueEndLibraryTests PRIVATE blueend_library)
  add_test(NAME BlueEndLibraryTests COMMAND BlueEndLibraryTests)
endif()

if(WIN32)
  add_executable(BlueEnd WIN32 src/ui/win32_main.cpp)
  target_compile_features(BlueEnd PRIVATE cxx_std_20)
  target_compile_definitions(BlueEnd PRIVATE UNICODE _UNICODE WIN32_LEAN_AND_MEAN NOMINMAX)
  target_link_libraries(BlueEnd PRIVATE blueend_library user32 gdi32 comctl32 shell32 ole32 gdiplus)
  if(MSVC)
    target_compile_options(BlueEnd PRIVATE /W4 /permissive-)
  endif()
else()
  message(STATUS "Building BlueEnd core and tests only; the native frontend is Windows-only.")
endif()


# Installable core and portable package generation.
include(GNUInstallDirs)
install(TARGETS blueend_library
  ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
  LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY src/
  DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/blueend
  FILES_MATCHING PATTERN "*.hpp")
if(TARGET BlueEnd)
  install(TARGETS BlueEnd RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

set(CPACK_PACKAGE_NAME "BlueEnd")
set(CPACK_PACKAGE_VENDOR "MeiKinosaki")
set(CPACK_PACKAGE_VERSION ${PROJECT_VERSION})
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Independent Nintendo Wii U emulator development build")
set(CPACK_PACKAGE_INSTALL_DIRECTORY "BlueEnd")
if(WIN32)
  set(CPACK_GENERATOR "ZIP;NSIS")
  set(CPACK_NSIS_DISPLAY_NAME "BlueEnd Wii U Emulator")
  set(CPACK_NSIS_PACKAGE_NAME "BlueEnd")
  set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL "ON")
else()
  set(CPACK_GENERATOR "TGZ;DEB")
  set(CPACK_DEBIAN_PACKAGE_MAINTAINER "BlueEnd Project")
  set(CPACK_DEBIAN_PACKAGE_SECTION "games")
  set(CPACK_DEBIAN_PACKAGE_ARCHITECTURE "amd64")
endif()
include(CPack)
