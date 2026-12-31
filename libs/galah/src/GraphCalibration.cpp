#include "galah/GraphCalibration.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "galah/RuntimeGraph.h"

namespace galah
{
namespace
{
constexpr double kMaxProbeReference = 9007199254740992.0;

const ParameterValue* FindParameter(const NodeDesc& node, std::string_view id)
{
  for (const ParameterValue& value : node.parameters)
  {
    if (value.id == id)
      return &value;
  }

  return nullptr;
}

double ParameterOr(const NodeDesc& node, std::string_view id, double fallback)
{
  const ParameterValue* value = FindParameter(node, id);
  return value != nullptr && std::isfinite(value->value) ? value->value : fallback;
}

void SetParameter(NodeDesc& node, std::string_view id, double value)
{
  for (ParameterValue& parameter : node.parameters)
  {
    if (parameter.id == id)
    {
      parameter.value = value;
      return;
    }
  }

  node.parameters.push_back({std::string(id), value});
}

std::string NodePrefix(const GraphDesc& graph, NodeId node)
{
  std::string prefix = "level_normalize node " + std::to_string(node);

  if (node >= 0 && node < static_cast<int>(graph.nodes.size()) &&
      graph.nodes[static_cast<std::size_t>(node)].id != 0)
  {
    prefix += " (id " +
              std::to_string(graph.nodes[static_cast<std::size_t>(node)].id) + ")";
  }

  return prefix;
}

bool ResolveProbeNode(const GraphDesc& graph, const NodeDesc& normalize, NodeId& probeNode,
                      std::string& reason)
{
  const double probe = ParameterOr(normalize, "probe", 0.0);

  if (!std::isfinite(probe) || probe < 1.0 || probe > kMaxProbeReference ||
      std::floor(probe) != probe)
  {
    reason = "parameter 'probe' must reference a level_probe node in this graph";
    return false;
  }

  const std::uint64_t reference = static_cast<std::uint64_t>(probe);

  for (int index = 0; index < static_cast<int>(graph.nodes.size()); ++index)
  {
    const NodeDesc& candidate = graph.nodes[static_cast<std::size_t>(index)];

    if (candidate.id != reference)
      continue;

    if (candidate.typeId == "level_probe")
    {
      probeNode = index;
      return true;
    }

    reason = "parameter 'probe' references node " + std::to_string(reference) + " of type '" +
             candidate.typeId + "', not a level_probe node";
    return false;
  }

  reason = "parameter 'probe' references node " + std::to_string(reference) +
           ", which does not exist in this graph";
  return false;
}

struct Slice
{
  NodeId normalizeNode = kInvalidNode;
  NodeId probeNode = kInvalidNode;
  std::vector<NodeId> nodes;
  std::vector<Wire> wires;
  NodeId sourceNode = kInvalidNode;
  int sourcePort = 0;
};

bool ExtractSlice(const GraphDesc& graph, NodeId normalizeNode, Slice& slice, std::string& reason)
{
  slice = Slice{};
  slice.normalizeNode = normalizeNode;

  if (normalizeNode < 0 || normalizeNode >= static_cast<int>(graph.nodes.size()))
  {
    reason = "level_normalize node index is out of range";
    return false;
  }

  if (!ResolveProbeNode(graph, graph.nodes[static_cast<std::size_t>(normalizeNode)],
                       slice.probeNode, reason))
    return false;

  const int nodeCount = static_cast<int>(graph.nodes.size());
  const auto validNode = [nodeCount](int node)
  { return node >= 0 && node < nodeCount; };

  // Forward reachability from the probe node's outputs (the probe itself is
  // the source).
  std::vector<bool> forward(static_cast<std::size_t>(nodeCount), false);
  std::vector<int> queue;
  forward[static_cast<std::size_t>(slice.probeNode)] = true;
  queue.push_back(slice.probeNode);

  for (std::size_t head = 0; head < queue.size(); ++head)
  {
    const int node = queue[head];

    for (const Wire& wire : graph.wires)
    {
      if (wire.fromNode != node || !validNode(wire.toNode))
        continue;

      if (!forward[static_cast<std::size_t>(wire.toNode)])
      {
        forward[static_cast<std::size_t>(wire.toNode)] = true;
        queue.push_back(wire.toNode);
      }
    }
  }

  // Backward reachability from the normalize node's input (including the
  // normalize node itself as the traversal start).
  std::vector<bool> backward(static_cast<std::size_t>(nodeCount), false);
  queue.clear();
  backward[static_cast<std::size_t>(normalizeNode)] = true;
  queue.push_back(normalizeNode);

  for (std::size_t head = 0; head < queue.size(); ++head)
  {
    const int node = queue[head];

    for (const Wire& wire : graph.wires)
    {
      if (wire.toNode != node || !validNode(wire.fromNode))
        continue;

      if (!backward[static_cast<std::size_t>(wire.fromNode)])
      {
        backward[static_cast<std::size_t>(wire.fromNode)] = true;
        queue.push_back(wire.fromNode);
      }
    }
  }

  // The source port that feeds this normalize node (its own gain is applied
  // after the measurement point).
  const Wire* sourceWire = nullptr;

  for (const Wire& wire : graph.wires)
  {
    if (wire.toNode != normalizeNode || wire.toPort != 0)
      continue;

    sourceWire = &wire;
    break;
  }

  if (sourceWire == nullptr)
  {
    reason = "probe node " + std::to_string(slice.probeNode) +
             " does not feed this node (its input has no upstream wire)";
    return false;
  }

  if (!validNode(sourceWire->fromNode) || sourceWire->fromPort < 0)
  {
    reason = "probe node " + std::to_string(slice.probeNode) +
             " does not feed this node (its input wire is invalid)";
    return false;
  }

  std::vector<bool> included(static_cast<std::size_t>(nodeCount), false);

  for (int index = 0; index < nodeCount; ++index)
  {
    if (index == normalizeNode)
      continue;

    if (forward[static_cast<std::size_t>(index)] && backward[static_cast<std::size_t>(index)])
    {
      included[static_cast<std::size_t>(index)] = true;
      slice.nodes.push_back(index);
    }
  }

  if (!included[static_cast<std::size_t>(slice.probeNode)])
  {
    reason = "probe node " + std::to_string(slice.probeNode) +
             " does not reach this node's input";
    return false;
  }

  if (!included[static_cast<std::size_t>(sourceWire->fromNode)])
  {
    reason = "probe node " + std::to_string(slice.probeNode) +
             " does not feed this node's input";
    return false;
  }

  slice.sourceNode = sourceWire->fromNode;
  slice.sourcePort = sourceWire->fromPort;

  // Internal wires only; the probe node is fed by the scratch graph's external
  // probe input, so wires into it are dropped as well.
  for (const Wire& wire : graph.wires)
  {
    if (!validNode(wire.fromNode) || !validNode(wire.toNode))
      continue;

    if (!included[static_cast<std::size_t>(wire.fromNode)] ||
        !included[static_cast<std::size_t>(wire.toNode)])
      continue;

    if (wire.toNode == slice.probeNode)
      continue;

    slice.wires.push_back(wire);
  }

  return true;
}

int FindLiveNode(const GraphDesc& graph, const RuntimeGraph& live, NodeId snapshotNode)
{
  if (snapshotNode < 0 || snapshotNode >= static_cast<int>(graph.nodes.size()))
    return -1;

  const NodeDesc& desc = graph.nodes[static_cast<std::size_t>(snapshotNode)];
  const GraphDesc& liveDescription = live.GetDescription();

  if (desc.id != 0)
  {
    for (int index = 0; index < static_cast<int>(liveDescription.nodes.size()); ++index)
    {
      const NodeDesc& candidate = liveDescription.nodes[static_cast<std::size_t>(index)];

      if (candidate.id == desc.id && candidate.typeId == desc.typeId)
        return index;
    }
  }

  if (snapshotNode < static_cast<int>(liveDescription.nodes.size()))
  {
    const NodeDesc& candidate = liveDescription.nodes[static_cast<std::size_t>(snapshotNode)];

    if (candidate.id == desc.id && candidate.typeId == desc.typeId)
      return snapshotNode;
  }

  return -1;
}

bool EffectiveEnabled(const GraphDesc& graph, const RuntimeGraph& live, NodeId snapshotNode,
                      int liveNode)
{
  if (liveNode >= 0)
    return live.IsNodeEnabled(liveNode);

  return snapshotNode >= 0 && snapshotNode < static_cast<int>(graph.nodes.size()) &&
         graph.nodes[static_cast<std::size_t>(snapshotNode)].enabled;
}

bool IsOutputParameter(const RuntimeGraph& live, int liveNode, const std::string& nodeType,
                       const std::string& parameterId)
{
  if (liveNode >= 0)
  {
    for (const ParameterInfo& info : live.GetParameters())
    {
      if (info.node == liveNode && info.desc.id == parameterId)
        return HasFlag(info.desc.flags, ParameterFlags::Output);
    }
  }

  if (nodeType == "level_normalize")
    return parameterId == "measured_level_db" || parameterId == "measured_peak_db" ||
           parameterId == "gain_clamped";

  return false;
}

class Hasher
{
public:
  void Bytes(const void* data, std::size_t size)
  {
    const auto* bytes = static_cast<const unsigned char*>(data);

    for (std::size_t index = 0; index < size; ++index)
    {
      mValue ^= bytes[index];
      mValue *= 0x100000001b3ull;
    }
  }

