#include "galah/GraphState.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

namespace galah
{
namespace
{
constexpr unsigned char kMagic[4] = {'G', 'L', 'S', 'G'};

GraphStateError MakeError(GraphStateErrorCode code, std::string message)
{
  GraphStateError error;
  error.code = code;
  error.message = std::move(message);
  return error;
}

/** Little-endian writer for the graph chunk. */
class Writer
{
public:
  void U32(std::uint32_t value)
  {
    for (int shift = 0; shift < 32; shift += 8)
      mBytes.push_back(static_cast<unsigned char>((value >> shift) & 0xFFu));
  }

  void I32(int value) { U32(static_cast<std::uint32_t>(value)); }

  void U64(std::uint64_t value)
  {
    for (int shift = 0; shift < 64; shift += 8)
      mBytes.push_back(static_cast<unsigned char>((value >> shift) & 0xFFu));
  }

  void F64(double value)
  {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));

    for (int shift = 0; shift < 64; shift += 8)
      mBytes.push_back(static_cast<unsigned char>((bits >> shift) & 0xFFu));
  }

  void String(const std::string& text)
  {
    U32(static_cast<std::uint32_t>(text.size()));
    mBytes.insert(mBytes.end(), text.begin(), text.end());
  }

  std::vector<unsigned char> Take() { return std::move(mBytes); }

private:
  std::vector<unsigned char> mBytes;
};

/** Bounds-checked little-endian reader; every call fails cleanly on overrun. */
class Reader
{
public:
  explicit Reader(const std::vector<unsigned char>& bytes) : mBytes(bytes) {}

  std::size_t Remaining() const { return mBytes.size() - mPos; }

  bool Skip(std::size_t count)
  {
    if (Remaining() < count)
      return false;

    mPos += count;
    return true;
  }

  bool U32(std::uint32_t& value)
  {
    if (Remaining() < 4)
      return false;

    value = 0;

    for (int shift = 0; shift < 32; shift += 8)
      value |= static_cast<std::uint32_t>(mBytes[mPos++]) << shift;

    return true;
  }

  bool I32(int& value)
  {
    std::uint32_t raw = 0;

    if (!U32(raw))
      return false;

    value = static_cast<int>(static_cast<std::int32_t>(raw));
    return true;
  }

  bool U64(std::uint64_t& value)
  {
    if (Remaining() < 8)
      return false;

    value = 0;

    for (int shift = 0; shift < 64; shift += 8)
      value |= static_cast<std::uint64_t>(mBytes[mPos++]) << shift;

    return true;
  }

  bool F64(double& value)
  {
    if (Remaining() < 8)
      return false;

    std::uint64_t bits = 0;

    for (int shift = 0; shift < 64; shift += 8)
      bits |= static_cast<std::uint64_t>(mBytes[mPos++]) << shift;

    std::memcpy(&value, &bits, sizeof(value));
    return true;
  }

  bool String(std::string& text)
  {
    std::uint32_t length = 0;

    if (!U32(length) || Remaining() < length)
      return false;

    text.assign(mBytes.begin() + static_cast<std::ptrdiff_t>(mPos),
                mBytes.begin() + static_cast<std::ptrdiff_t>(mPos + length));
    mPos += length;
    return true;
  }

private:
  const std::vector<unsigned char>& mBytes;
  std::size_t mPos = 0;
};

bool ReadEndpoints(Reader& reader, std::vector<GraphEndpoint>& endpoints, bool legacyLayout)
{
  std::uint32_t count = 0;

  if (!reader.U32(count) || count > reader.Remaining())
    return false;

  endpoints.resize(count);

  for (GraphEndpoint& endpoint : endpoints)
  {
    if (!reader.I32(endpoint.node) || !reader.I32(endpoint.port))
      return false;

    // Versions 5-8 stored an external input layout; it is host-supplied now,
    // so skip the field and leave the endpoint at its Mono default.
    if (legacyLayout)
    {
      std::uint32_t discardedLayout = 1;

      if (!reader.U32(discardedLayout))
        return false;
    }
  }

  return true;
}

void WriteEndpoints(Writer& writer, const std::vector<GraphEndpoint>& endpoints)
{
  writer.U32(static_cast<std::uint32_t>(endpoints.size()));

  for (const GraphEndpoint& endpoint : endpoints)
  {
    writer.I32(endpoint.node);
    writer.I32(endpoint.port);
  }
}

