# All desktop formats: standalone (all platforms), VST3, CLAP, AU (macOS) and
# AAX (when the SDK is present). WASM needs an Emscripten configure.
iplug_add_plugin(SimpleAmp
  SOURCES
    SimpleAmp.cpp
    SimpleAmp.h
    resources/resource.h
  RESOURCES
    resources/fonts/Roboto-Regular.ttf
  LINK
    Galah::galah
    Galah::nam
  FORMATS DESKTOP)

# The model and IR are plain data files next to the standalone executable.
add_custom_command(TARGET SimpleAmp-app POST_BUILD
  COMMAND ${CMAKE_COMMAND} -E copy_if_different
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/wavenet.nam"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/cab.wav"
    "$<TARGET_FILE_DIR:SimpleAmp-app>"
  VERBATIM)
