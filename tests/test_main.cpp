#include "galah/Version.h"

#ifdef GALAH_TESTS_HAVE_UI
#include "galahui/Version.h"
#endif

#include "test_harness.h"

void RunProcessorChecks();

int main()
{
  CHECK(!galah::VersionString().empty());

#ifdef GALAH_TESTS_HAVE_UI
  CHECK(!galah::ui::VersionString().empty());
#endif

  RunProcessorChecks();

  return test::Summary();
}
