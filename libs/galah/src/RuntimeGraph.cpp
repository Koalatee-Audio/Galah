#include "galah/RuntimeGraph.h"

#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace galah
{
namespace
{
/** Deterministic Kahn order; ValidateGraph has already rejected cycles. */
std::vector<int> TopologicalOrder(const GraphDesc& graph)
{
  const int nodeCount = static_cast<int>(graph.nodes.size());
  std::vector<int> inDegree(static_cast<std::size_t>(nodeCount), 0);
  std::vector<std::vector<int>> targets(static_cast<std::size_t>(nodeCount));

  for (const Wire& wire : graph.wires)
  {
    if (wire.fromNode < 0 || wire.fromNode >= nodeCount || wire.toNode < 0 || wire.toNode >= nodeCount)
      continue;

    targets[static_cast<std::size_t>(wire.fromNode)].push_back(wire.toNode);
    ++inDegree[static_cast<std::size_t>(wire.toNode)];
  }

  std::vector<int> order;
  order.reserve(static_cast<std::size_t>(nodeCount));
  std::vector<bool> emitted(static_cast<std::size_t>(nodeCount), false);

  for (int step = 0; step < nodeCount; ++step)
  {
    int next = -1;

    for (int node = 0; node < nodeCount; ++node)
    {
      if (!emitted[static_cast<std::size_t>(node)] && inDegree[static_cast<std::size_t>(node)] == 0)
      {
        next = node;
        break;
      }
    }

    if (next < 0)
      break;

    emitted[static_cast<std::size_t>(next)] = true;
    order.push_back(next);

    for (const int target : targets[static_cast<std::size_t>(next)])
      --inDegree[static_cast<std::size_t>(target)];
  }

  return order;
}

/** Strongly connected components, in topological order of the condensation. */
struct Components
{
  int count = 0;
  std::vector<int> ofNode;
  std::vector<std::vector<int>> nodes;
};

/** Kosaraju's algorithm, iterative so a long chain cannot overflow the stack. */
Components StronglyConnectedComponents(const GraphDesc& graph)
{
  const int nodeCount = static_cast<int>(graph.nodes.size());
  std::vector<std::vector<int>> edges(static_cast<std::size_t>(nodeCount));
  std::vector<std::vector<int>> reverse(static_cast<std::size_t>(nodeCount));

  for (const Wire& wire : graph.wires)
  {
    if (wire.fromNode < 0 || wire.fromNode >= nodeCount || wire.toNode < 0 || wire.toNode >= nodeCount)
      continue;

    edges[static_cast<std::size_t>(wire.fromNode)].push_back(wire.toNode);
    reverse[static_cast<std::size_t>(wire.toNode)].push_back(wire.fromNode);
  }

  // Pass 1: finish order of the graph.
  std::vector<bool> visited(static_cast<std::size_t>(nodeCount), false);
  std::vector<int> finished;
  finished.reserve(static_cast<std::size_t>(nodeCount));

  for (int start = 0; start < nodeCount; ++start)
  {
    if (visited[static_cast<std::size_t>(start)])
      continue;

    std::vector<std::pair<int, std::size_t>> stack;
    stack.emplace_back(start, 0);
    visited[static_cast<std::size_t>(start)] = true;

    while (!stack.empty())
    {
      const int node = stack.back().first;
      std::size_t& edge = stack.back().second;

      if (edge < edges[static_cast<std::size_t>(node)].size())
      {
        const int next = edges[static_cast<std::size_t>(node)][edge++];

        if (!visited[static_cast<std::size_t>(next)])
        {
          visited[static_cast<std::size_t>(next)] = true;
          stack.emplace_back(next, 0);
        }
      }
      else
      {
        finished.push_back(node);
        stack.pop_back();
      }
    }
  }

  // Pass 2 on the reversed graph in decreasing finish order: each search tree
  // is one component, and components come out in condensation topological
  // order (every component before the ones it feeds).
  Components result;
  result.ofNode.assign(static_cast<std::size_t>(nodeCount), -1);

  for (auto it = finished.rbegin(); it != finished.rend(); ++it)
  {
    if (result.ofNode[static_cast<std::size_t>(*it)] >= 0)
      continue;

    const int component = result.count++;
    result.nodes.emplace_back();
    std::vector<int> stack{*it};
    result.ofNode[static_cast<std::size_t>(*it)] = component;

    while (!stack.empty())
    {
      const int node = stack.back();
      stack.pop_back();
      result.nodes.back().push_back(node);

      for (const int next : reverse[static_cast<std::size_t>(node)])
      {
        if (result.ofNode[static_cast<std::size_t>(next)] < 0)
        {
          result.ofNode[static_cast<std::size_t>(next)] = component;
          stack.push_back(next);
        }
      }
    }

    std::sort(result.nodes.back().begin(), result.nodes.back().end());
  }

  return result;
}

GraphError MakeError(GraphErrorCode code, NodeId node, int port, int wire, std::string message)
{
  GraphError error;
  error.code = code;
  error.node = node;
  error.port = port;
  error.wire = wire;
  error.message = std::move(message);
  return error;
}

/** Node order and component grouping for the runner. */
struct Schedule
{
  struct Component
  {
    int begin = 0; // First index in order.
    int count = 0;
    bool cyclic = false;
  };

  std::vector<int> order;       // Node ids, grouped by component.
  std::vector<int> position;    // Node id -> index in order.
  std::vector<int> componentOf; // Node id -> component index.
  std::vector<Component> components;
};

/**
 * Orders the nodes so every feedback cycle is broken at a processor with a
 * guaranteed delay. Acyclic graphs keep the plain Kahn order; cyclic ones are
 * grouped by strongly connected component, and inside a component the edges
 * into delay-bearing nodes are treated as feedback (they read the previous
 * sample, so the producer may run after the consumer).
 */
Schedule BuildSchedule(const GraphDesc& graph,
                       const std::vector<std::unique_ptr<Processor>>& processors,
                       std::vector<GraphError>& errors)
{
  const int nodeCount = static_cast<int>(graph.nodes.size());
  Schedule schedule;
  schedule.position.assign(static_cast<std::size_t>(nodeCount), -1);
  schedule.componentOf.assign(static_cast<std::size_t>(nodeCount), -1);

  const std::vector<int> acyclic = TopologicalOrder(graph);

  if (static_cast<int>(acyclic.size()) == nodeCount)
  {
    schedule.order = acyclic;
    schedule.components.resize(static_cast<std::size_t>(nodeCount));

    for (int index = 0; index < nodeCount; ++index)
    {
      const int node = acyclic[static_cast<std::size_t>(index)];
      schedule.position[static_cast<std::size_t>(node)] = index;
      schedule.componentOf[static_cast<std::size_t>(node)] = index;
      schedule.components[static_cast<std::size_t>(index)] = {index, 1, false};
    }

    return schedule;
  }

  const Components components = StronglyConnectedComponents(graph);
  schedule.components.resize(static_cast<std::size_t>(components.count));

  for (int component = 0; component < components.count; ++component)
  {
    const std::vector<int>& members = components.nodes[static_cast<std::size_t>(component)];
    const int begin = static_cast<int>(schedule.order.size());

    bool cyclic = members.size() > 1;

    for (const Wire& wire : graph.wires)
    {
      if (wire.fromNode == wire.toNode && wire.fromNode >= 0 && wire.fromNode < nodeCount &&
          components.ofNode[static_cast<std::size_t>(wire.fromNode)] == component)
        cyclic = true;
    }

    std::vector<int> localOf(static_cast<std::size_t>(nodeCount), -1);

    for (int local = 0; local < static_cast<int>(members.size()); ++local)
      localOf[static_cast<std::size_t>(members[static_cast<std::size_t>(local)])] = local;

    // Internal edges, except the ones into a delay-bearing node: those are
    // the feedback edges the schedule is allowed to run "backwards".
    std::vector<int> inDegree(members.size(), 0);
    std::vector<std::vector<int>> targets(members.size());

    for (const Wire& wire : graph.wires)
    {
      if (wire.fromNode < 0 || wire.fromNode >= nodeCount || wire.toNode < 0 || wire.toNode >= nodeCount)
        continue;

      if (components.ofNode[static_cast<std::size_t>(wire.fromNode)] != component ||
          components.ofNode[static_cast<std::size_t>(wire.toNode)] != component)
        continue;

      const Processor* target = processors[static_cast<std::size_t>(wire.toNode)].get();
      const bool feedback = cyclic && target != nullptr && target->FeedbackBreakSamples() > 0;

      if (feedback)
        continue;

      const int from = localOf[static_cast<std::size_t>(wire.fromNode)];
      const int to = localOf[static_cast<std::size_t>(wire.toNode)];
      targets[static_cast<std::size_t>(from)].push_back(to);
      ++inDegree[static_cast<std::size_t>(to)];
    }

    std::vector<bool> emitted(members.size(), false);

    for (int step = 0; step < static_cast<int>(members.size()); ++step)
    {
      int next = -1;

      for (int local = 0; local < static_cast<int>(members.size()); ++local)
      {
        if (!emitted[static_cast<std::size_t>(local)] && inDegree[static_cast<std::size_t>(local)] == 0)
        {
          next = local;
          break;
        }
      }

      if (next < 0)
        break;

      emitted[static_cast<std::size_t>(next)] = true;
      schedule.order.push_back(members[static_cast<std::size_t>(next)]);

      for (const int target : targets[static_cast<std::size_t>(next)])
        --inDegree[static_cast<std::size_t>(target)];
    }

    int firstUnemitted = -1;

    for (int local = 0; local < static_cast<int>(members.size()); ++local)
    {
      if (!emitted[static_cast<std::size_t>(local)])
      {
        firstUnemitted = local;
        break;
      }
    }

    if (firstUnemitted >= 0)
    {
      const int node = members[static_cast<std::size_t>(firstUnemitted)];
      errors.push_back(MakeError(
        GraphErrorCode::Cycle, node, -1, -1,
        "node " + std::to_string(node) + " is on a feedback cycle that no delay breaks " +
          "(a processor in the loop needs FeedbackBreakSamples() > 0)"));

      // Keep the schedule complete so later validation stays safe; the graph
      // is discarded anyway because errors is not empty.
      for (int local = 0; local < static_cast<int>(members.size()); ++local)
      {
        if (!emitted[static_cast<std::size_t>(local)])
          schedule.order.push_back(members[static_cast<std::size_t>(local)]);
      }
    }

    schedule.components[static_cast<std::size_t>(component)] = {
      begin, static_cast<int>(members.size()), cyclic};
  }

  assert(static_cast<int>(schedule.order.size()) == nodeCount);

  for (int index = 0; index < nodeCount; ++index)
    schedule.position[static_cast<std::size_t>(schedule.order[static_cast<std::size_t>(index)])] = index;

  for (int component = 0; component < components.count; ++component)
    for (const int node : components.nodes[static_cast<std::size_t>(component)])
      schedule.componentOf[static_cast<std::size_t>(node)] = component;

  return schedule;
}
} // namespace

class RuntimeGraph::Impl
{
public:
  // ---- Compiled topology ----

  struct InputSource
  {
    enum class Kind
    {
      Silent,       // Unconnected port: reads as silence.
      Wire,         // Fed by another node's output.
      ExternalInput // Fed by one of the graph's own inputs.
    };

    Kind kind = Kind::Silent;
    int node = -1;      // Wire: source node position in mNodes.
    int port = 0;       // Wire: source port.
    int external = -1;  // ExternalInput: index into mExternalInputs.
    int delayLine = -1; // PDC delay, -1 when aligned already.
    bool inLoop = false;
    // Wire into a delay-bearing node: index into feedbackCarries, else -1.
    int feedbackCarry = -1;
  };

  struct Node
  {
    std::unique_ptr<Processor> processor;
    std::vector<InputSource> inputs;
    std::vector<int> outputBuffers;
    std::vector<AudioBlock> inputBlocks;
    std::vector<AudioBlock> outputBlocks;
    std::vector<AudioBlock*> inputPointers;
    std::vector<AudioBlock*> outputPointers;
    // Resolved port layouts after layout propagation (includes output widening).
    std::vector<ChannelLayout> inputLayouts;
    std::vector<ChannelLayout> outputLayouts;
    int parameterOffset = 0;
    int pathLatency = 0; // Longest path from a graph input to this output.
    int component = -1;
    // Per-sample views for cyclic components, refilled for every sample so
    // Process never allocates.
    std::vector<std::vector<Sample*>> inputBaseChannels;
    std::vector<std::vector<Sample*>> inputSampleChannels;
    std::vector<std::vector<Sample*>> outputSampleChannels;
    std::vector<std::vector<int>> feedbackOut; // Per output port: carry ids.
  };

  struct ExternalInput
  {
    int node = -1;
    int port = 0;
  };

  struct ExternalOutput
  {
    int node = -1;
    int port = 0;
    int delayLine = -1;
  };

  /** Ring buffer that delays one block, used for PDC alignment. */
  struct DelayLine
  {
    std::vector<Sample> ring;
    std::vector<Sample> scratch;
    std::vector<Sample*> scratchChannels;
    int numChannels = 0;
    int capacity = 0;
    int delay = 0;
    int writePos = 0;

    void Prepare(int channels, int delaySamples, int maxBlockSize)
    {
      numChannels = channels;
      delay = delaySamples;
      capacity = delaySamples + maxBlockSize;
      ring.assign(static_cast<std::size_t>(numChannels) * static_cast<std::size_t>(capacity), 0.0);
      scratch.assign(static_cast<std::size_t>(numChannels) * static_cast<std::size_t>(maxBlockSize),
                     0.0);
      scratchChannels.resize(static_cast<std::size_t>(numChannels));

      for (int channel = 0; channel < numChannels; ++channel)
        scratchChannels[static_cast<std::size_t>(channel)] =
          scratch.data() + static_cast<std::size_t>(channel) * static_cast<std::size_t>(maxBlockSize);

      writePos = 0;
    }

    void Reset()
    {
      std::fill(ring.begin(), ring.end(), 0.0);
      writePos = 0;
    }

    AudioBlock ScratchBlock(int frames)
    {
      AudioBlock block;
      block.channels = scratchChannels.data();
      block.numChannels = numChannels;
      block.numFrames = frames;
      return block;
    }

    void ProcessInto(const AudioBlock& in, AudioBlock& out)
    {
      const int frames = in.numFrames;
      out.numFrames = frames;

      for (int channel = 0; channel < numChannels; ++channel)
      {
        Sample* ringChannel =
          ring.data() + static_cast<std::size_t>(channel) * static_cast<std::size_t>(capacity);
        // A mono source feeding a stereo input duplicates its only channel.
        const int sourceChannel = std::min(channel, in.numChannels - 1);
        const Sample* source = in.channels[sourceChannel];
        Sample* destination = out.channels[channel];
        int position = writePos;

        for (int frame = 0; frame < frames; ++frame)
        {
          int readPos = position - delay;

          if (readPos < 0)
            readPos += capacity;

          ringChannel[position] = source[frame];
          destination[frame] = ringChannel[readPos];

          position = (position + 1 == capacity) ? 0 : position + 1;
        }
      }

      writePos = (writePos + frames) % capacity;
    }
  };

  // ---- Compilation ----

  /**
   * Stands in for a disabled node: the same port surface and parameter
   * declarations, silence out. The real processor is never run, so a
   * switched-off branch costs nothing on the audio thread while node indices
   * (and parameter paths and indices) stay stable.
   */
  class SilenceProcessor final : public Processor
  {
  public:
    SilenceProcessor(std::vector<ChannelLayout> inputs, std::vector<ChannelLayout> outputs,
                      std::vector<ParameterDesc> parameters)
    : mInputs(std::move(inputs))
    , mOutputs(std::move(outputs))
    , mParameters(std::move(parameters))
    {
    }

    std::string_view TypeId() const override { return "silence"; }
    int NumInputPorts() const override { return static_cast<int>(mInputs.size()); }
    int NumOutputPorts() const override { return static_cast<int>(mOutputs.size()); }

    ChannelLayout InputLayout(int port) const override
    {
      return mInputs[static_cast<std::size_t>(port)];
    }

    ChannelLayout OutputLayout(int port) const override
    {
      return mOutputs[static_cast<std::size_t>(port)];
    }

    std::vector<ParameterDesc> GetParameterDescs() const override { return mParameters; }

    void Prepare(const ProcessSetup& /*setup*/) override {}
    void Reset() override {}

    void Process(const ProcessContext& context, AudioBlock* const* /*inputs*/,
                 AudioBlock* const* outputs) override
    {
      for (int port = 0; port < static_cast<int>(mOutputs.size()); ++port)
      {
        const int channels = ChannelCount(mOutputs[static_cast<std::size_t>(port)]);

        for (int channel = 0; channel < channels; ++channel)
        {
          Sample* output = outputs[port]->channels[channel];

          for (int frame = 0; frame < context.numFrames; ++frame)
            output[frame] = 0.0;
        }
      }
    }

  private:
    std::vector<ChannelLayout> mInputs;
    std::vector<ChannelLayout> mOutputs;
    std::vector<ParameterDesc> mParameters;
  };

  static std::unique_ptr<Impl> Build(const GraphDesc& graph, const ProcessorRegistry& registry,
                                     std::vector<GraphError>& errors)
  {
    auto impl = std::make_unique<Impl>();
    impl->description = graph;
    const int nodeCount = static_cast<int>(graph.nodes.size());
    impl->nodeEnabled.resize(static_cast<std::size_t>(nodeCount), false);

    // Instantiate processors by node id: the schedule needs their feedback
    // declarations before it can order a graph that contains a cycle.
    std::vector<std::unique_ptr<Processor>> processors(static_cast<std::size_t>(nodeCount));

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      const NodeDesc& desc = graph.nodes[static_cast<std::size_t>(nodeId)];
      processors[static_cast<std::size_t>(nodeId)] = registry.Create(desc);

      if (!processors[static_cast<std::size_t>(nodeId)])
      {
        errors.push_back(MakeError(GraphErrorCode::UnknownType, nodeId, -1, -1,
                                   "node " + std::to_string(nodeId) + ": unknown processor type '" +
                                     desc.typeId + "'"));
      }
    }

    impl->nodeDiagnostics.resize(static_cast<std::size_t>(nodeCount));

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      const Processor* processor = processors[static_cast<std::size_t>(nodeId)].get();

      if (processor != nullptr)
        impl->nodeDiagnostics[static_cast<std::size_t>(nodeId)] =
          std::string(processor->Diagnostic());
    }

    // File wires need the processor instances: the source must be an
    // exposed_file marker and the destination must accept that file slot.
    for (int index = 0; index < static_cast<int>(graph.fileWires.size()); ++index)
    {
      const FileWire& wire = graph.fileWires[static_cast<std::size_t>(index)];

      if (wire.fromNode < 0 || wire.fromNode >= nodeCount || wire.toNode < 0 ||
          wire.toNode >= nodeCount)
        continue;

      const Processor* from = processors[static_cast<std::size_t>(wire.fromNode)].get();
      const Processor* to = processors[static_cast<std::size_t>(wire.toNode)].get();

      if (from != nullptr && from->TypeId() != "exposed_file")
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidFile, wire.fromNode, -1, -1,
                                   "file wire " + std::to_string(index) + ": source node " +
                                     std::to_string(wire.fromNode) + " is not an exposed file"));
      }

      if (to != nullptr && !to->HasFileSlot(wire.toSlot))
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidFile, wire.toNode, -1, -1,
                                   "file wire " + std::to_string(index) + ": node " +
                                     std::to_string(wire.toNode) + " has no file slot \"" +
                                     wire.toSlot + "\""));
      }
    }

    // Action wires need the processor instances: the source must be an
    // exposed_action marker and the destination must accept that action slot.
    for (int index = 0; index < static_cast<int>(graph.actionWires.size()); ++index)
    {
      const ActionWire& wire = graph.actionWires[static_cast<std::size_t>(index)];

      if (wire.fromNode < 0 || wire.fromNode >= nodeCount || wire.toNode < 0 ||
          wire.toNode >= nodeCount)
        continue;

      const Processor* from = processors[static_cast<std::size_t>(wire.fromNode)].get();
      const Processor* to = processors[static_cast<std::size_t>(wire.toNode)].get();

      if (from != nullptr && from->TypeId() != "exposed_action")
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidAction, wire.fromNode, -1, -1,
                                   "action wire " + std::to_string(index) + ": source node " +
                                     std::to_string(wire.fromNode) +
                                     " is not an exposed action"));
      }

      if (to != nullptr && !to->HasActionSlot(wire.toSlot))
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidAction, wire.toNode, -1, -1,
                                   "action wire " + std::to_string(index) + ": node " +
                                     std::to_string(wire.toNode) + " has no action slot \"" +
                                     wire.toSlot + "\""));
      }
    }

    // Resolve channel layouts. Layout-flexible nodes adopt the widest layout
    // reaching their inputs; fixed-layout nodes keep their declared per-port
    // layouts and must match their sources exactly (no auto-conversion into a
    // fixed node). External inputs are the layout sources. Output layouts are
    // queried through OutputLayoutForInput(), so a flexible node can widen its
    // output independently of its input (an IR with a stereo file on mono in).
    std::vector<std::vector<ChannelLayout>> nodeInputLayouts(static_cast<std::size_t>(nodeCount));
    std::vector<std::vector<ChannelLayout>> nodeOutputLayouts(static_cast<std::size_t>(nodeCount));

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      const Processor* node = processors[static_cast<std::size_t>(nodeId)].get();

      if (node == nullptr)
        continue;

      const std::size_t index = static_cast<std::size_t>(nodeId);
      nodeInputLayouts[index].resize(static_cast<std::size_t>(std::max(node->NumInputPorts(), 0)));
      nodeOutputLayouts[index].resize(static_cast<std::size_t>(std::max(node->NumOutputPorts(), 0)));

      if (node->IsLayoutFlexible())
      {
        std::fill(nodeInputLayouts[index].begin(), nodeInputLayouts[index].end(),
                  ChannelLayout::Mono);
      }
      else
      {
        for (int port = 0; port < node->NumInputPorts(); ++port)
          nodeInputLayouts[index][static_cast<std::size_t>(port)] = node->InputLayout(port);

        for (int port = 0; port < node->NumOutputPorts(); ++port)
          nodeOutputLayouts[index][static_cast<std::size_t>(port)] = node->OutputLayout(port);
      }
    }

    const auto flexibleLayoutOf = [&nodeInputLayouts](int nodeId) -> ChannelLayout
    {
      const std::vector<ChannelLayout>& layouts =
        nodeInputLayouts[static_cast<std::size_t>(nodeId)];
      return layouts.empty() ? ChannelLayout::Mono : layouts[0];
    };

    const auto resolvedOutputLayout = [&processors, &nodeInputLayouts, &nodeOutputLayouts,
                                       &flexibleLayoutOf](int nodeId,
                                                          int port) -> ChannelLayout
    {
      const Processor* node = processors[static_cast<std::size_t>(nodeId)].get();

      if (node == nullptr)
        return ChannelLayout::Mono;

      if (node->IsLayoutFlexible())
        return node->OutputLayoutForInput(port, flexibleLayoutOf(nodeId));

      return nodeOutputLayouts[static_cast<std::size_t>(nodeId)][static_cast<std::size_t>(port)];
    };

    bool layoutChanged = true;

    while (layoutChanged)
    {
      layoutChanged = false;

      for (const GraphEndpoint& endpoint : graph.inputs)
      {
        if (endpoint.node < 0 || endpoint.node >= nodeCount)
          continue;

        const Processor* node = processors[static_cast<std::size_t>(endpoint.node)].get();

        if (node == nullptr || endpoint.port < 0 || endpoint.port >= node->NumInputPorts())
          continue;

        if (node->IsLayoutFlexible() &&
            ChannelCount(endpoint.layout) >
              ChannelCount(flexibleLayoutOf(endpoint.node)))
        {
          nodeInputLayouts[static_cast<std::size_t>(endpoint.node)] = std::vector<ChannelLayout>(
            static_cast<std::size_t>(node->NumInputPorts()), endpoint.layout);
          layoutChanged = true;
        }
      }

      for (const Wire& wire : graph.wires)
      {
        if (wire.fromNode < 0 || wire.fromNode >= nodeCount || wire.toNode < 0 ||
            wire.toNode >= nodeCount)
          continue;

        const Processor* from = processors[static_cast<std::size_t>(wire.fromNode)].get();
        const Processor* to = processors[static_cast<std::size_t>(wire.toNode)].get();

        if (from == nullptr || to == nullptr || wire.fromPort < 0 ||
            wire.fromPort >= from->NumOutputPorts() || wire.toPort < 0 ||
            wire.toPort >= to->NumInputPorts())
          continue;

        if (!to->IsLayoutFlexible())
          continue;

        const ChannelLayout fromLayout = resolvedOutputLayout(wire.fromNode, wire.fromPort);

        if (ChannelCount(fromLayout) >
            ChannelCount(flexibleLayoutOf(wire.toNode)))
        {
          nodeInputLayouts[static_cast<std::size_t>(wire.toNode)] = std::vector<ChannelLayout>(
            static_cast<std::size_t>(to->NumInputPorts()), fromLayout);
          layoutChanged = true;
        }
      }
    }

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      Processor* node = processors[static_cast<std::size_t>(nodeId)].get();

      if (node == nullptr)
        continue;

      if (node->IsLayoutFlexible())
      {
        const ChannelLayout layout = flexibleLayoutOf(nodeId);
        node->SetChannelLayout(layout);

        for (int port = 0; port < node->NumOutputPorts(); ++port)
          nodeOutputLayouts[static_cast<std::size_t>(nodeId)][static_cast<std::size_t>(port)] =
            node->OutputLayoutForInput(port, layout);
      }
    }

    // Compile-time layout context for logic sources that report the containing
    // graph's external input layout (is_mono/is_stereo). A graph with no
    // external input defaults to mono. Nested RuntimeGraph composites keep the
    // input layout they were compiled with (their declared external input
    // layout) and do not forward the parent's layout.
    ChannelLayout graphInputLayout = ChannelLayout::Mono;

    for (const GraphEndpoint& endpoint : graph.inputs)
    {
      if (ChannelCount(endpoint.layout) > ChannelCount(graphInputLayout))
        graphInputLayout = endpoint.layout;
    }

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      if (Processor* node = processors[static_cast<std::size_t>(nodeId)].get())
        node->SetGraphInputLayout(graphInputLayout);
    }

    // A node is structurally active when its own enabled flag is on and it is
    // not reachable only from an unselected output of a structural switch.
    // Start from the graph's external inputs, follow every wire except those
    // leaving an inactive structural output, and disable only nodes behind
    // such an output that the active side cannot reach. Nodes unrelated to
    // structural switches keep their manual state, and a manually disabled
    // node does not disable what is downstream of it.
    std::vector<bool> effectiveEnabled(static_cast<std::size_t>(nodeCount), false);

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
      effectiveEnabled[static_cast<std::size_t>(nodeId)] =
        graph.nodes[static_cast<std::size_t>(nodeId)].enabled;

    {
      // activeOutputs[node] is empty for a non-structural processor; for a
      // structural switch it has one flag per output port.
      std::vector<std::vector<bool>> activeOutputs(static_cast<std::size_t>(nodeCount));
      bool hasStructural = false;

      for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
      {
        Processor* node = processors[static_cast<std::size_t>(nodeId)].get();

        if (node == nullptr)
          continue;

        std::vector<bool> mask;

        if (node->StructuralActiveOutputs(mask))
        {
          activeOutputs[static_cast<std::size_t>(nodeId)] = std::move(mask);
          hasStructural = true;
        }
      }

      if (hasStructural)
      {
        const auto isBlocked = [&activeOutputs](int fromNode, int fromPort)
        {
          const std::vector<bool>& mask = activeOutputs[static_cast<std::size_t>(fromNode)];

          if (mask.empty())
            return false;

          return fromPort < 0 || fromPort >= static_cast<int>(mask.size()) ||
                 !mask[static_cast<std::size_t>(fromPort)];
        };

        const auto traverse = [&graph, nodeCount](std::vector<int>& queue,
                                                   std::vector<bool>& reached)
        {
          for (std::size_t head = 0; head < queue.size(); ++head)
          {
            const int nodeId = queue[head];

            for (const Wire& wire : graph.wires)
            {
              if (wire.fromNode != nodeId || wire.toNode < 0 || wire.toNode >= nodeCount)
                continue;

              if (!reached[static_cast<std::size_t>(wire.toNode)])
              {
                reached[static_cast<std::size_t>(wire.toNode)] = true;
                queue.push_back(wire.toNode);
              }
            }
          }
        };

        // Nodes reachable from graph inputs through active switch outputs.
        std::vector<bool> reachable(static_cast<std::size_t>(nodeCount), false);
        std::vector<int> queue;

        for (const GraphEndpoint& endpoint : graph.inputs)
        {
          if (endpoint.node >= 0 && endpoint.node < nodeCount &&
              !reachable[static_cast<std::size_t>(endpoint.node)])
          {
            reachable[static_cast<std::size_t>(endpoint.node)] = true;
            queue.push_back(endpoint.node);
          }
        }

        for (std::size_t head = 0; head < queue.size(); ++head)
        {
          const int nodeId = queue[head];

          for (const Wire& wire : graph.wires)
          {
            if (wire.fromNode != nodeId || isBlocked(wire.fromNode, wire.fromPort) ||
                wire.toNode < 0 || wire.toNode >= nodeCount)
              continue;

            if (!reachable[static_cast<std::size_t>(wire.toNode)])
            {
              reachable[static_cast<std::size_t>(wire.toNode)] = true;
              queue.push_back(wire.toNode);
            }
          }
        }

        // Nodes behind any inactive structural output.
        std::vector<bool> behindInactive(static_cast<std::size_t>(nodeCount), false);
        queue.clear();

        for (const Wire& wire : graph.wires)
        {
          if (wire.fromNode < 0 || wire.fromNode >= nodeCount ||
              !isBlocked(wire.fromNode, wire.fromPort) || wire.toNode < 0 ||
              wire.toNode >= nodeCount)
            continue;

          if (!behindInactive[static_cast<std::size_t>(wire.toNode)])
          {
            behindInactive[static_cast<std::size_t>(wire.toNode)] = true;
            queue.push_back(wire.toNode);
          }
        }

        traverse(queue, behindInactive);

        for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
        {
          const std::size_t index = static_cast<std::size_t>(nodeId);

          if (behindInactive[index] && !reachable[index])
            effectiveEnabled[index] = false;
        }
      }
    }

    impl->nodeEnabled = effectiveEnabled;

    // A disabled node keeps its index, port surface and parameter
    // declarations but runs as silence: the namespace stays identical so
    // paths and indices survive a bypass.
    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      if (!effectiveEnabled[static_cast<std::size_t>(nodeId)])
      {
        Processor& node = *processors[static_cast<std::size_t>(nodeId)];
        std::vector<ChannelLayout> inputs =
          nodeInputLayouts[static_cast<std::size_t>(nodeId)];
        std::vector<ChannelLayout> outputs =
          nodeOutputLayouts[static_cast<std::size_t>(nodeId)];

        processors[static_cast<std::size_t>(nodeId)] = std::make_unique<SilenceProcessor>(
          std::move(inputs), std::move(outputs), node.GetParameterDescs());
      }
    }

    // Port ranges and channel layouts require the processor instances.
    for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
    {
      const Wire& wire = graph.wires[static_cast<std::size_t>(index)];
      const Processor* from = processors[static_cast<std::size_t>(wire.fromNode)].get();
      const Processor* to = processors[static_cast<std::size_t>(wire.toNode)].get();

      bool fromValid = false;
      bool toValid = false;

      if (from)
      {
        fromValid = wire.fromPort < from->NumOutputPorts();

        if (!fromValid)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidPort, wire.fromNode, wire.fromPort, index,
                                     "wire " + std::to_string(index) + ": source port " +
                                       std::to_string(wire.fromPort) + " is out of range for node " +
                                       std::to_string(wire.fromNode) + " (" +
                                       std::to_string(from->NumOutputPorts()) +
                                       " output ports)"));
        }
      }

      if (to)
      {
        toValid = wire.toPort < to->NumInputPorts();

        if (!toValid)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidPort, wire.toNode, wire.toPort, index,
                                     "wire " + std::to_string(index) + ": target port " +
                                       std::to_string(wire.toPort) + " is out of range for node " +
                                       std::to_string(wire.toNode) + " (" +
                                       std::to_string(to->NumInputPorts()) +
                                       " input ports)"));
        }
      }

      if (from && to && fromValid && toValid)
      {
        const ChannelLayout fromLayout =
          nodeOutputLayouts[static_cast<std::size_t>(wire.fromNode)]
                           [static_cast<std::size_t>(wire.fromPort)];
        const ChannelLayout toLayout =
          nodeInputLayouts[static_cast<std::size_t>(wire.toNode)]
                          [static_cast<std::size_t>(wire.toPort)];
        // A flexible destination running stereo accepts a mono source
        // (duplicated at input setup); everything else must match exactly.
        const bool upmixAllowed =
          to->IsLayoutFlexible() && ChannelCount(fromLayout) < ChannelCount(toLayout);

        if (fromLayout != toLayout && !upmixAllowed)
        {
          errors.push_back(MakeError(
            GraphErrorCode::LayoutMismatch, wire.toNode, wire.toPort, index,
            "wire " + std::to_string(index) + ": node " + std::to_string(wire.fromNode) +
              " output port " + std::to_string(wire.fromPort) + " is " + ChannelLayoutName(fromLayout) +
              " but node " + std::to_string(wire.toNode) + " input port " +
              std::to_string(wire.toPort) + " is " + ChannelLayoutName(toLayout)));
        }
      }
    }

    for (int index = 0; index < static_cast<int>(graph.inputs.size()); ++index)
    {
      const GraphEndpoint& endpoint = graph.inputs[static_cast<std::size_t>(index)];
      const Processor* node = processors[static_cast<std::size_t>(endpoint.node)].get();

      if (node && endpoint.port >= node->NumInputPorts())
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidPort, endpoint.node, endpoint.port, -1,
                                   "graph input " + std::to_string(index) + ": port " +
                                     std::to_string(endpoint.port) + " is out of range for node " +
                                     std::to_string(endpoint.node) + " (" +
                                     std::to_string(node->NumInputPorts()) + " input ports)"));
      }
      else if (node && !node->IsLayoutFlexible())
      {
        const ChannelLayout expected =
          nodeInputLayouts[static_cast<std::size_t>(endpoint.node)]
                          [static_cast<std::size_t>(endpoint.port)];

        if (endpoint.layout != expected)
        {
          errors.push_back(MakeError(
            GraphErrorCode::LayoutMismatch, endpoint.node, endpoint.port, -1,
            "graph input " + std::to_string(index) + ": layout " +
              ChannelLayoutName(endpoint.layout) + " does not match node " +
              std::to_string(endpoint.node) + " input port " + std::to_string(endpoint.port) +
              " (" + ChannelLayoutName(expected) + ")"));
        }
      }
    }

    for (int index = 0; index < static_cast<int>(graph.outputs.size()); ++index)
    {
      const GraphEndpoint& endpoint = graph.outputs[static_cast<std::size_t>(index)];
      const Processor* node = processors[static_cast<std::size_t>(endpoint.node)].get();

      if (node && endpoint.port >= node->NumOutputPorts())
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidPort, endpoint.node, endpoint.port, -1,
                                   "graph output " + std::to_string(index) + ": port " +
                                     std::to_string(endpoint.port) + " is out of range for node " +
                                     std::to_string(endpoint.node) + " (" +
                                     std::to_string(node->NumOutputPorts()) + " output ports)"));
      }
    }

    // Flatten the parameter namespace in node order so paths follow node ids.
    std::vector<double> initialValues;
    std::vector<int> parameterOffsets(static_cast<std::size_t>(nodeCount), 0);
    int totalParameters = 0;

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      const Processor* node = processors[static_cast<std::size_t>(nodeId)].get();

      if (!node)
        continue; // Already reported as an unknown type.

      const std::vector<ParameterDesc> descs = node->GetParameterDescs();
      const std::vector<ParameterValue>& values = graph.nodes[static_cast<std::size_t>(nodeId)].parameters;

      // Values are named: unknown ids, duplicates, non-finite values and
      // values outside the type's declared domain are errors. A missing id
      // takes the declared default.
      bool valuesValid = true;

      for (int index = 0; index < static_cast<int>(values.size()); ++index)
      {
        const ParameterValue& value = values[static_cast<std::size_t>(index)];
        const ParameterDesc* match = nullptr;

        for (const ParameterDesc& desc : descs)
        {
          if (desc.id == value.id)
            match = &desc;
        }

        if (match == nullptr)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidParameter, nodeId, -1, -1,
                                     "node " + std::to_string(nodeId) + ": unknown parameter '" +
                                       value.id + "'"));
          valuesValid = false;
          continue;
        }

        for (int previous = 0; previous < index; ++previous)
        {
          if (values[static_cast<std::size_t>(previous)].id == value.id)
          {
            errors.push_back(MakeError(GraphErrorCode::InvalidParameter, nodeId, -1, -1,
                                       "node " + std::to_string(nodeId) + ": duplicate parameter '" +
                                         value.id + "'"));
            valuesValid = false;
            break;
          }
        }

        if (!std::isfinite(value.value))
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidParameter, nodeId, -1, -1,
                                     "node " + std::to_string(nodeId) + ": parameter '" + value.id +
                                       "' is not finite"));
          valuesValid = false;
        }
        else if (value.value < match->minValue || value.value > match->maxValue)
        {
          errors.push_back(MakeError(
            GraphErrorCode::InvalidParameter, nodeId, -1, -1,
            "node " + std::to_string(nodeId) + ": parameter '" + value.id + "' value " +
              std::to_string(value.value) + " is outside [" + std::to_string(match->minValue) +
              ", " + std::to_string(match->maxValue) + "]" +
              (match->unit.empty() ? "" : " " + match->unit)));
          valuesValid = false;
        }
      }

      if (!valuesValid)
        continue;

      node->ValidateNodeReferences(graph, nodeId, errors);

      parameterOffsets[static_cast<std::size_t>(nodeId)] = totalParameters;

      for (int index = 0; index < static_cast<int>(descs.size()); ++index)
      {
        const ParameterDesc& desc = descs[static_cast<std::size_t>(index)];

        for (const ParameterInfo& other : impl->parameters)
        {
          if (other.node == nodeId && other.desc.id == desc.id)
          {
            errors.push_back(MakeError(GraphErrorCode::InvalidParameter, nodeId, -1, -1,
                                       "node " + std::to_string(nodeId) +
                                         ": duplicate parameter id '" + desc.id + "'"));
          }
        }

        ParameterInfo info;
        info.path = "n" + std::to_string(nodeId) + "/" + desc.id;
        info.desc = desc;
        info.node = nodeId;
        info.parameter = index;
        info.index = totalParameters;
        info.active = effectiveEnabled[static_cast<std::size_t>(nodeId)];
        impl->parameters.push_back(std::move(info));

        const ParameterValue* value = nullptr;

        for (const ParameterValue& candidate : values)
        {
          if (candidate.id == desc.id)
            value = &candidate;
        }

        initialValues.push_back(value != nullptr ? value->value : desc.defaultValue);
        ++totalParameters;
      }
    }

    if (!errors.empty())
      return nullptr;

    impl->parameterStore.Resize(totalParameters);

    for (int index = 0; index < totalParameters; ++index)
      impl->parameterStore.Set(index, initialValues[static_cast<std::size_t>(index)]);

    // Bind before scheduling: the schedule asks processors for their feedback
    // delay, which can depend on parameter values. Prepare() binds again.
    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      if (processors[static_cast<std::size_t>(nodeId)])
      {
        std::atomic<double>* values =
          impl->parameterStore.Data(parameterOffsets[static_cast<std::size_t>(nodeId)]);
        processors[static_cast<std::size_t>(nodeId)]->SetParameterValues(values);
        processors[static_cast<std::size_t>(nodeId)]->SetOutputParameterValues(values);
      }
    }

    const Schedule schedule = BuildSchedule(graph, processors, errors);
    const std::vector<int>& position = schedule.position;
    impl->nodePositions = position;

    impl->components.resize(schedule.components.size());

    for (int component = 0; component < static_cast<int>(schedule.components.size()); ++component)
    {
      const Schedule::Component& source = schedule.components[static_cast<std::size_t>(component)];
      impl->components[static_cast<std::size_t>(component)] = {source.begin, source.count,
                                                              source.cyclic};
    }

    impl->nodes.resize(static_cast<std::size_t>(nodeCount));

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      Node& node = impl->nodes[position[static_cast<std::size_t>(nodeId)]];
      node.processor = std::move(processors[static_cast<std::size_t>(nodeId)]);
      node.inputLayouts = std::move(nodeInputLayouts[static_cast<std::size_t>(nodeId)]);
      node.outputLayouts = std::move(nodeOutputLayouts[static_cast<std::size_t>(nodeId)]);
      node.parameterOffset = parameterOffsets[static_cast<std::size_t>(nodeId)];
      node.component = schedule.componentOf[static_cast<std::size_t>(nodeId)];
    }

    // Control graph: logic nodes compute their Output-flagged parameters, and
    // control wires map a source parameter onto a destination parameter. Each
    // destination has at most one writer; dependencies are evaluated in
    // topological order and a cycle is a compile error.
    {
      const int paramCount = static_cast<int>(impl->parameters.size());
      std::map<std::pair<int, std::string>, int> paramIndex;

      for (int index = 0; index < paramCount; ++index)
      {
        const ParameterInfo& info = impl->parameters[static_cast<std::size_t>(index)];
        paramIndex[{info.node, info.desc.id}] = index;
      }

      struct PendingUnit
      {
        bool isNode = false;
        int nodeId = -1;
        int wireIndex = -1;
        int readIndex = -1;
        int writeIndex = -1;
      };

      std::vector<PendingUnit> units;
      std::vector<int> writer(static_cast<std::size_t>(paramCount), -1);

      // A logic node owns its Output-flagged parameters.
      for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
      {
        Processor* processor = impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(nodeId)])]
                                  .processor.get();

        if (processor == nullptr || !processor->HasControlProcessing())
          continue;

        const int unitIndex = static_cast<int>(units.size());
        PendingUnit unit;
        unit.isNode = true;
        unit.nodeId = nodeId;
        units.push_back(unit);

        for (int index = 0; index < paramCount; ++index)
        {
          const ParameterInfo& info = impl->parameters[static_cast<std::size_t>(index)];

          if (info.node == nodeId && HasFlag(info.desc.flags, ParameterFlags::Output))
            writer[static_cast<std::size_t>(index)] = unitIndex;
        }
      }

      for (int wireIndex = 0; wireIndex < static_cast<int>(graph.controlWires.size());
           ++wireIndex)
      {
        const ControlWire& wire = graph.controlWires[static_cast<std::size_t>(wireIndex)];
        const std::string context = "control wire " + std::to_string(wireIndex);

        if (wire.fromNode < 0 || wire.fromNode >= nodeCount ||
            wire.toNode < 0 || wire.toNode >= nodeCount)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidControl, wire.toNode, -1, -1,
                                     context + ": node reference does not exist"));
          continue;
        }

        const auto fromIt = paramIndex.find({wire.fromNode, wire.fromParameter});

        if (fromIt == paramIndex.end())
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidControl, wire.fromNode, -1, -1,
                                     context + ": source parameter \"" + wire.fromParameter +
                                       "\" does not exist on node " +
                                       std::to_string(wire.fromNode)));
          continue;
        }

        const auto toIt = paramIndex.find({wire.toNode, wire.toParameter});

        if (toIt == paramIndex.end())
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidControl, wire.toNode, -1, -1,
                                     context + ": destination parameter \"" + wire.toParameter +
                                       "\" does not exist on node " +
                                       std::to_string(wire.toNode)));
          continue;
        }

        const int readIndex = fromIt->second;
        const int writeIndex = toIt->second;

        if (HasFlag(impl->parameters[static_cast<std::size_t>(writeIndex)].desc.flags,
                     ParameterFlags::Output))
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidControl, wire.toNode, -1, -1,
                                     context + ": destination \"" + wire.toParameter +
                                       "\" is an output parameter"));
          continue;
        }

        if (writer[static_cast<std::size_t>(writeIndex)] != -1)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidControl, wire.toNode, -1, -1,
                                     context + ": destination \"" + wire.toParameter +
                                       "\" already has a control source"));
          continue;
        }

        const int unitIndex = static_cast<int>(units.size());
        PendingUnit unit;
        unit.isNode = false;
        unit.wireIndex = wireIndex;
        unit.readIndex = readIndex;
        unit.writeIndex = writeIndex;
        units.push_back(unit);
        writer[static_cast<std::size_t>(writeIndex)] = unitIndex;
      }

      // Dependencies: a unit waits for the unit that writes each parameter it
      // reads.
      const int unitCount = static_cast<int>(units.size());
      std::vector<std::vector<int>> edges(static_cast<std::size_t>(unitCount));
      std::vector<int> indegree(static_cast<std::size_t>(unitCount), 0);

      for (int unitIndex = 0; unitIndex < unitCount; ++unitIndex)
      {
        const PendingUnit& unit = units[static_cast<std::size_t>(unitIndex)];
        std::vector<int> reads;

        if (unit.isNode)
        {
          for (int index = 0; index < paramCount; ++index)
          {
            const ParameterInfo& info = impl->parameters[static_cast<std::size_t>(index)];

            if (info.node == unit.nodeId &&
                !HasFlag(info.desc.flags, ParameterFlags::Output))
              reads.push_back(index);
          }
        }
        else if (unit.readIndex >= 0)
        {
          reads.push_back(unit.readIndex);
        }

        for (const int readIndex : reads)
        {
          const int sourceUnit = writer[static_cast<std::size_t>(readIndex)];

          if (sourceUnit >= 0 && sourceUnit != unitIndex)
          {
            edges[static_cast<std::size_t>(sourceUnit)].push_back(unitIndex);
            ++indegree[static_cast<std::size_t>(unitIndex)];
          }
        }
      }

      std::vector<int> queue;

      for (int unitIndex = 0; unitIndex < unitCount; ++unitIndex)
      {
        if (indegree[static_cast<std::size_t>(unitIndex)] == 0)
          queue.push_back(unitIndex);
      }

      std::vector<int> order;
      order.reserve(static_cast<std::size_t>(unitCount));

      for (std::size_t head = 0; head < queue.size(); ++head)
      {
        const int unitIndex = queue[head];
        order.push_back(unitIndex);

        for (const int next : edges[static_cast<std::size_t>(unitIndex)])
        {
          if (--indegree[static_cast<std::size_t>(next)] == 0)
            queue.push_back(next);
        }
      }

      if (static_cast<int>(order.size()) != unitCount)
      {
        errors.push_back(MakeError(
          GraphErrorCode::Cycle, -1, -1, -1,
          "control graph has a cycle (logic nodes and control wires must not depend on themselves)"));
      }

      impl->controlUnits.reserve(order.size());

      for (const int unitIndex : order)
      {
        const PendingUnit& unit = units[static_cast<std::size_t>(unitIndex)];
        ControlUnit control;

        if (unit.isNode)
        {
          control.isNode = true;
          control.schedulePos = position[static_cast<std::size_t>(unit.nodeId)];
          control.active = effectiveEnabled[static_cast<std::size_t>(unit.nodeId)];
        }
        else
        {
          control.isNode = false;
          control.readIndex = unit.readIndex;
          control.writeIndex = unit.writeIndex;
          const int sourceNode =
            graph.controlWires[static_cast<std::size_t>(unit.wireIndex)].fromNode;
          control.active = sourceNode >= 0 && sourceNode < nodeCount &&
                            effectiveEnabled[static_cast<std::size_t>(sourceNode)];

          if (control.writeIndex >= 0 &&
              control.writeIndex < static_cast<int>(impl->parameters.size()))
          {
            const ParameterInfo& target =
              impl->parameters[static_cast<std::size_t>(control.writeIndex)];
            control.desc = target.desc;

            if (!control.desc.countParameter.empty() && !control.desc.valueLabels.empty())
            {
              for (const ParameterInfo& sibling : impl->parameters)
              {
                if (sibling.node == target.node &&
                    sibling.desc.id == control.desc.countParameter)
                {
                  const int count =
                    static_cast<int>(std::lround(impl->parameterStore.Get(sibling.index)));
                  control.desc = NarrowParameterDesc(control.desc, count);
                  break;
                }
              }
            }
          }
        }

        impl->controlUnits.push_back(control);
      }
    }

    // Per-node input sources: wires first, then the graph's external inputs.
    for (Node& node : impl->nodes)
      node.inputs.assign(static_cast<std::size_t>(node.processor->NumInputPorts()), InputSource{});

    for (const Wire& wire : graph.wires)
    {
      InputSource& source =
        impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(wire.toNode)])]
          .inputs[static_cast<std::size_t>(wire.toPort)];
      assert(source.kind == InputSource::Kind::Silent);
      source.kind = InputSource::Kind::Wire;
      source.node = position[static_cast<std::size_t>(wire.fromNode)];
      source.port = wire.fromPort;

      const int fromComponent = schedule.componentOf[static_cast<std::size_t>(wire.fromNode)];
      const int toComponent = schedule.componentOf[static_cast<std::size_t>(wire.toNode)];

      if (fromComponent != toComponent ||
          !impl->components[static_cast<std::size_t>(toComponent)].cyclic)
        continue;

      // Inside a loop nothing is delay-compensated, and the edges into a
      // delay-bearing node are feedback: they read the producer's previous
      // sample through a one-sample carry.
      source.inLoop = true;

      Node& consumer =
        impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(wire.toNode)])];

      if (consumer.processor->FeedbackBreakSamples() <= 0)
        continue;

      source.feedbackCarry = static_cast<int>(impl->feedbackCarryChannels.size());
      impl->feedbackCarryChannels.push_back(
        ChannelCount(consumer.inputLayouts[static_cast<std::size_t>(wire.toPort)]));

      Node& producer =
        impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(wire.fromNode)])];
      producer.feedbackOut.resize(static_cast<std::size_t>(producer.processor->NumOutputPorts()));
      producer.feedbackOut[static_cast<std::size_t>(wire.fromPort)].push_back(source.feedbackCarry);
      ++impl->stats.feedbackWireCount;
    }

    impl->externalInputs.resize(graph.inputs.size());
    impl->inputLayouts.resize(graph.inputs.size());

    for (int index = 0; index < static_cast<int>(graph.inputs.size()); ++index)
    {
      const GraphEndpoint& endpoint = graph.inputs[static_cast<std::size_t>(index)];
      ExternalInput& external = impl->externalInputs[static_cast<std::size_t>(index)];
      external.node = position[static_cast<std::size_t>(endpoint.node)];
      external.port = endpoint.port;

      InputSource& source =
        impl->nodes[static_cast<std::size_t>(external.node)].inputs[static_cast<std::size_t>(external.port)];
      assert(source.kind == InputSource::Kind::Silent);
      source.kind = InputSource::Kind::ExternalInput;
      source.external = index;

      // The external input's own layout is what the caller supplies; a
      // flexible node running stereo duplicates it at input setup when needed.
      impl->inputLayouts[static_cast<std::size_t>(index)] = endpoint.layout;
    }

    impl->externalOutputs.resize(graph.outputs.size());
    impl->outputLayouts.resize(graph.outputs.size());

    for (int index = 0; index < static_cast<int>(graph.outputs.size()); ++index)
    {
      const GraphEndpoint& endpoint = graph.outputs[static_cast<std::size_t>(index)];
      ExternalOutput& external = impl->externalOutputs[static_cast<std::size_t>(index)];
      external.node = position[static_cast<std::size_t>(endpoint.node)];
      external.port = endpoint.port;

      impl->outputLayouts[static_cast<std::size_t>(index)] =
        impl->nodes[static_cast<std::size_t>(external.node)]
          .outputLayouts[static_cast<std::size_t>(endpoint.port)];
    }

    // Liveness: the last topological position that reads each output port.
    std::vector<std::vector<int>> lastUse(static_cast<std::size_t>(nodeCount));

    for (int pos = 0; pos < nodeCount; ++pos)
    {
      lastUse[static_cast<std::size_t>(pos)].assign(
        static_cast<std::size_t>(impl->nodes[static_cast<std::size_t>(pos)].processor->NumOutputPorts()), pos);
    }

    for (const Wire& wire : graph.wires)
    {
      int& end = lastUse[static_cast<std::size_t>(position[static_cast<std::size_t>(wire.fromNode)])]
                         [static_cast<std::size_t>(wire.fromPort)];
      end = std::max(end, position[static_cast<std::size_t>(wire.toNode)]);
    }

    for (const GraphEndpoint& endpoint : graph.outputs)
    {
      int& end = lastUse[static_cast<std::size_t>(position[static_cast<std::size_t>(endpoint.node)])]
                        [static_cast<std::size_t>(endpoint.port)];
      end = std::max(end, nodeCount); // Read after every node has run.
    }

    // A cyclic component runs sample by sample, so every output inside it is
    // live until the component ends: no buffer reuse within a loop.
    for (const Component& component : impl->components)
    {
      if (!component.cyclic)
        continue;

      const int last = component.begin + component.count - 1;

      for (int pos = component.begin; pos <= last; ++pos)
      {
        for (int& end : lastUse[static_cast<std::size_t>(pos)])
          end = std::max(end, last);
      }
    }

    // Greedy interval assignment: a buffer is reusable once its last reader has
    // run, and never within the same node (out-of-place processing only).
    std::vector<int> bufferEnds;

    for (int pos = 0; pos < nodeCount; ++pos)
    {
      Node& node = impl->nodes[static_cast<std::size_t>(pos)];
      node.outputBuffers.resize(static_cast<std::size_t>(node.processor->NumOutputPorts()));

      for (int port = 0; port < static_cast<int>(node.outputBuffers.size()); ++port)
      {
        int chosen = -1;

        for (int buffer = 0; buffer < static_cast<int>(bufferEnds.size()); ++buffer)
        {
          if (bufferEnds[static_cast<std::size_t>(buffer)] < pos)
          {
            chosen = buffer;
            break;
          }
        }

        if (chosen < 0)
        {
          chosen = static_cast<int>(bufferEnds.size());
          bufferEnds.push_back(0);
        }

        bufferEnds[static_cast<std::size_t>(chosen)] =
          lastUse[static_cast<std::size_t>(pos)][static_cast<std::size_t>(port)];
        node.outputBuffers[static_cast<std::size_t>(port)] = chosen;
      }
    }

    impl->bufferChannelCounts.assign(bufferEnds.size(), 1);

    for (const Node& node : impl->nodes)
    {
      for (int port = 0; port < static_cast<int>(node.outputBuffers.size()); ++port)
      {
        int& channels =
          impl->bufferChannelCounts[static_cast<std::size_t>(node.outputBuffers[static_cast<std::size_t>(port)])];
        channels = std::max(
          channels, ChannelCount(node.outputLayouts[static_cast<std::size_t>(port)]));
      }
    }

    impl->stats.nodeCount = nodeCount;
    impl->stats.bufferCount = static_cast<int>(bufferEnds.size());
    return impl;
  }

  // ---- Lifecycle ----

  void Prepare(const ProcessSetup& newSetup)
  {
    // The parent graph's range is the source of truth for a composite node;
    // sync before preparing so latency-affecting parameters are current.
    SyncFromParent();

    setup = newSetup;
    delayLines.clear();
    latencySamples = 0;
    prepared = false;

    assert(setup.sampleRate > 0.0 && "ProcessSetup::sampleRate must be provided by the project");
    assert(setup.maxBlockSize > 0 && "ProcessSetup::maxBlockSize must be positive");

    if (setup.sampleRate <= 0.0 || setup.maxBlockSize <= 0)
    {
      stats.delayLineCount = 0;
      stats.delaySamples = 0;
      stats.latencySamples = 0;
      return;
    }

    for (Node& node : nodes)
    {
      std::atomic<double>* values = parameterStore.Data(node.parameterOffset);
      node.processor->SetParameterValues(values);
      node.processor->SetOutputParameterValues(values);
      node.processor->Prepare(setup);
    }

    // Longest path latency per node, and the PDC delays that align every
    // input of a node to its longest one.
    for (Node& node : nodes)
    {
      int maxInputLatency = 0;
      const bool inLoop = components[static_cast<std::size_t>(node.component)].cyclic;

      for (const InputSource& source : node.inputs)
      {
        if (source.kind != InputSource::Kind::Wire)
          continue;

        // A loop's period is part of the sound, not processing latency: edges
        // inside a cycle neither align other inputs nor count toward the
        // reported latency (a delay inside the loop would also retune it).
        if (inLoop && nodes[static_cast<std::size_t>(source.node)].component == node.component)
          continue;

        maxInputLatency = std::max(maxInputLatency, nodes[static_cast<std::size_t>(source.node)].pathLatency);
      }

      for (int port = 0; port < static_cast<int>(node.inputs.size()); ++port)
      {
        InputSource& source = node.inputs[static_cast<std::size_t>(port)];
        source.delayLine = -1;

        // Never insert a delay inside a loop: even a forward edge of a cycle
        // is part of the loop's length.
        if (source.kind == InputSource::Kind::Silent || source.inLoop)
          continue;

        const int sourceLatency = source.kind == InputSource::Kind::Wire
                                    ? nodes[static_cast<std::size_t>(source.node)].pathLatency
                                    : 0;
        const int delay = maxInputLatency - sourceLatency;

        if (delay > 0)
        {
          const int channels = ChannelCount(node.inputLayouts[static_cast<std::size_t>(port)]);
          source.delayLine = static_cast<int>(delayLines.size());
          delayLines.emplace_back();
          delayLines.back().Prepare(channels, delay, setup.maxBlockSize);
        }
      }

      node.pathLatency = maxInputLatency + node.processor->LatencySamples();
    }

    // Align the graph's own outputs to the longest output path.
    int maxOutputLatency = 0;

    for (const ExternalOutput& output : externalOutputs)
      maxOutputLatency = std::max(maxOutputLatency, nodes[static_cast<std::size_t>(output.node)].pathLatency);

    for (int index = 0; index < static_cast<int>(externalOutputs.size()); ++index)
    {
      ExternalOutput& output = externalOutputs[static_cast<std::size_t>(index)];
      output.delayLine = -1;
      const int delay = maxOutputLatency - nodes[static_cast<std::size_t>(output.node)].pathLatency;

      if (delay > 0)
      {
        output.delayLine = static_cast<int>(delayLines.size());
        delayLines.emplace_back();
        delayLines.back().Prepare(ChannelCount(outputLayouts[static_cast<std::size_t>(index)]), delay,
                                  setup.maxBlockSize);
      }
    }

    latencySamples = maxOutputLatency;

    // Graph-owned buffers, one per live interval.
    buffers.resize(bufferChannelCounts.size());
    bufferChannels.resize(bufferChannelCounts.size());

    for (int buffer = 0; buffer < static_cast<int>(buffers.size()); ++buffer)
    {
      const int channels = bufferChannelCounts[static_cast<std::size_t>(buffer)];
      buffers[static_cast<std::size_t>(buffer)].assign(
        static_cast<std::size_t>(channels) * static_cast<std::size_t>(setup.maxBlockSize), 0.0);
      bufferChannels[static_cast<std::size_t>(buffer)].resize(static_cast<std::size_t>(channels));

      for (int channel = 0; channel < channels; ++channel)
      {
        bufferChannels[static_cast<std::size_t>(buffer)][static_cast<std::size_t>(channel)] =
          buffers[static_cast<std::size_t>(buffer)].data() +
          static_cast<std::size_t>(channel) * static_cast<std::size_t>(setup.maxBlockSize);
      }
    }

    int maxChannels = 1;

    for (const int channels : bufferChannelCounts)
      maxChannels = std::max(maxChannels, channels);

    for (const Node& node : nodes)
    {
      for (int port = 0; port < static_cast<int>(node.inputs.size()); ++port)
        maxChannels = std::max(maxChannels, ChannelCount(node.inputLayouts[static_cast<std::size_t>(port)]));
    }

    silence.assign(static_cast<std::size_t>(maxChannels) * static_cast<std::size_t>(setup.maxBlockSize),
                   0.0);
    silenceChannels.resize(static_cast<std::size_t>(maxChannels));

    for (int channel = 0; channel < maxChannels; ++channel)
    {
      silenceChannels[static_cast<std::size_t>(channel)] =
        silence.data() + static_cast<std::size_t>(channel) * static_cast<std::size_t>(setup.maxBlockSize);
    }

    externalInputChannels.resize(inputLayouts.size());
    externalOutputChannels.resize(outputLayouts.size());

    for (int index = 0; index < static_cast<int>(inputLayouts.size()); ++index)
      externalInputChannels[static_cast<std::size_t>(index)].resize(
        static_cast<std::size_t>(ChannelCount(inputLayouts[static_cast<std::size_t>(index)])));

    for (int index = 0; index < static_cast<int>(outputLayouts.size()); ++index)
      externalOutputChannels[static_cast<std::size_t>(index)].resize(
        static_cast<std::size_t>(ChannelCount(outputLayouts[static_cast<std::size_t>(index)])));

    // Stable per-node block and pointer arrays for Process().
    for (Node& node : nodes)
    {
      const int inPorts = static_cast<int>(node.inputs.size());
      const int outPorts = static_cast<int>(node.outputBuffers.size());

      node.inputBlocks.assign(static_cast<std::size_t>(inPorts), AudioBlock{});
      node.outputBlocks.assign(static_cast<std::size_t>(outPorts), AudioBlock{});
      node.inputPointers.resize(static_cast<std::size_t>(inPorts));
      node.outputPointers.resize(static_cast<std::size_t>(outPorts));

      for (int port = 0; port < inPorts; ++port)
      {
        node.inputBlocks[static_cast<std::size_t>(port)].numChannels =
          ChannelCount(node.inputLayouts[static_cast<std::size_t>(port)]);
        node.inputPointers[static_cast<std::size_t>(port)] =
          &node.inputBlocks[static_cast<std::size_t>(port)];
      }

      for (int port = 0; port < outPorts; ++port)
      {
        AudioBlock& block = node.outputBlocks[static_cast<std::size_t>(port)];
        block.channels = bufferChannels[static_cast<std::size_t>(
                                       node.outputBuffers[static_cast<std::size_t>(port)])]
                           .data();
        block.numChannels = ChannelCount(node.outputLayouts[static_cast<std::size_t>(port)]);
        node.outputPointers[static_cast<std::size_t>(port)] = &block;
      }

      // Per-sample views for cyclic components: the base pointers are kept
      // separately because the block's channel pointer is replaced each
      // sample with an offset view.
      node.inputBaseChannels.resize(static_cast<std::size_t>(inPorts));
      node.inputSampleChannels.resize(static_cast<std::size_t>(inPorts));

      for (int port = 0; port < inPorts; ++port)
      {
        const std::size_t channels =
          static_cast<std::size_t>(ChannelCount(node.inputLayouts[static_cast<std::size_t>(port)]));
        node.inputBaseChannels[static_cast<std::size_t>(port)].resize(channels);
        node.inputSampleChannels[static_cast<std::size_t>(port)].resize(channels);
      }

      node.outputSampleChannels.resize(static_cast<std::size_t>(outPorts));

      for (int port = 0; port < outPorts; ++port)
        node.outputSampleChannels[static_cast<std::size_t>(port)].resize(
          static_cast<std::size_t>(ChannelCount(node.outputLayouts[static_cast<std::size_t>(port)])));
    }

    // Feedback carries: one sample per channel, kept across blocks so the
    // feedback edge is a true z^-1.
    feedbackCarries.resize(feedbackCarryChannels.size());

    for (int carry = 0; carry < static_cast<int>(feedbackCarryChannels.size()); ++carry)
      feedbackCarries[static_cast<std::size_t>(carry)].assign(
        static_cast<std::size_t>(feedbackCarryChannels[static_cast<std::size_t>(carry)]), 0.0);

    stats.delayLineCount = static_cast<int>(delayLines.size());
    stats.delaySamples = 0;

    for (const DelayLine& line : delayLines)
      stats.delaySamples += line.delay;

    stats.latencySamples = latencySamples;
    prepared = true;
  }

  void Reset()
  {
    for (Node& node : nodes)
      node.processor->Reset();

    for (DelayLine& line : delayLines)
      line.Reset();

    for (std::vector<Sample>& buffer : buffers)
      std::fill(buffer.begin(), buffer.end(), 0.0);

    for (std::vector<Sample>& carry : feedbackCarries)
      std::fill(carry.begin(), carry.end(), 0.0);
  }

  /** Copies the parent graph's parameter range into this graph's store. */
  void SyncFromParent()
  {
    if (parentValues == nullptr)
      return;

    for (int index = 0; index < static_cast<int>(parameters.size()); ++index)
    {
      parameterStore.Set(index, parentValues[index].load(std::memory_order_relaxed));
    }
  }

  // ---- Audio thread ----

  /** Runs the control layer once for the block. Allocation free. */
  bool ProcessControl(const ProcessContext& context)
  {
    requiresPrepareChanged = false;

    for (const ControlUnit& unit : controlUnits)
    {
      if (!unit.active)
        continue;

      if (unit.isNode)
      {
        Processor* processor = nodes[static_cast<std::size_t>(unit.schedulePos)].processor.get();

        if (processor != nullptr && processor->ProcessControl(context))
          requiresPrepareChanged = true;

        continue;
      }

      if (unit.readIndex < 0 || unit.writeIndex < 0)
        continue;

      const double source = parameterStore.Get(unit.readIndex);
      const ParameterDesc& desc = unit.desc;
      const double value = SnapToDomain(desc, source);
      const double previous = parameterStore.Get(unit.writeIndex);

      if (HasFlag(desc.flags, ParameterFlags::RequiresPrepare) && previous != value)
        requiresPrepareChanged = true;

      parameterStore.Set(unit.writeIndex, value);
    }

    return requiresPrepareChanged;
  }

  void Process(const ProcessContext& context, AudioBlock* const* inputs, AudioBlock* const* outputs)
  {
    assert(prepared);

    if (!prepared || setup.maxBlockSize <= 0)
      return;

    // Pick up live changes from the parent graph once per block.
    SyncFromParent();

    // The control layer runs before the audio nodes so they see this block's
    // derived values in the parameter store.
    ProcessControl(context);

    int offset = 0;

    while (offset < context.numFrames)
    {
      const int frames = std::min(context.numFrames - offset, setup.maxBlockSize);
      ProcessChunk(frames, offset, inputs, outputs);
      offset += frames;
    }
  }

  /** Points one node's input blocks at their sources for the whole chunk. */
  void SetUpInputs(Node& node, int frames)
  {
    for (int port = 0; port < static_cast<int>(node.inputs.size()); ++port)
    {
      InputSource& source = node.inputs[static_cast<std::size_t>(port)];
      AudioBlock& block = node.inputBlocks[static_cast<std::size_t>(port)];
      std::vector<Sample*>& base = node.inputBaseChannels[static_cast<std::size_t>(port)];
      block.numFrames = frames;

      switch (source.kind)
      {
        case InputSource::Kind::Silent:
          for (int channel = 0; channel < block.numChannels; ++channel)
            base[static_cast<std::size_t>(channel)] = silenceChannels[static_cast<std::size_t>(channel)];
          break;

        case InputSource::Kind::Wire:
        {
          if (source.feedbackCarry >= 0)
            break; // Read per sample from the carry.

          AudioBlock& sourceBlock = nodes[static_cast<std::size_t>(source.node)]
                                      .outputBlocks[static_cast<std::size_t>(source.port)];

          if (source.delayLine >= 0)
          {
            DelayLine& line = delayLines[static_cast<std::size_t>(source.delayLine)];
            AudioBlock scratch = line.ScratchBlock(frames);
            line.ProcessInto(sourceBlock, scratch);

            for (int channel = 0; channel < block.numChannels; ++channel)
              base[static_cast<std::size_t>(channel)] = scratch.channels[channel];
          }
          else
          {
            for (int channel = 0; channel < block.numChannels; ++channel)
            {
              const int sourceChannel = std::min(channel, sourceBlock.numChannels - 1);
              base[static_cast<std::size_t>(channel)] = sourceBlock.channels[sourceChannel];
            }
          }

          break;
        }

        case InputSource::Kind::ExternalInput:
        {
          AudioBlock sourceBlock;
          sourceBlock.channels = externalInputChannels[static_cast<std::size_t>(source.external)].data();
          sourceBlock.numChannels =
            static_cast<int>(externalInputChannels[static_cast<std::size_t>(source.external)].size());
          sourceBlock.numFrames = frames;

          if (source.delayLine >= 0)
          {
            DelayLine& line = delayLines[static_cast<std::size_t>(source.delayLine)];
            AudioBlock scratch = line.ScratchBlock(frames);
            line.ProcessInto(sourceBlock, scratch);

            for (int channel = 0; channel < block.numChannels; ++channel)
              base[static_cast<std::size_t>(channel)] = scratch.channels[channel];
          }
          else
          {
            for (int channel = 0; channel < block.numChannels; ++channel)
            {
              const int sourceChannel = std::min(channel, sourceBlock.numChannels - 1);
              base[static_cast<std::size_t>(channel)] = sourceBlock.channels[sourceChannel];
            }
          }

          break;
        }
      }

      block.channels = base.data();
    }
  }

  void ProcessChunk(int frames, int offset, AudioBlock* const* inputs, AudioBlock* const* outputs)
  {
    for (int index = 0; index < static_cast<int>(externalInputs.size()); ++index)
    {
      for (int channel = 0; channel < static_cast<int>(externalInputChannels[static_cast<std::size_t>(index)].size());
           ++channel)
      {
        // A caller with fewer connected channels (a mono input into a stereo
        // graph) duplicates its last available channel.
        const int sourceChannel = std::min(channel, inputs[index]->numChannels - 1);
        externalInputChannels[static_cast<std::size_t>(index)][static_cast<std::size_t>(channel)] =
          inputs[index]->channels[sourceChannel] + offset;
      }
    }

    for (const Component& component : components)
    {
      if (!component.cyclic)
      {
        Node& node = nodes[static_cast<std::size_t>(component.begin)];
        SetUpInputs(node, frames);

        for (AudioBlock& block : node.outputBlocks)
          block.numFrames = frames;

        node.processor->Process(ProcessContext{frames}, node.inputPointers.data(),
                                node.outputPointers.data());
        continue;
      }

      for (int pos = component.begin; pos < component.begin + component.count; ++pos)
        SetUpInputs(nodes[static_cast<std::size_t>(pos)], frames);

      // A loop is evaluated sample by sample: the breaker runs first, reads the
      // producer's previous sample through its carry, and the rest of the
      // component runs in dependency order on the current one.
      for (int sample = 0; sample < frames; ++sample)
      {
        for (int pos = component.begin; pos < component.begin + component.count; ++pos)
        {
          Node& node = nodes[static_cast<std::size_t>(pos)];

          for (int port = 0; port < static_cast<int>(node.inputs.size()); ++port)
          {
            AudioBlock& block = node.inputBlocks[static_cast<std::size_t>(port)];
            std::vector<Sample*>& view = node.inputSampleChannels[static_cast<std::size_t>(port)];

            if (node.inputs[static_cast<std::size_t>(port)].feedbackCarry >= 0)
            {
              std::vector<Sample>& carry = feedbackCarries[static_cast<std::size_t>(
                node.inputs[static_cast<std::size_t>(port)].feedbackCarry)];

              for (int channel = 0; channel < block.numChannels; ++channel)
                view[static_cast<std::size_t>(channel)] = &carry[static_cast<std::size_t>(channel)];
            }
            else
            {
              const std::vector<Sample*>& base =
                node.inputBaseChannels[static_cast<std::size_t>(port)];

              for (int channel = 0; channel < block.numChannels; ++channel)
                view[static_cast<std::size_t>(channel)] =
                  base[static_cast<std::size_t>(channel)] + sample;
            }

            block.channels = view.data();
            block.numFrames = 1;
          }

          for (int port = 0; port < static_cast<int>(node.outputBlocks.size()); ++port)
          {
            AudioBlock& block = node.outputBlocks[static_cast<std::size_t>(port)];
            std::vector<Sample*>& view = node.outputSampleChannels[static_cast<std::size_t>(port)];
            const std::vector<Sample*>& base =
              bufferChannels[static_cast<std::size_t>(node.outputBuffers[static_cast<std::size_t>(port)])];

            for (int channel = 0; channel < block.numChannels; ++channel)
              view[static_cast<std::size_t>(channel)] = base[static_cast<std::size_t>(channel)] + sample;

            block.channels = view.data();
            block.numFrames = 1;
          }

          node.processor->Process(ProcessContext{1}, node.inputPointers.data(),
                                  node.outputPointers.data());

          // Latch the produced sample for the feedback consumers.
          for (int port = 0; port < static_cast<int>(node.feedbackOut.size()); ++port)
          {
            const std::vector<Sample*>& produced =
              bufferChannels[static_cast<std::size_t>(node.outputBuffers[static_cast<std::size_t>(port)])];

            for (const int carry : node.feedbackOut[static_cast<std::size_t>(port)])
            {
              std::vector<Sample>& target = feedbackCarries[static_cast<std::size_t>(carry)];

              for (int channel = 0; channel < static_cast<int>(target.size()); ++channel)
                target[static_cast<std::size_t>(channel)] =
                  produced[static_cast<std::size_t>(channel)][sample];
            }
          }
        }
      }

      // The per-sample views replaced the block pointers; restore them so later
      // components and the graph outputs read the whole block.
      for (int pos = component.begin; pos < component.begin + component.count; ++pos)
      {
        Node& node = nodes[static_cast<std::size_t>(pos)];

        for (int port = 0; port < static_cast<int>(node.outputBlocks.size()); ++port)
        {
          AudioBlock& block = node.outputBlocks[static_cast<std::size_t>(port)];
          block.channels =
            bufferChannels[static_cast<std::size_t>(node.outputBuffers[static_cast<std::size_t>(port)])].data();
          block.numFrames = frames;
        }
      }
    }

    for (int index = 0; index < static_cast<int>(externalOutputs.size()); ++index)
    {
      ExternalOutput& external = externalOutputs[static_cast<std::size_t>(index)];
      const AudioBlock sourceBlock = nodes[static_cast<std::size_t>(external.node)]
                                       .outputBlocks[static_cast<std::size_t>(external.port)];

      for (int channel = 0; channel < static_cast<int>(externalOutputChannels[static_cast<std::size_t>(index)].size());
           ++channel)
      {
        const int targetChannel = std::min(channel, outputs[index]->numChannels - 1);
        externalOutputChannels[static_cast<std::size_t>(index)][static_cast<std::size_t>(channel)] =
          outputs[index]->channels[targetChannel] + offset;
      }

      AudioBlock outputBlock;
      outputBlock.channels = externalOutputChannels[static_cast<std::size_t>(index)].data();
      outputBlock.numChannels = ChannelCount(outputLayouts[static_cast<std::size_t>(index)]);
      outputBlock.numFrames = frames;

      if (external.delayLine >= 0)
      {
        delayLines[static_cast<std::size_t>(external.delayLine)].ProcessInto(sourceBlock, outputBlock);
      }
      else
      {
        for (int channel = 0; channel < outputBlock.numChannels; ++channel)
          std::copy_n(sourceBlock.channels[channel], frames, outputBlock.channels[channel]);
      }
    }
  }

  // ---- State ----

  std::vector<Node> nodes;
  std::vector<ChannelLayout> inputLayouts;
  std::vector<ChannelLayout> outputLayouts;
  std::vector<ExternalInput> externalInputs;
  std::vector<ExternalOutput> externalOutputs;
  std::vector<DelayLine> delayLines;
  std::vector<std::vector<Sample>> buffers;
  std::vector<std::vector<Sample*>> bufferChannels;
  std::vector<int> bufferChannelCounts;
  /** One strongly connected component: a contiguous run of the node order. */
  struct Component
  {
    int begin = 0;
    int count = 0;
    bool cyclic = false;
  };

  std::vector<Component> components;
  // One-sample carries for feedback wires; one entry per channel.
  std::vector<std::vector<Sample>> feedbackCarries;
  std::vector<int> feedbackCarryChannels;
  std::vector<Sample> silence;
  std::vector<Sample*> silenceChannels;
  std::vector<std::vector<Sample*>> externalInputChannels;
  std::vector<std::vector<Sample*>> externalOutputChannels;
  std::vector<ParameterInfo> parameters;
  ParameterStore parameterStore;
  // Set when this graph runs as a node inside a parent graph.
  const std::atomic<double>* parentValues = nullptr;
  GraphDesc description;
  // Effective per-node enabled state after structural switches.
  std::vector<bool> nodeEnabled;
  // GraphDesc node id -> schedule position in `nodes`.
  std::vector<int> nodePositions;
  // Per-node load diagnostics collected during compilation.
  std::vector<std::string> nodeDiagnostics;
  // Control pass units in dependency order (logic nodes and control wires).
  struct ControlUnit
  {
    bool isNode = false;
    bool active = true;
    int schedulePos = -1;
    int readIndex = -1;
    int writeIndex = -1;
    // Destination domain narrowed by a sibling count (for example a switch's
    // select follows its outputs), precomputed for the audio thread.
    ParameterDesc desc;
  };
  std::vector<ControlUnit> controlUnits;
  bool requiresPrepareChanged = false;
  ProcessSetup setup;
  bool prepared = false;
  int latencySamples = 0;
  Stats stats;
};

