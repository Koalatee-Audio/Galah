#pragma once

#include "galah/Graph.h"
#include "galah/ProcessorRegistry.h"

namespace galah
{
/** Crossover settings shared by the band composites. No defaults: the caller
 * supplies the product's own policy. */
struct BandSplitterSettings
{
  /** 0 = no split, 1 = low/mid, 2 = low/mid/high. */
  int splitMode;
  /** 0 = BW2, 1 = LR2, 2 = LR4. */
  int alignment;
  double lowHz;
  double highHz;
};

/** Registry with the processors the band composites are assembled from. */
ProcessorRegistry MakeBandSplitterRegistry();

/**
 * Band-split composite: one input and one output per band, assembled from
 * SvfProcessor and LinearGainProcessor nodes.
 *
 * BW2/LR2 invert the high-pass side so the bands sum flat; LR4 cascades two
 * filter stages per edge instead. Unused bands output silence.
 */
GraphDesc MakeBandSplitterGraph(const BandSplitterSettings& settings);

/**
 * One band's post filter, re-applying its split response after a model:
 * one input, one output. Includes the crossover compensation bells.
 */
GraphDesc MakeBandPostFilterGraph(int band, const BandSplitterSettings& settings);
} // namespace galah
