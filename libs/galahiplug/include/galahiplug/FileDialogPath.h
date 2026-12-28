#pragma once

#include <filesystem>
#include <string>

#include "wdlstring.h"

namespace galah::iplug
{
/** Builds a filesystem path from UTF-8 text (iPlug dialog strings are UTF-8 on
 *  every platform, including Windows where the path constructor otherwise
 *  interprets bytes in the system code page). */
inline std::filesystem::path PathFromUtf8(const char* text)
{
  const std::string value = text != nullptr ? std::string(text) : std::string();

#if defined(__cpp_char8_t)
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(value.data()),
                                             value.size()));
#else
  return std::filesystem::u8path(value);
#endif
}

/** UTF-8 text for a filesystem path (model/IR loaders decode it with u8path). */
inline std::string Utf8FromPath(const std::filesystem::path& path)
{
#if defined(__cpp_char8_t)
  const std::u8string utf8 = path.u8string();
  return std::string(reinterpret_cast<const char*>(utf8.data()), utf8.size());
#else
  return path.u8string();
#endif
}

/**
 * The file chosen in an iPlug file dialog as a path: iPlug returns the full
 * path in fileName on Windows, while other platforms split it into fileName
 * and path. Both strings are UTF-8.
 */
inline std::filesystem::path ResolveDialogPath(const WDL_String& fileName, const WDL_String& path)
{
  const std::filesystem::path file = PathFromUtf8(fileName.Get());

  if (file.is_absolute())
    return file;

  return PathFromUtf8(path.Get()) / file;
}
} // namespace galah::iplug
