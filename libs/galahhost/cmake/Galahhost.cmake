# galah_add_product(): one call creates a product's plugin targets from its
# studio archive (`.galahstudio.zip`) or the legacy single product document.
#
# galah_add_product(<name>
#   DESCRIPTOR <file>          `.galahstudio.zip` archive or legacy JSON
#   SOURCES <files...>         the product's plugin sources
#   [RESOURCES <files...>]     extra fonts/images (legacy products)
#   [LINK <targets...>]        libraries, usually Galah::galahhost
#   [FORMATS <formats...>]     iPlug formats; defaults to APP)
#
# For a studio archive the zip bytes are embedded as kProductArchiveData /
# kProductArchiveSize and the project metadata is validated here from the zip.
# For a legacy JSON document it is embedded as kProductDocumentJson.

function(galah_add_product name)
  cmake_parse_arguments(ARG "" "DESCRIPTOR" "SOURCES;RESOURCES;LINK;FORMATS" ${ARGN})

  if(NOT ARG_DESCRIPTOR)
    message(FATAL_ERROR "galah_add_product(${name}): DESCRIPTOR is required")
  endif()

  if(NOT ARG_FORMATS)
    set(ARG_FORMATS APP)
  endif()

  get_filename_component(descriptor "${ARG_DESCRIPTOR}" ABSOLUTE
    BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
  # The document is read here at configure time: reconfigure when it changes.
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${descriptor}")

  # Embed the resources as data: fonts are looked up by family (file stem),
  # images by file name, and the document references them by those names.
  # Nothing is deployed loose next to the binary.
  set(GALAH_ASSET_ARRAYS "")
  set(GALAH_ASSET_TABLE "")
  set(GALAH_ASSET_COUNT 0)

  foreach(resource IN LISTS ARG_RESOURCES)
    get_filename_component(absolute "${resource}" ABSOLUTE
      BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

    if(NOT EXISTS "${absolute}")
      message(FATAL_ERROR
        "galah_add_product(${name}): resource not found: ${resource}")
    endif()

    file(READ "${absolute}" hex HEX)

    if(hex STREQUAL "")
      set(bytes "0")
    else()
      string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," bytes "${hex}")
    endif()

    get_filename_component(extension "${absolute}" EXT)
    get_filename_component(stem "${absolute}" NAME_WE)
    get_filename_component(filename "${absolute}" NAME)

    if(extension MATCHES "^\\.(ttf|otf)$")
      set(asset_name "${stem}")
      set(asset_is_font 1)
    else()
      set(asset_name "${filename}")
      set(asset_is_font 0)
    endif()

    string(APPEND GALAH_ASSET_ARRAYS
      "const unsigned char kAsset${GALAH_ASSET_COUNT}[] = {${bytes}};\n")
    string(APPEND GALAH_ASSET_TABLE
      "  {\"${asset_name}\", kAsset${GALAH_ASSET_COUNT}, static_cast<int>(sizeof(kAsset${GALAH_ASSET_COUNT})), ${asset_is_font} != 0},\n")
    math(EXPR GALAH_ASSET_COUNT "${GALAH_ASSET_COUNT} + 1")
  endforeach()

  if(GALAH_ASSET_COUNT EQUAL 0)
    set(GALAH_ASSET_TABLE "  {\"\", nullptr, 0, false},\n")
  endif()

  string(TOLOWER "${descriptor}" descriptor_lower)
  set(is_archive FALSE)

  if(descriptor_lower MATCHES "\\.zip$")
    set(is_archive TRUE)
  endif()

  if(is_archive)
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
  else()
    file(READ "${descriptor}" document)

    # The document is the product: its metadata must be complete.
    string(JSON product_name ERROR_VARIABLE json_error GET "${document}" product name)

    if(json_error OR product_name STREQUAL "")
      message(FATAL_ERROR "galah_add_product(${name}): ${ARG_DESCRIPTOR} has no product.name")
    endif()

    string(JSON unique_id ERROR_VARIABLE json_error GET "${document}" product uniqueId)

    if(json_error OR NOT unique_id MATCHES "^....$")
      message(FATAL_ERROR
        "galah_add_product(${name}): ${ARG_DESCRIPTOR} needs a four-character product.uniqueId")
    endif()

    # Embed the document as a raw string in a generated source.
    set(GALAH_PRODUCT_DESCRIPTOR "${ARG_DESCRIPTOR}")
    set(GALAH_PRODUCT_DOCUMENT "${document}")
    set(GALAH_PRODUCT_DELIMITER "GalPrd")

    string(FIND "${document}" ")${GALAH_PRODUCT_DELIMITER}\"" collision)

    if(NOT collision EQUAL -1)
      message(FATAL_ERROR
        "galah_add_product(${name}): the document contains the raw-string delimiter")
    endif()

    set(generated "${CMAKE_CURRENT_BINARY_DIR}/${name}ProductDocument.cpp")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ProductDocument.cpp.in"
      "${generated}" @ONLY)
  endif()

  set(product_args
    SOURCES ${ARG_SOURCES} "${generated}"
    FORMATS ${ARG_FORMATS})

  if(ARG_RESOURCES)
    list(APPEND product_args RESOURCES ${ARG_RESOURCES})
  endif()

  if(ARG_LINK)
    list(APPEND product_args LINK ${ARG_LINK})
  endif()

  iplug_add_plugin(${name} ${product_args})
endfunction()
