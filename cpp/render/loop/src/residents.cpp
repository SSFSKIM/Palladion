#include "residents.h"

#include <algorithm>
#include <cstring>
#include <exception>
#include <numeric>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace palladion::render::loop {

struct Residents::Content {
  ResidentKey key;
  RangeId id = 0;
  enum class State : std::uint8_t { New, Measuring, Known } state = State::New;  // under m_
  ResidentLayout layout;  // once Known
  // The store's. A recording reads `range` with no lock: an attempt's pin keeps it from before its instance is made
  // until its work is over, and Load and RetireRange run outside that.
  std::shared_ptr<gpu::ResidentRange> range;
  std::unique_ptr<gpu::Staged> staged;
  gpu::Lineage lineage, bothLineage;  // of a refusal that waits, for the retry: the range's, or its and its staging's
  std::uint64_t askBoth = 0;          // ... which it presents first, for so many bytes
};

struct Residents::Set final : ResidentSet {
  const Residents* store = nullptr;
  std::vector<std::shared_ptr<const Set>> parts;               // of a joined set, none of them joined itself
  std::vector<std::shared_ptr<Content>> contents;              // by place, as `ranges.needs`
  std::vector<std::shared_ptr<const ResidentLoader>> loaders;  // by place
  std::vector<std::uint32_t> places;                           // by the request's index
  std::vector<ResidentRequest> asked;                          // with no loaders, and none in a joined set
  RangeSet ranges;

  std::size_t size() const override { return contents.size(); }
  std::uint32_t place(std::size_t i) const override { return places.at(i); }
  const ResidentKey& key(std::uint32_t p) const override { return contents.at(p)->key; }
  const ResidentLayout& layout(std::uint32_t p) const override { return contents.at(p)->layout; }
  std::span<const std::uint64_t> pin(const graph::RecordContext& ctx) const override { return contents.empty() ? std::span<const std::uint64_t>{} : ctx.pin(group()); }
  gpu::Pin pin(const graph::RecordContext& ctx, std::uint32_t p) const override {
    const auto& c = contents.at(p);
    if (!c->range) unnamed(*c);
    return ctx.pin(c->range);
  }
  [[noreturn]] static void unnamed(const Content& c) {
    throw std::logic_error("resident content " + c.key.content.hex() + " read by a frame that did not name it");
  }
  // Every range of the set together, made when it is first read and again after one of them has gone (forget).
  std::shared_ptr<gpu::ResidentGroup> group() const {
    std::lock_guard l(groupM);
    if (!grouped) {
      std::vector<std::shared_ptr<gpu::ResidentRange>> of;
      of.reserve(contents.size());
      for (const auto& c : contents) {
        if (!c->range) unnamed(*c);
        of.push_back(c->range);
      }
      std::string why;
      if (!(grouped = store->dev_.group(of, &why))) throw std::logic_error("a set of resident contents: " + why);
    }
    return grouped;
  }
  // A group keeps the memory of the ranges it names, so it goes with the first of them that the store lets go.
  template <class F>
  void forget(F&& gone) const {
    if (std::ranges::none_of(ranges.needs, [&](const RangeNeed& n) { return gone(n.id); })) return;
    std::shared_ptr<gpu::ResidentGroup> old;
    std::lock_guard l(groupM);
    old.swap(grouped);
  }
  mutable std::mutex groupM;
  mutable std::shared_ptr<gpu::ResidentGroup> grouped;
  std::uint64_t handle(std::uint32_t p) const override {
    const auto& range = contents.at(p)->range;
    if (!range) throw std::logic_error("a handle asked of a set that no attempt has loaded");
    return range->handle();
  }
  std::uint64_t address(std::uint32_t p) const override {
    const auto& range = contents.at(p)->range;
    if (!range) throw std::logic_error("an address asked of a set that no attempt has loaded");
    return range->address();
  }
  bool serves(std::span<const ResidentRequest> requests) const {
    return std::ranges::equal(asked, requests, [](const ResidentRequest& a, const ResidentRequest& b) {
      return a.version == b.version && a.usage == b.usage && a.contents == b.contents && a.layout == b.layout;
    });
  }
};

