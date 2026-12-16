#include "galah/Version.h"

#ifdef GALAH_TESTS_HAVE_UI
#include "galahui/Version.h"
#endif

#include "test_harness.h"

void RunGraphChecks();
void RunGraphRunnerChecks();
void RunProcessorChecks();

int main()
{
  CHECK(!galah::VersionString().empty());

#ifdef GALAH_TESTS_HAVE_UI
  CHECK(!galah::ui::VersionString().empty());
#endif

  RunGraphChecks();
  RunGraphRunnerChecks();
  RunProcessorChecks();

  return test::Summary();
}
