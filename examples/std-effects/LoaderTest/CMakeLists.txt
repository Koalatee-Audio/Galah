# Loader Test: minimal product for trying the NAM/IR file-selector nodes.
galah_add_product(LoaderTest
  DESCRIPTOR LoaderTest.galahstudio.zip
  SOURCES
    LoaderTest.cpp
    LoaderTest.h
    resources/resource.h
  LINK
    Galah::galah
    Galah::galahiplug
    Galah::galahhost
  FORMATS APP VST3)
