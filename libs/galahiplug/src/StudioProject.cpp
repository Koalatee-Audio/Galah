#include "galahiplug/StudioProject.h"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iterator>
#include <utility>

#include <nlohmann/json.hpp>

namespace galah::iplug
{
namespace
{
using Json = nlohmann::json;

constexpr const char* kProjectEntry = "project.galahstudio.json";
constexpr const char* kMainEntry = "main.galahlab.json";
constexpr const char* kLabsPrefix = "labs/";
constexpr const char* kResourcesPrefix = "resources/";

bool Fail(std::string& error, std::string message)
{
  error = std::move(message);
  return false;
}

void PutU16(std::vector<unsigned char>& bytes, std::uint16_t value)
{
  bytes.push_back(static_cast<unsigned char>(value & 0xFFu));
  bytes.push_back(static_cast<unsigned char>((value >> 8) & 0xFFu));
}

void PutU32(std::vector<unsigned char>& bytes, std::uint32_t value)
{
  for (int shift = 0; shift < 32; shift += 8)
    bytes.push_back(static_cast<unsigned char>((value >> shift) & 0xFFu));
}

std::uint16_t GetU16(const unsigned char* data)
{
  return static_cast<std::uint16_t>(data[0] | (static_cast<std::uint16_t>(data[1]) << 8));
}

std::uint32_t GetU32(const unsigned char* data)
{
  return static_cast<std::uint32_t>(data[0]) |
         (static_cast<std::uint32_t>(data[1]) << 8) |
         (static_cast<std::uint32_t>(data[2]) << 16) |
         (static_cast<std::uint32_t>(data[3]) << 24);
}

std::uint32_t Crc32(const unsigned char* data, std::size_t size)
{
  static const std::array<std::uint32_t, 256> table = []()
  {
    std::array<std::uint32_t, 256> values{};

    for (std::uint32_t index = 0; index < 256; ++index)
    {
      std::uint32_t value = index;

      for (int bit = 0; bit < 8; ++bit)
        value = (value & 1u) != 0 ? (0xEDB88320u ^ (value >> 1)) : (value >> 1);

      values[index] = value;
    }

    return values;
  }();

  std::uint32_t crc = 0xFFFFFFFFu;

  for (std::size_t index = 0; index < size; ++index)
    crc = table[(crc ^ data[index]) & 0xFFu] ^ (crc >> 8);

  return crc ^ 0xFFFFFFFFu;
}

bool IsSafeRelativePath(const std::string& path)
{
  if (path.empty() || path.front() == '/' || path.back() == '/')
    return false;

  if (path.find('\\') != std::string::npos || path.find(':') != std::string::npos)
    return false;

  std::size_t start = 0;

  while (start <= path.size())
  {
    const std::size_t slash = path.find('/', start);
    const std::string segment = path.substr(
      start, slash == std::string::npos ? std::string::npos : slash - start);

    if (segment.empty() || segment == "." || segment == "..")
      return false;

    if (slash == std::string::npos)
      break;

    start = slash + 1;
  }

  return true;
}

bool ReadProductsProduct(const Json& entry, galah::ProductMetadata& product,
                         std::string& error)
{
  if (!entry.is_object())
    return Fail(error, "project: product must be an object");

  const auto readString = [&](const char* key, std::string& target)
  {
    const auto it = entry.find(key);

    if (it == entry.end())
      return true;

    if (!it->is_string())
      return Fail(error, std::string("project: product.") + key + " must be a string");

    target = it->get<std::string>();
    return true;
  };

  if (!readString("name", product.name) || !readString("manufacturer", product.manufacturer) ||
      !readString("uniqueId", product.uniqueId) || !readString("version", product.version))
    return false;

  const auto formatsIt = entry.find("formats");

  if (formatsIt != entry.end())
  {
    if (!formatsIt->is_array())
      return Fail(error, "project: product.formats must be an array");

    product.formats.clear();

    for (const Json& item : *formatsIt)
    {
      if (!item.is_string())
        return Fail(error, "project: product.formats must hold strings");

      product.formats.push_back(item.get<std::string>());
    }
  }

  return true;
}

Json WriteProductJson(const galah::ProductMetadata& product)
{
  return Json{{"name", product.name},
              {"manufacturer", product.manufacturer},
              {"uniqueId", product.uniqueId},
              {"version", product.version},
              {"formats", product.formats}};
}

struct ArchiveEntry
{
  std::string name;
  const std::vector<unsigned char>* bytes = nullptr;
};

std::vector<unsigned char> MakeArchive(const StudioProject& project, std::string& error)
{
  const std::string projectJson = project.SaveProjectJson();
  const std::string mainJson = project.Graph().SaveGraphDocumentJson();
  const std::vector<unsigned char> projectBytes(projectJson.begin(), projectJson.end());
  const std::vector<unsigned char> mainBytes(mainJson.begin(), mainJson.end());

  std::vector<ArchiveEntry> entries;
  entries.push_back({kProjectEntry, &projectBytes});
  entries.push_back({kMainEntry, &mainBytes});

  for (const auto& [path, bytes] : project.Labs())
  {
    if (!IsSafeRelativePath(path))
    {
      error = "unsafe lab path: " + path;
      return {};
    }

    entries.push_back({std::string(kLabsPrefix) + path, &bytes});
  }

  for (const auto& [path, bytes] : project.Resources())
  {
    if (!IsSafeRelativePath(path))
    {
      error = "unsafe resource path: " + path;
      return {};
    }

    entries.push_back({std::string(kResourcesPrefix) + path, &bytes});
  }

  std::sort(entries.begin(), entries.end(),
            [](const ArchiveEntry& left, const ArchiveEntry& right)
            { return left.name < right.name; });

  std::vector<unsigned char> bytes;
  std::vector<unsigned char> central;

  for (const ArchiveEntry& entry : entries)
  {
    if (entry.bytes == nullptr || entry.name.size() > 0xFFFFu ||
        entry.bytes->size() > 0xFFFFFFFFu)
    {
      error = "archive entry is too large: " + entry.name;
      return {};
    }

    const std::uint32_t offset = static_cast<std::uint32_t>(bytes.size());
    const std::uint32_t size = static_cast<std::uint32_t>(entry.bytes->size());
    const std::uint32_t crc = Crc32(entry.bytes->data(), entry.bytes->size());
    const std::uint16_t nameLength = static_cast<std::uint16_t>(entry.name.size());

    PutU32(bytes, 0x04034b50u);
    PutU16(bytes, 20);
    PutU16(bytes, 0x0800u); // UTF-8 names
    PutU16(bytes, 0);       // store
    PutU16(bytes, 0);
    PutU16(bytes, 0);
    PutU32(bytes, crc);
    PutU32(bytes, size);
    PutU32(bytes, size);
    PutU16(bytes, nameLength);
    PutU16(bytes, 0);
    bytes.insert(bytes.end(), entry.name.begin(), entry.name.end());
    bytes.insert(bytes.end(), entry.bytes->begin(), entry.bytes->end());

    PutU32(central, 0x02014b50u);
    PutU16(central, 20);
    PutU16(central, 20);
    PutU16(central, 0x0800u);
    PutU16(central, 0);
    PutU16(central, 0);
    PutU16(central, 0);
    PutU32(central, crc);
    PutU32(central, size);
    PutU32(central, size);
    PutU16(central, nameLength);
    PutU16(central, 0);
    PutU16(central, 0);
    PutU16(central, 0);
    PutU16(central, 0);
    PutU32(central, 0);
    PutU32(central, offset);
    central.insert(central.end(), entry.name.begin(), entry.name.end());
  }

  const std::uint32_t centralOffset = static_cast<std::uint32_t>(bytes.size());
  bytes.insert(bytes.end(), central.begin(), central.end());

  PutU32(bytes, 0x06054b50u);
  PutU16(bytes, 0);
  PutU16(bytes, 0);
  PutU16(bytes, static_cast<std::uint16_t>(entries.size()));
  PutU16(bytes, static_cast<std::uint16_t>(entries.size()));
  PutU32(bytes, static_cast<std::uint32_t>(central.size()));
  PutU32(bytes, centralOffset);
  PutU16(bytes, 0);
  return bytes;
}

/** Reads a store-only archive into name -> bytes. */
bool ParseArchive(const std::vector<unsigned char>& bytes,
                  std::map<std::string, std::vector<unsigned char>>& files,
                  std::string& error)
{
  if (bytes.size() < 22)
    return Fail(error, "archive is too short");

  std::size_t eocd = std::string::npos;
  const std::size_t minimum = bytes.size() > 65557 ? bytes.size() - 65557 : 0;

  for (std::size_t pos = bytes.size() - 22;; --pos)
  {
    if (GetU32(bytes.data() + pos) == 0x06054b50u)
    {
      const std::uint16_t commentLength = GetU16(bytes.data() + pos + 20);

      if (pos + 22 + commentLength == bytes.size())
      {
        eocd = pos;
        break;
      }
    }

    if (pos == minimum)
      break;
  }

  if (eocd == std::string::npos)
    return Fail(error, "archive has no end-of-central-directory record");

  const std::uint16_t disk = GetU16(bytes.data() + eocd + 4);
  const std::uint16_t centralDisk = GetU16(bytes.data() + eocd + 6);
  const std::uint16_t entryCount = GetU16(bytes.data() + eocd + 10);
  const std::uint32_t centralSize = GetU32(bytes.data() + eocd + 12);
  const std::uint32_t centralOffset = GetU32(bytes.data() + eocd + 16);

  if (disk != 0 || centralDisk != 0)
    return Fail(error, "multi-disk archives are not supported");

  if (static_cast<std::size_t>(centralOffset) + centralSize > eocd)
    return Fail(error, "central directory is out of bounds");

  std::size_t cursor = centralOffset;

  for (std::uint16_t index = 0; index < entryCount; ++index)
  {
    if (cursor + 46 > centralOffset + centralSize ||
        GetU32(bytes.data() + cursor) != 0x02014b50u)
      return Fail(error, "corrupt central directory entry");

    const std::uint16_t method = GetU16(bytes.data() + cursor + 10);
    const std::uint32_t expectedCrc = GetU32(bytes.data() + cursor + 16);
    const std::uint32_t compressedSize = GetU32(bytes.data() + cursor + 20);
    const std::uint32_t uncompressedSize = GetU32(bytes.data() + cursor + 24);
    const std::uint16_t nameLength = GetU16(bytes.data() + cursor + 28);
    const std::uint16_t extraLength = GetU16(bytes.data() + cursor + 30);
    const std::uint16_t commentLength = GetU16(bytes.data() + cursor + 32);
    const std::uint32_t localOffset = GetU32(bytes.data() + cursor + 42);

    if (cursor + 46 + nameLength + extraLength + commentLength > centralOffset + centralSize)
      return Fail(error, "truncated central directory entry");

    const std::string name(reinterpret_cast<const char*>(bytes.data() + cursor + 46), nameLength);
    cursor += 46 + nameLength + extraLength + commentLength;

    if (!name.empty() && name.back() == '/')
      continue; // Directory entry; files are all that matter.

    if (method != 0 || compressedSize != uncompressedSize)
      return Fail(error, "unsupported compression in archive entry " + name);

    if (!IsSafeRelativePath(name))
      return Fail(error, "unsafe path in archive entry \"" + name + "\"");

    if (static_cast<std::size_t>(localOffset) + 30 > bytes.size() ||
        GetU32(bytes.data() + localOffset) != 0x04034b50u)
      return Fail(error, "corrupt local header for archive entry " + name);

    const std::uint16_t localNameLength = GetU16(bytes.data() + localOffset + 26);
    const std::uint16_t localExtraLength = GetU16(bytes.data() + localOffset + 28);

    if (static_cast<std::size_t>(localOffset) + 30 + localNameLength + localExtraLength +
          compressedSize >
        bytes.size())
      return Fail(error, "truncated archive entry " + name);

    const std::string localName(
      reinterpret_cast<const char*>(bytes.data() + localOffset + 30), localNameLength);

    if (localName != name)
      return Fail(error, "local/central name mismatch for archive entry " + name);

    const std::size_t dataOffset = localOffset + 30 + localNameLength + localExtraLength;
    std::vector<unsigned char> content(bytes.begin() + static_cast<std::ptrdiff_t>(dataOffset),
                                       bytes.begin() +
                                         static_cast<std::ptrdiff_t>(dataOffset + compressedSize));

    if (Crc32(content.data(), content.size()) != expectedCrc)
      return Fail(error, "CRC mismatch in archive entry " + name);

    if (!files.emplace(name, std::move(content)).second)
      return Fail(error, "duplicate archive entry " + name);
  }

  return true;
}
} // namespace

std::string StudioProject::SaveProjectJson() const
{
  Json root;
  root["version"] = kProjectVersion;
  root["main"] = kMainEntry;
  root["product"] = WriteProductJson(mProduct);
  root["ui"] = Json::parse(SaveUiJson(mUi));
  return root.dump(2);
}

bool StudioProject::LoadProjectJson(const std::string& json, std::string& error)
{
  error.clear();
  const Json root = Json::parse(json, nullptr, false);

  if (root.is_discarded() || !root.is_object())
    return Fail(error, "project is not a JSON object");

  const auto versionIt = root.find("version");

  if (versionIt == root.end() || !versionIt->is_number_integer())
    return Fail(error, "project is missing an integer version");

  const int version = versionIt->get<int>();

  // v1-v3 were pre-release drafts and stay rejected; v4 upgrades to v5
  // (v5 adds icon_button elements and the optional single-icon field).
  if (version < 4 || version > kProjectVersion)
    return Fail(error, "unsupported project version " + std::to_string(version) +
                           " (expected v4-v" + std::to_string(kProjectVersion) + ")");

  const auto mainIt = root.find("main");

  if (mainIt != root.end())
  {
    if (!mainIt->is_string() || mainIt->get<std::string>() != kMainEntry)
      return Fail(error, "project main lab file must be \"" + std::string(kMainEntry) + "\"");
  }

  galah::ProductMetadata product;
  const auto productIt = root.find("product");

  if (productIt != root.end() && !ReadProductsProduct(*productIt, product, error))
    return false;

  UiSpec ui;
  const auto uiIt = root.find("ui");

  if (uiIt != root.end())
  {
    if (!uiIt->is_object())
      return Fail(error, "project ui must be an object");

    std::string uiError;

    if (!LoadUiJson(uiIt->dump(), ui, uiError))
      return Fail(error, uiError);
  }

  mProduct = std::move(product);
  mUi = std::move(ui);
  return true;
}

bool StudioProject::SaveArchive(std::vector<unsigned char>& bytes, std::string& error) const
{
  error.clear();
  bytes = MakeArchive(*this, error);
  return error.empty();
}

bool StudioProject::LoadArchive(const std::vector<unsigned char>& bytes, std::string& error)
{
  error.clear();

  std::map<std::string, std::vector<unsigned char>> files;

  if (!ParseArchive(bytes, files, error))
    return false;

  const auto projectIt = files.find(kProjectEntry);
  const auto mainIt = files.find(kMainEntry);

  if (projectIt == files.end())
    return Fail(error, "archive is missing " + std::string(kProjectEntry));

  if (mainIt == files.end())
    return Fail(error, "archive is missing " + std::string(kMainEntry));

  StudioProject loaded;

  if (!loaded.LoadProjectJson(
        std::string(projectIt->second.begin(), projectIt->second.end()), error))
    return false;

  if (!loaded.Graph().LoadGraphDocumentJson(
        std::string(mainIt->second.begin(), mainIt->second.end()), error))
    return false;

  for (const auto& [name, content] : files)
  {
    if (name == kProjectEntry || name == kMainEntry)
      continue;

    if (name.rfind(kLabsPrefix, 0) == 0)
    {
      loaded.mLabs[name.substr(std::strlen(kLabsPrefix))] = content;
      continue;
    }

    if (name.rfind(kResourcesPrefix, 0) == 0)
    {
      loaded.mResources[name.substr(std::strlen(kResourcesPrefix))] = content;
      continue;
    }

    return Fail(error, "unexpected archive entry \"" + name + "\"");
  }

  *this = std::move(loaded);
  return true;
}

bool StudioProject::SaveArchiveFile(const std::filesystem::path& file, std::string& error) const
{
  std::vector<unsigned char> bytes;

  if (!SaveArchive(bytes, error))
    return false;

  std::ofstream output(file, std::ios::binary | std::ios::trunc);

  if (!output)
    return Fail(error, "could not open archive for writing: " + file.string());

  output.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));

  if (!output.good())
    return Fail(error, "could not write archive: " + file.string());

  return true;
}

bool StudioProject::LoadArchiveFile(const std::filesystem::path& file, std::string& error)
{
  error.clear();
  std::ifstream input(file, std::ios::binary);

  if (!input)
    return Fail(error, "could not open archive: " + file.string());

  const std::vector<unsigned char> bytes{std::istreambuf_iterator<char>(input),
                                         std::istreambuf_iterator<char>()};
  return LoadArchive(bytes, error);
}
} // namespace galah::iplug
