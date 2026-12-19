#include "galah/Version.h"

#ifdef GALAH_TESTS_HAVE_IPLUG
#include "galahiplug/Version.h"
#endif

#include "test_harness.h"

void RunBandSplitterChecks();
void RunChainChecks();
void RunDelayChecks();
void RunGraphChecks();
void RunGraphHandoffChecks();
void RunGraphJsonChecks();
void RunGraphRunnerChecks();
void RunGraphStateChecks();
void RunMixerChecks();
void RunParameterChecks();
void RunProcessorChecks();

#ifdef GALAH_TESTS_HAVE_NAM
void RunBandPathChecks();
void RunNamChecks();
#endif

int main()
{
  CHECK(!galah::VersionString().empty());

#ifdef GALAH_TESTS_HAVE_IPLUG
  CHECK(!galah::iplug::VersionString().empty());
#endif

  RunBandSplitterChecks();
  RunChainChecks();
  RunDelayChecks();
  RunGraphChecks();
  RunGraphHandoffChecks();
  RunGraphJsonChecks();
  RunGraphRunnerChecks();
  RunGraphStateChecks();
  RunMixerChecks();
  RunParameterChecks();
  RunProcessorChecks();

#ifdef GALAH_TESTS_HAVE_NAM
  RunBandPathChecks();
  RunNamChecks();
#endif

  return test::Summary();
}
