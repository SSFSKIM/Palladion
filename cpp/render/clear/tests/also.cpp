// Of the sky's two tools (cpp/render/sky/tests/frames_main.cpp, times_main.cpp) what makes them pld-clear-frames and pld-clear-times:
//   CLEAR=24.12.2.0.20.20.3.50   engine.clear by this quality (clear.h, clear_group), whether or not the engine has it
//   EXACT=1024              or by so many ways a pixel, taken at random and each followed to its end
//   THROWN=64.2             and engine.thrown by this one of the engine's
//   PASSED=1024.0           and engine.passed, thin sheets' (cpp/render/sheets/sheets.h)
#include <cstdlib>
#include <sstream>
#include <stdexcept>
#include <string>

#include "../../sky/tests/choose.h"
#include "../src/frame.h"
#include "also.h"
#include "palladion/render/sheets/sheets.h"
#include "palladion/shaders/pld_clear_check_shaders.h"

namespace palladion::render::clear::test {
namespace {

std::string asked(const char* name) {
  const char* const v = std::getenv(name);
  return v ? v : "";
}
ClearQuality quality_of(const std::string& text) {
  ClearQuality q{};
  U* const to[] = {&q.faces, &q.places, &q.more, &q.all, &q.least, &q.shared, &q.between, &q.straight};
  std::istringstream parts(text);
  std::size_t k = 0;
  for (std::string part; std::getline(parts, part, '.') && k < std::size(to); ++k) *to[k] = U(std::stoul(part));
  if (clear_group(q) != text) throw std::invalid_argument("CLEAR=" + text + ": eight numbers, faces.places.more.all.least.shared.between.straight");
  return q;
}

}  // namespace

void ask(const std::string& quality, const std::string& exact, const std::string& thrown, const std::string& passed) {
  sky::test::also_registered = nullptr;
  if (!quality.empty() || !exact.empty())
    sky::test::also_registered = [=](graph::Registry& r) {
      constexpr U kEach = 4;
      const ExactKernels kernels{check::clear_exact(), check::clear_exact_images(), check::clear_exact_dull(), check::clear_exact_dull_images(), exact.empty() ? 0 : U(std::stoul(exact)) / kEach};
      ClearQuality q = exact.empty() ? quality_of(quality) : ClearQuality{kEach, kEach, 2, 0, 20, 20, 0};
      std::string why;
      if ((!exact.empty() || !r.implementation(kClear, clear_group(q))) && !r.add_implementation(clear_implementation(q, exact.empty() ? ExactKernels{} : kernels), &why)) throw std::logic_error(why);
    };
  sky::test::also_chosen = [=](schema::PresetT& preset) {
    for (auto& line : preset.class_preferences) {
      if (line->node == kClear && !quality.empty()) line->implementations = {quality};
      if (line->node == kClear && !exact.empty()) line->implementations = {"exact." + std::to_string(std::stoul(exact) / 4 * 4)};
      if (line->node == kThrown && !thrown.empty()) line->implementations = {thrown};
      if (line->node == sheets::kPassed && !passed.empty()) line->implementations = {passed};
    }
  };
}
const bool kAsked = (ask(asked("CLEAR"), asked("EXACT"), asked("THROWN"), asked("PASSED")), true);
}  // namespace palladion::render::clear::test
