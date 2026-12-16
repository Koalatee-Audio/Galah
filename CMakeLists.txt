cmake_minimum_required(VERSION 3.21)

project(Galah
  VERSION 0.1.0
  DESCRIPTION "Modular audio transformation graph and UI toolkit"
  LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GALAH_BUILD_IPLUG "Build the GalahIPlug library" ON)
option(GALAH_BUILD_TESTS "Build Galah tests" ON)

if(MSVC)
  add_compile_options(/W4 /permissive-)
else()
  add_compile_options(-Wall -Wextra)
endif()

add_subdirectory(libs/galah)

if(GALAH_BUILD_IPLUG)
  add_subdirectory(libs/galahiplug)
endif()

add_subdirectory(libs/galahnam)

if(GALAH_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
