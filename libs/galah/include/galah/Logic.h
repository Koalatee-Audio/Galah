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
 * A plain value node: its `value` parameter is the source.
 * Expose that parameter to the host/UI (an exposed parameter node in the lab)
 * and wire it to any parameter or logic input with a control wire. Mapping to
 * another range is an explicit `scale_offset` or `math` node.
 */
class ValueNode final : public LogicNodeBase
{
public:
  std::string_view TypeId() const override { return "value"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;
  // Nothing to compute: the value parameter is written by the host/UI.
  bool HasControlProcessing() const override { return false; }
  bool ProcessControl(const ProcessContext& /*context*/) override { return false; }

protected:
  void Evaluate(const ProcessContext& /*context*/) override {}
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
} // namespace galah
