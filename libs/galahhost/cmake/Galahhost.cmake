# galah_add_product(): one call creates a product's plugin targets from its
# document.
#
# galah_add_product(<name>
#   DESCRIPTOR <file>          the product document (required)
#   SOURCES <files...>         the product's plugin sources
#   [RESOURCES <files...>]     fonts, images and other data
#   [LINK <targets...>]        libraries, usually Galah::galahhost
#   [FORMATS <formats...>]     iPlug formats; defaults to APP)
#
# The document is embedded as kProductDocumentJson in a generated source, so
# the product reads it without a file next to the binary. The document's
# product metadata is validated here rather than at runtime.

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

  set(generated "${CMAKE_CURRENT_BINARY_DIR}/${name}ProductDocument.cpp")
  configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/ProductDocument.cpp.in"
    "${generated}" @ONLY)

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
