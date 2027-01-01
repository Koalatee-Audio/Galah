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
 * UI or the host, never widen it; ValidateExposedParameters() checks that
 * against a compiled graph.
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
 * One file selection exposed to the product UI: an `exposed_file` node wired
 * to a loader node's file slot. The selected path is stored in the target
 * node's opaque state, so it is saved with the graph and presets like any
 * other document state.
 */
struct ExposedFile
{
  /** Stable product/UI id ("model"); survives graph edits. */
  std::string id;
  /** Display name. */
  std::string name;
  /** Grouping label for the UI; may be empty. */
  std::string group;
  /** File extension filter ("nam", "wav"); empty accepts any file. */
  std::string extension;
  /** Current path from the target node's state; empty when none is set. */
  std::string path;
  /** Target graph node index, or -1 when the exposed file is not wired. */
  int targetNode = -1;
  /** Target file slot name on the node ("file"); empty when unwired. */
  std::string targetSlot;
};

/**
 * One action exposed to the product UI: an `exposed_action` node wired to a
 * target node's action slot (for example a level_normalize node's
 * "calibrate" slot, possibly through subgraph slots).
 */
struct ExposedAction
{
  /** Stable product/UI action id ("normalize_nam"); survives graph edits. */
  std::string id;
  /** Display name. */
  std::string name;
  /** Target graph node index, or -1 when the exposed action is not wired. */
  int targetNode = -1;
  /** Target action slot name on the node ("calibrate"); empty when unwired. */
  std::string targetSlot;
};

/** Resolved target of an exposed action, including a subgraph chain. */
struct ExposedActionTarget
{
  /** Stable ids of the subgraph nodes from the root graph to the target's
   *  containing graph; empty for a top-level target. */
  std::vector<std::uint64_t> scope;
  /** Stable id of the target `level_normalize` node in its graph. */
  std::uint64_t nodeId = 0;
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

/** A product version in MAJOR.MINOR.PATCH form. */
struct ProductVersion
{
  int major = 0;
  int minor = 0;
  int patch = 0;
};

/**
 * Parses a numeric MAJOR.MINOR.PATCH product version. The limits match
 * iPlug's packed 0xVVVVRRMM version field: major 0..65535, minor/patch
 * 0..255.
 */
bool ParseProductVersion(const std::string& text, ProductVersion& version);

/** Metadata a host or a build manifest needs. */
struct ProductMetadata
{
  std::string name;
  std::string manufacturer;
  /** Four-character plugin id ("BnCk"); empty while drafting. */
  std::string uniqueId;
  /** Semantic product version ("0.1.0"), stored on the product/UI side. */
  std::string version = "0.1.0";
  /** Target formats ("app", "vst3", "clap"); empty while drafting. */
  std::vector<std::string> formats;
};

/** One problem found while validating exposure or product metadata; message
 *  names the field and entry. */
struct ProductError
{
  std::string message;
};

/**
 * Derives the exposed parameter view from a graph's explicit exposed nodes,
 * sorted by (NodeDesc::displayOrder, node index). `exposed_value` nodes expose
 * their `value` input; `exposed_output` nodes expose a display-only output (always Output-flagged).
 * The default value comes from the node's `value` parameter.
 */
std::vector<ExposedParameter> DeriveExposedParameters(const GraphDesc& graph);

/**
 * Checks the exposure configuration on exposed nodes: unique product ids,
 * valid ranges/defaults, positive skew/display scale and (when graph is
 * non-null) resolution of each node's value path in the compiled namespace.
 * Display names come from NodeDesc::name with a plain type fallback, so they
 * need no validation.
 */
bool ValidateExposedParameters(const GraphDesc& graph, const RuntimeGraph* compiled,
                               std::vector<ProductError>& errors);

/** Derives the exposed file-selector view from exposed_file nodes and file
 *  wires, sorted by (NodeDesc::displayOrder, node index). */
std::vector<ExposedFile> DeriveExposedFiles(const GraphDesc& graph);

/** Checks exposed_file configuration: unique non-empty ids (no collision with
 *  numeric exposed ids) and a wired target file slot. */
bool ValidateExposedFiles(const GraphDesc& graph, std::vector<ProductError>& errors);

/** Derives the exposed action view from exposed_action nodes and action
 *  wires, sorted by (NodeDesc::displayOrder, node index). */
std::vector<ExposedAction> DeriveExposedActions(const GraphDesc& graph);

/** Checks exposed_action configuration: unique non-empty ids (no collision
 *  with numeric or file exposed ids) and a wired target action slot. */
bool ValidateExposedActions(const GraphDesc& graph, std::vector<ProductError>& errors);

/** Resolves an exposed action id through its action wire (and any subgraph
 *  action slots) to the target `level_normalize` node and its scope chain. */
bool ResolveExposedActionTarget(const GraphDesc& graph, const RuntimeGraph& live,
                                const std::string& actionId, ExposedActionTarget& target,
                                std::string& error);

/** Checks product metadata (name, four-character unique id). */
bool ValidateProductMetadata(const ProductMetadata& product,
                             std::vector<ProductError>& errors);

/** Index of a graph parameter path in graph's flattened namespace, or -1. */
int FindParameterIndex(const RuntimeGraph& graph, const std::string& path);

/**
 * True when path resolves to an active entry in graph. A missing path is
 * inactive; a path whose owning node is switched off is inactive too.
 */
bool IsParameterActive(const RuntimeGraph& graph, const std::string& path);
} // namespace galah
