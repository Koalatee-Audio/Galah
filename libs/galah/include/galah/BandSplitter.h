#pragma once

#include "galah/Graph.h"
#include "galah/ProcessorRegistry.h"

namespace galah
{
/** Crossover settings shared by the band composites. */
struct BandSplitterSettings
{
  /** 0 = no split, 1 = low/mid, 2 = low/mid/high. */
  int splitMode = 2;
  /** 0 = BW2, 1 = LR2, 2 = LR4. */
  int alignment = 2;
  double lowHz = 250.0;
  double highHz = 2500.0;
};

/** Registry with the processors the band composites are assembled from. */
ProcessorRegistry MakeBandSplitterRegistry();

/**
 * Band-split composite: one input and one output per band, assembled from
 * SvfProcessor and GainProcessor nodes.
 *
 * BW2/LR2 invert the high-pass side so the bands sum flat; LR4 cascades two
 * filter stages per edge instead. Unused bands output silence.
 */
GraphDesc MakeBandSplitterGraph(const BandSplitterSettings& settings, double sampleRate);

/**
 * One band's post filter, re-applying its split response after a model:
 * one input, one output. Includes the crossover compensation bells.
 */
GraphDesc MakeBandPostFilterGraph(int band, const BandSplitterSettings& settings, double sampleRate);
} // namespace galah
