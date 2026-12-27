# Bin Chicken: the first Standard Line product. Its graph, exposed parameters,
# editor and resources come from BinChicken.galahstudio.zip, embedded by the
# helper; this folder only hosts it.
galah_add_product(BinChicken
  DESCRIPTOR BinChicken.galahstudio.zip
  SOURCES
    BinChicken.cpp
    BinChicken.h
    resources/resource.h
  LINK
    Galah::galah
    Galah::galahiplug
    Galah::galahhost
  FORMATS APP VST3 CLAP)
