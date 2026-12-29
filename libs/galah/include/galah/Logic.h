#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"

namespace galah
{
/**
 * Base for zero-audio-port logic nodes: a processor that runs only in the
 * graph's control pass, reading its input parameters and writing its
 * ParameterFlags::Output parameters. Disabling the node (or a structural
 * switch that turns it off) removes its writes so the graph behaves as if it
 * were bypassed.
 */
class LogicNodeBase : public Processor
{
public:
  int NumInputPorts() const override { return 0; }
  int NumOutputPorts() const override { return 0; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }

  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }
  void SetOutputParameterValues(std::atomic<double>* values) override { mOutputs = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override {}
  void Process(const ProcessContext& /*context*/, AudioBlock* const* /*inputs*/,
               AudioBlock* const* /*outputs*/) override
  {
  }

  bool HasControlProcessing() const override { return true; }
  bool ProcessControl(const ProcessContext& context) override;

protected:
  virtual void Evaluate(const ProcessContext& context) = 0;
  void WriteOutput(int index, double value)
  {
    if (mOutputs != nullptr)
      mOutputs[index].store(value, std::memory_order_relaxed);
  }

  const std::atomic<double>* mParameters = nullptr;
  std::atomic<double>* mOutputs = nullptr;
  double mSampleRate = 0.0;
};

/**
 * A plain internal value node: its `value` parameter is a number that can be
 * wired to parameters or other logic. It is never exposed to a host or UI;
 * add an `exposed_value` node when a value must be exposed.
 */
class ValueNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "value"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;
  // Nothing to compute: the value parameter is written by the UI or wired in.
  bool HasControlProcessing() const override { return false; }
  bool ProcessControl(const ProcessContext& /*context*/) override { return false; }

protected:
  void Evaluate(const ProcessContext& /*context*/) override {}
};

/**
 * An explicit exposed input value: behaves like `value` but its NodeDesc
 * carries the inline ExposureConfig that names the host/UI parameter. Deleting
 * the node removes the exposure.
 */
class ExposedValueNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "exposed_value"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;
  // Nothing to compute: the value parameter is written by the host/UI.
  bool HasControlProcessing() const override { return false; }
  bool ProcessControl(const ProcessContext& /*context*/) override { return false; }

protected:
  void Evaluate(const ProcessContext& /*context*/) override {}
};

/**
 * An explicit exposed display output: a zero-audio-port node whose `value`
 * parameter is driven by a control wire (for example a meter level) and read
 * by the product UI through the node's ExposureConfig. It is display-only and
 * never registered as a host parameter.
 */
class ExposedOutputNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "exposed_output"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;
  // Nothing to compute: the control wire writes the value parameter.
  bool HasControlProcessing() const override { return false; }
  bool ProcessControl(const ProcessContext& /*context*/) override { return false; }

protected:
  void Evaluate(const ProcessContext& /*context*/) override {}
};

/**
 * An explicit exposed file: a zero-audio-port marker whose inline
 * FileExposureConfig names a product-UI file selector. A file wire from this
 * node chooses which loader node's file slot it drives. Deleting the node
 * removes the exposure.
 */
class ExposedFileNode final : public Processor
{
public:
  std::string_view TypeId() const override { return "exposed_file"; }
  int NumInputPorts() const override { return 0; }
  int NumOutputPorts() const override { return 0; }
  ChannelLayout InputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  ChannelLayout OutputLayout(int /*port*/) const override { return ChannelLayout::Mono; }
  void Prepare(const ProcessSetup& /*setup*/) override {}
  void Reset() override {}
  void Process(const ProcessContext& /*context*/, AudioBlock* const* /*inputs*/,
               AudioBlock* const* /*outputs*/) override
  {
  }
};

/** Linear map: out = offset + scale * input. */
class ScaleOffsetNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "scale_offset"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  void Evaluate(const ProcessContext& context) override;
};

/** Two-input math: add, subtract, multiply or divide. */
class MathNode final : public LogicNodeBase
{
public:
  enum class Operation : int
  {
    Add = 0,
    Subtract = 1,
    Multiply = 2,
    Divide = 3
  };

  std::string_view TypeId() const override { return "math"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  void Evaluate(const ProcessContext& context) override;
};

/** Clamps a value between a low and high limit. */
class ClampNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "clamp"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  void Evaluate(const ProcessContext& context) override;
};

/** Turns a note division into milliseconds using the host tempo. */
class TempoSyncNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "tempo_sync"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

  /** Note divisions, as fractions of a whole note, indexed by the stepped
   *  `division` parameter. Shared with editors and tests. */
  static std::vector<std::string> DivisionLabels();
  static std::vector<double> DivisionFractions();

protected:
  void Evaluate(const ProcessContext& context) override;
};

/** Converts a value between percent/linear/dB/Hz/kHz/samples/ms. */
class UnitConversionNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "unit_conversion"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

  static std::vector<std::string> UnitLabels();

protected:
  void Evaluate(const ProcessContext& context) override;
};

/** Chooses A or B by the stepped `select` value. */
class SelectNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "select"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  void Evaluate(const ProcessContext& context) override;
};

/**
 * Layout source: `out` is 1 when the containing graph's external input layout
 * is mono and 0 when it is stereo. `Compile` delivers that layout through
 * SetGraphInputLayout(); a composite subgraph reports the input layout it was
 * compiled with.
 */
class IsMonoNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "is_mono"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetGraphInputLayout(ChannelLayout layout) override { mGraphInputLayout = layout; }

protected:
  void Evaluate(const ProcessContext& context) override;

private:
  ChannelLayout mGraphInputLayout = ChannelLayout::Mono;
};

/**
 * Layout source: `out` is 1 when the containing graph's external input layout
 * is stereo and 0 when it is mono. Mutually exclusive with `is_mono`.
 */
class IsStereoNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "is_stereo"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;
  void SetGraphInputLayout(ChannelLayout layout) override { mGraphInputLayout = layout; }

protected:
  void Evaluate(const ProcessContext& context) override;

private:
  ChannelLayout mGraphInputLayout = ChannelLayout::Mono;
};
} // namespace galah
