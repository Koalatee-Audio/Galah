cmake_minimum_required(VERSION 3.21)

project(Galah
  VERSION 0.1.0
  DESCRIPTION "Modular audio transformation graph and UI toolkit"
  LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GALAH_BUILD_IPLUG "Build the GalahIPlug library" ON)
option(GALAH_BUILD_EXAMPLES "Build the Galah examples (requires external/iPlug2)" ON)
option(GALAH_BUILD_TOOLS "Build the Galah tools (requires external/iPlug2)" ON)
option(GALAH_BUILD_TESTS "Build Galah tests" ON)

if(MSVC)
  add_compile_options(/W4 /permissive-)
else()
  add_compile_options(-Wall -Wextra)
endif()

# ---------------------------------------------------------------------------
# iPlug2 (UI and example applications)
# ---------------------------------------------------------------------------
set(GALAH_IPLUG2_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/external/iPlug2")

if(EXISTS "${GALAH_IPLUG2_ROOT}/iPlug2.cmake")
  set(IPLUG2_DIR "${GALAH_IPLUG2_ROOT}" CACHE PATH "iPlug2 root directory")
  # Galah requires C++20, so tell iPlug2 to use it as well.
  set(IPLUG2_CXX_STANDARD 20 CACHE STRING "C++ standard for iPlug2" FORCE)
  include(${IPLUG2_DIR}/iPlug2.cmake)
  find_package(iPlug2 REQUIRED)
  set(GALAH_HAVE_IPLUG2 ON)
endif()

add_subdirectory(libs/galah)
add_subdirectory(libs/galahnam)

# One public library target: the core plus the NAM nodes and runtime when the
# external NAM checkout is present. The NAM core stays object files internally
# so its self-registering architecture parsers cannot be dropped by the linker.
add_library(galah INTERFACE)
add_library(Galah::galah ALIAS galah)
target_link_libraries(galah INTERFACE Galah::galah_core)

if(TARGET galah_nam_runtime)
  target_link_libraries(galah INTERFACE galah_nam_runtime)
endif()

if(GALAH_BUILD_IPLUG)
  add_subdirectory(libs/galahiplug)
  add_subdirectory(libs/galahhost)
endif()

if(GALAH_BUILD_EXAMPLES)
  if(GALAH_HAVE_IPLUG2)
    add_subdirectory(examples)
  else()
    message(STATUS "Galah: external/iPlug2 not found; skipping examples")
  endif()
endif()

if(GALAH_BUILD_TOOLS)
  if(GALAH_HAVE_IPLUG2)
    add_subdirectory(src)
  else()
    message(STATUS "Galah: external/iPlug2 not found; skipping tools")
  endif()
endif()

if(GALAH_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
