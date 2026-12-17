#include "galah/GraphHandoff.h"

#include <cstddef>
#include <utility>

namespace galah
{
GraphHandoff::~GraphHandoff()
{
  delete mActive.load(std::memory_order_acquire);

  for (const Retired& retired : mRetired)
    delete retired.graph;
}

void GraphHandoff::Publish(std::unique_ptr<RuntimeGraph> graph)
{
  RuntimeGraph* previous = mActive.exchange(graph.release(), std::memory_order_acq_rel);

  if (previous != nullptr)
    mRetired.push_back({previous, mBlocksStarted.load(std::memory_order_acquire)});
}

RuntimeGraph* GraphHandoff::BeginBlock()
{
  // Release: pairs with the UI's acquire reads of the block counter, so a
  // graph is only freed after the block that could still use it has finished.
  mBlocksStarted.fetch_add(1, std::memory_order_release);
  return mActive.load(std::memory_order_acquire);
}

void GraphHandoff::Collect()
{
  const int started = mBlocksStarted.load(std::memory_order_acquire);

  for (std::size_t index = 0; index < mRetired.size();)
  {
    if (started > mRetired[index].block)
    {
      delete mRetired[index].graph;
      mRetired.erase(mRetired.begin() + static_cast<std::ptrdiff_t>(index));
    }
    else
    {
      ++index;
    }
  }
}
} // namespace galah
