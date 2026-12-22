# INTERFACE on purpose, like galahiplug: iPlug2's targets are configured per
# plugin target, so the wrapper's sources compile in the consuming product.
add_library(galahost INTERFACE)
add_library(Galah::galahost ALIAS galahost)

target_include_directories(galahost INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_sources(galahost INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductEditor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/StandardRegistry.cpp)

target_link_libraries(galahost INTERFACE Galah::galah Galah::galahiplug)

if(TARGET iPlug2::IPlug)
  target_link_libraries(galahost INTERFACE iPlug2::IPlug iPlug2::IGraphics)
endif()

target_compile_features(galahost INTERFACE cxx_std_20)

# galah_add_product() for the product targets that link this library.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Galahost.cmake")