  void U64(std::uint64_t value)
  {
    unsigned char bytes[8];

    for (int index = 0; index < 8; ++index)
      bytes[index] = static_cast<unsigned char>((value >> (index * 8)) & 0xFFu);

    Bytes(bytes, sizeof(bytes));
  }

  void Double(double value)
  {
    std::uint64_t bits = 0;
    static_assert(sizeof(bits) == sizeof(value));
    std::memcpy(&bits, &value, sizeof(bits));
    U64(bits);
  }

  void Bool(bool value) { U64(value ? 1u : 0u); }

  void String(std::string_view text)
  {
    U64(static_cast<std::uint64_t>(text.size()));
    Bytes(text.data(), text.size());
  }

  std::uint64_t Finish() const { return mValue; }

private:
  std::uint64_t mValue = 0xcbf29ce484222325ull;
};

std::string BuildNodeSortKey(const GraphDesc& graph, const RuntimeGraph& live, NodeId node)
{
  const NodeDesc& desc = graph.nodes[static_cast<std::size_t>(node)];
  const int liveNode = FindLiveNode(graph, live, node);
  Hasher key;
  key.String(desc.typeId);
  key.String(desc.subgraphPath);

  for (const auto& [stateKey, stateValue] : desc.state)
  {
    key.String(stateKey);
    key.String(stateValue);
  }

  if (desc.typeId == "level_normalize")
  {
    key.String("gain_db");
    key.Double(ParameterOr(desc, "gain_db", 0.0));
  }
  else
  {
    std::vector<std::pair<std::string, double>> parameters;

    for (const ParameterValue& value : desc.parameters)
      parameters.emplace_back(value.id, value.value);

    std::sort(parameters.begin(), parameters.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });

    for (const auto& [id, value] : parameters)
    {
      if (IsOutputParameter(live, liveNode, desc.typeId, id))
        continue;

      key.String(id);
      key.Double(value);
    }
  }

