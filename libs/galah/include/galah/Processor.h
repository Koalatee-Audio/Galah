#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "galah/AudioBlock.h"
#include "galah/Graph.h"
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
  /** Host tempo in BPM when known (0 when the host supplies none). Logic
   *  nodes such as tempo_sync read it during the control pass. */
  double tempoBpm = 0.0;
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

  /**
   * True when this processor runs mono or stereo and takes its layout from
   * the graph (Compile resolves it from the incoming wires and calls
   * SetChannelLayout() before port validation and Prepare()). False means the
   * port layouts are fixed by the type (downmix, upmix, stereo_split, ...).
   */
  virtual bool IsLayoutFlexible() const { return false; }

  /** Sets the resolved layout of a layout-flexible processor (ignored by
   *  fixed-layout processors). Called by Compile() before Prepare(). */
  virtual void SetChannelLayout(ChannelLayout /*layout*/) {}

  /**
   * Compile-time layout context for logic sources that report the containing
   * graph's external input layout (`is_mono`/`is_stereo`). Compile() calls
   * this on each node with the layout resolved from this graph's external
   * inputs; a graph with no external input defaults to mono. Nested
   * RuntimeGraph composites keep the layout they were compiled with and do
   * not forward a parent layout. Processors that do not query layout ignore
   * it.
   */
  virtual void SetGraphInputLayout(ChannelLayout /*layout*/) {}

  /**
   * Resolved layout of an output port once this processor's incoming layout
   * is known. Compile() uses this for wire validation, downstream layout
   * propagation, buffers and the graph's external outputs. Fixed-layout
   * processors keep their declared OutputLayout(); ordinary flexible
   * processors return inputLayout; processors whose output can widen (an IR
   * node fed by mono input with a stereo IR file) override it.
   */
  virtual ChannelLayout OutputLayoutForInput(int port, ChannelLayout inputLayout) const
  {
    return IsLayoutFlexible() ? inputLayout : OutputLayout(port);
  }

  /**
   * Optional block-rate control pass, run on the audio thread before the
   * audio graph each block for logic nodes (zero audio ports). A logic node
   * reads its input parameters from the graph store and writes its
   * ParameterFlags::Output parameters. Returns true when a RequiresPrepare
   * parameter changed, so the caller can schedule a graph rebuild.
   */
  virtual bool HasControlProcessing() const { return false; }
  virtual bool ProcessControl(const ProcessContext& /*context*/) { return false; }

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
   * True when this type has a runtime-selectable file slot with this name
   * (for example "file" on a NAM/IR loader). File wires target these slots.
   */
  virtual bool HasFileSlot(std::string_view /*slot*/) const { return false; }

  /**
   * True when this type has an exposed action slot with this name (for
   * example "calibrate" on a level_normalize node). Action wires target these
   * slots.
   */
  virtual bool HasActionSlot(std::string_view /*slot*/) const { return false; }

  /**
   * Compile-time validation of node references carried by parameter values
   * (for example a level_normalize node's `probe` id). Compile() calls it once
   * per node after the node's parameters pass domain validation; add
   * diagnostics to errors. The default validates nothing.
   */
  virtual void ValidateNodeReferences(const GraphDesc& /*graph*/, NodeId /*nodeId*/,
                                      std::vector<GraphError>& /*errors*/) const
  {
  }

  /**
   * Non-empty diagnostic from construction or loading, for example a model
   * file that failed to load and left the node silent. Off the audio thread.
   * Graph compilation keeps the diagnostic for callers that need to report
   * resource failures separately from the silent fallback.
   */
  std::string_view Diagnostic() const { return mDiagnostic; }
  void SetDiagnostic(std::string diagnostic) { mDiagnostic = std::move(diagnostic); }

  /**
   * Known audible tail after the input goes silent, in seconds (for example an
   * impulse response's length or a reverb's decay). Used to size calibration
   * probe renders; 0 when no tail is known. Safe off the audio thread.
   */
  virtual double TailSeconds() const { return 0.0; }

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
   * Optional structural hint for switches: returns true when this processor
   * selects among its output ports, filling activeOutputs with one flag per
   * output port. Output ports marked false are inactive: nodes reachable only
   * from them are not run, while their parameters stay in the namespace as
   * inactive. Returns false (and leaves activeOutputs untouched) when the
   * processor has no structural outputs.
   */
  virtual bool StructuralActiveOutputs(std::vector<bool>& /*activeOutputs*/) const
  {
    return false;
  }

  /**
   * Audio thread. inputs and outputs hold NumInputPorts() and NumOutputPorts()
   * blocks in port order, each with context.numFrames frames.
   */
  virtual void Process(const ProcessContext& context, AudioBlock* const* inputs,
                       AudioBlock* const* outputs) = 0;

private:
  std::string mDiagnostic;
};
} // namespace galah
