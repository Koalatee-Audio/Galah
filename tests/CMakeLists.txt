set(GALAH_TEST_SOURCES
  test_main.cpp
  test_band_splitter.cpp
  test_chain.cpp
  test_delay.cpp
  test_graph.cpp
  test_graph_handoff.cpp
  test_graph_json.cpp
  test_graph_runner.cpp
  test_graph_state.cpp
  test_mixer.cpp
  test_parameters.cpp
  test_processor.cpp)

if(TARGET Galah::nam)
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

if(TARGET Galah::galahiplug)
  target_link_libraries(galah_tests PRIVATE Galah::galahiplug)
  target_compile_definitions(galah_tests PRIVATE GALAH_TESTS_HAVE_IPLUG=1)
endif()

if(TARGET Galah::nam)
  target_link_libraries(galah_tests PRIVATE Galah::nam)
  target_compile_definitions(galah_tests PRIVATE
    GALAH_TESTS_HAVE_NAM=1
    GALAH_NAM_MODELS_DIR="${CMAKE_SOURCE_DIR}/external/NeuralAmpModelerCore/example_models")
endif()

add_test(NAME galah_tests COMMAND galah_tests)
