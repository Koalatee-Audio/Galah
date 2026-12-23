#pragma once

#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/Smoothing.h"

#include "galahiplug/Theme.h"
#include "galahost/ProductRuntime.h"

const int kNumPresets = 1;

using namespace iplug;
using namespace igraphics;

/**
 * Bin Chicken: the first Standard Line product. Its graph, exposed parameters
 * and editor all come from BinChicken.galahlab.json; this class only hosts
 * them in iPlug2.
 */
class BinChicken final : public Plugin
{
public:
  BinChicken(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  void OnIdle() override;
  void OnParamChange(int paramIdx) override;

  // Versioned product state: the graph document plus the host parameters.
  bool SerializeState(IByteChunk& chunk) const override;
  int UnserializeState(const IByteChunk& chunk, int startPos) override;
  void OnRestoreState() override;

private:
  galah::host::ProductRuntime mRuntime;
  // Tempo-synced targets, resolved in OnReset and written per block.
  galah::CalculationRuntime mCalculations;
  // Owned theme value: controls keep a reference to it for their lifetime.
  galah::iplug::Theme mTheme;
  // iPlug's sample type depends on the format, while galah::Sample is double.
  std::vector<double> mInputScratch;
  std::vector<double> mOutputScratch;
  // Bypass: the dry path is delayed by the graph's latency so switching does
  // not comb against the wet path; the mix is smoothed. The ring is sized for
  // the latency at reset (plus headroom): a rebuild only moves the read offset.
  std::vector<double> mDryRing;
  int mDryWrite = 0;
  galah::LinearSmoother mBypassSmoother;
};
