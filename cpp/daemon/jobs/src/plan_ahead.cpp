// plan_ahead.h.
#include "plan_ahead.h"

#include <algorithm>
#include <exception>
#include <mutex>
#include <utility>

#include "mixed.h"
#include "palladion/render/loop/engine.h"

namespace palladion::daemon::jobs::detail {

namespace source = palladion::render::source;
using namespace std::chrono_literals;

namespace {

// Frames that one thread describes at a time, one after another: the first costs the most, since the others are described
// by what changed. Under a chunk's length over the threads, so that the first chunk is soon there. In a short film, and
// towards the end of any, fewer, so that every thread has some; but no fewer than kFewest, nor than one first frame costs.
constexpr std::int64_t kBlock = 24, kFewest = 4;
// Pictures still to be drawn of the chunks that the draw has, for it not to wait for the next: some windows of the engine's.
constexpr std::size_t kEnough = 128;

// What a description holds outside its block, about: the frame's record, its cards, the shaders' calls, and what a formula
// reads. Not the 3D draws that many frames share (Run3::serial), of which there is one list for as long as nothing in it
// changes.
std::size_t bytes_of(const scene::FrameDescription& d) {
  std::size_t out = sizeof d;
  for (const auto& e : d.effects) out += sizeof *e + e->values.capacity() * sizeof(std::uint32_t);
  if (d.around)  // its key views are many frames'
    out += sizeof *d.around + d.around->still.capacity() + d.around->moving.capacity() * sizeof(scene::Around::Box);
  if (!d.scene3) return out;
  out += sizeof *d.scene3 + d.scene3->lamps.capacity() * sizeof(scene::Lamp) + d.scene3->runs.capacity() * sizeof(scene::Scene3::Placed);
  for (const scene::Scene3::Placed& p : d.scene3->runs)
    if (!p.run->serial && p.run->formula)
      for (const scene::Draw3& x : p.run->draws) out += x.kernel.params.capacity() * sizeof(float);
  for (const scene::Card& c : d.scene3->cards)
    out += sizeof c + c.plane.capacity() * sizeof(c.plane[0]) + (c.content ? c.content->draws.capacity() * sizeof(scene::Draw2) : 0);
  return out;
}

}  // namespace

class PlanAhead::Describing {
 public:
  Describing(std::uint32_t of, std::shared_ptr<const scene::OpenedScene> opened, const source::Blur& blur)
      : package(of), scene(std::move(opened)), worker(scene, {.memo_entries = 1024, .memo_bytes = std::size_t(8) << 20}),
        proves(blur.only_3d && !scene->shows_3d() && !scene->has_world() ? eval::Shutter{} : blur.shutter), lights(lights_of(scene, blur)) {}
  const std::uint32_t package;
  const std::shared_ptr<const scene::OpenedScene> scene;
  source::Describer worker;
  const eval::Shutter proves;  // of frames that need not all be under the shutter, what the frame's start alone would
  const std::shared_ptr<const scene::LightScenes> lights;
};

// A block that a thread is at: it takes the frames one by one, and another thread may be given the later half of what is left.
// Every frame is one thread's.
class PlanAhead::Running {
 public:
  Running(const Block& b, Cost& cost) : block(b), cost_(cost), end_(b.first + b.count), at_(b.first), since_(Clock::now()) {}
  const Block block;

  // The next frame, or none.
  std::optional<std::int64_t> take() {
    std::lock_guard l(m_);
    if (at_ == end_) return std::nullopt;
    return at_++;
  }
  // Nanoseconds that another thread would take from this one, over what its first frame costs it: none where that isn't known.
  double worth() const {
    std::lock_guard l(m_);
    const double pace = std::max(cost_.next(), nexts_ ? double(next_ns_) / double(nexts_) : 0);
    return cost_.first() > 0 ? double(half()) * pace - cost_.first() : 0;
  }
  Block split() {
    std::lock_guard l(m_);
    Block out = block;
    out.count = half(), out.first = end_ -= out.count;
    out.goes_on = block.goes_on || out.first > block.first;  // all of it, where its thread hasn't begun
    out.order += std::uint64_t(out.first - block.first);
    return out;
  }
  // The frame it took is known. `described`: not by the frame before alone.
  void told(bool described) {
    std::lock_guard l(m_);
    const auto now = Clock::now();
    const std::int64_t took = std::chrono::nanoseconds(now - std::exchange(since_, now)).count();
    if (went_) {
      cost_.next_ns += took, ++cost_.nexts;
      next_ns_ += took, ++nexts_;
    } else if (described) {
      cost_.first_ns += took, ++cost_.firsts;
      went_ = true;
    }
  }
  void waited() { since_ = Clock::now(); }  // for others, which is no frame's cost

