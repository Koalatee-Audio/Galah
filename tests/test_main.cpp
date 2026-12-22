#include "galah/Version.h"

#include "test_harness.h"

void RunBandSplitterChecks();
void RunBiasChecks();
void RunChainChecks();
void RunDcBlockerChecks();
void RunDelayChecks();
void RunEchoChecks();
void RunGainChecks();
void RunGraphChecks();
void RunGraphHandoffChecks();
void RunGraphJsonChecks();
void RunGraphRunnerChecks();
void RunGraphStateChecks();
void RunMixerChecks();
void RunNodeEnabledChecks();
void RunParameterChecks();
void RunProcessorChecks();
void RunProductChecks();
void RunSwitchChecks();
void RunWaveshaperChecks();

#ifdef GALAH_TESTS_HAVE_NAM
void RunBandPathChecks();
void RunNamChecks();
#endif

int main()
{
  CHECK(!galah::VersionString().empty());

  RunBandSplitterChecks();
  RunBiasChecks();
  RunChainChecks();
  RunDcBlockerChecks();
  RunDelayChecks();
  RunEchoChecks();
  RunGainChecks();
  RunGraphChecks();
  RunGraphHandoffChecks();
  RunGraphJsonChecks();
  RunGraphRunnerChecks();
  RunGraphStateChecks();
  RunMixerChecks();
  RunNodeEnabledChecks();
  RunParameterChecks();
  RunProcessorChecks();
  RunProductChecks();
  RunSwitchChecks();
  RunWaveshaperChecks();

#ifdef GALAH_TESTS_HAVE_NAM
  RunBandPathChecks();
  RunNamChecks();
#endif

  return test::Summary();
}
