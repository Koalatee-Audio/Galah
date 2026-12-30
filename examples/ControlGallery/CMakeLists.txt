# Standalone preview of the galahiplug controls: APP only, no host formats.
iplug_add_plugin(ControlGallery
  SOURCES
    ControlGallery.cpp
    ControlGallery.h
    PrototypeControls.h
    resources/resource.h
  RESOURCES
    resources/fonts/fontaudio.ttf
    resources/fonts/Roboto-Regular.ttf
    resources/fonts/ibm-plex-sans-medium.ttf
    resources/fonts/remixicon.ttf
    resources/fonts/space-grotesk-medium.ttf
  LINK
    Galah::galah
    Galah::galahiplug
  FORMATS APP)
