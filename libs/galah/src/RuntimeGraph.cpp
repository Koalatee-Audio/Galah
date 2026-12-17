#include "galah/RuntimeGraph.h"

#include <algorithm>
#include <cassert>
#include <cstddef>
#include <string>
#include <utility>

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
    int parameterOffset = 0;
    int pathLatency = 0; // Longest path from a graph input to this output.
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
        const Sample* source = in.channels[channel];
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

  static std::unique_ptr<Impl> Build(const GraphDesc& graph, const ProcessorRegistry& registry,
                                     std::vector<GraphError>& errors)
  {
    auto impl = std::make_unique<Impl>();
    impl->description = graph;
    const int nodeCount = static_cast<int>(graph.nodes.size());

    const std::vector<int> order = TopologicalOrder(graph);
    assert(static_cast<int>(order.size()) == nodeCount);

    std::vector<int> position(static_cast<std::size_t>(nodeCount), -1);

    for (int index = 0; index < nodeCount; ++index)
      position[static_cast<std::size_t>(order[static_cast<std::size_t>(index)])] = index;

    // Instantiate processors in topological order.
    impl->nodes.resize(static_cast<std::size_t>(nodeCount));

    for (int pos = 0; pos < nodeCount; ++pos)
    {
      const int nodeId = order[static_cast<std::size_t>(pos)];
      const NodeDesc& desc = graph.nodes[static_cast<std::size_t>(nodeId)];
      Node& node = impl->nodes[static_cast<std::size_t>(pos)];

      node.processor = registry.Create(desc);

      if (!node.processor)
      {
        errors.push_back(MakeError(GraphErrorCode::UnknownType, nodeId, -1, -1,
                                   "node " + std::to_string(nodeId) + ": unknown processor type '" +
                                     desc.typeId + "'"));
      }
    }

    // Port ranges and channel layouts require the processor instances.
    for (int index = 0; index < static_cast<int>(graph.wires.size()); ++index)
    {
      const Wire& wire = graph.wires[static_cast<std::size_t>(index)];
      const Node& from = impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(wire.fromNode)])];
      const Node& to = impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(wire.toNode)])];

      bool fromValid = false;
      bool toValid = false;

      if (from.processor)
      {
        fromValid = wire.fromPort < from.processor->NumOutputPorts();

        if (!fromValid)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidPort, wire.fromNode, wire.fromPort, index,
                                     "wire " + std::to_string(index) + ": source port " +
                                       std::to_string(wire.fromPort) + " is out of range for node " +
                                       std::to_string(wire.fromNode) + " (" +
                                       std::to_string(from.processor->NumOutputPorts()) +
                                       " output ports)"));
        }
      }

      if (to.processor)
      {
        toValid = wire.toPort < to.processor->NumInputPorts();

        if (!toValid)
        {
          errors.push_back(MakeError(GraphErrorCode::InvalidPort, wire.toNode, wire.toPort, index,
                                     "wire " + std::to_string(index) + ": target port " +
                                       std::to_string(wire.toPort) + " is out of range for node " +
                                       std::to_string(wire.toNode) + " (" +
                                       std::to_string(to.processor->NumInputPorts()) +
                                       " input ports)"));
        }
      }

      if (from.processor && to.processor && fromValid && toValid)
      {
        const ChannelLayout fromLayout = from.processor->OutputLayout(wire.fromPort);
        const ChannelLayout toLayout = to.processor->InputLayout(wire.toPort);

        if (fromLayout != toLayout)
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
      const Node& node = impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(endpoint.node)])];

      if (node.processor && endpoint.port >= node.processor->NumInputPorts())
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidPort, endpoint.node, endpoint.port, -1,
                                   "graph input " + std::to_string(index) + ": port " +
                                     std::to_string(endpoint.port) + " is out of range for node " +
                                     std::to_string(endpoint.node) + " (" +
                                     std::to_string(node.processor->NumInputPorts()) + " input ports)"));
      }
    }

    for (int index = 0; index < static_cast<int>(graph.outputs.size()); ++index)
    {
      const GraphEndpoint& endpoint = graph.outputs[static_cast<std::size_t>(index)];
      const Node& node = impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(endpoint.node)])];

      if (node.processor && endpoint.port >= node.processor->NumOutputPorts())
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidPort, endpoint.node, endpoint.port, -1,
                                   "graph output " + std::to_string(index) + ": port " +
                                     std::to_string(endpoint.port) + " is out of range for node " +
                                     std::to_string(endpoint.node) + " (" +
                                     std::to_string(node.processor->NumOutputPorts()) + " output ports)"));
      }
    }

    // Flatten the parameter namespace in node order so paths follow node ids.
    std::vector<double> initialValues;
    int totalParameters = 0;

    for (int nodeId = 0; nodeId < nodeCount; ++nodeId)
    {
      Node& node = impl->nodes[static_cast<std::size_t>(position[static_cast<std::size_t>(nodeId)])];

      if (!node.processor)
        continue; // Already reported as an unknown type.

      const std::vector<ParameterDesc> descs = node.processor->GetParameterDescs();
      const std::vector<double>& values = graph.nodes[static_cast<std::size_t>(nodeId)].parameters;

      if (static_cast<int>(values.size()) > static_cast<int>(descs.size()))
      {
        errors.push_back(MakeError(GraphErrorCode::InvalidParameter, nodeId, -1, -1,
                                   "node " + std::to_string(nodeId) + ": " +
                                     std::to_string(values.size()) + " values for " +
                                     std::to_string(descs.size()) + " parameters"));
        continue;
      }

      node.parameterOffset = totalParameters;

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
        impl->parameters.push_back(std::move(info));

        initialValues.push_back(index < static_cast<int>(values.size())
                                  ? values[static_cast<std::size_t>(index)]
                                  : desc.defaultValue);
        ++totalParameters;
      }
    }

    if (!errors.empty())
      return nullptr;

    impl->parameterStore.Resize(totalParameters);

    for (int index = 0; index < totalParameters; ++index)
      impl->parameterStore.Set(index, initialValues[static_cast<std::size_t>(index)]);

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

      impl->inputLayouts[static_cast<std::size_t>(index)] =
        impl->nodes[static_cast<std::size_t>(external.node)].processor->InputLayout(endpoint.port);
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
        impl->nodes[static_cast<std::size_t>(external.node)].processor->OutputLayout(endpoint.port);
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
        channels = std::max(channels, ChannelCount(node.processor->OutputLayout(port)));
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
      node.processor->SetParameterValues(parameterStore.Data(node.parameterOffset));
      node.processor->Prepare(setup);
    }

    // Longest path latency per node, and the PDC delays that align every
    // input of a node to its longest one.
    for (Node& node : nodes)
    {
      int maxInputLatency = 0;

      for (const InputSource& source : node.inputs)
      {
        if (source.kind == InputSource::Kind::Wire)
          maxInputLatency = std::max(maxInputLatency, nodes[static_cast<std::size_t>(source.node)].pathLatency);
      }

      for (int port = 0; port < static_cast<int>(node.inputs.size()); ++port)
      {
        InputSource& source = node.inputs[static_cast<std::size_t>(port)];
        source.delayLine = -1;

        if (source.kind == InputSource::Kind::Silent)
          continue;

        const int sourceLatency = source.kind == InputSource::Kind::Wire
                                    ? nodes[static_cast<std::size_t>(source.node)].pathLatency
                                    : 0;
        const int delay = maxInputLatency - sourceLatency;

        if (delay > 0)
        {
          const int channels = ChannelCount(node.processor->InputLayout(port));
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
        maxChannels = std::max(maxChannels, ChannelCount(node.processor->InputLayout(port)));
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
          ChannelCount(node.processor->InputLayout(port));
        node.inputPointers[static_cast<std::size_t>(port)] =
          &node.inputBlocks[static_cast<std::size_t>(port)];
      }

      for (int port = 0; port < outPorts; ++port)
      {
        AudioBlock& block = node.outputBlocks[static_cast<std::size_t>(port)];
        block.channels = bufferChannels[static_cast<std::size_t>(
                                       node.outputBuffers[static_cast<std::size_t>(port)])]
                           .data();
        block.numChannels = ChannelCount(node.processor->OutputLayout(port));
        node.outputPointers[static_cast<std::size_t>(port)] = &block;
      }
    }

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

  void Process(const ProcessContext& context, AudioBlock* const* inputs, AudioBlock* const* outputs)
  {
    assert(prepared);

    if (!prepared || setup.maxBlockSize <= 0)
      return;

    // Pick up live changes from the parent graph once per block.
    SyncFromParent();

    int offset = 0;

    while (offset < context.numFrames)
    {
      const int frames = std::min(context.numFrames - offset, setup.maxBlockSize);
      ProcessChunk(frames, offset, inputs, outputs);
      offset += frames;
    }
  }

  void ProcessChunk(int frames, int offset, AudioBlock* const* inputs, AudioBlock* const* outputs)
  {
    for (int index = 0; index < static_cast<int>(externalInputs.size()); ++index)
    {
      for (int channel = 0; channel < static_cast<int>(externalInputChannels[static_cast<std::size_t>(index)].size());
           ++channel)
      {
        externalInputChannels[static_cast<std::size_t>(index)][static_cast<std::size_t>(channel)] =
          inputs[index]->channels[channel] + offset;
      }
    }

    for (Node& node : nodes)
    {
      for (int port = 0; port < static_cast<int>(node.inputs.size()); ++port)
      {
        InputSource& source = node.inputs[static_cast<std::size_t>(port)];
        AudioBlock& block = node.inputBlocks[static_cast<std::size_t>(port)];
        block.numFrames = frames;

        switch (source.kind)
        {
          case InputSource::Kind::Silent:
            block.channels = silenceChannels.data();
            break;

          case InputSource::Kind::Wire:
          {
            const AudioBlock sourceBlock = nodes[static_cast<std::size_t>(source.node)]
                                             .outputBlocks[static_cast<std::size_t>(source.port)];

            if (source.delayLine >= 0)
            {
              DelayLine& line = delayLines[static_cast<std::size_t>(source.delayLine)];
              AudioBlock scratch = line.ScratchBlock(frames);
              line.ProcessInto(sourceBlock, scratch);
              block.channels = scratch.channels;
            }
            else
            {
              block.channels = sourceBlock.channels;
            }

            break;
          }

          case InputSource::Kind::ExternalInput:
          {
            AudioBlock sourceBlock;
            sourceBlock.channels = externalInputChannels[static_cast<std::size_t>(source.external)].data();
            sourceBlock.numChannels = block.numChannels;
            sourceBlock.numFrames = frames;

            if (source.delayLine >= 0)
            {
              DelayLine& line = delayLines[static_cast<std::size_t>(source.delayLine)];
              AudioBlock scratch = line.ScratchBlock(frames);
              line.ProcessInto(sourceBlock, scratch);
              block.channels = scratch.channels;
            }
            else
            {
              block.channels = sourceBlock.channels;
            }

            break;
          }
        }
      }

      for (AudioBlock& block : node.outputBlocks)
        block.numFrames = frames;

      const ProcessContext context{frames};
      node.processor->Process(context, node.inputPointers.data(), node.outputPointers.data());
    }

    for (int index = 0; index < static_cast<int>(externalOutputs.size()); ++index)
    {
      ExternalOutput& external = externalOutputs[static_cast<std::size_t>(index)];
      const AudioBlock sourceBlock = nodes[static_cast<std::size_t>(external.node)]
                                       .outputBlocks[static_cast<std::size_t>(external.port)];

      for (int channel = 0; channel < static_cast<int>(externalOutputChannels[static_cast<std::size_t>(index)].size());
           ++channel)
      {
        externalOutputChannels[static_cast<std::size_t>(index)][static_cast<std::size_t>(channel)] =
          outputs[index]->channels[channel] + offset;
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
  std::vector<Sample> silence;
  std::vector<Sample*> silenceChannels;
  std::vector<std::vector<Sample*>> externalInputChannels;
  std::vector<std::vector<Sample*>> externalOutputChannels;
  std::vector<ParameterInfo> parameters;
  ParameterStore parameterStore;
  // Set when this graph runs as a node inside a parent graph.
  const std::atomic<double>* parentValues = nullptr;
  GraphDesc description;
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

GraphDesc RuntimeGraph::CaptureState() const
{
  GraphDesc state = mImpl->description;

  for (const ParameterInfo& info : mImpl->parameters)
  {
    if (info.node < 0 || info.node >= static_cast<int>(state.nodes.size()))
      continue;

    std::vector<double>& values = state.nodes[static_cast<std::size_t>(info.node)].parameters;

    if (static_cast<int>(values.size()) <= info.parameter)
      values.resize(static_cast<std::size_t>(info.parameter) + 1, 0.0);

    values[static_cast<std::size_t>(info.parameter)] = mImpl->parameterStore.Get(info.index);
  }

  return state;
}

// ---- Compile ----

CompileResult Compile(const GraphDesc& graph, const ProcessorRegistry& registry)
{
  CompileResult result;
  result.errors = ValidateGraph(graph);

  if (!result.errors.empty())
    return result;

  std::unique_ptr<RuntimeGraph::Impl> impl = RuntimeGraph::Impl::Build(graph, registry, result.errors);

  if (impl)
    result.graph = std::unique_ptr<RuntimeGraph>(new RuntimeGraph(std::move(impl)));

  return result;
}
} // namespace galah