// ---- RuntimeGraph ----

RuntimeGraph::RuntimeGraph(std::unique_ptr<Impl> impl) : mImpl(std::move(impl)) {}

RuntimeGraph::~RuntimeGraph() = default;

std::string_view RuntimeGraph::TypeId() const
{
  return "graph";
}

int RuntimeGraph::NumInputPorts() const
{
  return static_cast<int>(mImpl->externalInputs.size());
}

int RuntimeGraph::NumOutputPorts() const
{
  return static_cast<int>(mImpl->externalOutputs.size());
}

ChannelLayout RuntimeGraph::InputLayout(int port) const
{
  if (port < 0 || port >= NumInputPorts())
  {
    assert(false && "input port out of range");
    return ChannelLayout::Mono;
  }

  return mImpl->inputLayouts[static_cast<std::size_t>(port)];
}

ChannelLayout RuntimeGraph::OutputLayout(int port) const
{
  if (port < 0 || port >= NumOutputPorts())
  {
    assert(false && "output port out of range");
    return ChannelLayout::Mono;
  }

  return mImpl->outputLayouts[static_cast<std::size_t>(port)];
}

std::vector<ParameterDesc> RuntimeGraph::GetParameterDescs() const
{
  std::vector<ParameterDesc> descs;
  descs.reserve(mImpl->parameters.size());

  for (const ParameterInfo& info : mImpl->parameters)
  {
    ParameterDesc desc = info.desc;
    // Unique across the composite; the parent graph prefixes its node path.
    desc.id = info.path;
    // The inner graph was configured before the parent existed, so its
    // current values are the defaults a parent description inherits.
    desc.defaultValue = mImpl->parameterStore.Get(info.index);
    descs.push_back(std::move(desc));
  }

  return descs;
}

