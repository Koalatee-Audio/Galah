# INTERFACE on purpose, like galahiplug: iPlug2's targets are configured per
# plugin target, so the wrapper's sources compile in the consuming product.
add_library(galahhost INTERFACE)
add_library(Galah::galahhost ALIAS galahhost)

target_include_directories(galahhost INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_sources(galahhost INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ArchiveResources.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductEditor.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductParameters.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductPlugin.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductPresets.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductRuntime.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductSettings.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductState.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ProductStatus.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/StandardRegistry.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/TapTempo.cpp)

target_link_libraries(galahhost INTERFACE Galah::galah Galah::galahiplug)

if(TARGET iPlug2::IPlug)
  target_link_libraries(galahhost INTERFACE iPlug2::IPlug iPlug2::IGraphics)
endif()

target_compile_features(galahhost INTERFACE cxx_std_20)

# galah_add_product() for the product targets that link this library.
include("${CMAKE_CURRENT_SOURCE_DIR}/cmake/Galahhost.cmake")