  return std::to_string(key.Finish());
}

std::uint64_t HashSlice(const GraphDesc& working, const RuntimeGraph& live, const Slice& slice,
                        NodeId targetNode, const ProcessSetup& setup)
{
  Hasher hash;
  hash.String("galah-calibration-fingerprint-v1");
  hash.Double(setup.sampleRate);
  hash.U64(static_cast<std::uint64_t>(std::max(setup.maxBlockSize, 0)));

  const NodeDesc& target = working.nodes[static_cast<std::size_t>(targetNode)];
  hash.U64(target.id);
  hash.String("probe");
  hash.Double(ParameterOr(target, "probe", 0.0));
  hash.String("input_target_db");
  hash.Double(ParameterOr(target, "input_target_db", kCalibrationDefaultInputTargetDb));
  hash.String("output_target_db");
  hash.Double(ParameterOr(target, "output_target_db", kCalibrationDefaultOutputTargetDb));
  hash.String("max_gain_db");
  hash.Double(ParameterOr(target, "max_gain_db", kCalibrationDefaultMaxGainDb));
  hash.String("ceiling_db");
  hash.Double(ParameterOr(target, "ceiling_db", kCalibrationDefaultCeilingDb));
  hash.String("metric");
  hash.Double(ParameterOr(target, "metric", 0.0));

  struct NodeRecord
  {
    NodeId original = kInvalidNode;
    std::uint64_t stableId = 0;
    std::string typeId;
    std::string sortKey;
  };

  std::vector<NodeRecord> records;

  for (const NodeId node : slice.nodes)
  {
    const NodeDesc& desc = working.nodes[static_cast<std::size_t>(node)];
    records.push_back({node, desc.id, desc.typeId, BuildNodeSortKey(working, live, node)});
  }

  std::sort(records.begin(), records.end(), [](const NodeRecord& left, const NodeRecord& right)
  {
    return std::tie(left.stableId, left.typeId, left.sortKey) <
           std::tie(right.stableId, right.typeId, right.sortKey);
  });

  for (const NodeRecord& record : records)
  {
    const NodeDesc& desc = working.nodes[static_cast<std::size_t>(record.original)];
    const int liveNode = FindLiveNode(working, live, record.original);
    hash.U64(record.stableId);
    hash.String(record.typeId);
    hash.String(desc.subgraphPath);
    hash.Bool(EffectiveEnabled(working, live, record.original, liveNode));

    const int inputPorts = liveNode >= 0 ? live.GetNodeInputPortCount(liveNode) : 0;
    const int outputPorts = liveNode >= 0 ? live.GetNodeOutputPortCount(liveNode) : 0;
    hash.U64(static_cast<std::uint64_t>(std::max(inputPorts, 0)));
    hash.U64(static_cast<std::uint64_t>(std::max(outputPorts, 0)));

    for (int port = 0; port < inputPorts; ++port)
      hash.U64(static_cast<std::uint64_t>(
        static_cast<int>(live.GetNodeInputLayout(liveNode, port))));

    for (int port = 0; port < outputPorts; ++port)
      hash.U64(static_cast<std::uint64_t>(
        static_cast<int>(live.GetNodeOutputLayout(liveNode, port))));

    hash.U64(static_cast<std::uint64_t>(desc.state.size()));

    for (const auto& [stateKey, stateValue] : desc.state)
    {
      hash.String(stateKey);
      hash.String(stateValue);
    }

    if (desc.typeId == "level_normalize")
    {
      hash.String("gain_db");
      hash.Double(ParameterOr(desc, "gain_db", 0.0));
      continue;
    }

    std::vector<std::pair<std::string, double>> parameters;

    for (const ParameterValue& value : desc.parameters)
      parameters.emplace_back(value.id, value.value);

    std::sort(parameters.begin(), parameters.end(),
              [](const auto& left, const auto& right) { return left.first < right.first; });

    std::uint64_t included = 0;

    for (const auto& [id, value] : parameters)
    {
      if (!IsOutputParameter(live, liveNode, desc.typeId, id))
        ++included;
    }

    hash.U64(included);

    for (const auto& [id, value] : parameters)
    {
      if (IsOutputParameter(live, liveNode, desc.typeId, id))
        continue;

      hash.String(id);
      hash.Double(value);
    }
  }

  struct WireRecord
  {
    std::uint64_t fromId = 0;
    int fromPort = 0;
    std::uint64_t toId = 0;
    int toPort = 0;
  };

  std::vector<WireRecord> wires;
  wires.reserve(slice.wires.size());

  for (const Wire& wire : slice.wires)
  {
    wires.push_back({working.nodes[static_cast<std::size_t>(wire.fromNode)].id, wire.fromPort,
                     working.nodes[static_cast<std::size_t>(wire.toNode)].id, wire.toPort});
  }

  std::sort(wires.begin(), wires.end(), [](const WireRecord& left, const WireRecord& right)
  {
    return std::tie(left.fromId, left.fromPort, left.toId, left.toPort) <
           std::tie(right.fromId, right.fromPort, right.toId, right.toPort);
  });

  hash.U64(static_cast<std::uint64_t>(wires.size()));

  for (const WireRecord& wire : wires)
  {
    hash.U64(wire.fromId);
    hash.U64(static_cast<std::uint64_t>(wire.fromPort));
    hash.U64(wire.toId);
    hash.U64(static_cast<std::uint64_t>(wire.toPort));
  }

  hash.U64(working.nodes[static_cast<std::size_t>(slice.sourceNode)].id);
  hash.U64(static_cast<std::uint64_t>(slice.sourcePort));

  const NodeDesc& probe = working.nodes[static_cast<std::size_t>(slice.probeNode)];
  hash.U64(probe.id);
  const int liveProbe = FindLiveNode(working, live, slice.probeNode);
  hash.U64(static_cast<std::uint64_t>(static_cast<int>(
    liveProbe >= 0 ? live.GetNodeInputLayout(liveProbe, 0) : ChannelLayout::Mono)));

  return hash.Finish();
}

struct ScratchInfo
{
  int probeInputIndex = 0;
  ChannelLayout probeLayout = ChannelLayout::Mono;
  std::vector<NodeId> scratchToOriginal;
};

bool BuildScratchGraph(const GraphDesc& working, const RuntimeGraph& live, const Slice& slice,
                       GraphDesc& scratch, ScratchInfo& info, std::string& reason)
{
  scratch = GraphDesc{};
  info = ScratchInfo{};
  const int count = static_cast<int>(slice.nodes.size());
  std::vector<int> toScratch(working.nodes.size(), -1);
  scratch.nodes.reserve(static_cast<std::size_t>(count));
  info.scratchToOriginal = slice.nodes;

  const std::uint64_t outerProbeId =
    working.nodes[static_cast<std::size_t>(slice.probeNode)].id;

  for (int index = 0; index < count; ++index)
  {
    const NodeId original = slice.nodes[static_cast<std::size_t>(index)];
    const int liveNode = FindLiveNode(working, live, original);

    if (liveNode < 0)
    {
      reason = "the live graph does not match this graph description";
      return false;
    }

    NodeDesc copy = working.nodes[static_cast<std::size_t>(original)];
    copy.enabled = live.IsNodeEnabled(liveNode);

    // Inner normalizers act as frozen-gain nodes in this slice; point their
    // probe reference at the outer probe so scratch compilation validates.
    if (copy.typeId == "level_normalize")
      SetParameter(copy, "probe", static_cast<double>(outerProbeId));

    toScratch[static_cast<std::size_t>(original)] = index;
    scratch.nodes.push_back(std::move(copy));
  }

  for (const Wire& wire : slice.wires)
  {
    const int from = toScratch[static_cast<std::size_t>(wire.fromNode)];
    const int to = toScratch[static_cast<std::size_t>(wire.toNode)];

    if (from < 0 || to < 0)
      continue;

    scratch.wires.push_back(Wire{from, wire.fromPort, to, wire.toPort});
  }

  const int probeScratch = toScratch[static_cast<std::size_t>(slice.probeNode)];
  const int liveProbe = FindLiveNode(working, live, slice.probeNode);

  if (probeScratch < 0 || liveProbe < 0)
  {
    reason = "the probe node is not part of the slice";
    return false;
  }

  if (live.GetNodeInputPortCount(liveProbe) <= 0)
  {
    reason = "the probe node has no input port";
    return false;
  }

  info.probeLayout = live.GetNodeInputLayout(liveProbe, 0);

  std::vector<GraphEndpoint> silentInputs;

  for (int scratchIndex = 0; scratchIndex < count; ++scratchIndex)
  {
    const NodeId original = slice.nodes[static_cast<std::size_t>(scratchIndex)];
    const int liveNode = FindLiveNode(working, live, original);
    const int inputPorts = liveNode >= 0 ? live.GetNodeInputPortCount(liveNode) : 0;

    for (int port = 0; port < inputPorts; ++port)
    {
      if (original == slice.probeNode && port == 0)
        continue;

      bool wired = false;

      for (const Wire& wire : scratch.wires)
      {
        if (wire.toNode == scratchIndex && wire.toPort == port)
        {
          wired = true;
          break;
        }
      }

      if (!wired)
      {
        silentInputs.push_back(
          GraphEndpoint{scratchIndex, port, live.GetNodeInputLayout(liveNode, port)});
      }
    }
  }

  // The probe node is fed by the scratch graph's external input at index 0.
  scratch.inputs.push_back(GraphEndpoint{probeScratch, 0, info.probeLayout});
  info.probeInputIndex = 0;

  for (const GraphEndpoint& endpoint : silentInputs)
    scratch.inputs.push_back(endpoint);

  const int sourceScratch = toScratch[static_cast<std::size_t>(slice.sourceNode)];

  if (sourceScratch < 0)
  {
    reason = "the measurement source port is not part of the slice";
    return false;
  }

  scratch.outputs.push_back(GraphEndpoint{sourceScratch, slice.sourcePort, ChannelLayout::Mono});
  return true;
}

std::string JoinCompileErrors(const std::vector<GraphError>& errors)
{
  std::string text;

  for (const GraphError& error : errors)
  {
    if (!text.empty())
      text += "; ";

    text += error.message;
  }

  return text.empty() ? "unknown compile error" : text;
}

bool RenderScratch(const GraphDesc& scratch, const ScratchInfo& info, const GraphDesc& working,
                   const RuntimeGraph& live, const ProcessSetup& setup, NodeId targetNode,
                   const ProcessorRegistry& registry, const CalibrationCancelFunc& cancelled,
                   CalibrationMeasurement& measurement, std::string& reason)
{
  if (cancelled && cancelled())
  {
    reason = "calibration cancelled";
    return false;
  }

  CompileResult compiled = Compile(scratch, registry);

  if (!compiled.graph)
  {
    reason = "slice compile failed: " + JoinCompileErrors(compiled.errors);
    return false;
  }

  for (int scratchIndex = 0; scratchIndex < static_cast<int>(info.scratchToOriginal.size());
       ++scratchIndex)
  {
    const NodeId original = info.scratchToOriginal[static_cast<std::size_t>(scratchIndex)];
    const int liveNode = FindLiveNode(working, live, original);

    if (!EffectiveEnabled(working, live, original, liveNode))
      continue;

    const std::string_view diagnostic =
      compiled.graph->GetNodeDiagnostic(scratchIndex);

    if (!diagnostic.empty())
    {
      reason = "node " + std::to_string(original) + " (type '" +
               working.nodes[static_cast<std::size_t>(original)].typeId + "'): " +
               std::string(diagnostic);
      return false;
    }
  }

  if (!(setup.sampleRate > 0.0) || !std::isfinite(setup.sampleRate) ||
      setup.maxBlockSize <= 0)
  {
    reason = "process setup needs a positive sample rate and max block size";
    return false;
  }

  compiled.graph->Prepare(setup);
  compiled.graph->Reset();

  const int latencySamples = std::max(0, compiled.graph->LatencySamples());
  const ChannelLayout outputLayout = compiled.graph->OutputLayout(0);
  const int outputChannels = ChannelCount(outputLayout);
  const NodeDesc& target = working.nodes[static_cast<std::size_t>(targetNode)];
  double inputTargetDb =
    ParameterOr(target, "input_target_db", kCalibrationDefaultInputTargetDb);

  if (!std::isfinite(inputTargetDb))
    inputTargetDb = kCalibrationDefaultInputTargetDb;

  CalibrationProbe probe =
    GenerateCalibrationProbe(setup.sampleRate, inputTargetDb, info.probeLayout);

  if (probe.Frames() <= 0 || probe.ChannelCount() <= 0)
  {
    reason = "could not generate the calibration probe for this sample rate";
    return false;
  }

  double knownTailSeconds = 0.0;

  for (const NodeId original : info.scratchToOriginal)
  {
    const int liveNode = FindLiveNode(working, live, original);

    if (liveNode >= 0)
      knownTailSeconds = std::max(knownTailSeconds, live.GetNodeTailSeconds(liveNode));
  }

  const int tailFrames = CalibrationTailFrames(setup.sampleRate, knownTailSeconds);
  const std::int64_t totalFrames64 = static_cast<std::int64_t>(probe.Frames()) +
                                     static_cast<std::int64_t>(tailFrames) +
                                     static_cast<std::int64_t>(latencySamples);

  if (totalFrames64 <= 0 || totalFrames64 > 2147483647LL)
  {
    reason = "calibration render length is out of range";
    return false;
  }

  const int totalFrames = static_cast<int>(totalFrames64);
  const int probeInputIndex = info.probeInputIndex;
  const int inputCount = static_cast<int>(scratch.inputs.size());

  // The probe signal padded with silence for the tail and the graph latency.
  const int probeChannels = probe.ChannelCount();
  std::vector<std::vector<Sample>> probeInput(static_cast<std::size_t>(probeChannels),
                                              std::vector<Sample>(static_cast<std::size_t>(totalFrames),
                                                                  0.0));

  for (int channel = 0; channel < probeChannels; ++channel)
  {
    const std::vector<Sample>& source = probe.channels[static_cast<std::size_t>(channel)];
    const int copyFrames = std::min(probe.Frames(), totalFrames);
    std::copy_n(source.begin(), copyFrames, probeInput[static_cast<std::size_t>(channel)].begin());
  }

  std::vector<Sample> zero(static_cast<std::size_t>(setup.maxBlockSize), 0.0);
  std::vector<AudioBlock> inputBlocks(static_cast<std::size_t>(inputCount));
  std::vector<std::vector<Sample*>> inputChannels(static_cast<std::size_t>(inputCount));
  std::vector<AudioBlock*> inputPointers(static_cast<std::size_t>(inputCount));
  std::vector<int> inputChannelCounts(static_cast<std::size_t>(inputCount), 1);

  for (int index = 0; index < inputCount; ++index)
  {
    inputChannelCounts[static_cast<std::size_t>(index)] =
      ChannelCount(scratch.inputs[static_cast<std::size_t>(index)].layout);
    inputChannels[static_cast<std::size_t>(index)].resize(
      static_cast<std::size_t>(inputChannelCounts[static_cast<std::size_t>(index)]));
    inputPointers[static_cast<std::size_t>(index)] =
      &inputBlocks[static_cast<std::size_t>(index)];
  }

  std::vector<std::vector<Sample>> outputBuffers(
    static_cast<std::size_t>(outputChannels),
    std::vector<Sample>(static_cast<std::size_t>(setup.maxBlockSize), 0.0));
  std::vector<Sample*> outputChannelPointers(static_cast<std::size_t>(outputChannels));

  for (int channel = 0; channel < outputChannels; ++channel)
  {
    outputChannelPointers[static_cast<std::size_t>(channel)] =
      outputBuffers[static_cast<std::size_t>(channel)].data();
  }

  AudioBlock outputBlock{outputChannelPointers.data(), outputChannels, 0};
  AudioBlock* outputPointers[1] = {&outputBlock};
  const int levelFrames =
    CalibrationLevelFrames(probe.Frames(), setup.sampleRate, knownTailSeconds);
  CalibrationMeter meter(setup.sampleRate, outputLayout, latencySamples, levelFrames);

  for (int rendered = 0; rendered < totalFrames;)
  {
    if (cancelled && cancelled())
    {
      reason = "calibration cancelled";
      return false;
    }

    const int frames = std::min(setup.maxBlockSize, totalFrames - rendered);

    for (int index = 0; index < inputCount; ++index)
    {
      const int channels = inputChannelCounts[static_cast<std::size_t>(index)];
      std::vector<Sample*>& pointers = inputChannels[static_cast<std::size_t>(index)];

      for (int channel = 0; channel < channels; ++channel)
      {
        if (index == probeInputIndex)
        {
          const int sourceChannel = std::min(channel, probeChannels - 1);
          pointers[static_cast<std::size_t>(channel)] =
            probeInput[static_cast<std::size_t>(sourceChannel)].data() + rendered;
        }
        else
        {
          pointers[static_cast<std::size_t>(channel)] = zero.data();
        }
      }

      AudioBlock& block = inputBlocks[static_cast<std::size_t>(index)];
      block.channels = pointers.data();
      block.numChannels = channels;
      block.numFrames = frames;
    }

    outputBlock.channels = outputChannelPointers.data();
    outputBlock.numChannels = outputChannels;
    outputBlock.numFrames = frames;
    compiled.graph->Process(ProcessContext{frames}, inputPointers.data(), outputPointers);
    meter.PushBlock(outputBlock);
    rendered += frames;
  }

  measurement = meter.Finish();
  return true;
}

CalibrationSettings SettingsFromNode(const NodeDesc& node)
{
  CalibrationSettings settings;
  settings.inputTargetDb =
    ParameterOr(node, "input_target_db", kCalibrationDefaultInputTargetDb);
  settings.outputTargetDb =
    ParameterOr(node, "output_target_db", kCalibrationDefaultOutputTargetDb);
  settings.maxGainDb = ParameterOr(node, "max_gain_db", kCalibrationDefaultMaxGainDb);
  settings.ceilingDb = ParameterOr(node, "ceiling_db", kCalibrationDefaultCeilingDb);
  const double metric = ParameterOr(node, "metric", 0.0);
  settings.metric =
    std::isfinite(metric) && metric >= 0.5 ? CalibrationMetric::Loudness : CalibrationMetric::Level;
  return settings;
}

struct NormalizerInfo
{
  NodeId node = kInvalidNode;
  Slice slice;
  bool sliceValid = false;
};

} // namespace

