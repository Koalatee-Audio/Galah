# All desktop formats: standalone (all platforms), VST3, CLAP, AU (macOS),
# AAX (when the SDK is present) and VST2 (deprecated; needs an old SDK copy).
# WASM builds with the Emscripten configure preset.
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
  FORMATS DESKTOP VST2 WASM)

# The model and IR are plain data files next to the standalone executable.
if(TARGET SimpleAmp-app)
  add_custom_command(TARGET SimpleAmp-app POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/resources/wavenet.nam"
      "${CMAKE_CURRENT_SOURCE_DIR}/resources/cab.wav"
      "$<TARGET_FILE_DIR:SimpleAmp-app>"
    VERBATIM)
endif()

# Web builds read from the Emscripten virtual filesystem: preload the data.
if(TARGET SimpleAmp-wasm-dsp)
  target_link_options(SimpleAmp-wasm-dsp PRIVATE
    "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/resources/wavenet.nam@/wavenet.nam"
    "--preload-file=${CMAKE_CURRENT_SOURCE_DIR}/resources/cab.wav@/cab.wav")
endif()

# The Wasm UI reads Browser.preloadedImages, which iPlug2 never defines when no
# images are bundled: ship our own page over the generated one. The dist path is
# iPlug2's default (${CMAKE_BINARY_DIR}/out/<plugin>).
if(TARGET SimpleAmp-wasm-dist)
  add_custom_command(TARGET SimpleAmp-wasm-dist POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${CMAKE_CURRENT_SOURCE_DIR}/resources/web/index.html"
      "${CMAKE_BINARY_DIR}/out/SimpleAmp/index.html"
    VERBATIM)
endif()
