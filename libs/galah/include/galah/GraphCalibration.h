#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "galah/Graph.h"
#include "galah/LevelCalibration.h"
#include "galah/Processor.h"
#include "galah/ProcessorRegistry.h"

namespace galah
{
class RuntimeGraph;

/** Result of calibrating one `level_normalize` node. */
struct NodeCalibrationResult
{
  /** Index in the supplied GraphDesc. */
  NodeId node = kInvalidNode;
  /** Stable NodeDesc::id of the node (0 when unassigned). */
  std::uint64_t stableId = 0;
  double gainDb = 0.0;
  /** The selected metric (level or loudness) measured before this node's gain. */
  double measuredDb = 0.0;
  /** Probe peak estimated before this node's gain. */
  double peakDb = 0.0;
  bool clamped = false;
  /** Slice fingerprint for dirty tracking and stale-result rejection; 0 when
   *  the slice could not be resolved. */
  std::uint64_t fingerprint = 0;
  /** Stable ids of nested `level_normalize` nodes inside this node's slice;
   *  their fresh gains are frozen into this result's measurement. */
  std::vector<std::uint64_t> innerNormalizerIds;
  /** Empty when this node calibrated; otherwise diagnostics naming it. */
  std::string error;

  bool Succeeded() const { return error.empty(); }
};

/** Results for every `level_normalize` node, in graph node order. */
struct GraphCalibrationResult
{
  std::vector<NodeCalibrationResult> nodes;

  bool Succeeded() const
  {
    for (const NodeCalibrationResult& node : nodes)
    {
      if (!node.Succeeded())
        return false;
    }

    return true;
  }

  const NodeCalibrationResult* FindByStableId(std::uint64_t stableId) const
  {
    for (const NodeCalibrationResult& node : nodes)
    {
      if (node.stableId == stableId)
        return &node;
    }

    return nullptr;
  }

  const NodeCalibrationResult* FindByNode(NodeId nodeId) const
  {
    for (const NodeCalibrationResult& node : nodes)
    {
      if (node.node == nodeId)
        return &node;
    }

    return nullptr;
  }
};

/**
 * Headless calibration service. For every `level_normalize` node in `graph`,
 * builds its slice (the nodes between its referenced `level_probe` and its
 * input), renders the deterministic probe through a scratch graph compiled
 * with the same registry and setup, and applies the calibration gain rules.
 * Nested `level_normalize` nodes are calibrated bottom-up and their fresh gain
 * is frozen into the outer slice.
 *
 * `graph` is a snapshot with current parameter values (for example from
 * `RuntimeGraph::CaptureState()`), `live` is the prepared graph compiled from
 * it (used for resolved layouts and effective enabled state), and `setup`
 * must match the live graph's process setup. The live graph is never modified.
 * Safe off the audio thread; may allocate and load resources. When supplied,
 * `cancelled` is polled between render blocks so a UI job can stop early; a
 * cancelled node reports an error.
 */
using CalibrationCancelFunc = std::function<bool()>;

GraphCalibrationResult CalibrateGraph(const GraphDesc& graph, const RuntimeGraph& live,
                                      const ProcessorRegistry& registry,
                                      const ProcessSetup& setup,
                                      const CalibrationCancelFunc& cancelled = {});

/**
 * Stable hash of everything that can change one node's calibration result:
 * slice node types/stable ids, sound-affecting parameters, node state paths,
 * effective enabled flags, resolved layouts, internal wiring, the target
 * settings, and the ProcessSetup. Names, node positions and the target node's
 * own `gain_db` are excluded, so applying a computed gain does not dirty the
 * slice. Returns 0 when `normalizeNode` is not a level_normalize node or its
 * slice cannot be resolved.
 */
std::uint64_t ComputeCalibrationFingerprint(const GraphDesc& graph, const RuntimeGraph& live,
                                            NodeId normalizeNode,
                                            const ProcessSetup& setup);
} // namespace galah
