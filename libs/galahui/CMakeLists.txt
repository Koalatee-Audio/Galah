add_library(galahui STATIC
  src/Version.cpp)

add_library(GalahUI::galahui ALIAS galahui)

target_include_directories(galahui PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_link_libraries(galahui PUBLIC Galah::galah)

target_compile_features(galahui PUBLIC cxx_std_20)

set_target_properties(galahui PROPERTIES
  CXX_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)
