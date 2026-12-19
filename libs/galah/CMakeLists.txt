# ---------------------------------------------------------------------------
# Core library
# ---------------------------------------------------------------------------
add_library(galah STATIC
  src/BandSplitter.cpp
  src/Chain.cpp
  src/Delay.cpp
  src/GainProcessor.cpp
  src/Graph.cpp
  src/GraphHandoff.cpp
  src/GraphJson.cpp
  src/GraphState.cpp
  src/Mixer.cpp
  src/RuntimeGraph.cpp
  src/SvfProcessor.cpp
  src/Version.cpp)

add_library(Galah::galah ALIAS galah)

target_include_directories(galah PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

# nlohmann/json is a private implementation detail of the JSON codec.
target_include_directories(galah PRIVATE
  ${CMAKE_CURRENT_SOURCE_DIR}/../../external/json)

target_compile_features(galah PUBLIC cxx_std_20)

set_target_properties(galah PROPERTIES
  CXX_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)