void RuntimeGraph::SetParameterValues(const std::atomic<double>* values)
{
  mImpl->parentValues = values;
}

bool RuntimeGraph::HasFileSlot(std::string_view slot) const
{
  if (slot.size() < 2 || slot.front() != 'n')
    return false;

  int index = 0;

  for (std::size_t position = 1; position < slot.size(); ++position)
  {
    const char character = slot[position];

    if (character < '0' || character > '9')
      return false;

    index = index * 10 + (character - '0');

    if (index > 1000000)
      return false;
  }

  return index >= 0 && index < static_cast<int>(mImpl->description.nodes.size()) &&
         IsFileExposedNodeType(mImpl->description.nodes[static_cast<std::size_t>(index)].typeId);
}

bool RuntimeGraph::HasActionSlot(std::string_view slot) const
{
  if (slot.size() < 2 || slot.front() != 'n')
    return false;

  int index = 0;

  for (std::size_t position = 1; position < slot.size(); ++position)
  {
    const char character = slot[position];

    if (character < '0' || character > '9')
      return false;

    index = index * 10 + (character - '0');

    if (index > 1000000)
      return false;
  }

  return index >= 0 && index < static_cast<int>(mImpl->description.nodes.size()) &&
         IsActionExposedNodeType(
           mImpl->description.nodes[static_cast<std::size_t>(index)].typeId);
}

