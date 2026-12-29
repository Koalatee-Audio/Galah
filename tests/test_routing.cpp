#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

#include "galah/Gain.h"
#include "galah/Mixer.h"
#include "galah/ProcessorRegistry.h"
#include "galah/Routing.h"
#include "galah/RuntimeGraph.h"
#include "test_harness.h"

namespace
{
void FillStore(const galah::Processor& processor, const std::vector<double>& values,
                galah::ParameterStore& store)
{
  const std::vector<galah::ParameterDesc> descs = processor.GetParameterDescs();
  store.Resize(static_cast<int>(descs.size()));

  for (int index = 0; index < static_cast<int>(descs.size()); ++index)
  {
    store.Set(index, index < static_cast<int>(values.size())
                       ? values[static_cast<std::size_t>(index)]
                       : descs[static_cast<std::size_t>(index)].defaultValue);
  }
}

bool HasLayoutError(const galah::CompileResult& result)
{
  for (const galah::GraphError& error : result.errors)
  {
    if (error.code == galah::GraphErrorCode::LayoutMismatch)
      return true;
  }

  return false;
}

void ProcessSplit(galah::StereoSplitProcessor& split, const std::vector<double>& leftIn,
                   const std::vector<double>& rightIn, std::vector<double>& leftOut,
                   std::vector<double>& rightOut)
{
  const int frames = static_cast<int>(leftIn.size());
  std::vector<double> left = leftIn;
  std::vector<double> right = rightIn;
  leftOut.assign(left.size(), 0.0);
  rightOut.assign(right.size(), 0.0);
  double* inChannels[2] = {left.data(), right.data()};
  double* outLeftChannels[1] = {leftOut.data()};
  double* outRightChannels[1] = {rightOut.data()};
  galah::AudioBlock inBlock{inChannels, 2, frames};
  galah::AudioBlock outLeftBlock{outLeftChannels, 1, frames};
  galah::AudioBlock outRightBlock{outRightChannels, 1, frames};
  galah::AudioBlock* inputs[1] = {&inBlock};
  galah::AudioBlock* outputs[2] = {&outLeftBlock, &outRightBlock};
  split.Prepare({48000.0, frames});
  split.Process(galah::ProcessContext{frames}, inputs, outputs);
}

struct StereoResult
{
  std::vector<double> left;
  std::vector<double> right;
};

StereoResult ProcessPan(double pan, const std::vector<double>& input)
{
  galah::PanProcessor processor;
  galah::ParameterStore store;
  FillStore(processor, {pan}, store);
  processor.SetParameterValues(store.Data(0));
  const int frames = static_cast<int>(input.size());
  processor.Prepare({48000.0, frames});
  std::vector<double> in = input;
  StereoResult result{std::vector<double>(input.size(), 0.0),
                       std::vector<double>(input.size(), 0.0)};
  double* inChannels[1] = {in.data()};
  double* outChannels[2] = {result.left.data(), result.right.data()};
  galah::AudioBlock inBlock{inChannels, 1, frames};
  galah::AudioBlock outBlock{outChannels, 2, frames};
  galah::AudioBlock* inputs[1] = {&inBlock};
  galah::AudioBlock* outputs[1] = {&outBlock};
  processor.Process(galah::ProcessContext{frames}, inputs, outputs);
  return result;
}
} // namespace

