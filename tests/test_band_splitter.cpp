#include "galah/BandSplitter.h"
#include "galah/ProcessorRegistry.h"
#include "galah/RuntimeGraph.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "test_harness.h"

namespace
{
// Fixtures under tests/golden/ were rendered from Dropbear-Loader's old
// monolithic BandSplitter. Per the design principles they are an initial
// reference for required behaviour, not an authoritative golden: the band
// composites are expected to reproduce them exactly today, and a justified
// change may update them deliberately.

struct BandFixture
{
  int frames = 0;
  double sampleRate = 48000.0;
  int splitMode = 2;
  int alignment = 2;
  double lowHz = 250.0;
  double highHz = 2500.0;
  std::vector<double> input;
  std::vector<double> splitLow;
  std::vector<double> splitMid;
  std::vector<double> splitHigh;
  std::vector<double> postLow;
  std::vector<double> postMid;
  std::vector<double> postHigh;
};

bool LoadFixture(const std::string& path, BandFixture& fixture)
{
  std::ifstream stream(path);

  if (!stream)
  {
    std::fprintf(stderr, "cannot open fixture %s\n", path.c_str());
    return false;
  }

  std::string line;
  std::vector<double>* section = nullptr;
  int remaining = 0;

  while (std::getline(stream, line))
  {
    if (line.empty() || line[0] == '#')
      continue;

    if (section != nullptr && remaining > 0)
    {
      section->push_back(std::stod(line));
      --remaining;
      continue;
    }

    std::istringstream parts(line);
    std::string key;
    parts >> key;

    if (key == "version")
    {
      int version = 0;
      parts >> version;

      if (version != 1)
      {
        std::fprintf(stderr, "unsupported fixture version %d in %s\n", version, path.c_str());
        return false;
      }
    }
    else if (key == "sample_rate")
      parts >> fixture.sampleRate;
    else if (key == "frames")
      parts >> fixture.frames;
    else if (key == "split_mode")
      parts >> fixture.splitMode;
    else if (key == "alignment")
      parts >> fixture.alignment;
    else if (key == "low_hz")
      parts >> fixture.lowHz;
    else if (key == "high_hz")
      parts >> fixture.highHz;
    else if (key == "input")
    {
      section = &fixture.input;
      remaining = fixture.frames;
    }
    else if (key == "split_low")
    {
      section = &fixture.splitLow;
      remaining = fixture.frames;
    }
    else if (key == "split_mid")
    {
      section = &fixture.splitMid;
      remaining = fixture.frames;
    }
    else if (key == "split_high")
    {
      section = &fixture.splitHigh;
      remaining = fixture.frames;
    }
    else if (key == "post_low")
    {
      section = &fixture.postLow;
      remaining = fixture.frames;
    }
    else if (key == "post_mid")
    {
      section = &fixture.postMid;
      remaining = fixture.frames;
    }
    else if (key == "post_high")
    {
      section = &fixture.postHigh;
      remaining = fixture.frames;
    }
    else
    {
      std::fprintf(stderr, "unknown fixture key '%s' in %s\n", key.c_str(), path.c_str());
      return false;
    }
  }

  const std::vector<std::vector<double>*> sections = {&fixture.input,     &fixture.splitLow, &fixture.splitMid,
                                                     &fixture.splitHigh, &fixture.postLow,  &fixture.postMid,
                                                     &fixture.postHigh};

  if (fixture.frames <= 0)
    return false;

  for (const std::vector<double>* values : sections)
  {
    if (static_cast<int>(values->size()) != fixture.frames)
    {
      std::fprintf(stderr, "short section in %s\n", path.c_str());
      return false;
    }
  }

  return true;
}

/** Runs one mono block through a graph and returns every output port. */
std::vector<std::vector<double>> RunGraph(galah::RuntimeGraph& graph,
                                         const std::vector<double>& input)
{
  const int frames = static_cast<int>(input.size());
  std::vector<double> inputCopy = input;
  double* inputChannels[1] = {inputCopy.data()};
  galah::AudioBlock inputBlock{inputChannels, 1, frames};
  galah::AudioBlock* inputPointers[1] = {&inputBlock};

  const int outPorts = graph.NumOutputPorts();
  std::vector<std::vector<double>> outputData(static_cast<std::size_t>(outPorts),
                                             std::vector<double>(static_cast<std::size_t>(frames), 0.0));
  std::vector<double*> outputChannels(static_cast<std::size_t>(outPorts));
  std::vector<galah::AudioBlock> outputBlocks(static_cast<std::size_t>(outPorts));
  std::vector<galah::AudioBlock*> outputPointers(static_cast<std::size_t>(outPorts));

  for (int port = 0; port < outPorts; ++port)
  {
    outputChannels[static_cast<std::size_t>(port)] = outputData[static_cast<std::size_t>(port)].data();
    outputBlocks[static_cast<std::size_t>(port)] = {
      &outputChannels[static_cast<std::size_t>(port)], 1, frames};
    outputPointers[static_cast<std::size_t>(port)] = &outputBlocks[static_cast<std::size_t>(port)];
  }

  graph.Process(galah::ProcessContext{frames}, inputPointers, outputPointers.data());
  return outputData;
}

void CheckClose(const char* label, const std::vector<double>& actual,
                const std::vector<double>& expected)
{
  if (actual.size() != expected.size())
  {
    CHECK(false);
    return;
  }

  double maxDifference = 0.0;

  for (std::size_t index = 0; index < actual.size(); ++index)
    maxDifference = std::max(maxDifference, std::fabs(actual[index] - expected[index]));

  if (maxDifference != 0.0)
    std::fprintf(stderr, "  %s: max difference %.17g\n", label, maxDifference);

  CHECK_NEAR(maxDifference, 0.0, 1e-14);
}

void CheckFixture(const char* name)
{
  BandFixture fixture;

  if (!LoadFixture(std::string(GALAH_GOLDEN_DIR) + "/" + name, fixture))
  {
    CHECK(false);
    return;
  }

  const galah::BandSplitterSettings settings{fixture.splitMode, fixture.alignment, fixture.lowHz,
                                             fixture.highHz};
  const galah::ProcessorRegistry registry = galah::MakeBandSplitterRegistry();

  // The split is a composite of filter and gain nodes.
  const galah::CompileResult split =
    galah::Compile(galah::MakeBandSplitterGraph(settings, fixture.sampleRate), registry);
  CHECK(split.Succeeded());

  for (const galah::GraphError& error : split.errors)
    std::fprintf(stderr, "  compile error: %s\n", error.message.c_str());

  if (!split.graph)
    return;

  split.graph->Prepare({fixture.sampleRate, 512});
  const std::vector<std::vector<double>> bands = RunGraph(*split.graph, fixture.input);
  CHECK_EQ(bands.size(), 3u);

  const std::string prefix = std::string(name) + ": ";
  CheckClose((prefix + "split_low").c_str(), bands[0], fixture.splitLow);
  CheckClose((prefix + "split_mid").c_str(), bands[1], fixture.splitMid);
  CheckClose((prefix + "split_high").c_str(), bands[2], fixture.splitHigh);

  // Each band's post filter is its own composite.
  const std::vector<std::vector<double>> expected = {fixture.postLow, fixture.postMid, fixture.postHigh};
  const char* labels[3] = {"post_low", "post_mid", "post_high"};

  for (int band = 0; band < 3; ++band)
  {
    const galah::CompileResult post =
      galah::Compile(galah::MakeBandPostFilterGraph(band, settings, fixture.sampleRate), registry);
    CHECK(post.Succeeded());

    if (!post.graph)
      return;

    post.graph->Prepare({fixture.sampleRate, 512});
    const std::vector<std::vector<double>> outputs = RunGraph(*post.graph, bands[static_cast<std::size_t>(band)]);
    CheckClose((prefix + labels[band]).c_str(), outputs[0], expected[static_cast<std::size_t>(band)]);
  }
}
} // namespace

void RunBandSplitterChecks()
{
  CheckFixture("band_splitter_3way_lr4.golden");
  CheckFixture("band_splitter_2way_bw2.golden");
  CheckFixture("band_splitter_nosplit.golden");
}
