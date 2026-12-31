set(GALAH_TEST_SOURCES
  test_main.cpp
  test_band_splitter.cpp
  test_bias.cpp
  test_chain.cpp
  test_dc_block.cpp
  test_delay.cpp
  test_echo.cpp
  test_gain.cpp
  test_graph.cpp
  test_graph_handoff.cpp
  test_graph_json.cpp
  test_graph_runner.cpp
  test_graph_calibration.cpp
  test_graph_state.cpp
  test_level_calibration.cpp
  test_level_nodes.cpp
  test_logic.cpp
  test_meter.cpp
  test_mixer.cpp
  test_modulation.cpp
  test_processors.cpp
  test_node_enabled.cpp
  test_parameters.cpp
  test_pitch.cpp
  test_processor.cpp
  test_product.cpp
  test_product_presets.cpp
  test_product_runtime.cpp
  test_product_state.cpp
  test_routing.cpp
  test_stereo.cpp
  test_structural_switch.cpp
  test_switch.cpp
  test_svf.cpp
  test_synthesis.cpp
  test_waveshaper.cpp)

if(TARGET galah_nam_runtime)
  list(APPEND GALAH_TEST_SOURCES test_band_path.cpp test_nam.cpp)
endif()

add_executable(galah_tests ${GALAH_TEST_SOURCES})

# AddressSanitizer links against a runtime DLL that is not on PATH; put it next
# to the test executable so the tests can start from any shell.
if(MSVC AND CMAKE_CXX_FLAGS MATCHES "fsanitize=address")
  get_filename_component(GALAH_COMPILER_DIR "${CMAKE_CXX_COMPILER}" DIRECTORY)

  add_custom_command(TARGET galah_tests POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_if_different
      "${GALAH_COMPILER_DIR}/clang_rt.asan_dynamic-x86_64.dll"
      "${GALAH_COMPILER_DIR}/clang_rt.asan_dbg_dynamic-x86_64.dll"
      "$<TARGET_FILE_DIR:galah_tests>"
    VERBATIM)
endif()

target_link_libraries(galah_tests PRIVATE Galah::galah)
target_compile_features(galah_tests PRIVATE cxx_std_20)

# The product runtime is headless: galahhost's runtime plus the document codec
# compile into the test executable without iPlug2 or the editor.
if(TARGET galahhost)
  target_sources(galah_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/libs/galahiplug/src/CalibrationRunner.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahiplug/src/GraphDocument.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahiplug/src/StudioProject.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahiplug/src/UiSpec.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ArchiveResources.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ProductPresets.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ProductRuntime.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ProductSettings.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/ProductState.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/StandardRegistry.cpp
    ${CMAKE_SOURCE_DIR}/libs/galahhost/src/TapTempo.cpp)
  target_include_directories(galah_tests PRIVATE
    ${CMAKE_SOURCE_DIR}/libs/galahiplug/include
    ${CMAKE_SOURCE_DIR}/libs/galahhost/include
    ${CMAKE_SOURCE_DIR}/external/json)
  target_compile_definitions(galah_tests PRIVATE GALAH_TESTS_HAVE_GALAHHOST=1)
  target_sources(galah_tests PRIVATE test_product_settings.cpp test_recipes.cpp
    test_studio_project.cpp test_tap_tempo.cpp test_ui_spec.cpp)
endif()
target_compile_definitions(galah_tests PRIVATE
  GALAH_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden"
  GALAH_DOCS_DIR="${CMAKE_SOURCE_DIR}/docs"
  GALAH_SOURCE_DIR="${CMAKE_SOURCE_DIR}")

# The galah aggregate already carries the NAM runtime when it exists.
if(TARGET galah_nam_runtime)
  target_compile_definitions(galah_tests PRIVATE
    GALAH_TESTS_HAVE_NAM=1
    GALAH_NAM_MODELS_DIR="${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore/example_models")
endif()

add_test(NAME galah_tests COMMAND galah_tests)

# A minimal CLAP host that checks a product's state round-trip headlessly,
# using the CLAP headers vendored with iPlug2.
if(GALAH_HAVE_IPLUG2)
  add_executable(clap_state_check clap-state-check/main.cpp)
  target_include_directories(clap_state_check PRIVATE
    ${GALAH_IPLUG2_ROOT}/Dependencies/IPlug/CLAP_SDK/include)
  target_compile_features(clap_state_check PRIVATE cxx_std_20)
  target_link_libraries(clap_state_check PRIVATE ${CMAKE_DL_LIBS})
endif()