void RunRoutingChecks()
{
  // Fixed port/layout declarations and names.
  {
    galah::StereoSplitProcessor split;
    CHECK_EQ(split.TypeId(), "stereo_split");
    CHECK_EQ(split.NumInputPorts(), 1);
    CHECK_EQ(split.NumOutputPorts(), 2);
    CHECK(split.InputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(split.OutputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(split.OutputLayout(1) == galah::ChannelLayout::Mono);
    CHECK(!split.IsLayoutFlexible());
    CHECK_EQ(split.OutputPortName(0), "L");
    CHECK_EQ(split.OutputPortName(1), "R");
    CHECK(split.GetParameterDescs().empty());

    galah::StereoMergeProcessor merge;
    CHECK_EQ(merge.TypeId(), "stereo_merge");
    CHECK_EQ(merge.NumInputPorts(), 2);
    CHECK_EQ(merge.NumOutputPorts(), 1);
    CHECK(merge.InputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(merge.InputLayout(1) == galah::ChannelLayout::Mono);
    CHECK(merge.OutputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(!merge.IsLayoutFlexible());
    CHECK_EQ(merge.InputPortName(0), "L");
    CHECK_EQ(merge.InputPortName(1), "R");
    CHECK(merge.GetParameterDescs().empty());

    galah::PanProcessor pan;
    CHECK_EQ(pan.TypeId(), "pan");
    CHECK_EQ(pan.NumInputPorts(), 1);
    CHECK_EQ(pan.NumOutputPorts(), 1);
    CHECK(pan.InputLayout(0) == galah::ChannelLayout::Mono);
    CHECK(pan.OutputLayout(0) == galah::ChannelLayout::Stereo);
    CHECK(!pan.IsLayoutFlexible());
    const std::vector<galah::ParameterDesc> descs = pan.GetParameterDescs();
    CHECK_EQ(descs.size(), 1u);
    CHECK_EQ(descs[0].id, "pan");
    CHECK_EQ(descs[0].name, "Pan");
    CHECK_EQ(descs[0].minValue, -1.0);
    CHECK_EQ(descs[0].maxValue, 1.0);
    CHECK_EQ(descs[0].defaultValue, 0.0);
    CHECK(!descs[0].description.empty());
  }

  // Split and merge keep left and right completely independent.
  {
    const std::vector<double> left = {1.0, 2.0, 3.0, 4.0};
    const std::vector<double> right = {-1.0, -2.0, -3.0, -4.0};
    galah::StereoSplitProcessor split;
    std::vector<double> outLeft;
    std::vector<double> outRight;
    ProcessSplit(split, left, right, outLeft, outRight);

    for (std::size_t index = 0; index < left.size(); ++index)
    {
      CHECK_EQ(outLeft[index], left[index]);
      CHECK_EQ(outRight[index], right[index]);
    }

    std::vector<double> mergeLeft = left;
    std::vector<double> mergeRight = right;
    std::vector<double> mergedLeft(left.size(), 0.0);
    std::vector<double> mergedRight(left.size(), 0.0);
    double* inLeftChannels[1] = {mergeLeft.data()};
    double* inRightChannels[1] = {mergeRight.data()};
    double* outChannels[2] = {mergedLeft.data(), mergedRight.data()};
    galah::AudioBlock inLeftBlock{inLeftChannels, 1, 4};
    galah::AudioBlock inRightBlock{inRightChannels, 1, 4};
    galah::AudioBlock outBlock{outChannels, 2, 4};
    galah::AudioBlock* inputs[2] = {&inLeftBlock, &inRightBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    galah::StereoMergeProcessor merge;
    merge.Prepare({48000.0, 4});
    merge.Process(galah::ProcessContext{4}, inputs, outputs);

    for (std::size_t index = 0; index < left.size(); ++index)
    {
      CHECK_EQ(mergedLeft[index], left[index]);
      CHECK_EQ(mergedRight[index], right[index]);
    }
  }

  // Equal-power pan law: hard left/right, centre -3 dB, constant power.
  {
    const std::vector<double> signal = {1.0, 1.0};
    const StereoResult left = ProcessPan(-1.0, signal);
    CHECK_NEAR(left.left[0], 1.0, 1e-12);
    CHECK_NEAR(left.right[0], 0.0, 1e-12);

    const StereoResult right = ProcessPan(1.0, signal);
    CHECK_NEAR(right.left[0], 0.0, 1e-12);
    CHECK_NEAR(right.right[0], 1.0, 1e-12);

    const StereoResult centre = ProcessPan(0.0, signal);
    CHECK_NEAR(centre.left[0], std::sqrt(0.5), 1e-12);
    CHECK_NEAR(centre.right[0], std::sqrt(0.5), 1e-12);
    CHECK_NEAR(centre.left[0] * centre.left[0] + centre.right[0] * centre.right[0], 1.0,
               1e-12);

    for (const double pan : {-0.75, -0.2, 0.37, 0.8})
    {
      const StereoResult offCentre = ProcessPan(pan, {2.0});
      CHECK(offCentre.left[0] > 0.0 && offCentre.right[0] > 0.0);
      CHECK_NEAR(offCentre.left[0] * offCentre.left[0] +
                   offCentre.right[0] * offCentre.right[0],
                 4.0, 1e-12);
    }

    // Live pan moves ramp over 10 ms (480 samples at 48 kHz) instead of
    // clicking to the new position.
    galah::PanProcessor pan;
    galah::ParameterStore store;
    FillStore(pan, {-1.0}, store);
    pan.SetParameterValues(store.Data(0));
    pan.Prepare({48000.0, 600});
    store.Set(0, 1.0);
    std::vector<double> in(600, 1.0);
    std::vector<double> outLeft(600, 0.0);
    std::vector<double> outRight(600, 0.0);
    double* inChannels[1] = {in.data()};
    double* outChannels[2] = {outLeft.data(), outRight.data()};
    galah::AudioBlock inBlock{inChannels, 1, 600};
    galah::AudioBlock outBlock{outChannels, 2, 600};
    galah::AudioBlock* inputs[1] = {&inBlock};
    galah::AudioBlock* outputs[1] = {&outBlock};
    pan.Process(galah::ProcessContext{600}, inputs, outputs);
    CHECK(outLeft[0] > 0.999);
    CHECK(outRight[0] < 0.01);
    CHECK_NEAR(outLeft[239], std::sqrt(0.5), 0.01);
    CHECK_NEAR(outRight[239], std::sqrt(0.5), 0.01);
    CHECK_NEAR(outLeft[479], 0.0, 1e-12);
    CHECK_NEAR(outRight[479], 1.0, 1e-12);
    CHECK_NEAR(outLeft[599], 0.0, 1e-12);
    CHECK_NEAR(outRight[599], 1.0, 1e-12);
  }

  // Graph wiring: stereo_split -> independent mono gains -> stereo_merge.
  {
    galah::ProcessorRegistry registry;
    registry.Register("gain", [](const galah::NodeDesc&)
                      {
                        return std::make_unique<galah::LinearGainProcessor>(
                          galah::ChannelLayout::Mono);
                      });
    registry.Register("stereo_split", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::StereoSplitProcessor>(); });
    registry.Register("stereo_merge", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::StereoMergeProcessor>(); });

    galah::GraphDesc desc;
    desc.nodes = {{.typeId = "stereo_split"},
                  {.typeId = "gain", .parameters = {{"gain", 0.5}}},
                  {.typeId = "gain", .parameters = {{"gain", 2.0}}},
                  {.typeId = "stereo_merge"}};
    desc.wires = {{0, 0, 1, 0}, {0, 1, 2, 0}, {1, 0, 3, 0}, {2, 0, 3, 1}};
    desc.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    desc.outputs = {{3, 0}};
    galah::CompileResult compiled = galah::Compile(desc, registry);
    CHECK(compiled.Succeeded());

    if (compiled.graph)
    {
      compiled.graph->Prepare({48000.0, 2});
      CHECK(compiled.graph->InputLayout(0) == galah::ChannelLayout::Stereo);
      CHECK(compiled.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);

      std::vector<double> inLeft = {2.0, 4.0};
      std::vector<double> inRight = {3.0, -1.0};
      std::vector<double> outLeft(2, 0.0);
      std::vector<double> outRight(2, 0.0);
      double* inChannels[2] = {inLeft.data(), inRight.data()};
      double* outChannels[2] = {outLeft.data(), outRight.data()};
      galah::AudioBlock inBlock{inChannels, 2, 2};
      galah::AudioBlock outBlock{outChannels, 2, 2};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      compiled.graph->Process(galah::ProcessContext{2}, inputs, outputs);
      CHECK_NEAR(outLeft[0], 1.0, 1e-12);
      CHECK_NEAR(outLeft[1], 2.0, 1e-12);
      CHECK_NEAR(outRight[0], 6.0, 1e-12);
      CHECK_NEAR(outRight[1], -2.0, 1e-12);
    }
  }

  // Fixed-layout nodes reject mismatched sources with a layout error.
  {
    galah::ProcessorRegistry registry;
    registry.Register("stereo_split", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::StereoSplitProcessor>(); });
    registry.Register("stereo_merge", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::StereoMergeProcessor>(); });
    registry.Register("pan", [](const galah::NodeDesc&)
                      { return std::make_unique<galah::PanProcessor>(); });

    // Mono source into a fixed stereo input.
    galah::GraphDesc splitBad;
    splitBad.nodes = {{.typeId = "stereo_split"}};
    splitBad.inputs = {{0, 0, galah::ChannelLayout::Mono}};
    splitBad.outputs = {{0, 0}};
    CHECK(!galah::Compile(splitBad, registry).Succeeded());
    CHECK(HasLayoutError(galah::Compile(splitBad, registry)));

    // Stereo source into a fixed mono input.
    galah::GraphDesc mergeBad;
    mergeBad.nodes = {{.typeId = "stereo_merge"}};
    mergeBad.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    mergeBad.outputs = {{0, 0}};
    CHECK(HasLayoutError(galah::Compile(mergeBad, registry)));

    galah::GraphDesc panBad;
    panBad.nodes = {{.typeId = "pan"}};
    panBad.inputs = {{0, 0, galah::ChannelLayout::Stereo}};
    panBad.outputs = {{0, 0}};
    CHECK(HasLayoutError(galah::Compile(panBad, registry)));

    // Two mono inputs merge into one stereo output.
    galah::GraphDesc mergeOk;
    mergeOk.nodes = {{.typeId = "stereo_merge"}};
    mergeOk.inputs = {{0, 0, galah::ChannelLayout::Mono}, {0, 1, galah::ChannelLayout::Mono}};
    mergeOk.outputs = {{0, 0}};
    galah::CompileResult merged = galah::Compile(mergeOk, registry);
    CHECK(merged.Succeeded());

    if (merged.graph)
    {
      CHECK(merged.graph->InputLayout(0) == galah::ChannelLayout::Mono);
      CHECK(merged.graph->InputLayout(1) == galah::ChannelLayout::Mono);
      CHECK(merged.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);
    }

    // Pan widens a mono source to stereo.
    galah::GraphDesc panOk;
    panOk.nodes = {{.typeId = "pan"}};
    panOk.inputs = {{0, 0, galah::ChannelLayout::Mono}};
    panOk.outputs = {{0, 0}};
    galah::CompileResult panned = galah::Compile(panOk, registry);
    CHECK(panned.Succeeded());

    if (panned.graph)
    {
      panned.graph->Prepare({48000.0, 1});
      CHECK(panned.graph->OutputLayout(0) == galah::ChannelLayout::Stereo);

      double inputSample = 1.0;
      double outLeft = 0.0;
      double outRight = 0.0;
      double* inChannels[1] = {&inputSample};
      double* outChannels[2] = {&outLeft, &outRight};
      galah::AudioBlock inBlock{inChannels, 1, 1};
      galah::AudioBlock outBlock{outChannels, 2, 1};
      galah::AudioBlock* inputs[1] = {&inBlock};
      galah::AudioBlock* outputs[1] = {&outBlock};
      panned.graph->Process(galah::ProcessContext{1}, inputs, outputs);
      CHECK_NEAR(outLeft, std::sqrt(0.5), 1e-12);
      CHECK_NEAR(outRight, std::sqrt(0.5), 1e-12);
    }
  }
}
