#include "fold.h"

#include <algorithm>

namespace palladion::render::coverage2d::cpu {

void Fold::run(std::span<const Entry> all, const GroupTable& groups, std::span<const Paint> paints) {
  steps.clear(), clips.clear(), open_.clear(), levels_.clear();
  levels_.push_back({0});
  const uint32_t n = uint32_t(all.size());
  uint32_t i = 0;
  const auto skip = [&](uint32_t last) {
    while (i < n && all[i].draw < last) ++i;
  };
  while (i < n) {
    const Entry& e = all[i];
    while (!open_.empty() && open_.back().last <= e.draw) close(groups);
    uint32_t around = kNoGroup;
    int32_t clip = -1;
    if (!open_.empty()) {
      Open& o = open_.back();
      const Group& g = groups.groups[o.group];
      if (g.mask != MaskKind::None && !o.in_mask && g.mask_first <= e.draw) {
        if (!levels_.back().items) {  // a mask of nothing
          skip(o.last);
          continue;
        }
        o.in_mask = true, o.mask_at = uint32_t(steps.size());
        steps.push_back({Mask, o.group});
        levels_.push_back({uint32_t(steps.size())});
      }
      // What is outside a clip around the group is transparent in it already.
      around = o.group, clip = o.in_mask ? -1 : o.clip;
    }
    uint32_t g = groups.of_draw[e.draw];
    if (g == around) {
      const Paint& paint = paints[e.draw];
      Level& level = levels_.back();
      if (!e.edged && e.opaque && clip < 0) {  // it hides what its level holds
        steps.resize(level.first);
        level = {level.first, 1, true, true, paint.kind() == PAINT_SOLID && paint.color == std::array{1.f, 1.f, 1.f, 1.f}};
      } else {
        ++level.items, level.normal &= paint.blend() == BLEND_NORMAL, level.light |= paint.blend() == BLEND_PLUS;
      }
      steps.push_back({Draw, i, 0, clip});
      ++i;
      continue;
    }
    while (groups.parent[g] != around) g = groups.parent[g];
    const Group& group = groups.groups[g];
    if (group.opacity == 0 || (group.clipped && group.first != e.draw)) {  // not there, or its clip misses the tile
      skip(group.last);
      continue;
    }
    if (group.clipped) {
      if (e.edged) clips.push_back({i, clip}), clip = int32_t(clips.size()) - 1;
      ++i;
    }
    open_.push_back({g, group.last, clip, group.isolated()});
    if (!group.isolated()) continue;
    steps.push_back({Begin, g});
    levels_.push_back({uint32_t(steps.size())});
  }
  while (!open_.empty()) close(groups);
  name_clips();
}

void Fold::close(const GroupTable& groups) {
  const Open o = open_.back();
  open_.pop_back();
  if (!o.isolated) return;
  const Group& g = groups.groups[o.group];
  bool masked = g.mask != MaskKind::None, empty = masked && !o.in_mask;
  if (o.in_mask) {
    const Level& mask = levels_.back();
    empty = !mask.items;
    if (mask.items == 1 && mask.solid && (g.mask == MaskKind::Alpha || mask.white)) steps.resize(o.mask_at), masked = false;
    levels_.pop_back();
  }
  const Level content = levels_.back();
  levels_.pop_back();
  Level& below = levels_.back();
  const uint32_t begin = content.first - 1;
  if (empty || !content.items) {
    steps.resize(begin);
    return;
  }
  const bool normal = g.blend == BLEND_NORMAL;
  const auto move = [&](uint32_t to) { steps.erase(steps.begin() + to, steps.begin() + content.first); };
  if (!masked && g.opacity == 1 && normal && (content.solid || (content.normal && (!content.light || content.items == 1)))) {
    if (content.solid) {
      move(below.first);
      below = {below.first, content.items, content.normal, true, content.white, content.light};
    } else {
      move(begin);
      below.items += content.items, below.light |= content.light;  // and all normal
    }
    return;
  }
  if (!masked && content.normal && content.items == 1) {
    ++steps.back().taken;
    move(begin);
  } else {
    steps.push_back({End, o.group});
  }
  ++below.items, below.normal &= normal, below.light |= content.lit() || g.blend == BLEND_PLUS;
}

// Keeps the clips that a draw left is under, and counts the levels.
void Fold::name_clips() {
  plain = true, levels = 1;
  uint32_t now = 1;
  for (const Step& s : steps) {
    plain &= s.kind == Draw && s.clip < 0 && !s.taken;
    // An end leaves its level, and its mask's where that is one more; both began after what is below.
    if (s.kind == Begin) levels_.push_back({now}), ++now;
    if (s.kind == Mask) ++now;
    if (s.kind == End) now = levels_.back().first, levels_.pop_back();
    levels = std::max(levels, now);
  }
  if (clips.empty()) return;
  constexpr uint32_t kUsed = 1u << 31;  // of a clip's `at`, for now: a tile has no so many entries
  for (const Step& s : steps)
    for (int32_t c = s.clip; c >= 0 && !(clips[size_t(c)].at & kUsed); c = clips[size_t(c)].parent) clips[size_t(c)].at |= kUsed;
  std::vector<int32_t>& to = names_;
  to.resize(clips.size());
  int32_t kept = 0;
  for (size_t c = 0; c < clips.size(); ++c) {
    const Clip from = clips[c];
    if (!(from.at & kUsed)) continue;
    to[c] = kept;
    clips[size_t(kept++)] = {from.at & ~kUsed, from.parent < 0 ? -1 : to[size_t(from.parent)]};
  }
  clips.resize(size_t(kept));
  for (Step& s : steps)
    if (s.clip >= 0) s.clip = to[size_t(s.clip)];
}

}  // namespace palladion::render::coverage2d::cpu
