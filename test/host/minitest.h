#pragma once
// Tiny test runner: no dependencies, works with any C++17 compiler (clang on a Mac, g++ in CI).
#include <cstdio>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace mt {
struct Case { const char *name; std::function<void()> fn; };
inline std::vector<Case> &cases() { static std::vector<Case> c; return c; }
inline int &failures() { static int f = 0; return f; }
inline int &checks() { static int c = 0; return c; }
struct Reg { Reg(const char *n, std::function<void()> f) { cases().push_back({n, f}); } };
inline int runAll(const char *filter) {
  int failedCases = 0, ran = 0;
  for (auto &c : cases()) {
    if (filter && std::string(c.name).find(filter) == std::string::npos) continue;
    int before = failures();
    c.fn();
    ran++;
    bool ok = failures() == before;
    if (!ok) failedCases++;
    std::printf("%s  %s\n", ok ? "PASS" : "FAIL", c.name);
  }
  std::printf("\n%d tests, %d checks, %d failed\n", ran, checks(), failedCases);
  return failedCases ? 1 : 0;
}
}  // namespace mt

#define MT_CAT2(a, b) a##b
#define MT_CAT(a, b) MT_CAT2(a, b)
#define TEST(name) \
  static void MT_CAT(test_fn_, __LINE__)(); \
  static mt::Reg MT_CAT(test_reg_, __LINE__)(name, MT_CAT(test_fn_, __LINE__)); \
  static void MT_CAT(test_fn_, __LINE__)()

#define CHECK(cond) do { mt::checks()++; if (!(cond)) { mt::failures()++; \
  std::printf("    %s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_MSG(cond, ...) do { mt::checks()++; if (!(cond)) { mt::failures()++; \
  std::printf("    %s:%d: CHECK failed: %s -- ", __FILE__, __LINE__, #cond); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
#define CHECK_EQ(a, b) CHECK_MSG((a) == (b), "got %lld, expected %lld", (long long)(a), (long long)(b))
