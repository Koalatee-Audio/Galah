#include "galahhost/ProductState.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

namespace galah::host
{
namespace
{
constexpr unsigned char kMagic[4] = {'G', 'L', 'S', 'P'};

ProductStateError MakeError(ProductStateErrorCode code, std::string message)
{
  ProductStateError error;
  error.code = code;
  error.message = std::move(message);
  return error;
}

/** Little-endian writer for the product state blob. */
class Writer
{
public:
  void U32(std::uint32_t value)
  {
    for (int shift = 0; shift < 32; shift += 8)
      mBytes.push_back(static_cast<unsigned char>((value >> shift) & 0xFFu));
  }

  void F64(double value)
  {
    std::uint64_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));

    for (int shift = 0; shift < 64; shift += 8)
      mBytes.push_back(static_cast<unsigned char>((bits >> shift) & 0xFFu));
  }

  void Bytes(const std::vector<unsigned char>& bytes)
  {
    U32(static_cast<std::uint32_t>(bytes.size()));
    mBytes.insert(mBytes.end(), bytes.begin(), bytes.end());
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

  void Skip(std::size_t count) { mPos += count; }

  bool U32(std::uint32_t& value)
  {
    if (Remaining() < 4)
      return false;

    value = 0;

    for (int shift = 0; shift < 32; shift += 8)
      value |= static_cast<std::uint32_t>(mBytes[mPos++]) << shift;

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

  bool Bytes(std::vector<unsigned char>& bytes)
  {
    std::uint32_t length = 0;

    if (!U32(length) || Remaining() < length)
      return false;

    bytes.assign(mBytes.begin() + static_cast<std::ptrdiff_t>(mPos),
                 mBytes.begin() + static_cast<std::ptrdiff_t>(mPos + length));
    mPos += length;
    return true;
  }

private:
  const std::vector<unsigned char>& mBytes;
  std::size_t mPos = 0;
};
} // namespace

std::vector<unsigned char> SaveProductState(const ProductState& state)
{
  std::vector<unsigned char> bytes(kMagic, kMagic + sizeof(kMagic));
  Writer writer;

  writer.U32(static_cast<std::uint32_t>(kProductStateVersion));
  writer.Bytes(state.graph);
  writer.U32(static_cast<std::uint32_t>(state.parameters.size()));

  for (const double value : state.parameters)
    writer.F64(value);

  const std::vector<unsigned char> body = writer.Take();
  bytes.insert(bytes.end(), body.begin(), body.end());
  return bytes;
}

bool LoadProductState(const std::vector<unsigned char>& blob, ProductState& state,
                      ProductStateError& error)
{
  error = ProductStateError{};

  if (blob.size() < sizeof(kMagic) + 4)
  {
    error = MakeError(ProductStateErrorCode::Empty, "state is too short");
    return false;
  }

  if (std::memcmp(blob.data(), kMagic, sizeof(kMagic)) != 0)
  {
    error = MakeError(ProductStateErrorCode::InvalidData, "not a product state blob");
    return false;
  }

  Reader reader(blob);
  reader.Skip(sizeof(kMagic));

  std::uint32_t version = 0;

  if (!reader.U32(version))
  {
    error = MakeError(ProductStateErrorCode::Truncated, "state is truncated");
    return false;
  }

  if (version > static_cast<std::uint32_t>(kProductStateVersion))
  {
    error = MakeError(ProductStateErrorCode::UnknownVersion,
                      "state version " + std::to_string(version) + " is newer than " +
                        std::to_string(kProductStateVersion));
    return false;
  }

  // Version 2 is the current split format; older pre-split blobs (v1) are
  // rejected, not reinterpreted.
  switch (version)
  {
    case 2: break;
    default:
      error = MakeError(ProductStateErrorCode::UnknownVersion,
                        "state version " + std::to_string(version) +
                          " is not supported (pre-split state is rejected)");
      return false;
  }

  ProductState loaded;

  if (!reader.Bytes(loaded.graph))
  {
    error = MakeError(ProductStateErrorCode::Truncated, "graph chunk is truncated");
    return false;
  }

  std::uint32_t count = 0;

  if (!reader.U32(count) || count > reader.Remaining() / 8)
  {
    error = MakeError(ProductStateErrorCode::Truncated, "parameter values are truncated");
    return false;
  }

  loaded.parameters.resize(count);

  for (double& value : loaded.parameters)
  {
    if (!reader.F64(value))
    {
      error = MakeError(ProductStateErrorCode::Truncated, "parameter values are truncated");
      return false;
    }
  }

  if (reader.Remaining() != 0)
  {
    error = MakeError(ProductStateErrorCode::InvalidData, "unexpected trailing bytes");
    return false;
  }

  state = std::move(loaded);
  return true;
}
} // namespace galah::host
