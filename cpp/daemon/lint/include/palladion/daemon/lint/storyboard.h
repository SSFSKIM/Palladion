// The storyboard (C8): what a scene shows and when, as Markdown, for an agent to read beside
// contact sheets of the same frames. Three tables:
//
// - Pictures: a row per settled frame (moments.h), which is a cell of the sheets: the time it
//   stands for (from the cell before), how long nothing on screen changes about it, and the texts
//   on screen as displayed: a live number's chosen digits, the text a finished morph has become.
//   A text partly shown is marked `(part)`, a morph under way `(changing)`.
// - Actions: a row per action of the timeline in time order: when, how long, what the script calls
//   it, its source line and the elements it changes.
// - Findings: lint's (lint.h), each with the cells that show it, or its own frames when none does.
//
// Read from the package and its evaluation alone; no device.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"

namespace palladion::daemon::lint {

struct Storyboard {
  std::vector<std::int64_t> frames;  // the cells' frames, cell 1 first
  std::string markdown;
};

Storyboard storyboard(const ir::Container& package, const eval::SceneEvaluator& evaluator);

}  // namespace palladion::daemon::lint
