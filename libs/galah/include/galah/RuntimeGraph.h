#pragma once

#include <memory>
#include <string_view>
#include <vector>

#include "galah/Graph.h"
#include "galah/Processor.h"
#include "galah/ProcessorRegistry.h"

namespace galah
{
struct CompileResult;

/**
 * Immutable compiled graph. It is itself a Processor: its input ports are the
 * graph's external inputs and its output ports its external outputs, so a
 * pedal or a product can be a node in a bigger graph.
 *
 * Compile() builds one from a description. Prepare() then prepares every node,
 * computes latency compensation and allocates the graph-owned buffers.
 * Process() runs the nodes in topological order; it never allocates.
 */
class RuntimeGraph final : public Processor
{
public:
  ~RuntimeGraph() override;
  RuntimeGraph(const RuntimeGraph&) = delete;
  RuntimeGraph& operator=(const RuntimeGraph&) = delete;

  std::string_view TypeId() const override;
  int NumInputPorts() const override;
  int NumOutputPorts() const override;
  ChannelLayout InputLayout(int port) const override;
  ChannelLayout OutputLayout(int port) const override;

  /**
   * As a composite node: the inner graph's flattened namespace, with ids
   * qualified by the inner paths ("n0/gain"). The parent graph's paths then
   * nest ("n3/n0/gain").
   */
  std::vector<ParameterDesc> GetParameterDescs() const override;
  /** Binds the parent's range; it is synced into the inner store. */
  void SetParameterValues(const std::atomic<double>* values) override;
  /** Composite file slots: "n<index>" for an inner exposed_file node. */
  bool HasFileSlot(std::string_view slot) const override;
  /** Composite action slots: "n<index>" for an inner exposed_action node. */
  bool HasActionSlot(std::string_view slot) const override;

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  int LatencySamples() const override;
  double TailSeconds() const override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

  /**
   * Flattened parameter namespace over all nodes, in node order. The product
   * maps these path-based ids to host parameters and UI controls.
   */
  const std::vector<ParameterInfo>& GetParameters() const;
  int NumParameters() const;
  /** Live values from the graph-owned store; safe across threads. */
  double GetParameter(int index) const;
  void SetParameter(int index, double value);

  /** The description this graph was compiled from. */
  const GraphDesc& GetDescription() const;

  /** Effective enabled state of a node after structural switches (a
   *  switch_structural's unselected outputs disable what is behind them).
   *  Indexed like GraphDesc::nodes; false when out of range. */
  bool IsNodeEnabled(int nodeId) const;

  /** Resolved port counts and channel layouts after compilation, indexed like
   *  GraphDesc::nodes. Out-of-range nodes/ports report 0/Mono. */
  int GetNodeInputPortCount(int nodeId) const;
  int GetNodeOutputPortCount(int nodeId) const;
  ChannelLayout GetNodeInputLayout(int nodeId, int port) const;
  ChannelLayout GetNodeOutputLayout(int nodeId, int port) const;
  /** Known tail length of a node's processor in seconds; 0 when unknown. */
  double GetNodeTailSeconds(int nodeId) const;
  /** Nested compiled graph for a subgraph node, or null when the node has no
   *  compiled graph. */
  const RuntimeGraph* ChildGraph(int nodeId) const;
  /** Resolves a chain of subgraph node stable ids from this graph; empty
   *  returns this graph, an invalid/missing chain returns null. */
  const RuntimeGraph* ScopedGraph(const std::vector<std::uint64_t>& scope) const;
  /** Load diagnostic reported by the node's processor during compilation
   *  (for example a missing model file); empty when there is none. */
  std::string_view GetNodeDiagnostic(int nodeId) const;

  /**
   * Evaluates the graph's control layer once: logic nodes write their output
   * parameters, then control wires copy/map values into destination parameters
   * in dependency order. Allocation free and safe on the audio thread.
   * Returns true when a RequiresPrepare parameter changed.
   */
  bool ProcessControl(const ProcessContext& context);

  /** True when the last Process() or ProcessControl() changed a parameter
   *  flagged RequiresPrepare, so the host should schedule a graph rebuild. */
  bool RequiresPrepareChanged() const;

  /**
   * The description with the live parameter values written in - what state
   * serialization should save.
   */
  GraphDesc CaptureState() const;

  /** What compilation and preparation produced, for diagnostics and tests. */
  struct Stats
  {
    int nodeCount = 0;
    /** Node output buffers left after liveness reuse. */
    int bufferCount = 0;
    int delayLineCount = 0;
    /** Sum of the PDC delays inserted, in samples per channel. */
    int delaySamples = 0;
    /** Wires that close a feedback loop and carry a one-sample delay. */
    int feedbackWireCount = 0;
    /** Latency reported to the host; valid after Prepare(). */
    int latencySamples = 0;
  };

  const Stats& GetStats() const;

private:
  friend CompileResult Compile(const GraphDesc& graph, const ProcessorRegistry& registry);

  class Impl;
  explicit RuntimeGraph(std::unique_ptr<Impl> impl);

  std::unique_ptr<Impl> mImpl;
};

/** Diagnostics for one Compile(); graph is null when compilation failed. */
struct CompileResult
{
  std::unique_ptr<RuntimeGraph> graph;
  std::vector<GraphError> errors;

  bool Succeeded() const { return graph != nullptr; }
};

/**
 * Validates the description, instantiates every node through the registry,
 * checks port ranges and channel layouts, and orders the nodes topologically.
 * The returned graph is not prepared yet.
 */
CompileResult Compile(const GraphDesc& graph, const ProcessorRegistry& registry);
} // namespace galah