bool HasExposureConfig(const NodeDesc& node)
{
  const ExposureConfig& config = node.exposure;
  return IsExposedNodeType(node.typeId) || !config.id.empty() ||
         !config.group.empty() || !config.unit.empty() || !config.valueLabels.empty() ||
         config.minValue != ExposureConfig{}.minValue ||
         config.maxValue != ExposureConfig{}.maxValue ||
         config.skew != ExposureConfig{}.skew ||
         config.displayScale != ExposureConfig{}.displayScale ||
         config.flags != ExposureConfig{}.flags;
}

bool HasFileExposureConfig(const NodeDesc& node)
{
  const FileExposureConfig& config = node.fileExposure;
  return IsFileExposedNodeType(node.typeId) || !config.id.empty() ||
         !config.group.empty() || !config.extension.empty();
}

bool HasActionExposureConfig(const NodeDesc& node)
{
  return IsActionExposedNodeType(node.typeId) || !node.actionExposure.id.empty();
}

void WriteFileExposure(Writer& writer, const FileExposureConfig& config)
{
  writer.String(config.id);
  writer.String(config.group);
  writer.String(config.extension);
}

bool ReadFileExposure(Reader& reader, FileExposureConfig& config, bool legacy,
                      std::string& legacyName)
{
  if (!reader.String(config.id))
    return false;

  if (legacy && !reader.String(legacyName))
    return false;

  return reader.String(config.group) && reader.String(config.extension);
}

void WriteActionExposure(Writer& writer, const ActionExposureConfig& config)
{
  writer.String(config.id);
}

bool ReadActionExposure(Reader& reader, ActionExposureConfig& config)
{
  return reader.String(config.id);
}

void WriteExposure(Writer& writer, const ExposureConfig& config)
{
  writer.String(config.id);
  writer.String(config.group);
  writer.String(config.unit);
  writer.F64(config.minValue);
  writer.F64(config.maxValue);
  writer.F64(config.skew);
  writer.F64(config.displayScale);
  writer.U32(static_cast<std::uint32_t>(config.flags));
  writer.U32(static_cast<std::uint32_t>(config.valueLabels.size()));

  for (const std::string& label : config.valueLabels)
    writer.String(label);
}

bool ReadExposure(Reader& reader, ExposureConfig& config, bool legacy,
                  std::string& legacyName)
{
  std::uint32_t flags = 0;
  std::uint32_t labelCount = 0;

  if (!reader.String(config.id) || (legacy && !reader.String(legacyName)) ||
      !reader.String(config.group) || !reader.String(config.unit) ||
      !reader.F64(config.minValue) || !reader.F64(config.maxValue) ||
      !reader.F64(config.skew) || !reader.F64(config.displayScale) ||
      !reader.U32(flags) || !reader.U32(labelCount) || labelCount > reader.Remaining())
    return false;

  config.flags = static_cast<ParameterFlags>(flags);
  config.valueLabels.resize(labelCount);

  for (std::string& label : config.valueLabels)
  {
    if (!reader.String(label))
      return false;
  }

  return true;
}
} // namespace

