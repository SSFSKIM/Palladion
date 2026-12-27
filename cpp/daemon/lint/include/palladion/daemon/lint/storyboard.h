// The storyboard (C8): what a scene shows and when, as Markdown, for an agent to read beside
// contact sheets of the same frames:
//
// - Pictures: a row per settled frame (moments.h), or per even step of time for what moves without
//   rest or stands too long; each is a cell of the sheets: the time since
//   the cell before and the words spoken in it (package.fbs NarrationClip), and the texts that came
//   on screen and went, as displayed: a live number's chosen digits, the text that something has
//   become by a change of shape. A text partly shown is marked `(part)`, one still on its way there `(changing)`; one
//   outside the frame, or wholly under a later opaque fill, is not on screen.
// - Actions: a row per action of the timeline in time order: when, how long, what the script calls
//   it, its source line, the elements it changes, the spoken word the script pinned it to, and else
//   the action whose end or start holds its start. The sound effects are rows among them, each at the
//   event it is for.
// - Claims, where the script says some: what the film presents as true (package.fbs Claim), by what shows it, with the
//   cells that do; those said to be measured or computed without a source or a model first. Nothing about them is a finding.
// - Findings: lint's (lint.h), each with the cells in its time, or none when no cell falls in it.
//
// Read from the package and its evaluation alone; no device.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"

namespace palladion::daemon::lint {

/// Cells of a sheet; the text has a table for each.
inline constexpr std::uint32_t kStoryboardPage = 12;

struct Storyboard {
  std::vector<std::int64_t> frames;  // the cells' frames, cell 1 first
  std::string markdown;
};

/// `every`: a picture each that many seconds, the first and the last frame among them; 0: the settled ones. `findings`: lint's
/// of this package, where the caller keeps them; asked for on a thread beside the pictures.
using Findings = std::function<std::shared_ptr<const ir::Diagnostics>()>;
Storyboard storyboard(const ir::Container& package, const eval::SceneEvaluator& evaluator, double every = 0,
                      const Findings& findings = {});

}  // namespace palladion::daemon::lint