void RuntimeGraph::Prepare(const ProcessSetup& setup)
{
  mImpl->Prepare(setup);
}

void RuntimeGraph::Reset()
{
  mImpl->Reset();
}

int RuntimeGraph::LatencySamples() const
{
  return mImpl->latencySamples;
}

void RuntimeGraph::Process(const ProcessContext& context, AudioBlock* const* inputs,
                           AudioBlock* const* outputs)
{
  mImpl->Process(context, inputs, outputs);
}

const RuntimeGraph::Stats& RuntimeGraph::GetStats() const
{
  return mImpl->stats;
}

const std::vector<ParameterInfo>& RuntimeGraph::GetParameters() const
{
  return mImpl->parameters;
}

int RuntimeGraph::NumParameters() const
{
  return static_cast<int>(mImpl->parameters.size());
}

double RuntimeGraph::GetParameter(int index) const
{
  if (index < 0 || index >= NumParameters())
  {
    assert(false && "parameter index out of range");
    return 0.0;
  }

  return mImpl->parameterStore.Get(index);
}

void RuntimeGraph::SetParameter(int index, double value)
{
  if (index < 0 || index >= NumParameters())
  {
    assert(false && "parameter index out of range");
    return;
  }

  mImpl->parameterStore.Set(index, value);
}

