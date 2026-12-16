add_executable(galah_tests
  test_main.cpp
  test_graph.cpp
  test_graph_runner.cpp
  test_processor.cpp)

target_link_libraries(galah_tests PRIVATE Galah::galah)
target_compile_features(galah_tests PRIVATE cxx_std_20)

if(TARGET GalahUI::galahui)
  target_link_libraries(galah_tests PRIVATE GalahUI::galahui)
  target_compile_definitions(galah_tests PRIVATE GALAH_TESTS_HAVE_UI=1)
endif()

add_test(NAME galah_tests COMMAND galah_tests)
