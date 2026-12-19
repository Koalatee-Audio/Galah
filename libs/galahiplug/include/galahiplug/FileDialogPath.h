#pragma once

#include <filesystem>

#include "wdlstring.h"

namespace galah::iplug
{
/**
 * The file chosen in an iPlug file dialog as a path: iPlug returns the full
 * path in fileName on Windows, while other platforms split it into fileName
 * and path.
 */
inline std::filesystem::path ResolveDialogPath(const WDL_String& fileName, const WDL_String& path)
{
  const std::filesystem::path file(fileName.Get());

  if (file.is_absolute())
    return file;

  return std::filesystem::path(path.Get()) / file;
}
} // namespace galah::iplug
