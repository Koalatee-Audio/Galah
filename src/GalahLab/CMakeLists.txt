# GalahLab is a tool: standalone application plus the Wasm UI/DSP modules.
iplug_add_plugin(GalahLab
  SOURCES
    GalahLab.cpp
    GalahLab.h
    LabRegistry.cpp
    LabRegistry.h
    resources/resource.h
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
    resources/fonts/remixicon.ttf
    resources/img/galah-badge.png
    resources/img/galah-badge@2x.png
  LINK
    Galah::galah
    Galah::galahiplug
  FORMATS APP WASM)

# Example documents sit next to the standalone executable, ready to load.
if(TARGET GalahLab-app)
  add_custom_command(TARGET GalahLab-app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_SOURCE_DIR}/examples/GalahLab/echo.galahlab.json"
      "$<TARGET_FILE_DIR:GalahLab-app>"
    VERBATIM)
endif()
