#pragma once

#include <map>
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
  ParameterFlags flags = ParameterFlags::None;
  /** Optional display names for stepped values. */
  std::vector<std::string> valueLabels;
};

/** One graph parameter a macro drives, with its weight and offset. */
struct MacroTarget
{
  /** Graph parameter path. */
  std::string path;
  double scale = 1.0;
  double offset = 0.0;
};

/**
 * One control that drives several graph parameters: the host and the UI see
 * the macro, and the UI thread writes each target as offset + scale * value.
 * It is not part of the audio path.
 */
struct Macro
{
  /** Stable product id, unique among parameters and macros. */
  std::string id;
  std::string name;
  /** Host-facing range and default of the macro control. */
  double minValue = 0.0;
  double maxValue = 1.0;
  double defaultValue = 0.0;
  std::vector<MacroTarget> targets;
};

/**
 * One derived graph parameter: a named formula over other product values.
 * The kind decides which arguments it reads ("tempo_sync" takes "division").
 */
struct Calculation
{
  /** Graph parameter path it writes. */
  std::string target;
  /** Named kind; the evaluator decides which arguments it uses. */
  std::string kind;
  /** Kind-specific arguments, e.g. {"division": "1/32"}. */
  std::map<std::string, std::string> arguments;
};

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

/**
 * The headless half of a product document: the graph plus the parameter map,
 * macros and metadata that a host and the runtime need. The editor half (node
 * positions and the UI spec) lives in galahiplug and is joined by the app.
 */
struct ProductDescriptor
{
  /** Format version written by SaveProductJson and accepted by LoadProductJson. */
  static constexpr int kVersion = 1;

  GraphDesc graph;
  std::vector<ExposedParameter> parameters;
  std::vector<Macro> macros;
  std::vector<Calculation> calculations;
  ProductMetadata product;
};

/** One problem found in a descriptor; message names the field and entry. */
struct ProductError
{
  std::string message;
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
 * Serializes only the product sections (parameters, macros, product metadata)
 * as one JSON object, so an editor document can embed them next to its own
 * fields without duplicating the codec. The graph is not included.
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
 * path and macro target must also resolve in its flattened namespace and an
 * exposed range must stay inside the graph parameter's declared domain.
 * Returns true when no error was added.
 */
bool ValidateProduct(const ProductDescriptor& descriptor, const RuntimeGraph* graph,
                     std::vector<ProductError>& errors);

/** Index of a graph parameter path in graph's flattened namespace, or -1. */
int FindParameterIndex(const RuntimeGraph& graph, const std::string& path);

/**
 * Writes a macro value into the graph store: every target becomes
 * offset + scale * value, clamped to the target's declared domain. Runs on the
 * UI thread; the audio thread only sees the resulting plain values.
 * Returns true when a target flagged RequiresPrepare changed, so the caller
 * can schedule a graph rebuild.
 */
bool ApplyMacro(const Macro& macro, double value, RuntimeGraph& graph);

/**
 * Fraction of a whole note for a division string: "1/8" is an eighth note,
 * "1/8." dotted (x1.5) and "1/8t" a triplet (x2/3). Returns 0 when unparsable.
 * Shared by the calculation and the UI so the label and the value agree.
 */
double NoteDivisionFraction(std::string_view division);

/**
 * Ready-to-run calculations: every target resolved to a store index and every
 * argument parsed once, off the audio thread, so Process() only does
 * arithmetic and writes plain atomics.
 */
class CalculationRuntime
{
public:
  /** Resolves the descriptor's calculations against graph. sampleRate feeds
   *  the time conversions. Reports every problem in error and returns false
   *  when one remains. */
  bool Prepare(const ProductDescriptor& descriptor, const RuntimeGraph& graph,
               double sampleRate, std::string& error);

  /** Writes every derived target: tempo-synced values for the host tempo and
   *  unit conversions from their source parameters, clamped to each target's
   *  declared domain. Allocation free, so it can run from the audio thread (or
   *  the UI thread in the lab). Returns true when a target flagged
   *  RequiresPrepare changed, so the caller can schedule a graph rebuild. */
  bool Process(RuntimeGraph& graph, double hostTempoBpm) const;

  bool IsEmpty() const { return mTempoEntries.empty() && mConversionEntries.empty(); }

private:
  enum class Conversion
  {
    Multiply,
    ToDb,
    FromDb
  };

  struct Target
  {
    int index = -1;
    // The declared domain, so a calculation never widens it.
    double minValue = 0.0;
    double maxValue = 0.0;
    bool requiresPrepare = false;
  };

  struct TempoEntry
  {
    Target target;
    // Note length as a fraction of a whole note.
    double fraction = 0.0;
  };

  struct ConversionEntry
  {
    Target target;
    int sourceIndex = -1;
    Conversion conversion = Conversion::Multiply;
    double factor = 1.0;
  };

  std::vector<TempoEntry> mTempoEntries;
  std::vector<ConversionEntry> mConversionEntries;
};
} // namespace galah
