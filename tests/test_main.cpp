#include "galah/Version.h"

#ifdef GALAH_TESTS_HAVE_UI
#include "galahui/Version.h"
#endif

#include "test_harness.h"

void RunBandSplitterChecks();
void RunGraphChecks();
void RunGraphRunnerChecks();
void RunProcessorChecks();

#ifdef GALAH_TESTS_HAVE_NAM
void RunNamChecks();
#endif

int main()
{
  CHECK(!galah::VersionString().empty());

#ifdef GALAH_TESTS_HAVE_UI
  CHECK(!galah::ui::VersionString().empty());
#endif

  RunBandSplitterChecks();
  RunGraphChecks();
  RunGraphRunnerChecks();
  RunProcessorChecks();

#ifdef GALAH_TESTS_HAVE_NAM
  RunNamChecks();
#endif

  return test::Summary();
}
