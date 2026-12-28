#include "palladion/scene/light_keys.h"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "around.h"
#include "palladion/eval/timing.h"
#include "program.h"

namespace palladion::scene {

LightKeys::LightKeys(std::int64_t frames, double frames_a_second, std::vector<Cut> cuts, std::span<const Rest> rests, const LightKeyRules& rules) {
  if (frames < 1 || !(frames_a_second > 0)) throw std::invalid_argument("the light's key frames: a scene of no frames, or of no rate");
  sixtieths_ = 60 / frames_a_second;
  apart_ = std::int64_t(1) << std::max(2, int(std::lround(std::log2(std::max(rules.apart * frames_a_second / 60, 1.)))));
  std::vector<Rest> long_ones;
  for (const Rest& r : rests)
    if (r.last - r.first + 1 >= rules.rest) long_ones.push_back(r);
  std::erase_if(cuts, [&](const Cut& c) { return c.frame <= 0 || c.frame >= frames; });
  std::ranges::sort(cuts, {}, &Cut::frame);

  // What stands between two jumps, by itself.
  const auto between = [&](std::int64_t first, std::int64_t last) {
    std::vector<std::int64_t> firm{first, last}, at;
    for (const Rest& r : long_ones)
      if (r.first >= first && r.last <= last) firm.push_back(r.first), firm.push_back(r.last);
    std::ranges::sort(firm);
    firm.erase(std::ranges::unique(firm).begin(), firm.end());
    const auto rests_at = [&](std::int64_t f) { return std::ranges::any_of(long_ones, [&](const Rest& r) { return r.first <= f && f <= r.last; }); };
    std::size_t next = 0;
    for (const Cut& c : cuts) {
      if (c.jumps || c.frame <= first || c.frame >= last || rests_at(c.frame)) continue;
      for (; firm[next] < c.frame; ++next) at.push_back(firm[next]);
      if (c.frame - at.back() >= apart_ / 2 && firm[next] - c.frame >= apart_ / 2) at.push_back(c.frame);
    }
    at.insert(at.end(), firm.begin() + std::ptrdiff_t(next), firm.end());
    if (at.size() == 1) at.push_back(at[0]);
    const std::size_t begun = spans_.size();
    for (std::size_t k = 0; k + 1 < at.size(); ++k) {
      const bool rest = std::ranges::any_of(long_ones, [&](const Rest& r) { return r.first == at[k] && r.last == at[k + 1]; });
      spans_.push_back({at[k], at[k + 1], rest, false});
    }
    if (spans_.size() == begun + 1 && !spans_[begun].rests) spans_[begun].asks = last - first + 1 < rules.least;
  };
  std::int64_t first = 0;
  for (const Cut& c : cuts)
    if (c.jumps && c.frame > first) between(first, c.frame - 1), first = c.frame;
  between(first, frames - 1);
}

std::int64_t LightKeys::named(std::int64_t frame) const {
  const auto it = std::ranges::lower_bound(spans_, frame, {}, &Span::last);
  return it != spans_.end() && it->rests && it->last == frame ? it->first : frame;
}

LightKeysOf LightKeys::of(std::int64_t frame) const {
  LightKeysOf out;
  auto it = std::ranges::lower_bound(spans_, frame, {}, &Span::last);
  if (it == spans_.end()) --it, frame = it->last;
  frame = std::max(frame, it->first);
  if (it->asks) return out;
  if (it->rests) {
    out.at[0] = {it->first, it->first, 0}, out.levels = 1;
    return out;
  }
  const auto one = [&](std::int64_t f) { return LightKeysOf::Pair{named(f), named(f), 0}; };
  if (frame == it->last) {
    out.at[0] = one(frame), out.levels = 1;
    return out;
  }
  std::pair<std::int64_t, std::int64_t> coarser{-1, -1};
  for (std::int64_t by = apart_; out.levels < kLightLevels; by /= 2) {
    const std::int64_t before = it->first + (frame - it->first) / by * by, after = std::min(before + by, it->last);
    if (frame == before) {
      out.at[out.levels++] = one(frame);
      break;
    }
    if (const std::pair now{before, after}; now != coarser)
      out.at[out.levels++] = {named(before), named(after), float(double(frame - before) / double(after - before))}, coarser = now;
    if (by == apart_ >> (kLightLevels - 1)) break;
  }
  return out;
}

LightKeysOf LightKeys::coarser(std::int64_t key) const {
  LightKeysOf out = of(key);
  if (out.levels && out.at[out.levels - 1].before == out.at[out.levels - 1].after) out.at[--out.levels] = {};
  return out;
}

std::int64_t LightKeys::begins(std::int64_t before, std::int64_t after) const {
  for (const Span& s : spans_)
    if (s.rests && s.first == before && s.last < after) return s.last;
  return before;
}

std::vector<std::int64_t> LightKeys::within(std::int64_t before, std::int64_t after) const {
  std::vector<std::int64_t> out;
  const std::int64_t from = begins(before, after);
  for (const Span& s : spans_) {
    if (s.rests || after <= s.first || from >= s.last) continue;
    for (std::int64_t f = std::max(from + 1, s.first); f < std::min(after, s.last); ++f)
      if (const std::int64_t part = (f - s.first) % apart_ * 16; part == 5 * apart_ || part == 11 * apart_) out.push_back(f);
  }
  return out;
}

std::vector<std::int64_t> LightKeys::coarsest() const {
  std::vector<std::int64_t> out;
  for (const Span& s : spans_) {
    if (s.asks) continue;
    out.push_back(named(s.first));
    if (s.rests) continue;
    for (std::int64_t f = s.first + apart_; f < s.last; f += apart_) out.push_back(f);
    out.push_back(named(s.last));
  }
  std::ranges::sort(out);
  out.erase(std::ranges::unique(out).begin(), out.end());
  return out;
}

LightKeys LightKeys::of_scene(const OpenedScene& scene, const LightKeyRules& rules) {
  const OpenedScene::Impl& o = scene.impl();
  const eval::FrameGrid& grid = o.evaluator->grid();
  const std::int64_t frames = std::max<std::int64_t>(o.evaluator->duration(), 1);
  std::vector<Cut> cuts;
  for (const schema::SolvedInterval& i : eval::timeline_items(*scene.container().package())) cuts.push_back({i.start()}), cuts.push_back({i.end()});

  // Whether anything 3D may change from a frame's opening until the end of the next.
  std::vector<char> goes(std::size_t(frames), 0);
  const auto changes = [&](std::span<const std::uint32_t> nodes, bool lamps) {
    for (const auto& c : o.varies->changes_of(nodes)) {
      if (c.always) return void(std::ranges::fill(goes, char(1)));
      for (const auto& [first, last] : c.at) {
        if (last <= 0 || first >= grid.frame_start(frames)) continue;
        const std::int64_t from = first <= 0 ? 0 : grid.frame_at(first), to = std::min(grid.frame_at(last - 1), frames - 1);
        for (std::int64_t f = std::max<std::int64_t>(from - 1, 0); f <= to; ++f) goes[std::size_t(f)] = 1;
        if (lamps && first == last) cuts.push_back({grid.frame_start(from) == first ? from : from + 1, true});
      }
    }
  };
  changes(o.parts3.nodes, false);
  changes(o.densities, false);
  changes(o.lights, true);
  if (detail::CameraPath path(o); path.goes()) {
    detail::CameraPath::Camera at = path.at(0);
    for (std::int64_t f = 0; f + 1 < frames; ++f) {
      const detail::CameraPath::Camera next = path.at(f + 1);
      if (!(next == at)) goes[std::size_t(f)] = 1;
      if (detail::CameraPath::jumps(at, next, path.far(at), {})) cuts.push_back({f + 1, true});
      at = next;
    }
  }
  std::vector<Rest> rests;
  for (std::int64_t f = 0; f < frames; ++f) {
    const std::int64_t first = f;
    while (f + 1 < frames && !goes[std::size_t(f)]) ++f;
    if (f > first) rests.push_back({first, f});
  }
  return LightKeys(frames, 1 / eval::FrameGrid::seconds(grid.frame_start(1)), std::move(cuts), rests, rules);
}

}  // namespace palladion::scene