const GraphDesc& RuntimeGraph::GetDescription() const
{
  return mImpl->description;
}

bool RuntimeGraph::ProcessControl(const ProcessContext& context)
{
  return mImpl->ProcessControl(context);
}

bool RuntimeGraph::RequiresPrepareChanged() const
{
  return mImpl->requiresPrepareChanged;
}

bool RuntimeGraph::IsNodeEnabled(int nodeId) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodeEnabled.size()))
    return false;

  return mImpl->nodeEnabled[static_cast<std::size_t>(nodeId)];
}

int RuntimeGraph::GetNodeInputPortCount(int nodeId) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodePositions.size()))
    return 0;

  const int position = mImpl->nodePositions[static_cast<std::size_t>(nodeId)];

  if (position < 0 || position >= static_cast<int>(mImpl->nodes.size()))
    return 0;

  return static_cast<int>(mImpl->nodes[static_cast<std::size_t>(position)].inputLayouts.size());
}

int RuntimeGraph::GetNodeOutputPortCount(int nodeId) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodePositions.size()))
    return 0;

  const int position = mImpl->nodePositions[static_cast<std::size_t>(nodeId)];

  if (position < 0 || position >= static_cast<int>(mImpl->nodes.size()))
    return 0;

  return static_cast<int>(mImpl->nodes[static_cast<std::size_t>(position)].outputLayouts.size());
}