 private:
  // Its thread is in the middle of a frame, so of an odd number the other has one more.
  std::int64_t half() const { return (end_ - at_ + 1) / 2; }
  Cost& cost_;
  mutable std::mutex m_;
  std::int64_t end_, at_;
  std::int64_t next_ns_ = 0, nexts_ = 0;  // of its frames after the first it described
  bool went_ = false;                     // that one is done
  Clock::time_point since_;               // its thread's
};

PlanAhead::PlanAhead(With with)
    : with_(std::move(with)), processors_(render::loop::usableCpus()), few_(std::max<std::size_t>(1, processors_ / 4)),
      most_held_(memory_share()), plans_(with_.packages.size()), costs_(std::make_unique<Cost[]>(with_.packages.size())) {
  for (const Part& p : with_.parts) {
    Progress at;
    at.of = p;
    const auto part = std::uint32_t(parts_.size());
    // These frames, and those they may be made from.
    const auto shows = [&](std::uint32_t package, std::int64_t from, std::int64_t count) {
      const PackageFacts& facts = with_.packages[package].facts;
      std::int64_t first = from, end = from + count;
      for (std::int64_t f = from; with_.blur.beside && f < from + count; ++f)
        for (const std::int64_t at : graph::frames_beside(f, facts.frames, facts.jumps))
          if (at != graph::kNoFrame) first = std::min(first, at), end = std::max(end, at + 1);
      if (!stretches_.empty())
        if (Stretch& s = stretches_.back(); s.part == part && s.package == package && first >= s.first && first <= s.first + s.count)
          return void(s.count = std::max(s.count, end - s.first));
      stretches_.push_back({part, package, first, end - first});
    };
    if (p.mixed.empty()) {
      for (const std::int64_t b : with_.packages[p.package].facts.beats) at.beats.push_back(b - p.first);
      shows(p.package, p.first, p.count);
    } else {
      at.mixed.resize(p.mixed.size());
      for (const W::MixedFrame& m : p.mixed) shows(m.package(), m.frame(), 1);
      for (const W::MixedFrame& m : p.mixed)
        if (m.over() == W::Over::Picture) shows(m.over_package(), m.over_frame(), 1);
    }
    parts_.push_back(std::move(at));
  }
  for (const Stretch& s : stretches_) to_describe_ += s.count;
  for (std::size_t t = 0; t < processors_; ++t) threads_.emplace_back([this, t] { work(t); });
}

void PlanAhead::stop() {
  {
    std::lock_guard l(m_);
    stop_ = true;
  }
  moved_.notify_all();
  for (std::thread& t : threads_) t.join();
  threads_.clear();
}

std::span<const ir::Hash> PlanAhead::keys_of(const Progress& p) const {
  if (!p.of.mixed.empty()) return p.mixed;
  const std::shared_ptr<PlannedFrames>& plan = plans_[p.of.package];
  return plan ? plan->keys().subspan(std::size_t(p.of.first), std::size_t(p.of.count)) : std::span<const ir::Hash>();
}

bool PlanAhead::planned() const {
  if (!looks_.empty() || busy_) return false;
  return failure_ || first_part_ == parts_.size();
}

std::size_t PlanAhead::held() const {
  std::size_t out = 0;
  for (const auto& b : blocks_) out += b->counts().held_bytes;
  std::lock_guard l(kept_m_);
  return out + kept_bytes_;
}

void PlanAhead::fail(Failure f) {
  if (!failure_ || f.order < failure_->order) failure_ = std::move(f);
}

std::optional<PlanAhead::Block> PlanAhead::next(std::size_t thread) {
  if (failure_) return std::nullopt;  // those before it are under way
  const std::size_t to_draw = to_draw_ + ready_pictures_, threads = to_draw < kEnough ? processors_ : few_;
  if (thread >= threads) return std::nullopt;
  if (stretch_ == stretches_.size()) return share();
  Stretch& s = stretches_[stretch_];
  if (!plans_[s.package]) return std::nullopt;
  std::erase_if(blocks_, [](const auto& b) { return b.use_count() == 1 && !b->counts().held; });
  const bool full = held() >= most_held_;
  if (full && to_draw) return std::nullopt;  // the draw makes room
  const Cost& cost = costs_[s.package];
  const std::int64_t fewest = cost.next() > 0 ? std::clamp(std::int64_t(cost.first() / cost.next()), kFewest, kBlock) : kFewest;
  const std::int64_t each = std::clamp((to_describe_ + std::int64_t(threads) - 1) / std::int64_t(threads), fewest, kBlock);
  Block b;
  static_cast<Stretch&>(b) = {s.part, s.package, s.first + at_, std::min(each, s.count - at_)};
  b.order = order_, b.keep = !full, b.goes_on = at_ > 0;
  order_ += std::uint64_t(b.count), to_describe_ -= b.count;
  last_part_ = std::max<std::size_t>(last_part_, s.part);
  if ((at_ += b.count) == s.count) ++stretch_, at_ = 0;
  return b;
}

// Where another thread takes the most.
std::optional<PlanAhead::Block> PlanAhead::share() {
  Running* of = nullptr;
  double most = 0;
  for (Running* r : running_)
    if (const double worth = r->worth(); worth > most) of = r, most = worth;
  if (!of) return std::nullopt;
  Block b = of->split();
  return b.count ? std::optional(b) : std::nullopt;  // its thread may have come to the end meanwhile
}

void PlanAhead::advance() {
  for (std::size_t i = first_part_; i < parts_.size() && i <= last_part_; ++i) {
    Progress& p = parts_[i];
    if (p.cut == p.of.count) {
      if (i == first_part_) ++first_part_;
      continue;
    }
    const auto known = [&](std::uint32_t package, std::int64_t frame) { return plans_[package] && plans_[package]->known(std::size_t(frame)); };
    for (; p.known < p.of.count; ++p.known) {
      if (p.of.mixed.empty()) {
        if (!known(p.of.package, p.of.first + p.known)) break;
        continue;
      }
      const W::MixedFrame& m = p.of.mixed[std::size_t(p.known)];
      const bool two = m.over() == W::Over::Picture;
      if (!known(m.package(), m.frame()) || (two && !known(m.over_package(), m.over_frame()))) break;
      p.mixed[std::size_t(p.known)] = mixed_key(m, plans_[m.package()]->keys()[std::size_t(m.frame())],
                                                two ? plans_[m.over_package()]->keys()[std::size_t(m.over_frame())] : ir::Hash{});
    }
    // A cut needs what follows it for a window or two, so a few frames more seldom settle one.
    if (p.known == p.looked || (p.known < p.of.count && p.known - p.looked < with_.rule.window / 4)) continue;
    p.looked = p.known;
    const std::span<const ir::Hash> keys = keys_of(p);
    for (const media::ChunkRange& r : media::chunkRangesSoFar(keys.first(std::size_t(p.known)), p.of.count, p.beats, with_.rule, p.cut)) {
      Chunk c{.part = std::uint32_t(i), .first = r.first, .count = r.count, .keys = keys.subspan(std::size_t(r.first), std::size_t(r.count)), .key = {}};
      c.key = with_.name(c.keys);
      for (std::size_t k = 0; k < c.keys.size(); ++k) c.pictures += !k || c.keys[k] != c.keys[k - 1];
      Chunk& made = p.chunks.emplace_back(std::move(c));
      p.cut = r.first + r.count;
      if (const auto [it, fresh] = named_.emplace(made.key, &made); fresh) {
        looks_.push_back(&made);
      } else {  // the same pictures stand elsewhere in the film
        const Chunk& other = *it->second;
        const Part &here = p.of, &there = parts_[other.part].of;
        made.there = true;
        // Of the same frames, the descriptions are that one's to be drawn from.
        if (here.package != there.package || here.first + made.first != there.first + other.first || !here.mixed.empty() || !there.mixed.empty())
          let_go(p, made);
      }
    }
    if (i == first_part_ && p.cut == p.of.count) ++first_part_;
  }
}

void PlanAhead::settle(Chunk& c, bool there) {
  c.there = there;
  let_go(parts_[c.part], c);
  if (there) return;
  ready_.push_back(&c);
  ready_pictures_ += c.pictures;
}

void PlanAhead::let_go(const Progress& p, const Chunk& c) {
  std::vector<Kept> gone;  // freed outside the lock
  std::lock_guard l(kept_m_);
  const auto drop = [&](std::uint32_t package, std::int64_t frame) {
    const auto it = kept_.find({package, frame});
    if (it == kept_.end()) return;
    kept_bytes_ -= it->second.bytes;
    gone.push_back(std::move(it->second));
    kept_.erase(it);
  };
  for (std::int64_t k = 0; k < c.count; ++k) {
    // A run of equal frames is drawn at its first.
    if (p.of.mixed.empty()) {
      if (c.there || (k && c.keys[std::size_t(k)] == c.keys[std::size_t(k - 1)])) drop(p.of.package, p.of.first + c.first + k);
      continue;
    }
    const W::MixedFrame& m = p.of.mixed[std::size_t(c.first + k)];
    if (!c.there) continue;
    drop(m.package(), m.frame());
    if (m.over() == W::Over::Picture) drop(m.over_package(), m.over_frame());
  }
}

std::shared_ptr<const scene::FrameDescription> PlanAhead::description(std::uint32_t package, std::int64_t frame) {
  std::lock_guard l(kept_m_);
  const auto it = kept_.find({package, frame});
  if (it == kept_.end()) return nullptr;
  kept_bytes_ -= it->second.bytes;
  auto out = std::move(it->second.description);
  kept_.erase(it);
  return out;
}

void PlanAhead::open(std::uint32_t package) {
  auto plan = begun_plan(with_.packages[package].file, with_.blur);
  std::lock_guard l(m_);
  plans_[package] = std::move(plan);
}

bool PlanAhead::describe(Running& running, std::unique_ptr<Describing>& at, Failure& f) {
  const Block& b = running.block;
  PlannedFrames* plan = nullptr;
  {
    std::lock_guard l(m_);
    plan = plans_[b.package].get();
  }
  f.part = b.part, f.package = b.package;
  // Of a frame that is only read, no description is kept. (A passage may keep some, three to each side: they go with the plan.)
  const auto& shown = with_.parts[b.part];
  const auto drawn = [&](std::int64_t frame) { return !shown.mixed.empty() || (frame >= shown.first && frame < shown.first + shown.count); };
  std::optional<Shown> last;  // of the frame before, if this block has it
  if (b.goes_on && plan->told(std::size_t(b.first - 1))) last = plan->shown(std::size_t(b.first - 1));
  while (const std::optional<std::int64_t> taken = stop_ ? std::nullopt : running.take()) {
    const std::int64_t frame = *taken;
    if (plan->told(std::size_t(frame))) {
      last = plan->shown(std::size_t(frame));
      continue;
    }
    if (with_.give_way && with_.give_way()) {
      while (!stop_ && with_.give_way()) std::this_thread::sleep_for(1ms);
      running.waited();
    }
    if (!at || at->package != b.package) {
      at.reset();
      at = std::make_unique<Describing>(b.package, opened_scene(with_.packages[b.package].file), with_.blur);
      std::lock_guard l(m_);
      blocks_.push_back(at->worker.blocks());
    }
    if (last && at->scene->holds_between(frame - 1, frame, at->proves)) {
      plan->tell_as_before(std::size_t(frame), *last);
      running.told(false);
      continue;
    }
    const auto description = at->worker.describe(frame, with_.blur, f.said);
    if (!description) {
      f.order = b.order + std::uint64_t(frame - b.first);
      return false;
    }
    const Shown now = shown_by(*at->scene, *description, with_.blur, frame, at->lights.get());
    if (b.keep && !(last && last->key == now.key) && drawn(frame)) {
      const std::size_t bytes = bytes_of(*description);
      std::lock_guard l(kept_m_);
      if (kept_.try_emplace({b.package, frame}, Kept{description, bytes}).second) kept_bytes_ += bytes;
    }
    // Last: from here on the frame may be settled, and its description asked for.
    plan->tell(std::size_t(frame), now, description->loose);
    running.told(true);
    last = now;
  }
  return true;
}

void PlanAhead::work(std::size_t thread) {
  std::unique_ptr<Describing> at;
  std::unique_lock l(m_);
  const auto unlocked = [&](std::uint64_t order, const auto& f) {
    ++busy_;
    l.unlock();
    Failure failed;
    failed.order = order;
    bool well = false;
    try {
      well = f(failed);
    } catch (...) {
      failed.thrown = std::current_exception();
    }
    l.lock();
    --busy_;
    if (!well) fail(std::move(failed));
    advance();
    moved_.notify_all();
    return well;
  };
  while (!stop_ && !planned()) {
    if (opening_ < plans_.size()) {
      const std::uint32_t package = opening_++;
      unlocked(0, [&](Failure& f) {
        f.package = package;
        open(package);
        return true;
      });
      ++open_;
      moved_.notify_all();
    } else if (!looks_.empty()) {
      Chunk& c = *looks_.front();
      looks_.pop_front();
      bool there = false;
      unlocked(~std::uint64_t(0), [&](Failure&) {
        there = with_.there(c);
        return true;
      });
      settle(c, there);
      moved_.notify_all();
    } else if (const std::optional<Block> b = next(thread)) {
      Running running(*b, costs_[b->package]);
      running_.push_back(&running);
      unlocked(b->order, [&](Failure& f) { return describe(running, at, f); });
      std::erase(running_, &running);
    } else {
      // Some of what it waits for is told by nobody: memory the draw let go of, and frames that another request describes.
      moved_.wait_for(l, 10ms);
      advance();
    }
  }
  moved_.notify_all();
}

std::vector<source::Brought> PlanAhead::brought() {
  std::unique_lock l(m_);
  moved_.wait(l, [&] { return open_ == plans_.size() || (planned() && failure_); });
  std::vector<source::Brought> out;
  for (const auto& p : plans_) out.push_back(p ? p->brought : source::Brought{});
  return out;
}

std::vector<const PlanAhead::Chunk*> PlanAhead::take(std::chrono::milliseconds most) {
  std::unique_lock l(m_);
  moved_.wait_for(l, most, [&] { return !ready_.empty() || planned(); });
  ready_pictures_ = 0;
  return std::exchange(ready_, {});
}

bool PlanAhead::over() const {
  std::lock_guard l(m_);
  return ready_.empty() && planned();
}

std::optional<std::uint32_t> PlanAhead::failed(ir::Diagnostics& d) const {
  std::lock_guard l(m_);
  if (!failure_) return std::nullopt;
  if (failure_->thrown) try {
      std::rethrow_exception(failure_->thrown);
    } catch (const JobError& e) {
      if (with_.packages.size() == 1) throw;
      throw JobError(with_.packages[failure_->package].file.path.string() + ": " + e.what());
    }
  for (const ir::Diagnostic& i : failure_->said.items()) d.add(*i.code, i.message);
  return failure_->part;
}

std::span<const ir::Hash> PlanAhead::keys(std::size_t part) const {
  std::lock_guard l(m_);
  const Progress& p = parts_[part];
  const std::span<const ir::Hash> all = keys_of(p);
  return all.first(std::min(all.size(), std::size_t(p.known)));
}

std::vector<const PlanAhead::Chunk*> PlanAhead::chunks(std::size_t part) const {
  std::lock_guard l(m_);
  std::vector<const Chunk*> out;
  for (const Chunk& c : parts_[part].chunks) out.push_back(&c);
  return out;
}

bool PlanAhead::whole(std::size_t part) const {
  std::lock_guard l(m_);
  return parts_[part].cut == parts_[part].of.count;
}

void PlanAhead::report_loose(ir::Diagnostics& d) const {
  std::lock_guard l(m_);
  for (std::uint32_t i = 0; i < plans_.size(); ++i) {
    const eval::LooseCurves loose = plans_[i]->loose();
    if (loose.empty()) continue;
    std::vector<std::pair<std::int64_t, std::int64_t>> shown;
    for (const Progress& p : parts_) {
      if (!p.of.mixed.empty()) shown.push_back(frames_shown(i, p.of.mixed));
      else if (p.of.package == i) shown.emplace_back(p.of.first, p.of.first + p.of.count);
    }
    std::ranges::sort(shown);
    for (std::size_t k = 0; k < shown.size();) {
      auto [first, end] = shown[k];
      while (++k < shown.size() && shown[k].first <= end) end = std::max(end, shown[k].second);
      detail::report_loose(with_.packages[i].file, loose, d, first, end);
    }
  }
}

}  // namespace palladion::daemon::jobs::detail
