# Bin Chicken: the first Standard Line product. Its graph, exposed parameters
# and editor come from BinChicken.galahlab.json, embedded by the helper; this
# folder only hosts it.
galah_add_product(BinChicken
  DESCRIPTOR BinChicken.galahlab.json
  SOURCES
    BinChicken.cpp
    BinChicken.h
    resources/resource.h
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
    resources/fonts/remixicon.ttf
    resources/fonts/space-grotesk-medium.ttf
    resources/background.png
  LINK
    Galah::galah
    Galah::galahiplug
    Galah::galahhost
  FORMATS APP VST3 CLAP)
