// The math census (the plan's D12): every math symbol the new path imports (pld-scene, which links
// pld_scene and what it links of this repository: pld_eval, pld_curve, pld_ir) is in one of D12's
// two lists, or this test fails naming it. And the library's identity is a stable hash.
#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "palladion/scene/encoder.h"
#include "palladion/scene/math_identity.h"
#include "spawn.h"

#if !defined(__APPLE__)
#include <dlfcn.h>
#include <link.h>
#endif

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
  // nm run with no shell, the tool's path one argument whatever it holds.
#if defined(__APPLE__)
  const std::vector<std::string> argv{"nm", "-u", PLD_SCENE_TOOL};
#else
  const std::vector<std::string> argv{"nm", "-D", "--undefined-only", PLD_SCENE_TOOL};
#endif
  const std::string command = "nm on " PLD_SCENE_TOOL;
  const test::Ran ran = test::run_program(argv);
  ASSERT_TRUE(ran.ok()) << command << ": exit " << ran.exit_code << ", signal " << ran.signal;
  const std::set<std::string> math = math_names();
  std::set<std::string> imported, unlisted;
  std::size_t symbols = 0;
  std::istringstream lines(ran.out);
  for (std::string s; std::getline(lines, s);) {
    s.erase(s.find_last_not_of(" \r") + 1);
    if (s.empty()) continue;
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

#if !defined(__APPLE__)
/// D12: a library update that changes only constants or tables moves the identity, so on Linux it
/// covers every loaded segment of the math library that is not writable (its code, read-only data
/// and tables), and no writable one (relocated at load, or written at run time).
TEST(SceneMath, TheIdentityCoversTheLibrarysReadOnlyDataAndNoWritableSegment) {
  Dl_info info{};
  ASSERT_TRUE(dladdr(reinterpret_cast<void*>(dlsym(RTLD_DEFAULT, "sin")), &info) && info.dli_fbase);
  struct Seen {
    const void* base;
    std::vector<std::pair<const std::uint8_t*, std::size_t>> read_only, writable;
  } seen{info.dli_fbase, {}, {}};
  dl_iterate_phdr(
      [](dl_phdr_info* in, std::size_t, void* data) -> int {
        auto* s = static_cast<Seen*>(data);
        bool mine = false;
        for (int k = 0; k < in->dlpi_phnum; ++k) {
          const ElfW(Phdr)& ph = in->dlpi_phdr[k];
          const auto* start = reinterpret_cast<const std::uint8_t*>(in->dlpi_addr + ph.p_vaddr);
          mine = mine || (ph.p_type == PT_LOAD && start <= s->base && s->base < start + ph.p_memsz);
        }
        if (!mine) return 0;
        for (int k = 0; k < in->dlpi_phnum; ++k) {
          const ElfW(Phdr)& ph = in->dlpi_phdr[k];
          if (ph.p_type != PT_LOAD) continue;
          const auto* start = reinterpret_cast<const std::uint8_t*>(in->dlpi_addr + ph.p_vaddr);
          ((ph.p_flags & PF_W) ? s->writable : s->read_only).emplace_back(start, std::size_t(ph.p_memsz));
        }
        return 1;
      },
      &seen);
  ASSERT_GE(seen.read_only.size(), 2u) << "the math library maps its code and its constants apart";
  const auto ranges = math_library_ranges();
  auto covered = [&](const std::pair<const std::uint8_t*, std::size_t>& seg) {
    return std::any_of(ranges.begin(), ranges.end(),
                       [&](std::span<const std::uint8_t> r) { return r.data() == seg.first && r.size() == seg.second; });
  };
  for (const auto& seg : seen.read_only) EXPECT_TRUE(covered(seg)) << "a read-only segment of " << info.dli_fname;
  for (const auto& seg : seen.writable) EXPECT_FALSE(covered(seg)) << "a writable segment of " << info.dli_fname;
}
#endif

TEST(SceneMath, TheLibrarysIdentityIsAStableHash) {
  const ir::Hash& a = math_library_identity();
  EXPECT_FALSE(a.is_zero());
  EXPECT_EQ(&a, &math_library_identity());
  std::printf("math library identity %s\n", a.hex().c_str());
  // What computing it costs (once per process; untimed): its ranges read and hashed again.
  const auto t0 = std::chrono::steady_clock::now();
  std::size_t bytes = 0;
  Encoder h("palladion.scene.math-library.cost");
  for (std::span<const std::uint8_t> r : math_library_ranges()) {
    h.raw(r.data(), r.size());
    bytes += r.size();
  }
  const ir::Hash cost = h.done();
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
  std::printf("math library identity covers %zu bytes in %zu ranges; computing it took %.3f ms (%s)\n", bytes,
              math_library_ranges().size(), ms, cost.hex().substr(0, 8).c_str());
}

}  // namespace
}  // namespace palladion::scene
