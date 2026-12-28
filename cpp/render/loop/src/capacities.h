// The sizes that frames have shown their GPU buffers to need (graph::CapacityTable), kept by whose frames they were: a scene
// is sized for itself, whatever else the engine draws before it or beside it.
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <utility>

#include "palladion/graph/instance.h"
#include "palladion/render/loop/core.h"

namespace palladion::render::loop {

// By name (Described::sizedAs) and capacity: the most that a frame needed of the last four jobs whose frames used it. A
// need that has fallen, as after an edit, is so forgotten with the jobs that had it. Where a first frame's guess is not
// known to be too small for that, it says nothing: the guess leaves room for the frames to come, and this does not. The
// names used last are kept; one that has gone is drawn as one never seen. A name may be of several scenes, one to a line: a
// frame of all their pictures, which are drawn with one size. Until such frames have shown what they need themselves, that
// is the most that the scenes' own frames did, and it teaches those nothing. Where a name's frames
// have found no guess too small, what its next larger picture needed goes before the guess (from_larger). Read and learned
// from pool threads, and from the hooks of a recording, which may outlive the engine.
class Capacities {
 public:
  // `most`: of names' capacities. One takes about 300 bytes, and a scene of one size ten or so of them.
  explicit Capacities(std::size_t most = 1 << 14) : most_(most) {}

  std::optional<std::uint64_t> get(std::string_view name, const graph::CapacityId& id) const {
    std::lock_guard l(m_);
    const auto most = [](const Needs& n) { return std::ranges::max(n.by, {}, &Need::most).most; };
    const auto shown = [&](std::string_view of) {  // its own frames found a guess too small
      const Needs* n = find(of, id);
      return n && most(*n) >= n->past;
    };
    const auto size = size_of(name, id, most);
    if (size && (shown(name) || !name.contains('\n'))) return size;
    std::uint64_t larger = std::max(size.value_or(0), from_larger(name, id, most));
    if (name.contains('\n'))
      for (const auto scene : std::views::split(name, '\n'))
        if (const std::string_view of(scene); !shown(of)) larger = std::max(larger, from_larger(of, id, most));
    return larger ? std::optional(larger) : std::nullopt;
  }
  // How many pixels a preset's pictures have.
  void drawn_at(const ir::Hash& preset, std::uint64_t pixels) {
    std::lock_guard l(m_);
    if (pixels_.size() >= kMostPresets && !pixels_.contains(preset)) pixels_.clear();
    pixels_[preset] = pixels;
  }
  // What a node's own capacity takes (Fragment::node_capacities): not an estimate from other frames, so it has no spare,
  // no history and no name: the node's hash says whose it is. Forgotten, it is found again, by one more
  // retry or one more product larger than it has to be (graph::Verdict::smaller).
  std::optional<std::uint64_t> fact(const graph::CapacityId& id) const {
    std::lock_guard l(m_);
    const auto it = facts_.find(id);
    return it == facts_.end() ? std::nullopt : std::optional(it->second);
  }
  // What this job's own frames needed alone.
  std::optional<std::uint64_t> own(std::string_view name, JobId job, const graph::CapacityId& id) const {
    std::lock_guard l(m_);
    return size_of(name, id, [job](const Needs& n) {
      const auto it = std::ranges::find(n.by, job, &Need::job);
      return it == n.by.end() ? 0 : it->most;
    });
  }
  // What a frame's size did not hold.
  void learn(std::string_view name, JobId job, const graph::CapacityId& id, std::uint64_t demand) {
    std::lock_guard l(m_);
    if (!id.node.is_zero()) return fact(id, demand);
    Needs& n = at(name, id);
    n.past = std::min(n.past, demand);  // a size read here is no less than the guess, so this is above it as well
    n.need(job, demand);
  }
  // What one that held its size needed.
  void needed(std::string_view name, JobId job, const graph::CapacityId& id, std::uint64_t demand) {
    std::lock_guard l(m_);
    if (!id.node.is_zero()) return fact(id, demand);
    at(name, id).need(job, demand);
  }
  // Of a job that asked for more than there is: no later one starts from that.
  void forget(JobId job) {
    std::lock_guard l(m_);
    for (auto& [name, of] : names_)
      for (auto& [id, n] : of.needs) std::ranges::fill(std::ranges::remove(n.by, job, &Need::job), Need{});
  }
  std::size_t size() const {
    std::lock_guard l(m_);
    return size_;
  }

