# GalahLab is a tool: standalone application plus the Wasm UI/DSP modules.
iplug_add_plugin(GalahLab
  SOURCES
    GalahLab.cpp
    GalahLab.h
    LabRegistry.cpp
    LabRegistry.h
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ArchiveResources.cpp
    resources/resource.h
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
    resources/fonts/remixicon.ttf
    resources/fonts/fontaudio.ttf
    resources/img/galah-badge.png
    resources/img/galah-badge@2x.png
  LINK
    Galah::galah
    Galah::galahiplug
  FORMATS APP WASM)

target_include_directories(_GalahLab-base INTERFACE
  ${CMAKE_SOURCE_DIR}/libs/galahhost/include)

# Example documents sit next to the standalone executable, ready to load.
# The example folder is optional: the copy is checked at build time (see
# copy-example.cmake), so removing examples/GalahLab does not break the build
# or run-galahlab.bat even without a reconfigure.
if(TARGET GalahLab-app)
  add_custom_command(TARGET GalahLab-app POST_BUILD
    COMMAND ${CMAKE_COMMAND}
      "-DGALAH_LAB_EXAMPLE_DOCUMENT=${CMAKE_SOURCE_DIR}/examples/GalahLab/echo.galahlab.json"
      "-DGALAH_LAB_EXAMPLE_DIRECTORY=$<TARGET_FILE_DIR:GalahLab-app>"
      -P "${CMAKE_CURRENT_SOURCE_DIR}/copy-example.cmake"
    VERBATIM)
endif()
