#pragma once

#include <atomic>
#include <memory>
#include <vector>

#include "galah/RuntimeGraph.h"

namespace galah
{
/**
 * Hands a compiled graph from the UI thread to the audio thread without
 * locking or allocating on the audio side.
 *
 * Protocol:
 * - UI thread: build and Prepare() a new RuntimeGraph, then Publish() it.
 *   Replaced graphs are kept until the audio thread has provably moved on;
 *   call Collect() periodically (for example from a UI timer) to free them.
 * - Audio thread: call BeginBlock() once at the start of every block, use the
 *   returned graph for that whole block only, and never keep the pointer.
 *
 * The audio thread touches one atomic counter and one atomic pointer; the UI
 * thread owns all memory management.
 */
class GraphHandoff
{
public:
  GraphHandoff() = default;
  ~GraphHandoff();
  GraphHandoff(const GraphHandoff&) = delete;
  GraphHandoff& operator=(const GraphHandoff&) = delete;

  /** UI thread: makes a prepared graph active. Takes ownership. */
  void Publish(std::unique_ptr<RuntimeGraph> graph);

  /** Audio thread: the graph for this block, possibly null. Real-time safe. */
  RuntimeGraph* BeginBlock();

  /** UI thread: deletes graphs the audio thread can no longer reach. */
  void Collect();

  /** UI thread: graphs waiting for Collect(). */
  int NumRetired() const { return static_cast<int>(mRetired.size()); }

  bool HasActive() const { return mActive.load(std::memory_order_acquire) != nullptr; }

  /** UI thread: the current graph, or null. Do not keep the pointer across a
   *  Publish()/Collect(); the audio thread must use BeginBlock() instead. */
  RuntimeGraph* Active() const { return mActive.load(std::memory_order_acquire); }

private:
  struct Retired
  {
    RuntimeGraph* graph = nullptr;
    int block = 0; // Blocks started when the graph was replaced.
  };

  std::atomic<RuntimeGraph*> mActive{nullptr};
  // Incremented by the audio thread at the start of every block. Blocks are
  // sequential, so once it has moved past a retired entry's block, that block
  // has finished and the graph is unreachable.
  std::atomic<int> mBlocksStarted{0};
  // UI thread only.
  std::vector<Retired> mRetired;
};
} // namespace galah
