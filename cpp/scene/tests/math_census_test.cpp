// The math census (the plan's D12): every math symbol the new path imports (pld-scene, which links
// pld_scene and what it links of this repository: pld_eval, pld_curve, pld_ir) is in one of D12's
// two lists, or this test fails naming it. And the library's identity is a stable hash.
#include <gtest/gtest.h>

#include <algorithm>
#include <cstdio>
#include <set>
#include <string>

#include "palladion/scene/math_identity.h"

namespace palladion::scene {
namespace {

/// Every function <math.h> declares (C23, in double, float and long double), and the platforms'
/// internal entries a compiler may call in their place: what counts as a math symbol here.
std::set<std::string> math_names() {
  const char* base[] = {
      "acos", "asin", "atan", "atan2", "cos", "sin", "tan", "acosh", "asinh", "atanh", "cosh", "sinh", "tanh",
      "exp", "exp2", "expm1", "frexp", "ilogb", "ldexp", "log", "log10", "log1p", "log2", "logb", "modf",
      "scalbn", "scalbln", "cbrt", "fabs", "hypot", "pow", "sqrt", "erf", "erfc", "lgamma", "tgamma", "ceil",
      "floor", "nearbyint", "rint", "lrint", "llrint", "round", "lround", "llround", "trunc", "roundeven", "fmod",
      "remainder", "remquo", "copysign", "nan", "nextafter", "nexttoward", "fdim", "fmax", "fmin", "fma",
      "fmaximum", "fminimum", "exp10", "sincos", "sinpi", "cospi", "tanpi", "j0", "j1", "jn", "y0", "y1", "yn",
      "significand", "gamma", "drem", "finite", "isinf", "isnan", "pown", "powr", "rootn", "rsqrt", "compound"};
  std::set<std::string> out;
  for (const char* b : base)
    for (const char* suffix : {"", "f", "l"}) {
      const std::string n = std::string(b) + suffix;
      out.insert(n);
      out.insert("__" + n);              // Apple's and glibc's internal entries (__sinpi, __exp10)
      out.insert("__" + n + "_finite");  // glibc's
      out.insert("__" + n + "_stret");   // Apple's __sincos_stret
    }
  for (const char* x : {"__fpclassify", "__fpclassifyf", "__signbit", "__signbitf", "__isnan", "__isinf", "__finite"})
    out.insert(x);
  return out;
}

TEST(SceneMath, EveryImportedMathSymbolIsInOneOfTheTwoLists) {
  std::set<std::string> listed;
  for (std::string_view n : math_functions_exact()) listed.insert(std::string(n));
  for (std::string_view n : math_functions_library()) listed.insert(std::string(n));
#if defined(__APPLE__)
  const std::string command = "nm -u '" PLD_SCENE_TOOL "'";
#else
  const std::string command = "nm -D --undefined-only '" PLD_SCENE_TOOL "'";
#endif
  std::FILE* p = popen(command.c_str(), "r");
  ASSERT_TRUE(p) << command;
  const std::set<std::string> math = math_names();
  std::set<std::string> imported, unlisted;
  char line[512];
  std::size_t symbols = 0;
  while (std::fgets(line, sizeof line, p)) {
    std::string s(line);
    s.erase(s.find_last_not_of(" \n\r") + 1);
    s = s.substr(s.find_last_of(' ') + 1);    // "                 U sin@GLIBC_2.2.5" -> its name
    if (const auto at = s.find('@'); at != std::string::npos) s.resize(at);
#if defined(__APPLE__)
    if (!s.empty() && s[0] == '_') s.erase(0, 1);  // Mach-O's leading underscore
#endif
    ++symbols;
    if (!math.count(s)) continue;
    imported.insert(s);
    if (!listed.count(s)) unlisted.insert(s);
  }
  ASSERT_EQ(pclose(p), 0) << command;
  ASSERT_GT(symbols, 10u) << command << ": no imports listed";
  std::string names;
  for (const std::string& s : unlisted) names += " " + s;
  EXPECT_TRUE(unlisted.empty()) << "math symbols the new path imports that are in neither list of the plan's D12:"
                                << names;
  std::string all;
  for (const std::string& s : imported) all += " " + s;
  RecordProperty("imported_math", all);
  std::printf("math symbols imported:%s\n", all.c_str());
  EXPECT_TRUE(imported.count("sin") || imported.count("__sincos_stret") || imported.count("sincos"));
}

TEST(SceneMath, TheLibrarysIdentityIsAStableHash) {
  const ir::Hash& a = math_library_identity();
  EXPECT_FALSE(a.is_zero());
  EXPECT_EQ(&a, &math_library_identity());
  std::printf("math library identity %s\n", a.hex().c_str());
}

}  // namespace
}  // namespace palladion::scene
