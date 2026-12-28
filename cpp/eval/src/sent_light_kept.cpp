#include "palladion/eval/sent_light_kept.h"

#include <algorithm>
#include <utility>

namespace palladion::eval {

std::optional<KeptSentLight::Next> KeptSentLight::find(const ir::Hash& state) {
  const std::lock_guard lock(mutex_);
  const auto at = entries_.find(state);
  if (at == entries_.end()) return std::nullopt;
  at->second.used = ++clock_;
  found_ += at->second.next.result != nullptr;
  return at->second.next;
}

void KeptSentLight::keep(const ir::Hash& state, Next next) {
  Entry e{std::move(next), sizeof(Entry) + sizeof(ir::Hash), 0};
  if (const SentLight* r = e.next.result.get()) e.bytes += r->numbers.size() * sizeof(SentLight::Place) + r->places.size() * sizeof(r->places[0]) + r->reaches.size() * sizeof(r->reaches[0]) + r->frames.size() * sizeof(r->frames[0]);
  const std::lock_guard lock(mutex_);
  e.used = ++clock_;
  Entry& to = entries_[state];
  bytes_ += e.bytes - to.bytes;
  to = std::move(e);
  while (bytes_ > most_ && entries_.size() > 1) {
    const auto oldest = std::ranges::min_element(entries_, {}, [](const auto& x) { return x.second.used; });
    bytes_ -= oldest->second.bytes;
    entries_.erase(oldest);
  }
}

std::shared_ptr<const SceneWatch> KeptSentLight::watched(const ir::Hash& by) const {
  const std::lock_guard lock(mutex_);
  const auto at = std::ranges::find(watches_, by, [](const auto& x) { return x.first; });
  return at == watches_.end() ? nullptr : at->second;
}

void KeptSentLight::keep(const ir::Hash& by, SceneWatch watch) {
  constexpr std::size_t kMost = 256;
  auto held = std::make_shared<const SceneWatch>(std::move(watch));
  const std::lock_guard lock(mutex_);
  std::erase_if(watches_, [&](const auto& x) { return x.first == by; });
  if (watches_.size() == kMost) watches_.erase(watches_.begin());
  watches_.emplace_back(by, std::move(held));
}

KeptSentLight::Counts KeptSentLight::counts() const {
  const std::lock_guard lock(mutex_);
  return {std::size_t(std::ranges::count_if(entries_, [](const auto& x) { return x.second.next.result != nullptr; })), found_, watches_.size()};
}

KeptSentLight::Turn::Turn(KeptSentLight& of, const ir::Hash& state) : of_(of), state_(state) {
  std::unique_lock lock(of_.mutex_);
  of_.done_.wait(lock, [&] { return !of_.measured_.contains(state_); });
  of_.measured_.insert(state_);
}
KeptSentLight::Turn::~Turn() {
  {
    const std::lock_guard lock(of_.mutex_);
    of_.measured_.erase(state_);
  }
  of_.done_.notify_all();
}

}  // namespace palladion::eval