namespace {
std::uint64_t word(const ir::Hash& h) {  // it is a BLAKE3 hash
  std::uint64_t w = 0;
  std::memcpy(&w, h.bytes.data(), sizeof w);
  return w;
}
std::uint64_t hashOf(std::span<const ResidentRequest> requests) {
  std::uint64_t h = 0;
  for (const ResidentRequest& r : requests) {
    h = (h ^ std::hash<std::string>{}(r.layout) ^ (std::uint64_t(r.version) << 8 | std::uint64_t(r.usage))) * 0x9e3779b97f4a7c15ull;
    for (const ir::Hash& c : r.contents) h = (h ^ word(c)) * 0x9e3779b97f4a7c15ull, h ^= h >> 32;
  }
  return h;
}
template <class Table>
void sweep(Table& t, std::size_t& at) {
  if (t.size() < at) return;
  std::erase_if(t, [](const auto& e) { return e.second.expired(); });
  at = 2 * t.size() + 64;
}
// A copy's time on the GPU, for the credit it takes (S6): 8 GB/s, less than any device's bus.
std::uint64_t copyNs(std::uint64_t bytes) { return bytes / 8; }
}  // namespace

std::shared_ptr<Residents::Content> Residents::content(const ResidentRequest& r, const ir::Hash& hash) {
  ResidentKey key{hash, r.layout, r.version, r.usage};
  std::weak_ptr<Content>& known = contents_[key];
  if (auto c = known.lock()) return c;
  auto c = std::make_shared<Content>();
  c->key = std::move(key);
  c->id = ++lastRange_;
  known = c;
  return c;
}

// Every range of a device lies in one type of memory, so the smallest tells.
std::string Residents::learnStaged() {
  const auto probe = dev_.allocate(dev_.residentBudget(), 1, "whether resident memory is mapped");
  const bool refused = probe->state() == gpu::RangeState::Refused;
  if (refused && !probe->refused().never()) return probe->refusal();
  staged_ = !refused && !probe->cpu();  // a budget that never holds the smallest range holds none, whichever it is
  return {};
}

bool Residents::staged() {
  std::lock_guard l(m_);
  if (!staged_)
    if (const std::string why = learnStaged(); !why.empty())
      throw std::runtime_error("the device did not say whether its resident memory is mapped: " + why);
  return *staged_;
}

// One thread measures a content; a thread that finds another at it goes on to the next, and waits for it at the end.
void Residents::measure(const ResidentLoader& loader, Content& c, bool wait) {
  using State = Content::State;
  {
    std::unique_lock l(m_);
    if (wait) measuredCv_.wait(l, [&] { return c.state != State::Measuring; });
    if (c.state != State::New) return;
    c.state = State::Measuring;
  }
  ResidentLayout layout;
  std::exception_ptr threw;
  try {
    layout = loader.measure(c.key.content);
    if (layout.texture.format != gpu::Format::Undefined && layout.bytes != gpu::textureBytes(layout.texture))
      throw std::logic_error(c.key.layout + " " + loader.name(c.key.content) + ": a texture's bytes are its levels'");
    if (!layout.bytes) throw std::runtime_error(c.key.layout + " " + loader.name(c.key.content) + " has no bytes");
  } catch (...) {
    threw = std::current_exception();
  }
  {
    std::lock_guard l(m_);
    if (!threw) c.layout = layout, ++measured_;
    c.state = threw ? State::New : State::Known;
  }
  measuredCv_.notify_all();
  if (threw) std::rethrow_exception(threw);
}

// The set there is for a request, compared outside the lock, since a set never changes. With the lock held where none is.
std::shared_ptr<const Residents::Set> Residents::known(std::span<const ResidentRequest> r, std::uint64_t h,
                                                       std::unique_lock<std::mutex>& l) const {
  std::vector<std::shared_ptr<const Set>> others;
  for (;;) {
    std::shared_ptr<const Set> next;
    const auto [first, last] = sets_.equal_range(h);
    for (auto it = first; it != last && !next; ++it)
      if (auto s = it->second.lock(); s && !std::ranges::count(others, s)) next = std::move(s);
    if (!next) return nullptr;
    l.unlock();
    if (next->serves(r)) return next;
    others.push_back(std::move(next));
    l.lock();
  }
}

