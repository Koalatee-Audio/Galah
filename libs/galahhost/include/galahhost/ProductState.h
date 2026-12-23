#pragma once

#include <string>
#include <vector>

namespace galah::host
{
/** Version of the product state blob written by SaveProductState(). */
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
 * success. A newer version is rejected; there is no older version to migrate.
 */
bool LoadProductState(const std::vector<unsigned char>& blob, ProductState& state,
                      ProductStateError& error);
} // namespace galah::host
