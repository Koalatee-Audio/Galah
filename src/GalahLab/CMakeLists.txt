# The lab's document format uses the same vendored JSON as galah's codec.
add_library(galah_lab_json INTERFACE)
target_include_directories(galah_lab_json INTERFACE
  ${CMAKE_SOURCE_DIR}/external/json)

# GalahLab is a tool: standalone application plus the Wasm UI/DSP modules.
iplug_add_plugin(GalahLab
  SOURCES
    GalahLab.cpp
    GalahLab.h
    GraphCanvasControl.cpp
    GraphCanvasControl.h
    GraphDocument.cpp
    GraphDocument.h
    LabRegistry.cpp
    LabRegistry.h
    NodeCatalog.h
    resources/resource.h
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
  LINK
    Galah::galah
    Galah::galahiplug
    galah_lab_json
  FORMATS APP WASM)

# Example documents sit next to the standalone executable, ready to load.
if(TARGET GalahLab-app)
  add_custom_command(TARGET GalahLab-app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_SOURCE_DIR}/examples/GalahLab/echo.galahlab.json"
      "$<TARGET_FILE_DIR:GalahLab-app>"
    VERBATIM)
endif()
