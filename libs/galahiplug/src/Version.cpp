#include "galahiplug/Version.h"

namespace galah::iplug
{
std::string_view VersionString()
{
  // Keep in sync with the constants in Version.h and the CMake project version.
  return "0.1.0";
}
} // namespace galah::iplug
