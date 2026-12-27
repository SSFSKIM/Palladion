// The qualities that a tool of the tests is asked for.
#pragma once
#include <array>
#include <functional>
#include <sstream>
#include <string>

#include "palladion/graph/preset.h"
#include "palladion/render/shadows/shadows.h"
#include "palladion/render/sky/sky.h"

namespace palladion::render::sky::test {

/// What a program built on one of these tools adds to its registry and its preset (cpp/render/clear/tests/also.cpp).
inline std::function<void(graph::Registry&)> also_registered;
inline std::function<void(schema::PresetT&)> also_chosen;

/// `ask`, by commas: a group of sky.h's qualities for all its kinds, or three with a / between them, for the key views, for
/// what moves and for what a frame asks by itself; and a group of shadows.h's rays. The preset's own where there is none.
inline void choose(schema::PresetT& preset, const std::string& ask) {
  const auto set = [&](const std::string& kind, const std::string& group) {
    for (auto& line : preset.class_preferences)
      if (line->node == kind && !group.empty()) line->implementations = {group};
  };
  if (also_chosen) also_chosen(preset);
  std::istringstream words(ask);
  for (std::string word; std::getline(words, word, ',');) {
    if (word.starts_with("shared_rays")) {
      set(shadows::kLampSharesKind, word), set(shadows::kLampSharesFromFirst, word);
      continue;
    }
    const bool apart = word.find('/') != std::string::npos;
    std::istringstream parts(word);
    for (const char* kind : {kKeyLight, kSkyNow, kSkyLight}) {
      std::string group;
      if (apart) std::getline(parts, group, '/');
      set(kind, apart ? group : word);
    }
  }
}

}  // namespace palladion::render::sky::test
