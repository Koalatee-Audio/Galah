# Bin Chicken: the first Standard Line product. Its graph, exposed parameters
# and editor come from BinChicken.galahlab.json; this target only hosts it.
iplug_add_plugin(BinChicken
  SOURCES
    BinChicken.cpp
    BinChicken.h
    resources/resource.h
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
    resources/fonts/remixicon.ttf
    resources/fonts/space-grotesk-medium.ttf
    BinChicken.galahlab.json
  LINK
    Galah::galah
    Galah::galahiplug
    Galah::galahost
  FORMATS APP VST3)

# The document next to the standalone executable, like the product's data.
if(TARGET BinChicken-app)
  add_custom_command(TARGET BinChicken-app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/BinChicken.galahlab.json"
      "$<TARGET_FILE_DIR:BinChicken-app>"
    VERBATIM)
endif()
