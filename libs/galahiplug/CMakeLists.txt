add_library(galahiplug STATIC
  src/Version.cpp)

add_library(Galah::galahiplug ALIAS galahiplug)

target_include_directories(galahiplug PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_link_libraries(galahiplug PUBLIC Galah::galah)

if(TARGET iPlug2::iPlug2)
  target_link_libraries(galahiplug PUBLIC iPlug2::iPlug2)
endif()

target_compile_features(galahiplug PUBLIC cxx_std_20)

set_target_properties(galahiplug PROPERTIES
  CXX_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)