std::vector<std::shared_ptr<const Residents::Set>> Residents::known() const {
  std::vector<std::shared_ptr<const Set>> out;
  for (const auto& [h, s] : sets_)
    if (auto set = s.lock()) out.push_back(std::move(set));
  for (const auto& [k, s] : joined_)
    if (auto set = s.lock()) out.push_back(std::move(set));
  return out;
}

void Residents::seal(Set& set, bool unmapped) const {
  std::uint64_t bytes = 0, staging = 0;
  set.ranges.needs.reserve(set.contents.size());
  for (const auto& c : set.contents) {
    // What the layer charges: the range and its staged copy are each rounded alike.
    const std::uint64_t charge = dev_.stagingCharge(c->layout.bytes);
    const bool stage = unmapped || c->layout.texture.format != gpu::Format::Undefined;
    set.ranges.needs.push_back({c->id, charge, stage, stage ? copyNs(charge) : 0, c->layout.writeNs});
    bytes += charge;
    if (stage) staging = std::max(staging, charge);
  }
  if (bytes + staging <= limit_) return;
  // It will end its job: say of what it is made.
  std::vector<std::size_t> largest(set.contents.size());
  std::iota(largest.begin(), largest.end(), std::size_t(0));
  const std::size_t n = std::min<std::size_t>(3, largest.size());
  std::partial_sort(largest.begin(), largest.begin() + n, largest.end(), [&](std::size_t a, std::size_t b) {
    return set.contents[a]->layout.bytes > set.contents[b]->layout.bytes;
  });
  for (std::size_t i = 0; i < n; ++i) {
    const Content& c = *set.contents[largest[i]];
    set.ranges.what += (i ? ", " : "") + c.key.layout + " " + set.loaders[largest[i]]->name(c.key.content) + " of " +
                       std::to_string(c.layout.bytes) + " bytes";
  }
}

std::shared_ptr<const ResidentSet> Residents::request(std::span<const ResidentRequest> requests) {
  for (const ResidentRequest& r : requests)
    if (!r.contents.empty() && !r.loader) throw std::invalid_argument("a resident request without a loader");
  const std::uint64_t h = hashOf(requests);
  auto set = std::make_shared<Set>();
  {
    std::unique_lock l(m_);
    if (auto s = known(requests, h, l)) return s;
    std::unordered_map<RangeId, std::uint32_t> places;
    for (const ResidentRequest& r : requests)
      for (const ir::Hash& hash : r.contents) {
        auto c = content(r, hash);
        const auto [at, fresh] = places.try_emplace(c->id, std::uint32_t(set->contents.size()));
        if (fresh) set->contents.push_back(std::move(c)), set->loaders.push_back(r.loader);
        set->places.push_back(at->second);
      }
    sweep(contents_, sweepContents_);
    set->ranges.id = ++lastSet_;
  }
  set->store = this;
  for (const ResidentRequest& r : requests) set->asked.push_back({r.layout, r.version, r.usage, r.contents, nullptr});
  for (const bool wait : {false, true})
    for (std::size_t i = 0; i < set->contents.size(); ++i) measure(*set->loaders[i], *set->contents[i], wait);
  seal(*set, staged());
  std::unique_lock l(m_);
  if (auto s = known(requests, h, l)) return s;  // another thread may have made it meanwhile: one set for both
  sets_.emplace(h, set);
  sweep(sets_, sweepSets_);
  return set;
}