std::vector<unsigned char> SaveGraphState(const GraphDesc& graph)
{
  std::vector<unsigned char> bytes(kMagic, kMagic + sizeof(kMagic));
  Writer writer;

  writer.U32(static_cast<std::uint32_t>(kGraphStateVersion));

  writer.U32(static_cast<std::uint32_t>(graph.nodes.size()));

  for (const NodeDesc& node : graph.nodes)
  {
    writer.U64(node.id);
    writer.String(node.typeId);
    // Version 10: optional display name (empty when unnamed).
    writer.String(node.name);
    writer.U32(node.enabled ? 1u : 0u);
    writer.U32(static_cast<std::uint32_t>(node.parameters.size()));

    for (const ParameterValue& value : node.parameters)
    {
      writer.String(value.id);
      writer.F64(value.value);
    }

    writer.U32(static_cast<std::uint32_t>(node.state.size()));

    for (const auto& [key, value] : node.state)
    {
      writer.String(key);
      writer.String(value);
    }

    // Version 7: relative lab reference for subgraph/component nodes.
    writer.String(node.subgraphPath);

    // Version 6: typed inline exposure config, written when present.
    const bool hasExposure = HasExposureConfig(node);
    writer.U32(hasExposure ? 1u : 0u);

    if (hasExposure)
      WriteExposure(writer, node.exposure);

    // Version 8: inline file-selection exposure config.
    const bool hasFileExposure = HasFileExposureConfig(node);
    writer.U32(hasFileExposure ? 1u : 0u);

    if (hasFileExposure)
      WriteFileExposure(writer, node.fileExposure);

    // Version 12: inline action exposure config.
    const bool hasActionExposure = HasActionExposureConfig(node);
    writer.U32(hasActionExposure ? 1u : 0u);

    if (hasActionExposure)
      WriteActionExposure(writer, node.actionExposure);

    // Version 13: exposed-node display ordering.
    writer.I32(node.displayOrder);
  }

  writer.U32(static_cast<std::uint32_t>(graph.wires.size()));

  for (const Wire& wire : graph.wires)
  {
    writer.I32(wire.fromNode);
    writer.I32(wire.fromPort);
    writer.I32(wire.toNode);
    writer.I32(wire.toPort);
  }

  // Version 5: plain control wires; input layouts were persisted through v8
  // and are host-supplied from v9 on.
  WriteEndpoints(writer, graph.inputs);
  WriteEndpoints(writer, graph.outputs);

  writer.U32(static_cast<std::uint32_t>(graph.controlWires.size()));

  for (const ControlWire& wire : graph.controlWires)
  {
    writer.I32(wire.fromNode);
    writer.String(wire.fromParameter);
    writer.I32(wire.toNode);
    writer.String(wire.toParameter);
  }

  // Version 8: file-selection wires.
  writer.U32(static_cast<std::uint32_t>(graph.fileWires.size()));

  for (const FileWire& wire : graph.fileWires)
  {
    writer.I32(wire.fromNode);
    writer.I32(wire.toNode);
    writer.String(wire.toSlot);
  }

  // Version 12: action wires.
  writer.U32(static_cast<std::uint32_t>(graph.actionWires.size()));

  for (const ActionWire& wire : graph.actionWires)
  {
    writer.I32(wire.fromNode);
    writer.I32(wire.toNode);
    writer.String(wire.toSlot);
  }

  std::vector<unsigned char> tail = writer.Take();
  bytes.insert(bytes.end(), tail.begin(), tail.end());
  return bytes;
}

