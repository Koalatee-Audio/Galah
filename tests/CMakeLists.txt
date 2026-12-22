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
  test_graph_state.cpp
  test_mixer.cpp
  test_node_enabled.cpp
  test_parameters.cpp
  test_processor.cpp
  test_product.cpp
  test_switch.cpp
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
target_compile_definitions(galah_tests PRIVATE
  GALAH_GOLDEN_DIR="${CMAKE_CURRENT_SOURCE_DIR}/golden")

# The galah aggregate already carries the NAM runtime when it exists.
if(TARGET galah_nam_runtime)
  target_compile_definitions(galah_tests PRIVATE
    GALAH_TESTS_HAVE_NAM=1
    GALAH_NAM_MODELS_DIR="${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore/example_models")
endif()

add_test(NAME galah_tests COMMAND galah_tests)