std::shared_ptr<const ResidentSet> Residents::join(std::span<const std::shared_ptr<const ResidentSet>> given) {
  std::vector<std::shared_ptr<const Set>> parts;
  const auto add = [&](const std::shared_ptr<const Set>& s) {
    if (!std::ranges::count(parts, s)) parts.push_back(s);
  };
  std::shared_ptr<const ResidentSet> last;
  for (const auto& p : given) {
    if (!p) continue;
    const auto s = std::dynamic_pointer_cast<const Set>(p);
    if (!s || s->store != this) throw std::invalid_argument("a resident set of another store");
    last = p;
    if (s->parts.empty()) add(s);
    else std::ranges::for_each(s->parts, add);
  }
  if (parts.size() < 2) return last;
  std::vector<SetId> key;
  for (const auto& p : parts) key.push_back(p->ranges.id);
  auto set = std::make_shared<Set>();
  {
    std::lock_guard l(m_);
    if (const auto it = joined_.find(key); it != joined_.end())
      if (auto s = it->second.lock()) return s;
    set->ranges.id = ++lastSet_;
  }
  set->store = this;
  std::unordered_set<RangeId> named;
  for (const auto& p : parts)
    for (std::size_t i = 0; i < p->contents.size(); ++i)  // a content that two name is loaded by the first one's loader
      if (named.insert(p->contents[i]->id).second)
        set->contents.push_back(p->contents[i]), set->loaders.push_back(p->loaders[i]);
  set->places.resize(set->contents.size());
  std::iota(set->places.begin(), set->places.end(), 0u);
  set->parts = std::move(parts);
  seal(*set, staged());
  std::lock_guard l(m_);
  std::weak_ptr<const Set>& known = joined_[std::move(key)];
  if (auto s = known.lock()) return s;  // another thread made it meanwhile
  known = set;
  sweep(joined_, sweepJoined_);
  return set;
}

std::shared_ptr<const RangeSet> Residents::rangeSet(const std::shared_ptr<const ResidentSet>& set) const {
  const auto* s = dynamic_cast<const Set*>(set.get());
  if (!s || s->store != this) return nullptr;
  return {set, &s->ranges};
}

Residents::Load Residents::load(const ResidentSet& set, std::span<const RangeId> ids, const std::function<bool()>& stop) {
  const Set& s = static_cast<const Set&>(set);
  Load out;
  std::size_t at = 0;
  for (const RangeId id : ids) {
    if (stop()) return out;
    while (s.contents.at(at)->id != id) ++at;  // the ids come in the set's order
    Content& c = *s.contents[at];
    const ResidentLoader& loader = *s.loaders[at];
    const bool stage = s.ranges.needs[at].staged, texture = c.layout.texture.format != gpu::Format::Undefined;
    const std::uint64_t bytes = c.layout.bytes, charge = dev_.stagingCharge(bytes);
    const auto refuse = [&](const gpu::Refusal& why, std::string text, gpu::Lineage& of) {
      out.refused = why, out.text = std::move(text), out.asked = stage ? 2 * charge : charge;
      if (why.waits()) of = why.lineage();
    };
    std::string label = c.key.layout + " " + c.key.content.hex();
    try {
      label = c.key.layout + " " + loader.name(c.key.content);
    } catch (...) {
    }
    // A range and its staging are one ask, both had or neither. The range's own coming and going would call the staging's
    // ticket, and that of whoever else waits, and the retry come to the same refusal, on and on. So the wait is on one
    // for the bytes of both, taken once the range has gone, and the retry asks for those first. That says when to try,
    // not whether they fit: the two may lie in different memory, so a final no is the pair's own.
    const auto both = [&] {
      const auto probe = dev_.allocate(dev_.residentBudget(), c.askBoth, label + " and its staging", std::exchange(c.bothLineage, {}));
      const gpu::Refusal why = probe->refused();
      if (why.waits()) refuse(why, probe->refusal(), c.bothLineage);
      else c.askBoth = 0;
      out.final = why.never();
      return !why.waits();
    };
    if (c.askBoth && !both()) return out;
    std::shared_ptr<gpu::ResidentRange> range;
    std::unique_ptr<gpu::Staged> staged;
    std::span<std::byte> dst;
    for (int tries = 0;; ++tries) {
      range = texture ? dev_.allocateTexture(dev_.residentBudget(), c.layout.texture, label, std::exchange(c.lineage, {}))
                      : dev_.allocate(dev_.residentBudget(), bytes, label, std::exchange(c.lineage, {}), c.key.usage);
      if (range->state() == gpu::RangeState::Refused) {
        refuse(range->refused(), range->refusal(), c.lineage);
        return out;
      }
      dst = {range->cpu(), range->cpu() ? bytes : 0};
      if (!stage) break;
      staged = dev_.stage(range);
      dst = staged->bytes();
      if (!dst.empty()) break;
      const gpu::Refusal why = staged->refused();
      const std::string text = label + ": " + staged->refusal();
      staged.reset(), range.reset();
      dev_.reclaim();
      if (!why.waits() || why.obstacle() == gpu::RoomObstacle::Gate) {
        gpu::Lineage none;
        refuse(why, text, none);
        return out;
      }
      // No room for both will come, or there is some and still none for the copy, of a memory no ticket here speaks for.
      // This ends the job without the core's judgement of what other jobs hold: a device that maps its resident memory
      // comes here for textures alone.
      if (out.final || tries == 2) {
        out.final = true, out.asked = 2 * charge, out.text = text;
        return out;
      }
      // Of the budget, what both are charged; of the device, about what the layer makes for a copy of this size.
      c.askBoth = 2 * charge;
      if (why.obstacle() == gpu::RoomObstacle::Device) c.askBoth += std::max(charge, std::uint64_t(1) << 16);
      c.askBoth = std::min(c.askBoth, dev_.residentBudget().limit());
      if (!both()) return out;
    }
    out.final = false;
    try {
      if (dst.empty()) throw std::logic_error("the device maps no resident memory, and the store was not told");
      loader.write(c.key.content, c.layout, dst.first(bytes));
      if (!stage && !range->publish()) throw std::logic_error("the range could not be published");
    } catch (const std::exception& e) {
      out.threw = true, out.text = label + ": " + e.what();
      return out;
    } catch (...) {
      out.threw = true, out.text = label + ": its loader threw";
      return out;
    }
    c.range = std::move(range);
    c.staged = std::move(staged);
    std::lock_guard l(m_);
    there_.emplace(id, s.contents[at]);
    ++out.loaded;
  }
  return out;
}

