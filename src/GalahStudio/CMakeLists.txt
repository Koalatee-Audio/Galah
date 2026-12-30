# GalahStudio is a tool: the product UI editor over a GalahLab graph file.
iplug_add_plugin(GalahStudio
  SOURCES
    GalahStudio.cpp
    GalahStudio.h
    LabRegistry.cpp
    LabRegistry.h
    resources/resource.h
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ArchiveResources.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/TapTempo.cpp
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
    resources/fonts/remixicon.ttf
    resources/fonts/fontaudio.ttf
    resources/img/galah-badge-pink.png
    resources/img/galah-badge-pink@2x.png
  LINK
    Galah::galah
    Galah::galahiplug
  FORMATS APP WASM)

target_include_directories(_GalahStudio-base INTERFACE
  ${CMAKE_SOURCE_DIR}/libs/galahhost/include)
