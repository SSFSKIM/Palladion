#include "palladion/render/coverage2d/groups.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {

GroupTable group_table(std::span<const Group> groups, uint32_t draws, std::span<const BlendMode> blend) {
  const auto need = [](bool ok, const char* what) {
    if (!ok) throw std::invalid_argument(what);
  };
  need(blend.empty() || blend.size() == draws, "coverage2d: a blend mode per draw");
  need(groups.size() < (1u << 28), "coverage2d: too many groups");
  GroupTable t;
  if (std::ranges::any_of(blend, [](BlendMode m) { return m != BlendMode::Normal; })) t.blend.assign(blend.begin(), blend.end());
  if (groups.empty()) return t;
  t.groups.assign(groups.begin(), groups.end());
  t.of_draw.assign(draws, kNoGroup), t.level_of.assign(draws, kNoGroup);
  uint32_t open = kNoGroup, at = 0;
  const auto close = [&](uint32_t to) {  // the draws up to `to`, and the groups that end there
    for (;;) {
      const uint32_t end = open == kNoGroup ? to : std::min(to, t.groups[open].last);
      const uint32_t level = open == kNoGroup ? kNoGroup : t.groups[open].isolated() ? open : t.up[open];
      for (; at < end; ++at) t.of_draw[at] = open, t.level_of[at] = level;
      if (open == kNoGroup || t.groups[open].last > to) return;
      open = t.parent[open];
    }
  };
  for (uint32_t g = 0; g < groups.size(); ++g) {
    Group& it = t.groups[g];
    need(it.first >= at && it.first <= it.last && it.last <= draws, "coverage2d: groups out of order");
    need(!it.clipped || it.first < it.last, "coverage2d: a clipped group without its clip");
    need(it.opacity >= 0 && it.opacity <= 1, "coverage2d: a group's opacity outside [0, 1]");
    if (it.mask == MaskKind::None) it.mask_first = it.last;
    need(it.mask_first >= it.content_first() && it.mask_first <= it.last, "coverage2d: a mask outside its group");
    close(it.first);
    t.parent.push_back(open);
    if (open == kNoGroup) {
      t.up.push_back(kNoGroup);
    } else {
      const Group& around = t.groups[open];
      need(it.last <= around.last && it.first >= around.content_first(), "coverage2d: groups that cross");
      need(it.last <= around.mask_first || it.first >= around.mask_first, "coverage2d: a group across a mask's border");
      t.up.push_back(around.isolated() ? open : t.up[open]);
    }
    t.fixed.push_back(tier0::to_fixed(it.opacity));
    open = g;
  }
  close(draws);
  return t;
}

}  // namespace palladion::render::coverage2d
