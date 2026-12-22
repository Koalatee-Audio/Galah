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

bool ReadEndpoints(Reader& reader, std::vector<GraphEndpoint>& endpoints)
{
  std::uint32_t count = 0;

  if (!reader.U32(count) || count > reader.Remaining())
    return false;

  endpoints.resize(count);

  for (GraphEndpoint& endpoint : endpoints)
  {
    if (!reader.I32(endpoint.node) || !reader.I32(endpoint.port))
      return false;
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
  }

  writer.U32(static_cast<std::uint32_t>(graph.wires.size()));

  for (const Wire& wire : graph.wires)
  {
    writer.I32(wire.fromNode);
    writer.I32(wire.fromPort);
    writer.I32(wire.toNode);
    writer.I32(wire.toPort);
  }

  WriteEndpoints(writer, graph.inputs);
  WriteEndpoints(writer, graph.outputs);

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

  // Migration hook: version 3 is current. Version 2 has no enabled flag, so
  // its nodes load as enabled; older chunks are rejected, never reinterpreted.
  if (version != 2 && version != 3)
  {
    error = MakeError(GraphStateErrorCode::UnknownVersion,
                      "chunk version " + std::to_string(version) +
                        " is not supported (v1 documents are gone with the blank-slate "
                        "v2 format)");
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

    if (!reader.U64(node.id) || !reader.String(node.typeId) ||
        (version >= 3 && !reader.U32(enabled)) || !reader.U32(parameterCount) ||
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

  if (!ReadEndpoints(reader, loaded.inputs) || !ReadEndpoints(reader, loaded.outputs))
  {
    error = MakeError(GraphStateErrorCode::Truncated, "chunk is truncated");
    return false;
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
