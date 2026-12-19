# ---------------------------------------------------------------------------
# Neural Amp Modeler integration
#
# Kept out of galah proper: the core never references NAM, nor the iPlug-derived
# names its dependencies still use. Products link Galah::galah plus Galah::nam.
# ---------------------------------------------------------------------------
set(GALAH_NAM_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../../external/NeuralAmpModelerCore")

if(NOT EXISTS "${GALAH_NAM_ROOT}/NAM/version.h")
  message(STATUS "galahnam: external/NeuralAmpModelerCore not found; skipping NAM processors")
  return()
endif()

# Headers and defines NAM consumers need.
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
add_library(galah_nam_core OBJECT ${GALAH_NAM_SOURCES})
target_link_libraries(galah_nam_core PRIVATE galah_nam_headers)
target_compile_definitions(galah_nam_core PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)

if(MSVC)
  target_compile_options(galah_nam_core PRIVATE /bigobj /wd4244 /wd4267 /wd4996)
endif()

# The NAM-backed processor nodes.
add_library(galahnam STATIC src/NamProcessors.cpp)
add_library(Galah::galahnam ALIAS galahnam)

target_include_directories(galahnam PUBLIC
  $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>)
target_link_libraries(galahnam PUBLIC Galah::galah_core)
target_link_libraries(galahnam PRIVATE galah_nam_headers)
target_compile_features(galahnam PUBLIC cxx_std_20)
target_compile_definitions(galahnam PUBLIC GALAH_HAVE_NAM=1)

set_target_properties(galahnam PROPERTIES
  CXX_EXTENSIONS OFF
  CXX_STANDARD 20
  CXX_STANDARD_REQUIRED ON)

# The complete NAM runtime for executables: the processor nodes plus the
# registered architecture parsers, delivered as object files so the linker
# cannot drop them. The `galah` aggregate (repository root) carries this, so
# consumers link one target and never see the split.
add_library(galah_nam_runtime INTERFACE)
target_link_libraries(galah_nam_runtime INTERFACE galahnam galah_nam_headers)
target_sources(galah_nam_runtime INTERFACE $<TARGET_OBJECTS:galah_nam_core>)
