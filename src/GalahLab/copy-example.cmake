# Copies the optional GalahLab example document next to the standalone app.
# Run from the GalahLab POST_BUILD step with:
#   -DGALAH_LAB_EXAMPLE_DOCUMENT=<source>
#   -DGALAH_LAB_EXAMPLE_DIRECTORY=<output dir>
# The example folder is optional, and checking here (at build time) means a
# checkout that removed it still builds even without reconfiguring.

if(EXISTS "${GALAH_LAB_EXAMPLE_DOCUMENT}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
      "${GALAH_LAB_EXAMPLE_DOCUMENT}"
      "${GALAH_LAB_EXAMPLE_DIRECTORY}"
    RESULT_VARIABLE galah_lab_copy_result)

  if(NOT galah_lab_copy_result EQUAL 0)
    message(FATAL_ERROR "Failed to copy ${GALAH_LAB_EXAMPLE_DOCUMENT}")
  endif()
endif()
