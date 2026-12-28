#pragma once

#include <atomic>
#include <string_view>
#include <vector>

#include "galah/Processor.h"
#include "galah/Smoothing.h"

namespace galah
{
/**
 * Shared gain implementation: scales a signal of the given layout by a
 * smoothed amplitude. Subclasses own the parameter unit and turn the stored
 * value into a linear amplitude.
 */
class GainProcessorBase : public Processor
{
public:
  explicit GainProcessorBase(ChannelLayout layout);

  int NumInputPorts() const override { return 1; }
  int NumOutputPorts() const override { return 1; }
  ChannelLayout InputLayout(int /*port*/) const override { return mLayout; }
  ChannelLayout OutputLayout(int /*port*/) const override { return mLayout; }
  bool IsLayoutFlexible() const override { return true; }
  void SetChannelLayout(ChannelLayout layout) override { mLayout = layout; }

  void SetParameterValues(const std::atomic<double>* values) override { mParameters = values; }

  void Prepare(const ProcessSetup& setup) override;
  void Reset() override;
  void Process(const ProcessContext& context, AudioBlock* const* inputs,
               AudioBlock* const* outputs) override;

protected:
  /** Stored parameter value to linear amplitude (unit-specific). */
  virtual double ToAmplitude(double value) const = 0;

  ChannelLayout mLayout;

private:
  LinearSmoother mSmoother;
  const std::atomic<double>* mParameters = nullptr;
};

/**
 * Linear amplitude gain: 1 is a copy, -1 a polarity inversion and 0 silence.
 * Displayed as a percentage so it cannot be mistaken for decibels.
 */
class LinearGainProcessor final : public GainProcessorBase
{
public:
  using GainProcessorBase::GainProcessorBase;

  std::string_view TypeId() const override { return "gain"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  double ToAmplitude(double value) const override { return value; }
};

/** Gain in decibels: 0 dB is a copy, -6 dB roughly halves it. */
class DecibelGainProcessor final : public GainProcessorBase
{
public:
  using GainProcessorBase::GainProcessorBase;

  std::string_view TypeId() const override { return "gain_db"; }
  std::vector<ParameterDesc> GetParameterDescs() const override;

protected:
  double ToAmplitude(double value) const override;
};
} // namespace galah
