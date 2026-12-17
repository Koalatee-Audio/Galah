#pragma once

#include <memory>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/RuntimeGraph.h"

const int kNumPresets = 1;

enum EParams
{
  kOutputGain = 0,
  kNumParams
};

using namespace iplug;
using namespace igraphics;

/**
 * Smallest useful Galah product: input -> NAM model -> IR -> gain -> output,
 * one graph per channel, with an iPlug2 editor on top.
 */
class SimpleAmp final : public Plugin
{
public:
  SimpleAmp(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  void OnParamChange(int paramIdx) override;

private:
  void ApplyGain();

  std::unique_ptr<galah::RuntimeGraph> mGraph;
  int mGainParameter = -1;
  // iPlug's sample type depends on the format (float for WASM DSP), while
  // galah::Sample is double: the example converts through these.
  std::vector<double> mInputScratch;
  std::vector<double> mOutputScratch;
};