bool LoadGraphState(const std::vector<unsigned char>& chunk, GraphDesc& graph,
                    GraphStateError& error)
{
  error = GraphStateError{};

  if (chunk.size() < sizeof(kMagic) + 4)
  {
    error = MakeError(GraphStateErrorCode::Empty, "chunk is too short");
    return false;
  }

  if (std::memcmp(chunk.data(), kMagic, sizeof(kMagic)) != 0)
  {
    error = MakeError(GraphStateErrorCode::InvalidData, "not a graph state chunk");
    return false;
  }

  Reader reader(chunk);
  reader.Skip(sizeof(kMagic));

  std::uint32_t version = 0;

  if (!reader.U32(version))
  {
    error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
    return false;
  }

  if (version > static_cast<std::uint32_t>(kGraphStateVersion))
  {
    error = MakeError(GraphStateErrorCode::UnknownVersion,
                      "chunk version " + std::to_string(version) + " is newer than " +
                        std::to_string(kGraphStateVersion));
    return false;
  }

  // Versions 7-12 upgrade to 13: v13 adds exposed-node displayOrder (v7-v12
  // assign sequential orders over exposed nodes in node order, preserving
  // their previous order), v12 adds exposed_action config/action wires, v11
  // removes the duplicate exposure/file name fields (a legacy exposure name
  // becomes the node name when the node has no name), v10 added
  // NodeDesc::name, v7 defaults the file-exposure fields, and v7/v8 discard
  // their persisted external input layouts. Older split versions are rejected,
  // never reinterpreted.
  if (version < 7 || version > static_cast<std::uint32_t>(kGraphStateVersion))
  {
    error = MakeError(GraphStateErrorCode::UnknownVersion,
                      "chunk version " + std::to_string(version) + " is not supported");
    return false;
  }

  GraphDesc loaded;

  std::uint32_t nodeCount = 0;

  if (!reader.U32(nodeCount) || nodeCount > reader.Remaining())
  {
    error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
    return false;
  }

  loaded.nodes.resize(nodeCount);

  for (NodeDesc& node : loaded.nodes)
  {
    std::uint32_t enabled = 1;
    std::uint32_t parameterCount = 0;

    if (!reader.U64(node.id) || !reader.String(node.typeId))
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    if (version >= 10 && !reader.String(node.name))
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    if (!reader.U32(enabled) || !reader.U32(parameterCount) ||
        parameterCount > reader.Remaining())
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    node.enabled = enabled != 0;

    node.parameters.resize(parameterCount);

    for (ParameterValue& value : node.parameters)
    {
      if (!reader.String(value.id) || !reader.F64(value.value))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }
    }

    std::uint32_t stateCount = 0;

    if (!reader.U32(stateCount) || stateCount > reader.Remaining())
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    for (std::uint32_t entry = 0; entry < stateCount; ++entry)
    {
      std::string key;
      std::string value;

      if (!reader.String(key) || !reader.String(value))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }

      node.state[key] = std::move(value);
    }

    if (!reader.String(node.subgraphPath))
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    std::uint32_t hasExposure = 0;

    if (!reader.U32(hasExposure) || hasExposure > 1)
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    std::string legacyExposureName;

    if (hasExposure != 0 &&
        !ReadExposure(reader, node.exposure, version < 11, legacyExposureName))
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    if (version >= 8)
    {
      std::uint32_t hasFileExposure = 0;

      if (!reader.U32(hasFileExposure) || hasFileExposure > 1)
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }

      if (hasFileExposure != 0 &&
          !ReadFileExposure(reader, node.fileExposure, version < 11, legacyExposureName))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }
    }

    if (version >= 12)
    {
      std::uint32_t hasActionExposure = 0;

      if (!reader.U32(hasActionExposure) || hasActionExposure > 1)
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }

      if (hasActionExposure != 0 && !ReadActionExposure(reader, node.actionExposure))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }
    }

    if (version >= 13)
    {
      if (!reader.I32(node.displayOrder))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }

      if (node.displayOrder < 0)
      {
        error = MakeError(GraphStateErrorCode::InvalidData,
                          "node displayOrder must be non-negative");
        return false;
      }
    }

    if (version < 11 && node.name.empty() && !legacyExposureName.empty())
      node.name = std::move(legacyExposureName);
  }

  if (version < 13)
  {
    int displayOrder = 0;

    for (NodeDesc& node : loaded.nodes)
    {
      if (IsAnyExposedNodeType(node.typeId))
        node.displayOrder = displayOrder++;
    }
  }

  std::uint32_t wireCount = 0;

  if (!reader.U32(wireCount) || wireCount > reader.Remaining())
  {
    error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
    return false;
  }

  loaded.wires.resize(wireCount);

  for (Wire& wire : loaded.wires)
  {
    if (!reader.I32(wire.fromNode) || !reader.I32(wire.fromPort) || !reader.I32(wire.toNode) ||
        !reader.I32(wire.toPort))
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }
  }

  if (!ReadEndpoints(reader, loaded.inputs, version <= 8) ||
      !ReadEndpoints(reader, loaded.outputs, false))
  {
    error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
    return false;
  }

  {
    std::uint32_t controlCount = 0;

    if (!reader.U32(controlCount) || controlCount > reader.Remaining())
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    loaded.controlWires.resize(controlCount);

    for (ControlWire& wire : loaded.controlWires)
    {
      if (!reader.I32(wire.fromNode) || !reader.String(wire.fromParameter) ||
          !reader.I32(wire.toNode) || !reader.String(wire.toParameter))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }
    }
  }

  if (version >= 8)
  {
    std::uint32_t fileWireCount = 0;

    if (!reader.U32(fileWireCount) || fileWireCount > reader.Remaining())
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    loaded.fileWires.resize(fileWireCount);

    for (FileWire& wire : loaded.fileWires)
    {
      if (!reader.I32(wire.fromNode) || !reader.I32(wire.toNode) ||
          !reader.String(wire.toSlot))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }
    }
  }

  if (version >= 12)
  {
    std::uint32_t actionWireCount = 0;

    if (!reader.U32(actionWireCount) || actionWireCount > reader.Remaining())
    {
      error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
      return false;
    }

    loaded.actionWires.resize(actionWireCount);

    for (ActionWire& wire : loaded.actionWires)
    {
      if (!reader.I32(wire.fromNode) || !reader.I32(wire.toNode) ||
          !reader.String(wire.toSlot))
      {
        error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
        return false;
      }
    }
  }

  if (reader.Remaining() != 0)
  {
    error = MakeError(GraphStateErrorCode::InvalidData, "trailing bytes after graph state");
    return false;
  }

  graph = std::move(loaded);
  return true;
}
} // namespace galah
