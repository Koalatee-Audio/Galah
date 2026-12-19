#pragma once

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "IPlug_include_in_plug_hdr.h"

#include "galah/GraphHandoff.h"
#include "galah/RuntimeGraph.h"

#include "GraphDocument.h"
#include "NodeCatalog.h"

const int kNumPresets = 1;

enum EParams
{
  kOutputGain = 0,
  kNumParams
};

using namespace iplug;
using namespace igraphics;

/**
 * GalahLab: a standalone (and Wasm) tool for designing and prototyping Galah
 * graphs with a live editor. The editor owns a GraphDocument; structural
 * edits rebuild the runtime graph on the UI thread and hand it to the audio
 * thread through GraphHandoff, while parameter edits write straight into the
 * graph-owned store.
 */
class GalahLab final : public Plugin
{
public:
  GalahLab(const InstanceInfo& info);

#if IPLUG_DSP
  void ProcessBlock(sample** inputs, sample** outputs, int nFrames) override;
  void OnReset() override;
#endif

  void OnIdle() override;
  void OnParamChange(int paramIdx) override;

private:
  void ApplyOutputGain();
  void AddNode(const std::string& typeId);
  void SaveDocument();
  void LoadDocument();
  void RequestFileForNode(std::uint64_t nodeId, const std::string& stateKey,
                          const std::string& extension);
  void RebuildGraph();
  void ApplyParameterToGraph(std::uint64_t nodeId, const std::string& parameterId, double value);
  void RefreshCanvas();
  void RefreshStatus();

  galah::lab::GraphDocument mDocument;
  std::unique_ptr<galah::lab::NodeCatalog> mCatalog;
  galah::GraphHandoff mHandoff;
  galah::RuntimeGraph* mActiveGraph = nullptr; // Owned by mHandoff.
  std::vector<galah::ParameterInfo> mParameters;
  std::string mStatus;
  std::atomic<bool> mGraphDirty{false};
  std::atomic<double> mSampleRate{0.0};
  std::atomic<double> mOutputGain{1.0};
  // iPlug's sample type depends on the format, while galah::Sample is double.
  std::vector<double> mInputScratch;
  std::vector<double> mOutputScratch;
};
