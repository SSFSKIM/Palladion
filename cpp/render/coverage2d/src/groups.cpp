#include "palladion/render/coverage2d/groups.h"

#include <algorithm>
#include <stdexcept>

#include "palladion/render/tier0/fixed.h"

namespace palladion::render::coverage2d {

namespace {
// The groups from `g` out that a draw inside it can take over, or a level that begins with the draw.
void takes(const GroupTable& t, uint32_t draw, uint32_t g, auto&& each) {
  float opacity = 1;
  for (; g != kNoGroup; g = t.up[g]) {
    const Group& it = t.groups[g];
    if (it.mask != MaskKind::None && it.mask_first <= draw) return;  // of its mask: no part of its picture
    if (!it.weighs()) continue;
    each(opacity *= it.opacity, it.blend);
    if (it.blend != BLEND_NORMAL) return;  // it may hand itself to nobody
  }
}
}  // namespace

GroupTable group_table(std::span<const Group> groups, uint32_t draws, bool above) {
  const auto need = [](bool ok, const char* what) {
    if (!ok) throw std::invalid_argument(what);
  };
  constexpr uint64_t kMaxPaints = uint64_t(1) << 30;  // record.h's kIndexMask
  GroupTable t;
  if (groups.empty()) return t;
  t.groups.assign(groups.begin(), groups.end());
  t.of_draw.assign(draws, kNoGroup);
  uint32_t open = kNoGroup, at = 0;
  const auto close = [&](uint32_t to) {  // the draws up to `to`, and the groups that end there
    for (;;) {
      const uint32_t end = open == kNoGroup ? to : std::min(to, t.groups[open].last);
      for (; at < end; ++at) t.of_draw[at] = open;
      if (open == kNoGroup || t.groups[open].last > to) return;
      open = t.parent[open];
    }
  };
  for (uint32_t g = 0; g < groups.size(); ++g) {
    Group& it = t.groups[g];
    need(it.first >= at && it.first <= it.last && it.last <= draws, "coverage2d: groups out of order");
    need(!it.clipped || it.first < it.last, "coverage2d: a clipped group without its clip");
    need(it.opacity >= 0 && it.opacity <= 1, "coverage2d: a group's opacity outside [0, 1]");
    need(it.blend < BLEND_MODES, "coverage2d: unknown blend mode");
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
    open = g;
  }
  close(draws);
  // A group that neither clips nor sets its draws apart does nothing.
  const auto idle = [](const Group& g) { return !g.clipped && !g.isolated(); };
  if (std::ranges::any_of(groups, idle)) {
    std::vector<Group> rest = t.groups;
    std::erase_if(rest, idle);
    return group_table(rest, draws, above);
  }
  if (above)
    for (Group& g : t.groups) g.blend = BLEND_ABOVE(g.blend);
  uint64_t paints = draws;
  for (uint32_t d = 0; d < draws; ++d) {
    t.paint.push_back(uint32_t(paints));
    if (!t.is_clip(d)) takes(t, d, t.of_draw[d], [&](float, uint32_t) { ++paints; });
    need(paints <= kMaxPaints, "coverage2d: too many draws in groups");
  }
  t.paints = uint32_t(paints);
  for (uint32_t g = 0; g < t.groups.size(); ++g) {
    const Group& it = t.groups[g];
    const auto add = [&](float opacity, uint32_t blend) { t.ends.push_back({tier0::to_fixed(opacity), opacity, blend, it.mask, above}); };
    t.end.push_back(uint32_t(t.ends.size()));
    add(it.opacity, it.blend);
    if (it.isolated() && it.blend == BLEND_NORMAL) takes(t, it.first, t.up[g], [&](float o, uint32_t blend) { add(it.opacity * o, blend); });
    need(t.ends.size() < (1u << 28), "coverage2d: too many groups");
  }
  return t;
}

void add_paints(const GroupTable& t, std::vector<Paint>& paints) {
  if (t.groups.empty()) return;
  const uint32_t draws = uint32_t(t.of_draw.size());
  if (paints.size() != draws) throw std::invalid_argument("coverage2d: groups of another step");
  paints.reserve(t.paints);
  for (uint32_t d = 0; d < draws; ++d) {
    if (t.is_clip(d)) continue;
    takes(t, d, t.of_draw[d], [&](float opacity, uint32_t blend) {
      Paint p = paints[d];
      for (float& c : p.color) c *= opacity;  // a gradient has its opacity there and nothing else
      p.what = (p.what & ~(PAINT_BLEND_BITS | PAINT_OPAQUE)) | PAINT_BLENDS(blend);
      paints.push_back(p);
    });
  }
}

}  // namespace palladion::render::coverage2d
