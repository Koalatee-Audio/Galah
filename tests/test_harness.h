#pragma once

// Minimal first-party test harness: no external dependency, MIT-compatible by
// construction. Usage:
//   CHECK(expression);
//   CHECK_EQ(actual, expected);
//   CHECK_NEAR(actual, expected, tolerance);
//   return test::Summary();

#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

namespace test
{
inline int gChecks = 0;
inline int gFailures = 0;

inline void Record(bool passed, std::string_view expression, const char* file, int line)
{
  ++gChecks;

  if (passed)
    return;

  ++gFailures;
  std::fprintf(stderr, "%s(%d): check failed: %s\n", file, line, std::string(expression).c_str());
}

inline int Summary()
{
  std::printf("%d checks, %d failures\n", gChecks, gFailures);

  if (gFailures == 0)
    std::printf("All checks passed\n");

  return gFailures == 0 ? 0 : 1;
}
} // namespace test

#define CHECK(expression) test::Record(static_cast<bool>(expression), #expression, __FILE__, __LINE__)
#define CHECK_EQ(actual, expected) test::Record((actual) == (expected), #actual " == " #expected, __FILE__, __LINE__)
#define CHECK_NEAR(actual, expected, tolerance) \
  test::Record(std::fabs((actual) - (expected)) <= (tolerance), #actual " ~= " #expected, __FILE__, __LINE__)
