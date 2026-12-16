#pragma once

#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "galah/Graph.h"
#include "galah/Processor.h"

namespace galah
{
/** Creates a processor instance for one node description. */
using ProcessorFactory = std::function<std::unique_ptr<Processor>(const NodeDesc&)>;

/**
 * Maps stable type ids to factories. Owned by the product; Compile() looks
 * node types up here. Registering the same id again replaces the earlier
 * factory. A registry never allocates on the audio thread.
 */
class ProcessorRegistry
{
public:
  void Register(std::string typeId, ProcessorFactory factory)
  {
    for (Entry& entry : mEntries)
    {
      if (entry.typeId == typeId)
      {
        entry.factory = std::move(factory);
        return;
      }
    }

    mEntries.push_back({std::move(typeId), std::move(factory)});
  }

  bool Contains(std::string_view typeId) const
  {
    for (const Entry& entry : mEntries)
    {
      if (entry.typeId == typeId)
        return true;
    }

    return false;
  }

  /** Null when the type is not registered. */
  std::unique_ptr<Processor> Create(const NodeDesc& desc) const
  {
    for (const Entry& entry : mEntries)
    {
      if (entry.typeId == desc.typeId)
        return entry.factory(desc);
    }

    return nullptr;
  }

private:
  struct Entry
  {
    std::string typeId;
    ProcessorFactory factory;
  };

  std::vector<Entry> mEntries;
};
} // namespace galah
