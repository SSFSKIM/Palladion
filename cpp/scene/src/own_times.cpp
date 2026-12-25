#include "own_times.h"

#include <algorithm>
#include <limits>

namespace palladion::scene::detail {

namespace {
constexpr std::int64_t kMin = std::numeric_limits<std::int64_t>::min(), kMax = std::numeric_limits<std::int64_t>::max();

/// Whether one of `changes` (joined) lies between instants `lo` and `hi`.
bool crossed(std::span<const TimeChange> changes, std::int64_t lo, std::int64_t hi) {
  const auto next = std::partition_point(changes.begin(), changes.end(), [&](const TimeChange& c) { return c.last <= lo; });
  return next != changes.end() && next->first <= hi;
}
}  // namespace

void join(std::vector<TimeChange>& changes) {
  std::sort(changes.begin(), changes.end(), [](const TimeChange& a, const TimeChange& b) { return a.first < b.first; });
  std::size_t n = 0;
  for (const TimeChange& c : changes)
    if (n > 0 && c.first <= changes[n - 1].last)
      changes[n - 1].last = std::max(changes[n - 1].last, c.last);
    else
      changes[n++] = c;
  changes.resize(n);
}

void ChangesByTime::clear() {
  scene.clear();
  for (auto& list : own) list.clear();
  std::fill(whenever.begin(), whenever.end(), char(0));
}

OwnTimes::OwnTimes(const eval::SceneEvaluator::Impl& e) : grid_(e.grid) {
  if (e.domains.empty()) return;
  shown_.resize(e.domains.size());
  const std::int64_t frames = std::max<std::int64_t>(e.duration, 1);
  constexpr std::int64_t kFar = std::int64_t(1) << 22;  // frames, two days at 24 a second
  for (std::size_t d = 1; d < shown_.size(); ++d) shown_[d].reserve(std::size_t(frames) + 1);
  for (std::int64_t f = 0; f <= frames; ++f) {
    const auto spans = e.domain_spans(grid_.frame_start(f), grid_.frame_start(f < frames ? f + 1 : f + kFar) - 1);
    for (std::size_t d = 1; d < shown_.size(); ++d) shown_[d].push_back(spans[d]);
  }
  rests_from_.resize(shown_.size());
  for (std::size_t d = 1; d < shown_.size(); ++d)
    for (std::size_t f = 0; f < shown_[d].size(); ++f) {
      const bool same = f > 0 && shown_[d][f - 1].point() && shown_[d][f].point() && shown_[d][f - 1].first == shown_[d][f].first;
      rests_from_[d].push_back(same ? rests_from_[d][f - 1] : std::uint32_t(f));
    }
  ever_.assign(shown_.size(), {});
  for (std::size_t d = 1; d < shown_.size(); ++d) {
    ever_[d] = shown_[d][0];
    for (const eval::TimeSpan& s : shown_[d]) ever_[d] = {std::min(ever_[d].first, s.first), std::max(ever_[d].last, s.last)};
  }
}

ChangesByTime OwnTimes::found() const {
  ChangesByTime out;
  out.own.resize(shown_.size());
  out.whenever.assign(shown_.size(), 0);
  return out;
}

bool OwnTimes::rests(std::uint32_t d, std::int64_t f0, std::int64_t f1) const {
  if (f0 == f1) return true;
  const auto place = [&](std::int64_t f) { return std::size_t(std::clamp<std::int64_t>(f, 0, std::int64_t(shown_[d].size()) - 1)); };
  const std::size_t a = place(std::min(f0, f1)), b = place(std::max(f0, f1));
  return shown_[d][b].point() && rests_from_[d][b] <= a;
}

void OwnTimes::into_scene(ChangesByTime& changes) const {
  for (std::uint32_t d = 1; d < shown_.size(); ++d) {
    std::vector<TimeChange>& own = changes.own[d];
    const bool whenever = changes.whenever[d] != 0;
    if (own.empty() && !whenever) continue;
    join(own);
    const auto passes = [&](std::int64_t lo, std::int64_t hi) { return lo != hi && (whenever || crossed(own, lo, hi)); };
    const std::int64_t frames = std::int64_t(shown_[d].size());
    for (std::int64_t f = 0; f < frames; ++f) {
      const eval::TimeSpan now = shown_[d][std::size_t(f)];
      const std::int64_t opens = grid_.frame_start(f);
      if (f > 0) {
        // The step from the frame before. Where the two frames' stretches of it touch or overlap, what lies between two
        // instants of theirs lies in the one or in the other.
        const eval::TimeSpan before = shown_[d][std::size_t(f - 1)];
        if (before.last < now.first ? passes(before.last, now.first) : now.last < before.first && passes(now.last, before.first))
          changes.scene.push_back({opens, opens});
      }
      if (passes(now.first, now.last)) changes.scene.push_back({opens, f + 1 < frames ? grid_.frame_start(f + 1) : kMax});
    }
    own.clear();
    changes.whenever[d] = 0;
  }
  join(changes.scene);
}

OwnTimes::Spans OwnTimes::when(std::uint32_t d, const Spans& spans) const {
  if (spans.empty() || (spans.size() == 1 && spans[0].first == kMin && spans[0].second == kMax)) return spans;
  Spans out;
  const std::int64_t frames = std::int64_t(shown_[d].size());
  for (std::int64_t f = 0; f < frames; ++f) {
    const eval::TimeSpan now = shown_[d][std::size_t(f)];
    const auto next = std::partition_point(spans.begin(), spans.end(), [&](const auto& s) { return s.second <= now.first; });
    if (next == spans.end() || next->first > now.last) continue;
    // No frame before the first is asked for.
    const std::int64_t a = f == 0 ? kMin : grid_.frame_start(f), b = f + 1 == frames ? kMax : grid_.frame_start(f + 1);
    if (!out.empty() && out.back().second == a) out.back().second = b;
    else out.emplace_back(a, b);
  }
  return out;
}

}  // namespace palladion::scene::detail
