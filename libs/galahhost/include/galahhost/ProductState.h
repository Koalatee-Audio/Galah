#pragma once

#include <string>
#include <vector>

namespace galah::host
{
/**
 * Version of the product state blob written by SaveProductState().
 *
 * Migration path: a newer version is always rejected as a whole (a build
 * cannot know what fields it would drop). An older version is upgraded by a
 * version switch in LoadProductState() before its fields are read, never
 * reinterpreted. Version 1 is the current format. DBLR v3 state is not a
 * product state blob (it has no GLSP header): Dropbear Loader adapts its own
 * chunk into a ProductState when it adopts galahhost (see
 * docs/design/state-versions.md).
 */
inline constexpr int kProductStateVersion = 1;

/**
 * The host-visible state of a product: the graph document's binary chunk and
 * every host parameter value in host order (exposed parameters, macros and the
 * footswitch). The product fills the graph from galah::SaveGraphState() and
 * the values from its iPlug parameters.
 */
struct ProductState
{
  std::vector<unsigned char> graph;
  std::vector<double> parameters;
};

/** Serializes the state into the versioned blob the host chunk carries. */
std::vector<unsigned char> SaveProductState(const ProductState& state);

/** Why a product state blob could not be read. */
enum class ProductStateErrorCode
{
  Empty,
  UnknownVersion,
  Truncated,
  InvalidData,
};

struct ProductStateError
{
  ProductStateErrorCode code = ProductStateErrorCode::Empty;
  std::string message;
};

/**
 * Parses a blob written by SaveProductState(). The target is only replaced on
 * success. A newer version is rejected; an older one is upgraded in place
 * before its fields are read (version 1 is currently the only version).
 */
bool LoadProductState(const std::vector<unsigned char>& blob, ProductState& state,
                      ProductStateError& error);
} // namespace galah::host
