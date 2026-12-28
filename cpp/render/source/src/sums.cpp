#include "palladion/render/source/sums.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace palladion::render::source {

using U = std::uint32_t;

std::shared_ptr<graph::PlanMemo> plans_of_sums() { return std::make_shared<graph::PlanMemo>(std::size_t(1) << 15); }

SumsSource::SumsSource(With with) : with_(std::move(with)) {
  if (!with_.most) throw std::invalid_argument("a sum of no parts");
  const auto whole = of(1);
  for (U frame = 0; frame < with_.has.size(); ++frame) frames_.push_back(whole->frames(0, frame));
  std::lock_guard l(m_);
  next_frames();
}
std::shared_ptr<loop::JobSource> SumsSource::of(U sums) {
  constexpr std::size_t kKept = 4;        // those on their way, and the one after them
  std::shared_ptr<loop::JobSource> gone;  // let go outside the lock
  std::lock_guard l(m_);
  if (const auto it = std::ranges::find(kept_, sums, [](const auto& k) { return k.first; }); it != kept_.end()) {
    std::rotate(it, it + 1, kept_.end());
    return kept_.back().second;
  }
  if (kept_.size() == kKept) gone = std::move(kept_.front().second), kept_.erase(kept_.begin());
  return kept_.emplace_back(sums, with_.of(sums)).second;
}
void SumsSource::next_frames() {
  for (; frame_ < with_.has.size(); ++frame_) {
    if (with_.has[frame_]) {
      at_.push_back({frame_, 0}), at_.push_back({frame_, 1}), steps_ = 2;
      return;
    }
    at_.push_back({frame_, 0, 1});
  }
}
U SumsSource::positions() const {
  std::lock_guard l(m_);
  return U(at_.size());
}
void SumsSource::extend(std::unique_lock<std::mutex> l) {
  if (!more_) return;  // begin tells of them
  const auto more = more_;
  const loop::StreamMore now{.positions = U(at_.size()), .last = frame_ == with_.has.size()};
  l.unlock();
  more(now);
}
void SumsSource::begin(std::function<void(loop::StreamMore)> more) {
  std::unique_lock l(m_);
  more_ = std::move(more);
  extend(std::move(l));
}
std::optional<traced::State> SumsSource::state(U frame) const {
  std::lock_guard l(m_);
  const auto it = states_.find(frame);
  return it == states_.end() ? std::nullopt : std::optional(it->second);
}
SumsSource::Met SumsSource::met(U frame) const {
  const auto s = state(frame);
  if (!s || with_.enough({s->worst, s->samples})) return Met::Yes;
  if (ends(*s)) return Met::Ended;
  constexpr float kNear = 1.1f;  // what a place says of itself is no truer
  return s->worst <= with_.enough.codes * kNear ? Met::Yes : Met::LightFoundLate;
}
bool SumsSource::ends(const traced::State& s) const { return s.parts >= with_.most || (with_.most_samples > 0 && s.samples >= with_.most_samples); }
U SumsSource::begun(U stream, U frame) {
  if (!with_.standing) return 0;
  {
    std::lock_guard l(m_);
    if (const auto found = begun_.find(frame); found != begun_.end()) return found->second;
  }
  U sums = 0;
  const auto standing = [&](U of_first) {
    const auto d = of(of_first)->describe(stream, frame);
    return d && d->refusal.empty() ? with_.standing(*d) : loop::Engine::Standing{};
  };
  if (const U ever = standing(1).ever) sums = standing(std::min(ever, with_.most)).now;
  std::lock_guard l(m_);
  return begun_.try_emplace(frame, sums).first->second;
}
std::shared_ptr<const loop::Described> SumsSource::describe(U stream, U pos) {
  At a;
  {
    std::lock_guard l(m_);
    a = at_.at(pos);
  }
  if (a.sums) return of(a.sums)->describe(stream, a.frame);
  // One that stands is told of first, and the position beside it, which was asked for before anybody knew, is the same.
  const U stood = begun(stream, a.frame);
  return of(std::min(with_.most, stood ? stood + std::max(a.step, 1u) - 1 : a.step + 1))->describe(stream, a.frame);
}
U SumsSource::frames(U, U pos) const {
  std::lock_guard l(m_);
  const At a = at_.at(pos);
  return a.sums ? frames_.at(a.frame) : 0;
}
void SumsSource::told(U, U pos, std::span<const std::byte> words) {
  std::unique_lock l(m_);
  const At a = at_.at(pos);
  if (!with_.has.at(a.frame)) {
    if (with_.whole) l.unlock(), with_.whole(a.frame, 1);
    return;
  }
  traced::State state;
  if (words.size() < sizeof state) throw std::logic_error("a sum told less than it has to");
  std::memcpy(&state, words.data(), sizeof state);
  if (with_.heard) with_.heard(a.frame, state);
  if (a.sums) {
    states_[a.frame] = state;
    if (with_.whole) l.unlock(), with_.whole(a.frame, a.sums);
    return;
  }
  if (a.frame != frame_) return;  // its picture is on its way already
  if (words.size() < traced::told_bytes(state.parts)) throw std::logic_error("a sum told less than it has to");
  U good = 0;
  for (; good < state.parts; ++good) {
    traced::State::After after;
    std::memcpy(&after, words.data() + sizeof state + good * sizeof after, sizeof after);
    if (with_.enough(after)) break;
  }
  if (good < state.parts || ends(state)) {
    at_.push_back({frame_, 0, std::min(good + 2, with_.most)});
    ++frame_;
    next_frames();
  } else {
    at_.push_back({frame_, steps_++});
  }
  extend(std::move(l));
}

SummedSource::SummedSource(std::function<std::shared_ptr<loop::JobSource>(U)> of, U frames, std::function<void(loop::StreamMore)> extend)
    : of_(std::move(of)), extend_(std::move(extend)) {
  const auto first = of_(1);
  for (U k = 0; k < frames; ++k) counts_.push_back(first->frames(0, k));
}
void SummedSource::whole(U frame, U sums) {
  std::unique_lock l(m_);
  if (frame != sums_.size()) throw std::logic_error("a frame of sums out of its order");
  sums_.push_back(sums);
  const U now = U(sums_.size());
  l.unlock();
  extend_({.positions = now, .last = now == counts_.size()});
}
std::shared_ptr<const loop::Described> SummedSource::describe(U stream, U pos) {
  std::unique_lock l(m_);
  const U sums = sums_.at(pos);
  l.unlock();
  return of_(sums)->describe(stream, pos);
}

}  // namespace palladion::render::source