 private:
  struct Need {
    JobId job = 0;
    std::uint64_t most = 0;  // 0: of no job
  };
  struct Needs {
    std::array<Need, 4> by{};                // the job whose frame needed it last first
    std::uint64_t past = ~std::uint64_t(0);  // the least that was more than the guess
    void need(JobId job, std::uint64_t demand) {
      const auto it = std::ranges::find(by, job, &Need::job);
      if (it == by.end()) {
        std::shift_right(by.begin(), by.end(), 1);
        by.front() = {job, 0};
      } else {
        std::rotate(by.begin(), it, it + 1);
      }
      by.front().most = std::max(by.front().most, demand);
    }
  };
  struct Name {
    std::map<graph::CapacityId, Needs> needs;
    std::uint64_t used = 0;
  };
  // `most`: of what a name's frames needed, 0 for nothing.
  std::optional<std::uint64_t> size_of(std::string_view name, const graph::CapacityId& id, const auto& most) const {
    std::uint64_t of_name = 0, of_scenes = 0, past = ~std::uint64_t(0);
    if (const Needs* n = find(name, id)) of_name = most(*n), past = n->past;
    if (name.contains('\n'))
      for (const auto scene : std::views::split(name, '\n'))
        if (const Needs* n = find(std::string_view(scene), id)) of_scenes = std::max(of_scenes, most(*n)), past = std::min(past, n->past);
    // Of one that needed a little less than a scene's too small guess showed, nobody knows if the guess holds it.
    const std::uint64_t size = of_name >= past ? of_name : of_scenes;
    return size >= past ? std::optional(size) : std::nullopt;
  }
  // Of the smallest picture that has at least as many pixels, whose guess was too small. A guess goes by a picture's pixels, so
  // this one's is as likely too small, and each size a frame finds too small has it drawn once more. A smaller picture
  // needs more of a pixel, by no more than its side is shorter: edges are as many as the side is long, and what lights a
  // large picture's pixels in pairs or fours lights each of a small one's. And some guesses are the same for any picture, at most kFloor: the larger one's need is
  // past such a guess, so it is no less here. `name`: of one scene, or a joined one as it is.
  std::uint64_t from_larger(std::string_view name, const graph::CapacityId& id, const auto& most) const {
    const std::uint64_t pixels = pixels_of(id);
    const auto of = names_.find(name);
    if (!pixels || of == names_.end()) return 0;
    std::uint64_t nearest = ~std::uint64_t(0), size = 0;
    const auto same = [&](const graph::CapacityId& x) { return x.kind == id.kind && x.implementation == id.implementation && x.role == id.role; };
    for (auto it = of->second.needs.lower_bound({id.kind, id.implementation, id.role}); it != of->second.needs.end() && same(it->first); ++it) {
      const std::uint64_t at = pixels_of(it->first), needed = most(it->second);
      if (at < pixels || at > nearest || needed < it->second.past || needed >= graph::kUnmeetableDemand) continue;
      size = at < nearest ? needed : std::max(size, needed), nearest = at;
    }
    return std::max(std::uint64_t(std::ceil(double(size) * std::sqrt(double(pixels) / double(nearest)))), std::min(size, kFloor));
  }
  // 0: nobody said.
  std::uint64_t pixels_of(const graph::CapacityId& id) const {
    if (id.extent[0] && id.extent[1]) return std::uint64_t(id.extent[0]) * id.extent[1];
    const auto at = pixels_.find(id.preset);
    return at == pixels_.end() ? 0 : at->second;
  }
  const Needs* find(std::string_view name, const graph::CapacityId& id) const {
    const auto of = names_.find(name);
    if (of == names_.end()) return nullptr;
    const auto it = of->second.needs.find(id);
    return it == of->second.needs.end() ? nullptr : &it->second;
  }
  Needs& at(std::string_view name, const graph::CapacityId& id) {
    auto of = names_.find(name);
    if (of == names_.end() || !of->second.needs.contains(id)) {
      // Whole names go, this one's other capacities too where it is the only one.
      while (size_ && size_ >= most_) {
        const auto oldest = std::ranges::min_element(names_, {}, [](const auto& n) { return n.second.used; });
        size_ -= oldest->second.needs.size();
        names_.erase(oldest);
      }
      of = names_.try_emplace(std::string(name)).first;
      ++size_;
    }
    of->second.used = ++uses_;
    return of->second.needs[id];
  }

