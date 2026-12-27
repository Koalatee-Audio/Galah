#pragma once

#include <string>
#include <string_view>
#include <vector>

#include "galah/Graph.h"
#include "galah/Parameter.h"

namespace galah
{
class RuntimeGraph;

/**
 * One graph parameter exposed by a product: a curated entry from the graph's
 * flattened namespace with a stable product id and its own display policy.
 *
 * The graph keeps the honest domain. The exposed range may narrow it for the
 * UI or the host, never widen it; ValidateProduct() checks that against a
 * compiled graph.
 */
struct ExposedParameter
{
  /** Stable product id ("drive"); survives graph edits. */
  std::string id;
  /** Graph parameter path: "n<nodeId>/<parameter id>". */
  std::string path;
  /** Display name. */
  std::string name;
  /** Grouping label for the UI and the host ("Amp"); may be empty. */
  std::string group;
  double minValue = 0.0;
  double maxValue = 0.0;
  double defaultValue = 0.0;
  /** Display skew (1 = linear); must be positive. */
  double skew = 1.0;
  /** Display unit ("dB", "Hz"); may be empty. */
  std::string unit;
  /** Multiplier applied when the value is displayed (100 for linear gain as
   *  percent); the stored and host values stay unscaled. */
  double displayScale = 1.0;
  ParameterFlags flags = ParameterFlags::None;
  /** Optional display names for stepped values. */
  std::vector<std::string> valueLabels;
};

/**
 * How an exposed parameter is offered to a host or a preview control:
 * a toggle (Boolean, 0/1), a choice (Stepped with at least two labels on an
 * integer range), or a continuous number. Both the product host registration
 * and the lab preview derive their parameter from this one classification.
 */
struct HostParameterDomain
{
  enum class Kind
  {
    Continuous,
    Toggle,
    Choice
  };

  Kind kind = Kind::Continuous;
  double minValue = 0.0;
  double maxValue = 1.0;
  double defaultValue = 0.0;
  /** Two labels for Toggle (Off/On by default), one per value for Choice. */
  std::vector<std::string> valueLabels;
};

/** Classifies an exposed parameter and resolves the real domain it presents. */
HostParameterDomain HostParameterDomainOf(const ExposedParameter& parameter);

/** Metadata a host or a build manifest needs. */
struct ProductMetadata
{
  std::string name;
  std::string manufacturer;
  /** Four-character plugin id ("BnCk"); empty while drafting. */
  std::string uniqueId;
  /** Target formats ("app", "vst3", "clap"); empty while drafting. */
  std::vector<std::string> formats;
};

/** One problem found in a descriptor; message names the field and entry. */
struct ProductError
{
  std::string message;
};

/**
 * Derives the exposed parameter view from a graph's explicit exposed nodes, in
 * graph node order. `exposed_value` nodes expose their `value` input;
 * `exposed_output` nodes expose a display-only output (always Output-flagged).
 * The default value comes from the node's `value` parameter.
 */
std::vector<ExposedParameter> DeriveExposedParameters(const GraphDesc& graph);

/**
 * Checks the exposure configuration on exposed nodes: unique product ids,
 * names, valid ranges/defaults, positive skew/display scale and (when graph is
 * non-null) resolution of each node's value path in the compiled namespace.
 */
bool ValidateExposedParameters(const GraphDesc& graph, const RuntimeGraph* compiled,
                               std::vector<ProductError>& errors);

/** Checks product metadata (name, four-character unique id). */
bool ValidateProductMetadata(const ProductMetadata& product,
                             std::vector<ProductError>& errors);

/**
 * The headless half of a product document: the graph plus the exposed
 * parameter policy and metadata that a host and the runtime need. The editor
 * half (node positions and the UI spec) lives in galahiplug and is joined by
 * the app.
 *
 * Logic (macros, calculations, control mapping) lives in the graph itself as
 * logic nodes and control wires; there are no separate product-level lists.
 */
struct ProductDescriptor
{
  /** Format version written by SaveProductJson and accepted by LoadProductJson. */
  static constexpr int kVersion = 3;

  GraphDesc graph;
  std::vector<ExposedParameter> parameters;
  ProductMetadata product;
};

/** Serializes the descriptor as versioned JSON (the graph uses its own codec). */
std::string SaveProductJson(const ProductDescriptor& descriptor);

/**
 * Parses JSON written by SaveProductJson(). The target is only replaced on
 * success; malformed documents, a newer version and invalid fields are
 * reported through error.
 */
bool LoadProductJson(const std::string& json, ProductDescriptor& descriptor,
                     ProductError& error);

/**
 * Serializes only the product sections (parameters, product metadata) as one
 * JSON object, so an editor document can embed them next to its own fields
 * without duplicating the codec. The graph is not included.
 */
std::string SaveProductSectionsJson(const ProductDescriptor& descriptor);

/**
 * Reads sections written by SaveProductSectionsJson() into descriptor,
 * keeping its graph. Same failure rules as LoadProductJson.
 */
bool LoadProductSectionsJson(const std::string& json, ProductDescriptor& descriptor,
                             ProductError& error);

/**
 * Checks ids, ranges and references. When graph is non-null, every exposed
 * path must also resolve in its flattened namespace and an exposed range must
 * stay inside the graph parameter's declared domain.
 * Returns true when no error was added.
 */
bool ValidateProduct(const ProductDescriptor& descriptor, const RuntimeGraph* graph,
                      std::vector<ProductError>& errors);

/** Index of a graph parameter path in graph's flattened namespace, or -1. */
int FindParameterIndex(const RuntimeGraph& graph, const std::string& path);

/**
 * True when path resolves to an active entry in graph. A missing path is
 * inactive; a path whose owning node is switched off is inactive too.
 */
bool IsParameterActive(const RuntimeGraph& graph, const std::string& path);
} // namespace galah
