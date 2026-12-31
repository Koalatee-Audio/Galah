# ---------------------------------------------------------------------------
# Core library
# ---------------------------------------------------------------------------
# The core DSP library. Consumers link the `galah` aggregate (defined at the
# repository root), which adds the NAM nodes when they are available.
add_library(galah_core STATIC
  src/BandSplitter.cpp
  src/Bias.cpp
  src/Bitcrusher.cpp
  src/Chain.cpp
  src/Compressor.cpp
  src/DcBlocker.cpp
  src/Delay.cpp
  src/Echo.cpp
  src/Gain.cpp
  src/Graph.cpp
  src/GraphCalibration.cpp
  src/GraphHandoff.cpp
  src/GraphJson.cpp
  src/GraphState.cpp
  src/LevelCalibration.cpp
  src/LevelCalibrationNodes.cpp
  src/Logic.cpp
  src/Meter.cpp
  src/Mixer.cpp
  src/Modulation.cpp
  src/NoiseGate.cpp
  src/Oscillator.cpp
  src/PitchDetector.cpp
  src/PitchShift.cpp
  src/Product.cpp
  src/Reverb.cpp
  src/Routing.cpp
  src/RuntimeGraph.cpp
  src/SvfProcessor.cpp
  src/Subgraph.cpp
  src/Switch.cpp
  src/Version.cpp
  src/Waveshaper.cpp)

add_library(Galah::galah_core ALIAS galah_core)

target_include_directories(galah_core PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# nlohmann/json is a private implementation detail of the JSON codec.
target_include_directories(galah_core PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../external/json)

target_compile_features(galah_core PUBLIC cxx_std_20)

set_target_properties(galah_core PROPERTIES
  OUTPUT_NAME galah
  CXX_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)
