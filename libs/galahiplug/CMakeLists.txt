# INTERFACE on purpose: iPlug2's targets carry their sources (IGraphics and
# the platform backends are compiled into the consuming plugin target, which
# iplug_add_plugin configures per format). A static library linking them would
# compile a second copy and fail at link time.
add_library(galahiplug INTERFACE)

add_library(Galah::galahiplug ALIAS galahiplug)

target_include_directories(galahiplug INTERFACE
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# nlohmann/json backs the graph document codec; it is a vendored dependency,
# not part of this library's public API.
target_include_directories(galahiplug INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../external/json)

target_sources(galahiplug INTERFACE
  ${CMAKE_CURRENT_SOURCE_DIR}/src/CalibrationRunner.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/GraphCanvasControl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/GraphDocument.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/NodePickerField.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/ParameterField.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/StudioProject.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/Theme.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/UiElementFactory.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/UiLayoutControl.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/UiSpec.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/Version.cpp
  ${CMAKE_CURRENT_SOURCE_DIR}/src/WindowChrome.cpp)

target_link_libraries(galahiplug INTERFACE Galah::galah)

# iPlug2 is optional at configure time so a headless checkout can still build
# the DSP libraries; anything that includes a galahiplug header needs it.
if(TARGET iPlug2::IPlug)
  target_link_libraries(galahiplug INTERFACE iPlug2::IPlug iPlug2::IGraphics)
endif()

target_compile_features(galahiplug INTERFACE cxx_std_20)
