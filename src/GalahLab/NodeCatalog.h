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

#include "LabRegistry.h"

namespace galah::lab
{
/** What the editor needs to know about one processor type. */
struct NodeTypeInfo
{
  std::string typeId;
  int inputPorts = 0;
  int outputPorts = 0;
  std::vector<ParameterDesc> parameters;
  /** Opaque state key holding a file path, empty when the type takes none. */
  std::string fileStateKey;
  std::string fileExtension;
};

/**
 * Ports and parameter declarations per type, resolved once by instantiating
 * the registered processors (they are cheap to create: no audio setup yet).
 */
class NodeCatalog
{
public:
  NodeCatalog(const ProcessorRegistry& registry, const std::vector<LabTypeInfo>& types)
  {
    for (const LabTypeInfo& type : types)
    {
      NodeDesc desc;
      desc.typeId = type.typeId;
      std::unique_ptr<Processor> processor = registry.Create(desc);

      if (!processor)
        continue;

      NodeTypeInfo info;
      info.typeId = type.typeId;
      info.inputPorts = processor->NumInputPorts();
      info.outputPorts = processor->NumOutputPorts();
      info.parameters = processor->GetParameterDescs();
      info.fileStateKey = type.fileStateKey;
      info.fileExtension = type.fileExtension;
      mTypes.emplace(type.typeId, std::move(info));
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