ChannelLayout RuntimeGraph::GetNodeInputLayout(int nodeId, int port) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodePositions.size()))
    return ChannelLayout::Mono;

  const int position = mImpl->nodePositions[static_cast<std::size_t>(nodeId)];

  if (position < 0 || position >= static_cast<int>(mImpl->nodes.size()))
    return ChannelLayout::Mono;

  const std::vector<ChannelLayout>& layouts =
    mImpl->nodes[static_cast<std::size_t>(position)].inputLayouts;

  if (port < 0 || port >= static_cast<int>(layouts.size()))
    return ChannelLayout::Mono;

  return layouts[static_cast<std::size_t>(port)];
}

ChannelLayout RuntimeGraph::GetNodeOutputLayout(int nodeId, int port) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodePositions.size()))
    return ChannelLayout::Mono;

  const int position = mImpl->nodePositions[static_cast<std::size_t>(nodeId)];

  if (position < 0 || position >= static_cast<int>(mImpl->nodes.size()))
    return ChannelLayout::Mono;

  const std::vector<ChannelLayout>& layouts =
    mImpl->nodes[static_cast<std::size_t>(position)].outputLayouts;

  if (port < 0 || port >= static_cast<int>(layouts.size()))
    return ChannelLayout::Mono;

  return layouts[static_cast<std::size_t>(port)];
}

