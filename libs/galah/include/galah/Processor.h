#pragma once

#include <string_view>
#include <vector>

#include "galah/AudioBlock.h"
#include "galah/Parameter.h"
#include "galah/Port.h"

namespace galah
{
/**
 * Static audio configuration, fixed until the next Prepare(). The embedding
 * project always supplies it; there are no defaults.
 */
struct ProcessSetup
{
  double sampleRate = 0.0;
  int maxBlockSize = 0;
};

/** Per-block information for Process(). */
struct ProcessContext
{
  int numFrames = 0;
};

/**
 * A sound transformation: N audio input ports and M audio output ports (each
 * mono or stereo), optional latency and its own parameters.
 *
 * Lifecycle:
 * - Construction, Prepare() and Reset() run off the audio thread. They may
 *   allocate and are never concurrent with Process().
 * - Process() runs on the audio thread: no allocation, locks, file I/O or
 *   logging. The graph owns the buffers; a processor only reads its inputs and
 *   writes its outputs.
 *
 * A processor must be deterministic for a given input and parameter state.
 */
class Processor
{
public:
  virtual ~Processor() = default;

  /** Stable id written into graph state. Append-only; never reuse an id. */
  virtual std::string_view TypeId() const = 0;

  virtual int NumInputPorts() const = 0;
  virtual int NumOutputPorts() const = 0;
  virtual ChannelLayout InputLayout(int port) const = 0;
  virtual ChannelLayout OutputLayout(int port) const = 0;

  /** Optional short name of a port for editors ("A", "L", "in"); empty when
   *  the port order is self-explanatory. */
  virtual std::string_view InputPortName(int /*port*/) const { return {}; }
  virtual std::string_view OutputPortName(int /*port*/) const { return {}; }

  /**
   * Parameters this type declares, in NodeDesc::parameters order. The graph
   * owns the values and hands them to the node through SetParameterValues().
   */
  virtual std::vector<ParameterDesc> GetParameterDescs() const { return {}; }

  /**
   * Binds this node's graph-owned parameter values. The graph calls it before
   * Prepare(), and the pointer stays valid for the node's lifetime; read it in
   * Prepare() (latency, allocation) and at the start of each Process block.
   */
  virtual void SetParameterValues(const std::atomic<double>* /*values*/) {}

  /**
   * Writable view of the same range, for parameters flagged
   * ParameterFlags::Output (a meter publishes its level here). A processor may
   * only write entries it declared as Output; everything else stays input.
   */
  virtual void SetOutputParameterValues(std::atomic<double>* /*values*/) {}

  /** Allocate and size everything for the setup. Off the audio thread. */
  virtual void Prepare(const ProcessSetup& setup) = 0;

  /** Clear tails and detector state without reallocating. */
  virtual void Reset() = 0;

  /** Latency added by this processor, in samples, after Prepare(). */
  virtual int LatencySamples() const { return 0; }

  /**
   * Shortest delay, in samples, between any input and any output for the
   * current parameter values (0 when audio can pass through immediately).
   * A non-zero value means the processor can break a feedback cycle.
   *
   * This must be a guarantee, not an estimate: every input-to-output path is
   * delayed by at least this many samples. A filter with internal state does
   * not qualify (it still has a direct path); a pure delay does.
   */
  virtual int FeedbackBreakSamples() const { return 0; }

  /**
   * Audio thread. inputs and outputs hold NumInputPorts() and NumOutputPorts()
   * blocks in port order, each with context.numFrames frames.
   */
  virtual void Process(const ProcessContext& context, AudioBlock* const* inputs,
                       AudioBlock* const* outputs) = 0;
};
} // namespace galah
