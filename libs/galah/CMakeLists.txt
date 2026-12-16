# ---------------------------------------------------------------------------
# Neural Amp Modeler core (optional)
# ---------------------------------------------------------------------------
set(GALAH_NAM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../external/NeuralAmpModelerCore")

option(GALAH_BUILD_NAM "Build the NAM/IR processors (requires external/NeuralAmpModelerCore)" ON)

if(GALAH_BUILD_NAM AND EXISTS "${GALAH_NAM_ROOT}/NAM/version.h")
  set(GALAH_HAVE_NAM ON)

  # Headers and defines NAM consumers need. Kept apart from the objects so they
  # can be attached without pulling the NAM objects into galah.lib.
  add_library(galah_nam_headers INTERFACE)
  target_include_directories(galah_nam_headers INTERFACE
    "${GALAH_NAM_ROOT}"
    "${GALAH_NAM_ROOT}/NAM"
    "${GALAH_NAM_ROOT}/Dependencies/eigen"
    "${GALAH_NAM_ROOT}/Dependencies/nlohmann"
    "${GALAH_NAM_ROOT}/Dependencies/AudioDSPTools"
    "${GALAH_NAM_ROOT}/Dependencies/AudioDSPTools/dsp")
  target_compile_features(galah_nam_headers INTERFACE cxx_std_20)
  target_compile_definitions(galah_nam_headers INTERFACE NAM_ENABLE_A2_FAST)

  # OBJECT, not STATIC: the architecture parsers register themselves from
  # static initializers, and a static library would let the linker drop the
  # unreferenced object files, making every model fail to load at runtime.
  file(GLOB_RECURSE GALAH_NAM_SOURCES CONFIGURE_DEPENDS "${GALAH_NAM_ROOT}/NAM/*.cpp")

  add_library(galah_nam OBJECT ${GALAH_NAM_SOURCES})
  target_link_libraries(galah_nam PRIVATE galah_nam_headers)
  target_compile_definitions(galah_nam PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

  if(MSVC)
    target_compile_options(galah_nam PRIVATE /bigobj /wd4244 /wd4267 /wd4996)
  endif()

  # Executables that need the NAM runtime (the tests today, products later)
  # link Galah::nam for the headers and add $<TARGET_OBJECTS:galah_nam> to
  # their sources so the registered parsers are kept. galah.lib itself never
  # embeds the objects, so the final product keeps control of the NAM runtime
  # it links.
  add_library(galah_nam_runtime INTERFACE)
  target_link_libraries(galah_nam_runtime INTERFACE galah_nam_headers)
  add_library(Galah::nam ALIAS galah_nam_runtime)
endif()

# ---------------------------------------------------------------------------
# Core library
# ---------------------------------------------------------------------------
add_library(galah STATIC
  src/BandSplitter.cpp
  src/GainProcessor.cpp
  src/Graph.cpp
  src/RuntimeGraph.cpp
  src/SvfProcessor.cpp
  src/Version.cpp)

add_library(Galah::galah ALIAS galah)

target_include_directories(galah PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)

target_compile_features(galah PUBLIC cxx_std_20)

if(GALAH_HAVE_NAM)
  target_sources(galah PRIVATE src/NamProcessors.cpp)
  target_link_libraries(galah PRIVATE galah_nam_headers)
  target_compile_definitions(galah PUBLIC GALAH_HAVE_NAM=1)
endif()

set_target_properties(galah PROPERTIES
  CXX_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)
