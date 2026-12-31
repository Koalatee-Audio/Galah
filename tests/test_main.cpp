#include "galah/Version.h"

#include "test_harness.h"

void RunBandSplitterChecks();
void RunBiasChecks();
void RunChainChecks();
void RunDcBlockerChecks();
void RunDelayChecks();
void RunEchoChecks();
void RunGainChecks();
void RunGraphCalibrationChecks();
void RunGraphChecks();
void RunGraphHandoffChecks();
void RunGraphJsonChecks();
void RunGraphRunnerChecks();
void RunGraphStateChecks();
void RunLevelCalibrationChecks();
void RunLevelNodeChecks();
void RunLogicChecks();
void RunMeterChecks();
void RunMixerChecks();
void RunModulationChecks();
void RunNewProcessorChecks();
void RunNodeEnabledChecks();
void RunParameterChecks();
void RunPitchChecks();
void RunPitchShiftChecks();
void RunProcessorChecks();
void RunProductChecks();
void RunRoutingChecks();

#ifdef GALAH_TESTS_HAVE_GALAHHOST
void RunProductPresetsChecks();
void RunProductRuntimeChecks();
void RunProductSettingsChecks();
void RunRecipeChecks();
void RunProductStateChecks();
void RunStudioProjectChecks();
void RunTapTempoChecks();
void RunUiSpecChecks();
#endif

void RunStereoChecks();
void RunStructuralSwitchChecks();
void RunSwitchChecks();
void RunSvfChecks();
void RunSynthesisChecks();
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
  RunGraphCalibrationChecks();
  RunGraphChecks();
  RunGraphHandoffChecks();
  RunGraphJsonChecks();
  RunGraphRunnerChecks();
  RunGraphStateChecks();
  RunLevelCalibrationChecks();
  RunLevelNodeChecks();
  RunLogicChecks();
  RunMeterChecks();
  RunMixerChecks();
  RunModulationChecks();
  RunNewProcessorChecks();
  RunNodeEnabledChecks();
  RunParameterChecks();
  RunPitchChecks();
  RunPitchShiftChecks();
  RunProcessorChecks();
  RunProductChecks();
  RunRoutingChecks();

#ifdef GALAH_TESTS_HAVE_GALAHHOST
  RunProductPresetsChecks();
  RunProductRuntimeChecks();
  RunProductSettingsChecks();
  RunProductStateChecks();
  RunRecipeChecks();
  RunStudioProjectChecks();
  RunTapTempoChecks();
  RunUiSpecChecks();
#endif

  RunStereoChecks();
  RunStructuralSwitchChecks();
  RunSwitchChecks();
  RunSvfChecks();
  RunSynthesisChecks();
  RunWaveshaperChecks();

#ifdef GALAH_TESTS_HAVE_NAM
  RunBandPathChecks();
  RunNamChecks();
#endif

  return test::Summary();
}