bool Residents::commit(RangeId id) {
  std::unique_ptr<gpu::Staged> staged;
  {
    std::lock_guard l(m_);
    if (const auto it = there_.find(id); it != there_.end()) staged = std::move(it->second->staged);
  }
  return staged && staged->commit();
}

void Residents::retire(RangeId id) {
  std::shared_ptr<Content> c;
  std::vector<std::shared_ptr<const Set>> sets;
  {
    std::lock_guard l(m_);
    const auto it = there_.find(id);
    if (it == there_.end()) return;
    c = std::move(it->second);
    there_.erase(it);
    sets = known();
  }
  for (const auto& s : sets) s->forget([&](RangeId r) { return r == id; });
  c->staged.reset();
  c->range->retire();
  c->range.reset();
}

void Residents::clear() {
  decltype(there_) there;
  std::vector<std::shared_ptr<const Set>> sets;
  {
    std::lock_guard l(m_);
    there.swap(there_);
    sets = known();
  }
  for (const auto& s : sets) s->forget([](RangeId) { return true; });
  for (auto& [id, c] : there) c->staged.reset(), c->range->retire(), c->range.reset();
}

std::shared_ptr<gpu::ResidentRange> Residents::range(RangeId id) const {
  std::lock_guard l(m_);
  const auto it = there_.find(id);
  return it == there_.end() ? nullptr : it->second->range;
}

std::shared_ptr<gpu::ResidentRange> Residents::range(const ResidentSet& set, std::uint32_t place) const {
  return range(static_cast<const Set&>(set).contents.at(place)->id);
}

Residents::Counts Residents::counts() const {
  std::lock_guard l(m_);
  Counts n{0, 0, there_.size(), measured_};
  for (const auto& [h, s] : sets_) n.sets += !s.expired();
  for (const auto& [k, s] : joined_) n.sets += !s.expired();
  for (const auto& [k, c] : contents_) n.contents += !c.expired();
  return n;
}

}  // namespace palladion::render::loop
