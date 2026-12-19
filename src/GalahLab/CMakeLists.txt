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
  FORMATS APP WASM)