double RuntimeGraph::GetNodeTailSeconds(int nodeId) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodePositions.size()))
    return 0.0;

  const int position = mImpl->nodePositions[static_cast<std::size_t>(nodeId)];

  if (position < 0 || position >= static_cast<int>(mImpl->nodes.size()))
    return 0.0;

  const Processor* processor = mImpl->nodes[static_cast<std::size_t>(position)].processor.get();
  return processor != nullptr ? processor->TailSeconds() : 0.0;
}

const RuntimeGraph* RuntimeGraph::ChildGraph(int nodeId) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodePositions.size()))
    return nullptr;

  const int position = mImpl->nodePositions[static_cast<std::size_t>(nodeId)];

  if (position < 0 || position >= static_cast<int>(mImpl->nodes.size()))
    return nullptr;

  const Processor* processor =
    mImpl->nodes[static_cast<std::size_t>(position)].processor.get();
  return dynamic_cast<const RuntimeGraph*>(processor);
}

const RuntimeGraph* RuntimeGraph::ScopedGraph(const std::vector<std::uint64_t>& scope) const
{
  const RuntimeGraph* current = this;

  for (const std::uint64_t id : scope)
  {
    const GraphDesc& description = current->GetDescription();
    int nodeIndex = -1;

    for (int index = 0; index < static_cast<int>(description.nodes.size()); ++index)
    {
      const NodeDesc& node = description.nodes[static_cast<std::size_t>(index)];

      if (node.id == id && IsSubgraphNodeType(node.typeId))
      {
        nodeIndex = index;
        break;
      }
    }

    if (nodeIndex < 0)
      return nullptr;

    current = current->ChildGraph(nodeIndex);

    if (current == nullptr)
      return nullptr;
  }

  return current;
}

