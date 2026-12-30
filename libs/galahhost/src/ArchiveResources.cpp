#include "galahhost/ArchiveResources.h"

#include <memory>
#include <string_view>
#include <utility>

#ifdef GALAH_HAVE_NAM
#include "galahnam/NamProcessors.h"
#endif

namespace galah::host
{
void RegisterArchiveResourceLoaders(ProcessorRegistry& registry,
                                    const std::map<std::string, std::vector<unsigned char>>& resources,
                                    const ArchiveResourceError& onError)
{
  RegisterArchiveResourceLoaders(
    registry,
    [&resources](const std::string& relativePath) -> const std::vector<unsigned char>*
    {
      const auto it = resources.find(relativePath);
      return it == resources.end() ? nullptr : &it->second;
    },
    onError);
}

void RegisterArchiveResourceLoaders(ProcessorRegistry& registry,
                                    const ArchiveResourceLookup& lookup,
                                    const ArchiveResourceError& onError)
{
#ifndef GALAH_HAVE_NAM
  (void)registry;
  (void)lookup;
  (void)onError;
#else
  constexpr std::string_view kResourcePrefix = "resources/";
  const auto isResourcePath = [kResourcePrefix](const std::string& path)
  { return path.rfind(kResourcePrefix, 0) == 0; };
  const auto describe = [](const char* type, const NodeDesc& node,
                           const std::string& path)
  {
    return std::string(type) + " node " + std::to_string(node.id) + " (\"" +
           path + "\"): ";
  };
  const auto reportError = [onError](const std::string& message)
  {
    if (onError)
      onError(message);
  };
  const auto findResource = [lookup, kResourcePrefix](const std::string& path)
  { return lookup ? lookup(path.substr(kResourcePrefix.size())) : nullptr; };

  const auto selectedState = [](const NodeDesc& node)
  {
    std::pair<const std::string*, bool> selected{nullptr, false};

    if (const auto it = node.state.find("file"); it != node.state.end())
      selected.first = &it->second;
    else if (const auto fallback = node.state.find("default");
             fallback != node.state.end())
      selected = {&fallback->second, true};

    return selected;
  };

  if (registry.Contains("nam_loader"))
  {
    registry.Register("nam_loader", [reportError, isResourcePath, findResource,
                                      describe, selectedState](
                                        const NodeDesc& node)
    {
      auto processor = std::make_unique<NamLoaderProcessor>();
      const auto [value, isDefault] = selectedState(node);

      if (value != nullptr && isDefault && isResourcePath(*value))
      {
        const std::vector<unsigned char>* bytes = findResource(*value);

        if (bytes == nullptr)
          reportError(describe("nam_loader", node, *value) +
                      "missing archive resource");
        else
        {
          std::string error;

          if (!processor->LoadModelFromMemory(bytes->data(), bytes->size(), error))
            reportError(describe("nam_loader", node, *value) + error);
        }
      }
      else if (value != nullptr)
      {
        std::string error;
        processor->LoadModel(*value, error);
      }

      return processor;
    });
  }

  if (registry.Contains("ir_loader"))
  {
    registry.Register("ir_loader", [reportError, isResourcePath, findResource,
                                     describe, selectedState](
                                       const NodeDesc& node)
    {
      auto processor = std::make_unique<IrLoaderProcessor>();
      const auto [value, isDefault] = selectedState(node);

      if (value != nullptr && isDefault && isResourcePath(*value))
      {
        const std::vector<unsigned char>* bytes = findResource(*value);

        if (bytes == nullptr)
          reportError(describe("ir_loader", node, *value) +
                      "missing archive resource");
        else
        {
          std::string error;

          if (!processor->LoadIRFromMemory(bytes->data(), bytes->size(), error))
            reportError(describe("ir_loader", node, *value) + error);
        }
      }
      else if (value != nullptr)
      {
        std::string error;
        processor->LoadIR(*value, error);
      }

      return processor;
    });
  }
#endif
}
} // namespace galah::host
