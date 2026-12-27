# galah_add_product(): one call creates a product's plugin targets from its
# studio archive (`.galahstudio.zip`).
#
# galah_add_product(<name>
#   DESCRIPTOR <file>          `.galahstudio.zip` archive
#   SOURCES <files...>         the product's plugin sources
#   [LINK <targets...>]        libraries, usually Galah::galahhost
#   [FORMATS <formats...>]     iPlug formats; defaults to APP)
#
# The zip bytes are embedded as kProductArchiveData / kProductArchiveSize and
# the project metadata is validated here from the zip. product.version is
# converted to PLUG_VERSION_HEX (0xVVVVRRMM) and PLUG_VERSION_STR and passed
# to iPlug as compile definitions for every product target.

function(galah_add_product name)
  cmake_parse_arguments(ARG "" "DESCRIPTOR" "SOURCES;LINK;FORMATS" ${ARGN})

  if(NOT ARG_DESCRIPTOR)
    message(FATAL_ERROR "galah_add_product(${name}): DESCRIPTOR is required")
  endif()

  if(NOT ARG_FORMATS)
    set(ARG_FORMATS APP)
  endif()

  get_filename_component(descriptor "${ARG_DESCRIPTOR}" ABSOLUTE
    BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
  # The archive is read here at configure time: reconfigure when it changes.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${descriptor}")

  string(TOLOWER "${descriptor}" descriptor_lower)

  if(NOT descriptor_lower MATCHES "\\.zip$")
    message(FATAL_ERROR
      "galah_add_product(${name}): DESCRIPTOR must be a .galahstudio.zip archive")
  endif()

  set(extract_dir "${CMAKE_CURRENT_BINARY_DIR}/${name}StudioMetadata")
  file(REMOVE_RECURSE "${extract_dir}")
  file(MAKE_DIRECTORY "${extract_dir}")
  execute_process(
    COMMAND "${CMAKE_COMMAND}" -E tar xf "${descriptor}"
    WORKING_DIRECTORY "${extract_dir}"
    RESULT_VARIABLE tar_result)

  if(NOT tar_result EQUAL 0)
    message(FATAL_ERROR
      "galah_add_product(${name}): could not extract ${ARG_DESCRIPTOR}")
  endif()

  set(project_file "${extract_dir}/project.galahstudio.json")

  if(NOT EXISTS "${project_file}")
    message(FATAL_ERROR
      "galah_add_product(${name}): ${ARG_DESCRIPTOR} has no project.galahstudio.json")
  endif()

  file(READ "${project_file}" project_json)
  string(JSON product_name ERROR_VARIABLE json_error GET "${project_json}" product name)

  if(json_error OR product_name STREQUAL "")
    message(FATAL_ERROR
      "galah_add_product(${name}): ${ARG_DESCRIPTOR} has no product.name")
  endif()

  string(JSON unique_id ERROR_VARIABLE json_error GET "${project_json}" product uniqueId)

  if(json_error OR NOT unique_id MATCHES "^....$")
    message(FATAL_ERROR
      "galah_add_product(${name}): ${ARG_DESCRIPTOR} needs a four-character product.uniqueId")
  endif()

  # Product version comes from the studio project; older project v1 archives
  # without the field default to 0.1.0 (same migration as StudioProject).
  string(JSON product_version ERROR_VARIABLE json_error GET "${project_json}" product version)

  if(json_error OR product_version STREQUAL "")
    set(product_version "0.1.0")
  endif()

  if(NOT product_version MATCHES "^([0-9]+)\\.([0-9]+)\\.([0-9]+)$")
    message(FATAL_ERROR
      "galah_add_product(${name}): ${ARG_DESCRIPTOR} needs product.version as MAJOR.MINOR.PATCH")
  endif()

  set(version_major "${CMAKE_MATCH_1}")
  set(version_minor "${CMAKE_MATCH_2}")
  set(version_patch "${CMAKE_MATCH_3}")
  foreach(part version_major version_minor version_patch)
    string(REGEX REPLACE "^0+([0-9])" "\\1" ${part} "${${part}}")
  endforeach()

  if(version_major GREATER 65535 OR version_minor GREATER 255 OR
     version_patch GREATER 255)
    message(FATAL_ERROR
      "galah_add_product(${name}): product.version ${product_version} is out of range")
  endif()

  # iPlug packs the version as 0xVVVVRRMM (major 16 bits, minor and patch 8).
  math(EXPR version_number "${version_major} * 65536 + ${version_minor} * 256 + ${version_patch}")
  math(EXPR version_hex "${version_number}" OUTPUT_FORMAT HEXADECIMAL)

  file(READ "${descriptor}" hex HEX)

  if(hex STREQUAL "")
    set(bytes "")
  else()
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
  endif()

  file(SIZE "${descriptor}" archive_size)
  set(GALAH_PRODUCT_DESCRIPTOR "${ARG_DESCRIPTOR}")
  set(GALAH_ARCHIVE_BYTES "${bytes}")
  set(GALAH_ARCHIVE_SIZE "${archive_size}")

  set(generated "${CMAKE_CURRENT_BINARY_DIR}/${name}ProductArchive.cpp")
  configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ProductArchive.cpp.in"
    "${generated}" @ONLY)
  file(REMOVE_RECURSE "${extract_dir}")

  set(product_args
    SOURCES ${ARG_SOURCES} "${generated}"
    FORMATS ${ARG_FORMATS}
    DEFINES
      "PLUG_VERSION_HEX=${version_hex}"
      "PLUG_VERSION_STR=\"${product_version}\""
  )

  if(ARG_LINK)
    list(APPEND product_args LINK ${ARG_LINK})
  endif()

  iplug_add_plugin(${name} ${product_args})
endfunction()
