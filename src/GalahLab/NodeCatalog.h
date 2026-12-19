#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "galah/Graph.h"
#include "galah/Parameter.h"
#include "galah/Processor.h"
#include "galah/ProcessorRegistry.h"

namespace galah::lab
{
/** What the editor needs to know about one processor type. */
struct NodeTypeInfo
{
  std::string typeId;
  int inputPorts = 0;
  int outputPorts = 0;
  std::vector<ParameterDesc> parameters;
};

/**
 * Ports and parameter declarations per type, resolved once by instantiating
 * the registered processors (they are cheap to create: no audio setup yet).
 */
class NodeCatalog
{
public:
  NodeCatalog(const ProcessorRegistry& registry, const std::vector<std::string>& typeIds)
  {
    for (const std::string& typeId : typeIds)
    {
      NodeDesc desc;
      desc.typeId = typeId;
      std::unique_ptr<Processor> processor = registry.Create(desc);

      if (!processor)
        continue;

      NodeTypeInfo info;
      info.typeId = typeId;
      info.inputPorts = processor->NumInputPorts();
      info.outputPorts = processor->NumOutputPorts();
      info.parameters = processor->GetParameterDescs();
      mTypes.emplace(typeId, std::move(info));
    }
  }

  const NodeTypeInfo* Find(const std::string& typeId) const
  {
    const auto it = mTypes.find(typeId);
    return it != mTypes.end() ? &it->second : nullptr;
  }

  const std::vector<ParameterDesc>* Parameters(const std::string& typeId) const
  {
    const NodeTypeInfo* info = Find(typeId);
    return info != nullptr ? &info->parameters : nullptr;
  }

private:
  std::map<std::string, NodeTypeInfo> mTypes;
};
} // namespace galah::lab