std::uint64_t ComputeCalibrationFingerprint(const GraphDesc& graph, const RuntimeGraph& live,
                                            NodeId normalizeNode, const ProcessSetup& setup)
{
  if (normalizeNode < 0 || normalizeNode >= static_cast<int>(graph.nodes.size()) ||
      graph.nodes[static_cast<std::size_t>(normalizeNode)].typeId != "level_normalize")
    return 0;

  Slice slice;
  std::string reason;

  if (!ExtractSlice(graph, normalizeNode, slice, reason))
    return 0;

  for (const NodeId node : slice.nodes)
  {
    if (FindLiveNode(graph, live, node) < 0)
      return 0;
  }

  if (FindLiveNode(graph, live, slice.probeNode) < 0)
    return 0;

  return HashSlice(graph, live, slice, normalizeNode, setup);
}

GraphCalibrationResult CalibrateGraph(const GraphDesc& graph, const RuntimeGraph& live,
                                      const ProcessorRegistry& registry,
                                      const ProcessSetup& setup,
                                      const CalibrationCancelFunc& cancelled)
{
  GraphCalibrationResult result;
  std::vector<NodeId> normalizeNodes;

  for (int index = 0; index < static_cast<int>(graph.nodes.size()); ++index)
  {
    if (graph.nodes[static_cast<std::size_t>(index)].typeId == "level_normalize")
      normalizeNodes.push_back(index);
  }

  if (normalizeNodes.empty())
    return result;

  const int count = static_cast<int>(normalizeNodes.size());
  result.nodes.resize(static_cast<std::size_t>(count));
  GraphDesc working = graph;
  std::vector<NormalizerInfo> infos(static_cast<std::size_t>(count));

  for (int index = 0; index < count; ++index)
  {
    const NodeId node = normalizeNodes[static_cast<std::size_t>(index)];
    NodeCalibrationResult& entry = result.nodes[static_cast<std::size_t>(index)];
    entry.node = node;
    entry.stableId = working.nodes[static_cast<std::size_t>(node)].id;

    NormalizerInfo& info = infos[static_cast<std::size_t>(index)];
    info.node = node;
    std::string reason;

    if (!ExtractSlice(working, node, info.slice, reason))
    {
      entry.error = NodePrefix(working, node) + ": " + reason;
      continue;
    }

    bool liveMatches = true;

    for (const NodeId sliceNode : info.slice.nodes)
    {
      if (FindLiveNode(working, live, sliceNode) < 0)
      {
        liveMatches = false;
        break;
      }
    }

    if (!liveMatches || FindLiveNode(working, live, info.slice.probeNode) < 0)
    {
      entry.error = NodePrefix(working, node) +
                    ": the live graph does not match this graph description";
      continue;
    }

    info.sliceValid = true;

    for (const NodeId sliceNode : info.slice.nodes)
    {
      if (working.nodes[static_cast<std::size_t>(sliceNode)].typeId == "level_normalize")
        entry.innerNormalizerIds.push_back(
          working.nodes[static_cast<std::size_t>(sliceNode)].id);
    }
  }

  // Containment dependencies: B in A's slice means B must be calibrated before
  // A, so B's fresh gain is frozen into A's scratch slice.
  std::vector<std::vector<int>> dependents(static_cast<std::size_t>(count));
  std::vector<int> indegree(static_cast<std::size_t>(count), 0);

  for (int a = 0; a < count; ++a)
  {
    if (!infos[static_cast<std::size_t>(a)].sliceValid)
      continue;

    const Slice& slice = infos[static_cast<std::size_t>(a)].slice;

    for (int b = 0; b < count; ++b)
    {
      if (a == b)
        continue;

      const NodeId bNode = normalizeNodes[static_cast<std::size_t>(b)];

      if (std::find(slice.nodes.begin(), slice.nodes.end(), bNode) != slice.nodes.end())
      {
        dependents[static_cast<std::size_t>(b)].push_back(a);
        ++indegree[static_cast<std::size_t>(a)];
      }
    }
  }

  std::vector<int> order;
  order.reserve(static_cast<std::size_t>(count));
  std::vector<bool> processed(static_cast<std::size_t>(count), false);

  for (int step = 0; step < count; ++step)
  {
    int pick = -1;

    for (int index = 0; index < count; ++index)
    {
      if (!processed[static_cast<std::size_t>(index)] &&
          indegree[static_cast<std::size_t>(index)] == 0)
      {
        pick = index;
        break;
      }
    }

    if (pick < 0)
      break;

    processed[static_cast<std::size_t>(pick)] = true;
    order.push_back(pick);

    for (const int dependent : dependents[static_cast<std::size_t>(pick)])
      --indegree[static_cast<std::size_t>(dependent)];
  }

  std::vector<int> cyclic;

  for (int index = 0; index < count; ++index)
  {
    if (processed[static_cast<std::size_t>(index)])
      continue;

    cyclic.push_back(index);
  }

  for (const int index : cyclic)
  {
    NodeCalibrationResult& entry = result.nodes[static_cast<std::size_t>(index)];

    if (!entry.Succeeded())
      continue;

    const NodeId node = normalizeNodes[static_cast<std::size_t>(index)];
    std::string members;

    for (const int member : cyclic)
    {
      if (!members.empty())
        members += ", ";

      const NodeId memberNode = normalizeNodes[static_cast<std::size_t>(member)];
      const std::uint64_t stableId =
        working.nodes[static_cast<std::size_t>(memberNode)].id;
      members += "node " + std::to_string(memberNode);

      if (stableId != 0)
        members += " (id " + std::to_string(stableId) + ")";
    }

    entry.error = NodePrefix(working, node) +
                  ": nested level_normalize dependency cycle between " + members;
  }

  for (const int index : order)
  {
    NodeCalibrationResult& entry = result.nodes[static_cast<std::size_t>(index)];

    if (!entry.Succeeded())
      continue;

    NormalizerInfo& info = infos[static_cast<std::size_t>(index)];

    if (!info.sliceValid)
      continue;

    const NodeId target = normalizeNodes[static_cast<std::size_t>(index)];
    const std::string prefix = NodePrefix(working, target);

    if (cancelled && cancelled())
    {
      entry.error = prefix + ": calibration cancelled";
      continue;
    }

    entry.fingerprint = HashSlice(working, live, info.slice, target, setup);

    // A would-be inner normalizer with no usable result cannot contribute a
    // fresh frozen gain; fail this outer node rather than reuse a stale gain.
    bool innerFailed = false;

    for (const NodeId sliceNode : info.slice.nodes)
    {
      if (working.nodes[static_cast<std::size_t>(sliceNode)].typeId != "level_normalize")
        continue;

      const auto inner = std::find(normalizeNodes.begin(), normalizeNodes.end(), sliceNode);

      if (inner == normalizeNodes.end())
        continue;

      const NodeCalibrationResult& innerResult =
        result.nodes[static_cast<std::size_t>(inner - normalizeNodes.begin())];

      if (!innerResult.Succeeded())
      {
        entry.error = prefix + ": inner " + innerResult.error;
        innerFailed = true;
        break;
      }
    }

    if (innerFailed)
      continue;

    GraphDesc scratch;
    ScratchInfo scratchInfo;
    std::string reason;

    if (!BuildScratchGraph(working, live, info.slice, scratch, scratchInfo, reason))
    {
      entry.error = prefix + ": " + reason;
      continue;
    }

    CalibrationMeasurement measurement;

    if (!RenderScratch(scratch, scratchInfo, working, live, setup, target, registry, cancelled,
                       measurement, reason))
    {
      entry.error = prefix + ": " + reason;
      continue;
    }

    const CalibrationSettings settings =
      SettingsFromNode(working.nodes[static_cast<std::size_t>(target)]);
    const CalibrationResult gained = ComputeCalibrationGain(measurement, settings);
    entry.gainDb = gained.gainDb;
    entry.measuredDb = gained.measuredDb;
    entry.peakDb = gained.peakDb;
    entry.clamped = gained.clamped;

    // Freeze this fresh gain for any enclosing normalizer slice.
    SetParameter(working.nodes[static_cast<std::size_t>(target)], "gain_db", gained.gainDb);
  }

  return result;
}
} // namespace galah