double RuntimeGraph::TailSeconds() const
{
  double tail = 0.0;

  for (const Impl::Node& node : mImpl->nodes)
  {
    if (node.processor != nullptr)
      tail = std::max(tail, node.processor->TailSeconds());
  }

  return tail;
}

std::string_view RuntimeGraph::GetNodeDiagnostic(int nodeId) const
{
  if (nodeId < 0 || nodeId >= static_cast<int>(mImpl->nodeDiagnostics.size()))
    return {};

  return mImpl->nodeDiagnostics[static_cast<std::size_t>(nodeId)];
}

GraphDesc RuntimeGraph::CaptureState() const
{
  GraphDesc state = mImpl->description;

  for (const ParameterInfo& info : mImpl->parameters)
  {
    if (info.node < 0 || info.node >= static_cast<int>(state.nodes.size()))
      continue;

    std::vector<ParameterValue>& values = state.nodes[static_cast<std::size_t>(info.node)].parameters;
    ParameterValue* target = nullptr;

    for (ParameterValue& value : values)
    {
      if (value.id == info.desc.id)
        target = &value;
    }

    if (target == nullptr)
    {
      values.push_back({info.desc.id, 0.0});
      target = &values.back();
    }

    target->value = mImpl->parameterStore.Get(info.index);
  }

  return state;
}

// ---- Compile ----

CompileResult Compile(const GraphDesc& graph, const ProcessorRegistry& registry)
{
  CompileResult result;
  // Cycles are allowed structurally; BuildSchedule checks that a delay breaks
  // each one, which needs the processor instances.
  result.errors = ValidateGraph(graph, CyclePolicy::Allow);

  if (!result.errors.empty())
    return result;

  std::unique_ptr<RuntimeGraph::Impl> impl = RuntimeGraph::Impl::Build(graph, registry, result.errors);

  // Build can still add errors after it has produced an implementation (the
  // feedback schedule), so check both.
  if (impl && result.errors.empty())
    result.graph = std::unique_ptr<RuntimeGraph>(new RuntimeGraph(std::move(impl)));

  return result;
}
} // namespace galah
