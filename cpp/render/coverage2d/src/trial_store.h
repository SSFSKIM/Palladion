// A trial's switch, never set where a picture is wanted: PLD_TRIAL_STORE=small or none has the passes that draw a step's overlay
// store its pixels in 4 MB one over another, or compute them and store none (shaders/regions/trial_store.slang). The pictures
// are wrong then; what the passes take less by it bounds what storing takes.
#pragma once
#include <cstdlib>
#include <stdexcept>
#include <string>

namespace palladion::render::coverage2d::parts {

enum class TrialStore { No, Small, None };
inline TrialStore trial_store() {
  static const TrialStore how = [] {
    const char* v = std::getenv("PLD_TRIAL_STORE");
    const std::string s = v ? v : "";
    if (s.empty() || s == "today") return TrialStore::No;
    if (s == "small") return TrialStore::Small;
    if (s == "none") return TrialStore::None;
    throw std::invalid_argument("PLD_TRIAL_STORE is today, small or none, not " + s);
  }();
  return how;
}

}  // namespace palladion::render::coverage2d::parts