  void fact(const graph::CapacityId& id, std::uint64_t demand) {
    if (facts_.size() >= kMostFacts && !facts_.contains(id)) facts_.clear();
    std::uint64_t& f = facts_[id];
    f = std::max(f, demand);
  }

  static constexpr std::size_t kMostFacts = 1 << 16, kMostPresets = 1 << 10;
  static constexpr std::uint64_t kFloor = 1 << 15;
  const std::size_t most_;
  mutable std::mutex m_;
  std::map<std::string, Name, std::less<>> names_;
  std::size_t size_ = 0;
  std::uint64_t uses_ = 0;
  std::map<graph::CapacityId, std::uint64_t> facts_;  // by node
  std::map<ir::Hash, std::uint64_t> pixels_;          // of a preset's pictures
};

// How much of what the table holds a position asks for (FixedCapacities).
struct Sized {
  bool own = false;   // only what frames of its own job needed, or else a first frame's guess
  bool bare = false;  // nothing to spare (EngineOptions::capacityMargin)
};

// The table as one instantiation reads it: with `spare` percent more than it holds, and with what earlier jobs' frames
// needed beside this one's own. Neither says for certain what this frame needs, so one that its sizes would keep from
// being made or admitted is made again with less of either. A capacity is read once, though another frame may teach the
// table a new size meanwhile. The table keeps what frames demanded, so the spare does not grow from frame to frame.
class FixedCapacities final : public graph::CapacityTable {
 public:
  FixedCapacities(Capacities& of, std::string name, JobId job, std::uint32_t spare, Sized at)
      : of_(of), name_(std::move(name)), job_(job), spare_(spare), at_(at) {}
  std::optional<std::uint64_t> get(const graph::CapacityId& id) const override {
    auto it = read_.find(id);
    if (!id.node.is_zero()) return it != read_.end() ? it->second : read_.emplace(id, of_.fact(id)).first->second;
    if (small_) return 1;
    if (it == read_.end()) {
      const auto own = of_.own(name_, job_, id), all = at_.own ? own : of_.get(name_, id);
      older_ |= all != own;
      it = read_.emplace(id, all).first;
    }
    if (!it->second) return std::nullopt;
    const std::uint64_t needed = *it->second;
    const std::uint64_t more = at_.bare ? 0 : needed / 100 * spare_ + (needed % 100 * spare_ + 99) / 100;
    if (!more || needed >= graph::kUnmeetableDemand - more) return needed;  // the mark of a demand nothing meets stays it
    spared_ = true;
    return needed + more;
  }
  void learn(const graph::CapacityId& id, std::uint64_t demand) override { of_.learn(name_, job_, id, demand); }
  Sized at() const { return at_; }
  void small() { small_ = true; }  // EngineOptions::startSmall
  bool older() const { return older_; }  // whether an earlier job made anything that was read larger
  bool may_shrink() const { return spared_ || older_; }
  // Whether frames have since shown a need that half the room to spare doesn't hold, or that a first frame's guess
  // doesn't. The other half is for what this one needs beyond them. Read once its walk has ended.
  bool outgrown() const {
    return std::ranges::any_of(read_, [&](const auto& r) {
      const auto& [id, was] = r;
      const auto now = at_.own ? of_.own(name_, job_, id) : of_.get(name_, id);
      return now && (!was || *now > *was + (at_.bare ? 0 : *was / 200 * spare_ + *was % 200 * spare_ / 200));
    });
  }
  void shrink() {
    if (spared_) at_.bare = true, spared_ = false;
    else use_own();
  }
  void use_own() {
    at_ = {.own = true, .bare = false};
    older_ = spared_ = false;
    read_.clear();
  }

 private:
  Capacities& of_;
  const std::string name_;
  const JobId job_;
  std::uint32_t spare_;
  Sized at_;
  mutable bool spared_ = false, older_ = false;
  bool small_ = false;
  mutable std::map<graph::CapacityId, std::optional<std::uint64_t>> read_;
};

}  // namespace palladion::render::loop
