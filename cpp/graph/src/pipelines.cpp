// The pipelines of a device's implementations (exec.h, Pipelines): made before the frames, or beside them.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <system_error>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"

namespace palladion::graph {
namespace {

// Who waits for several slots. Under the maker's lock.
struct Asker {
  std::size_t left = 0;
  std::size_t first = ~std::size_t(0);  // the place of the first refused one
  std::string refused;
  std::function<void(const std::string&)> then;
  std::shared_ptr<const void> edit;  // held where somebody sits before the frame (Maker::State::edits)
};

// What PALLADION_WARM_THREADS says; 0 where it says nothing.
std::uint32_t said_threads() {
  const char* const v = std::getenv("PALLADION_WARM_THREADS");
  return v ? std::uint32_t(std::clamp(std::atoi(v), 1, 64)) : 0;
}

}  // namespace

struct Pipelines::Slot final : gpu::Pipeline, std::enable_shared_from_this<Slot> {
  enum class State : std::uint8_t { Waiting, Making, Made, Refused };

  const std::shared_ptr<const void> item;  // holds `desc`
  const PipelineDesc& desc;
  const std::string owner;  // what a refusal says of it
  std::atomic<State> state{State::Waiting};  // changed under the maker's lock
  std::shared_ptr<gpu::Pipeline> made;       // written before `state`
  std::string refused;                       // the same
  std::vector<std::pair<std::shared_ptr<Asker>, std::size_t>> askers;  // and the place each gave it. Under the maker's lock

  Slot(std::shared_ptr<const void> i, const PipelineDesc& d, std::string o) : item(std::move(i)), desc(d), owner(std::move(o)) {}
  const std::string& label() const override {
    return std::visit([](const auto& d) -> const std::string& { return d.label; }, desc);
  }
  const gpu::ShaderModule& module() const override { return *code(); }
  std::uint32_t groupThreads() const override { return 0; }

  const std::shared_ptr<const gpu::ShaderModule>& code() const {
    return std::visit([](const auto& d) -> const std::shared_ptr<const gpu::ShaderModule>& { return d.module; }, desc);
  }
  std::size_t code_size() const { return code() ? std::max(code()->spirv.size(), code()->msl.size()) : 0; }
  gpu::Pipeline* pipeline() const { return state.load(std::memory_order_acquire) == State::Made ? made.get() : nullptr; }
  // By this a slot is looked up for a description, and `is` says whether it is the one: the same code, wherever it lies, and all else alike.
  static std::string name_of(const PipelineDesc& d) {
    return std::visit([](const auto& x) { return (x.module ? x.module->id : std::string()) + "\n" + x.label; }, d);
  }
  bool is(const PipelineDesc& other) const {
    return std::visit([&]<class D>(const D& mine) {
      const D* const its = std::get_if<D>(&other);
      if (!its || !mine.module || !its->module) return false;
      if (mine.module == its->module) return mine == *its;
      if (mine.module->id != its->module->id || mine.module->spirv != its->module->spirv || mine.module->msl != its->module->msl) return false;
      D x = *its;
      x.module = mine.module;
      return mine == x;
    }, desc);
  }
};

struct Pipelines::Maker {
  enum class For : std::uint8_t { Waiting, Later, Nobody };
  // Its threads hold it too, so that the last of them may still leave it when the maker goes.
  struct State {
    State(gpu::Device& d, std::function<bool()> i) : device(d), idle(std::move(i)) {}
    gpu::Device& device;
    const std::function<bool()> idle;  // whether what nobody asked for may be begun; empty: always
    std::mutex m;
    std::condition_variable cv;
    // What a frame waits for, and what a later one will.
    std::array<std::deque<std::shared_ptr<Slot>>, 2> queues;
    std::deque<std::shared_ptr<Slot>>& of(For f) { return queues[std::size_t(f)]; }
    // What nobody has asked for: as long as a set has it, since it may be long until its turn comes.
    std::deque<std::weak_ptr<Slot>> rest;
    std::size_t size(For f) const { return f == For::Nobody ? rest.size() : queues[std::size_t(f)].size(); }
    std::array<std::uint32_t, 3> threads{};  // on each of the three
    std::weak_ptr<const void> edits;  // there while an edit's frame waits: who asks holds it, and may go before it is told
    std::uint32_t& on(For f) { return threads[std::size_t(f)]; }
    // What the sets have begun, by the registered item: the newest set's that has it. For as long as somebody holds either.
    struct Begun {
      std::weak_ptr<const void> item;
      std::vector<std::weak_ptr<Slot>> slots;
    };
    std::map<const void*, Begun> begun;
    // The same slots by what they are made of (Slot::name_of), for as long as a set has them: a package that is opened again is registered
    // anew, with the engine's kernels that draw beside its own, and each has its code from there.
    std::unordered_multimap<std::string, std::weak_ptr<Slot>> alike;
    bool stop = false;
  };
  const std::shared_ptr<State> s;
  // On how many threads what a frame waits for is made: as many as the host has processors, where nobody says fewer.
  const std::uint32_t every;

  Maker(gpu::Device& d, std::function<bool()> idle, std::uint32_t most)
      : s(std::make_shared<State>(d, std::move(idle))), every(most ? most : std::max(2u, std::thread::hardware_concurrency())) {}
  Maker(const Maker&) = delete;
  Maker& operator=(const Maker&) = delete;
  ~Maker() {
    // What the queues still hold goes here, and not with the last thread to leave: the device may go next.
    decltype(s->queues) left;
    std::unique_lock l(s->m);
    s->stop = true;
    s->cv.notify_all();
    s->cv.wait(l, [&] { return s->threads == decltype(s->threads){}; });
    left.swap(s->queues);
    l.unlock();
  }

  // By their code: where there are more than processors, the longest should not begin last.
  static void longest_first(auto& slots) {
    std::ranges::stable_sort(slots, std::greater{}, [](const std::shared_ptr<Slot>& x) { return x->code_size(); });
  }
  static std::shared_ptr<Slot> held(const std::shared_ptr<Slot>& slot) { return slot; }
  static std::shared_ptr<Slot> held(const std::weak_ptr<Slot>& slot) { return slot.lock(); }
  static std::shared_ptr<Slot> take(auto& from) {
    while (!from.empty()) {
      const std::shared_ptr<Slot> slot = held(from.front());
      from.pop_front();
      if (slot && slot->state == Slot::State::Waiting) return slot;  // not one that was hurried, or that a base's queue had too
    }
    return nullptr;
  }
  // Leaves of the rest what is still to be made for somebody.
  static void sweep(State& s) {
    std::erase_if(s.rest, [](const std::weak_ptr<Slot>& x) {
      const std::shared_ptr<Slot> slot = x.lock();
      return !slot || slot->state != Slot::State::Waiting;
    });
  }

  // Until its queue is empty, under the lock but while it makes one. What nobody asked for is not begun while a frame waits,
  // or a later one's are to be made, or somebody draws: who has the device says so, and is asked now and then.
  // None has a lower priority: one of the rest under way may be the next that a frame waits for, and on a host with
  // other work it was then seen to take 9 s in place of 1.
  static void run(State& s, For whom, std::unique_lock<std::mutex>& l) {
    constexpr std::chrono::milliseconds kAsks(100);
    const auto may = [&] { return s.stop || (!s.on(For::Waiting) && !s.on(For::Later) && (!s.idle || s.idle())); };
    for (;;) {
      if (whom == For::Nobody)
        while (!may()) {
          sweep(s);
          if (s.rest.empty()) return;
          s.cv.wait_for(l, kAsks);
        }
      if (whom == For::Later)
        while (!s.stop && !s.edits.expired()) s.cv.wait_for(l, kAsks);
      if (s.stop) return;
      const std::shared_ptr<Slot> slot = whom == For::Nobody ? take(s.rest) : take(s.of(whom));
      if (!slot) return;
      slot->state = Slot::State::Making;
      l.unlock();
      std::string why;
      std::shared_ptr<gpu::Pipeline> made;
      try {
        made = make_pipeline(s.device, slot->desc);
      } catch (const std::exception& e) {
        why = std::string(": ") + e.what();
      } catch (...) {
      }
      std::vector<std::shared_ptr<Asker>> over;
      l.lock();
      slot->made = std::move(made);
      if (!slot->made) slot->refused = slot->owner + " was refused by the device" + why;
      slot->state = slot->made ? Slot::State::Made : Slot::State::Refused;
      for (auto& [w, at] : slot->askers) {
        if (!slot->made && at < w->first) w->first = at, w->refused = slot->refused;
        if (!--w->left) over.push_back(std::move(w));
      }
      slot->askers.clear();
      l.unlock();
      for (const auto& w : over) w->then(w->refused);
      over.clear();
      s.cv.notify_all();  // for who waits for an edit's to be over
      l.lock();
    }
  }

  // Threads for a queue, up to `most`, under the lock. False where it has work and the host gives it none.
  bool start(For whom, std::size_t most) {
    std::uint32_t& count = s->on(whom);
    for (std::size_t k = 0, all = s->size(whom); k < all && count < most; ++k) {
      ++count;
      try {
        std::thread([s = s, whom] {
          std::unique_lock l(s->m);
          run(*s, whom, l);
          --s->on(whom);
          s->cv.notify_all();
        }).detach();
      } catch (const std::system_error&) {
        --count;
        break;
      }
    }
    return count || !s->size(whom);
  }
  std::shared_ptr<Slot> begun(const std::shared_ptr<const void>& item, std::size_t k) {
    const std::lock_guard l(s->m);
    const auto it = s->begun.find(item.get());
    return it == s->begun.end() || it->second.item.lock() != item ? nullptr : it->second.slots[k].lock();
  }

  std::shared_ptr<Slot> alike(const PipelineDesc& desc) {
    const std::lock_guard l(s->m);
    const auto [from, to] = s->alike.equal_range(Slot::name_of(desc));
    for (auto it = from; it != to; ++it)
      if (std::shared_ptr<Slot> slot = it->second.lock(); slot && slot->state != Slot::State::Refused && slot->is(desc)) return slot;
    return nullptr;
  }

  void begin(const Body& set, const std::vector<std::shared_ptr<Slot>>& slots, std::uint32_t threads) {
    std::unique_lock l(s->m);
    std::erase_if(s->alike, [](const auto& x) { return x.second.expired(); });
    for (const std::shared_ptr<Slot>& slot : slots) s->alike.emplace(Slot::name_of(slot->desc), slot);
    std::erase_if(s->begun, [](const auto& x) { return x.second.item.expired(); });
    for (const auto& [_, e] : set.entries) s->begun[e.item.get()] = {e.item, {e.slots.begin(), e.slots.end()}};
    if (!threads) return;
    sweep(*s);
    s->rest.insert(s->rest.begin(), slots.begin(), slots.end());
    // This thread may be one that draws, for which `idle` would wait: then they are made as frames ask for them.
    if (!start(For::Nobody, threads) && !s->idle) run(*s, For::Nobody, l);
  }

  // Before a frame waits for them. Where the host gives no thread they are made when one does. On a quarter of the
  // processors: those under way can't be put aside when an edit's frame comes, and on all 16 they made its picture 3 s
  // later than on 4, while the film that they are for gained 1 s of 27.
  void later(std::span<const std::shared_ptr<Slot>> slots) {
    const std::lock_guard l(s->m);
    auto& queue = s->of(For::Later);
    for (const std::shared_ptr<Slot>& slot : slots)
      if (slot->state == Slot::State::Waiting && std::ranges::find(queue, slot) == queue.end()) queue.push_back(slot);
    longest_first(queue);
    start(For::Later, std::max(2u, every / 4));
  }

  void wait(std::span<const std::shared_ptr<Slot>> slots, bool hurry, bool edit, std::function<void(const std::string&)> then) {
    const auto w = std::make_shared<Asker>();
    w->then = std::move(then);
    bool alone = false;  // no thread but this one to make them
    {
      const std::lock_guard l(s->m);
      std::vector<std::shared_ptr<Slot>> more;
      for (std::size_t at = 0; at < slots.size(); ++at) {
        const std::shared_ptr<Slot>& slot = slots[at];
        switch (slot->state) {
          case Slot::State::Made: continue;
          case Slot::State::Refused:
            if (at < w->first) w->first = at, w->refused = slot->refused;
            continue;
          case Slot::State::Waiting:
            if (hurry) more.push_back(slot);
            [[fallthrough]];
          case Slot::State::Making: ++w->left, slot->askers.emplace_back(w, at);
        }
      }
      longest_first(more);
      auto& queue = s->of(For::Waiting);
      queue.insert(edit ? queue.begin() : queue.end(), more.begin(), more.end());
      if (edit && w->left && !(w->edit = s->edits.lock())) s->edits = w->edit = std::make_shared<int>();
      alone = !more.empty() && !start(For::Waiting, every);
      if (w->left && !alone) return;
    }
    if (!alone) return w->then(w->refused);
    std::unique_lock l(s->m);
    run(*s, For::Waiting, l);
  }
};

void Pipelines::Body::finish() {
  for (auto& [_, e] : entries)
    for (std::size_t k = 0; k < e.slots.size(); ++k) e.made[k] = e.slots[k]->made.get();
  complete.store(true, std::memory_order_release);
}

std::shared_ptr<Pipelines> Pipelines::collect(const RegistrySnapshot& registry, gpu::Device& device, const Pipelines* base,
                                              std::string* error, const ResolvedPreset* preset, bool begun,
                                              std::vector<std::shared_ptr<Slot>>& todo) {
  const auto fail = [&](std::string m) {
    if (error) *error = std::move(m);
    return nullptr;
  };
  if (base && base->device_ != &device) return fail("the base set was warmed on another device");
  const gpu::DeviceClass cls = device.deviceClass();
  if (preset && gpu_class(preset->table.device_class) != cls)
    return fail("preset '" + preset->table.name + "' was resolved for another device class than " + gpu::className(cls));
  auto out = std::make_shared<Pipelines>();
  out->device_ = &device;
  std::vector<std::shared_ptr<Slot>> all;  // each once
  // What `base` made is shared for the same registered item: an implementation or fused form is immutable once
  // registered and shared by pointer between every snapshot made from the builder that registered it, so the item is
  // the executable's identity (its modules, entries, render state and pipeline order included). A set holds its items,
  // so an item's address is never another's while a set that names it lives. A set that is begun shares by the pipeline's own
  // description too, code and all (Maker::alike): of an item that was registered anew.
  const auto add = [&](std::shared_ptr<const void> item, const Executable& e, std::string kind, std::string id) {
    const Entry* before = nullptr;
    if (base)
      if (const auto it = base->body_->entries.find(std::pair(kind, id)); it != base->body_->entries.end() && it->second.item == item)
        before = &it->second;
    Entry entry;
    const std::string owner = kind.empty() ? "fused form '" + id + "'" : "implementation '" + id + "' of kind '" + kind + "'";
    for (std::size_t k = 0; k < e.pipelines.size(); ++k) {
      std::shared_ptr<Slot> slot = begun && base && base->maker_ ? base->maker_->begun(item, k) : nullptr;
      if (!slot && before) slot = before->slots[k];
      if (!slot && begun && base && base->maker_) slot = base->maker_->alike(e.pipelines[k]);
      const Slot::State state = slot ? slot->state.load() : Slot::State::Refused;
      if (state == Slot::State::Refused || (state != Slot::State::Made && !begun)) {
        const auto it = std::ranges::find_if(all, [&](const auto& x) { return x->desc == e.pipelines[k]; });
        if (it != all.end()) {
          slot = *it;
        } else {
          slot = std::make_shared<Slot>(item, e.pipelines[k], owner + ": its pipeline " + std::to_string(k));
          todo.push_back(slot);
        }
      }
      if (std::ranges::find(all, slot) == all.end()) all.push_back(slot);
      gpu::Pipeline* const made = slot->pipeline();
      entry.early.push_back(made ? made : slot.get());
      entry.slots.push_back(std::move(slot));
    }
    entry.item = std::move(item);
    entry.made.resize(entry.slots.size());
    out->held_ += entry.slots.size();
    out->body_->entries.emplace(std::pair(std::move(kind), std::move(id)), std::move(entry));
  };
  const auto chosen = [&](std::string_view kind, std::string_view group) { return !preset || preset->group(kind) == group; };
  for (const auto& ip : registry.implementations()) {
    const Implementation& i = *ip;
    if (!i.runs_on(cls) || !chosen(i.kind, i.group_id())) continue;
    if (!std::all_of(i.needs.begin(), i.needs.end(), [&](const Need& n) { return n.holds(device.facts()); })) continue;
    add(ip, i.exec, i.kind, i.id);
  }
  for (const auto& [_, f] : registry.fused_)
    if (f->runs_on(cls) && std::ranges::all_of(f->chain, [&](const ChainLink& l) { return chosen(l.kind, l.group); }))
      add(f, f->exec, "", f->id);
  out->created_ = todo.size();
  return out;
}

std::shared_ptr<const Pipelines> Pipelines::warm(const RegistrySnapshot& registry, gpu::Device& device, const Pipelines* base,
                                                 std::string* error, std::uint32_t threads, const ResolvedPreset* preset) {
  std::vector<std::shared_ptr<Slot>> todo;
  const auto out = collect(registry, device, base, error, preset, false, todo);
  if (!out) return nullptr;
  if (!threads) threads = said_threads();
  // Threads take the next one in order, so when one is refused every earlier one has been taken, and is finished.
  std::vector<std::exception_ptr> threw(todo.size());
  std::atomic<std::size_t> next{0};
  std::atomic<bool> stop{false};
  const auto work = [&]() noexcept {
    while (!stop) {
      const std::size_t at = next.fetch_add(1);
      if (at >= todo.size()) return;
      Slot& slot = *todo[at];
      try {
        slot.made = make_pipeline(device, slot.desc);
      } catch (...) {
        threw[at] = std::current_exception();
      }
      slot.state = slot.made ? Slot::State::Made : Slot::State::Refused;
      if (!slot.made) stop = true;
    }
  };
  {
    std::vector<std::jthread> beside;
    try {
      while (beside.size() + 1 < std::min<std::size_t>(threads, todo.size())) beside.emplace_back(work);
    } catch (const std::system_error&) {  // no more threads to be had: those there are make them all
    }
    work();
  }
  for (std::size_t at = 0; at < std::min(next.load(), todo.size()); ++at) {
    if (todo[at]->made) continue;
    if (threw[at]) std::rethrow_exception(threw[at]);
    if (error) *error = todo[at]->owner + " was refused by the device";
    return nullptr;
  }
  out->body_->finish();
  return out;
}

std::shared_ptr<const Pipelines> Pipelines::begin(const RegistrySnapshot& registry, gpu::Device& device, const Pipelines* base,
                                                  std::string* error, std::uint32_t threads, const ResolvedPreset* preset,
                                                  std::function<bool()> idle) {
  std::vector<std::shared_ptr<Slot>> todo;
  const auto out = collect(registry, device, base, error, preset, true, todo);
  if (!out) return nullptr;
  out->maker_ = base && base->maker_ ? base->maker_ : std::make_shared<Maker>(device, std::move(idle), threads ? 0 : said_threads());
  // Not the set, whose end a thread of the maker's could not wait for.
  out->settled([body = std::weak_ptr(out->body_)](const std::string& refused) {
    if (const auto b = body.lock(); b && refused.empty()) b->finish();
  });
  out->maker_->begin(*out->body_, std::move(todo), threads);
  return out;
}

void Pipelines::settled(std::function<void(const std::string&)> then) const {
  if (!maker_) return then({});
  std::vector<std::shared_ptr<Slot>> slots;
  for (const auto& [_, e] : body_->entries) slots.insert(slots.end(), e.slots.begin(), e.slots.end());
  maker_->wait(slots, false, false, std::move(then));
}

bool Pipelines::refused() const {
  return maker_ && !complete() && std::ranges::any_of(body_->entries, [](const auto& x) {
    return std::ranges::any_of(x.second.slots, [](const auto& slot) { return slot->state.load() == Slot::State::Refused; });
  });
}

bool Pipelines::covers(const Pipelines& other) const {
  std::unordered_set<const Slot*> mine;
  for (const auto& [_, e] : body_->entries)
    for (const auto& slot : e.slots) mine.insert(slot.get());
  return std::ranges::all_of(other.body_->entries, [&](const auto& x) {
    return std::ranges::all_of(x.second.slots, [&](const auto& slot) { return mine.contains(slot.get()); });
  });
}

std::vector<std::shared_ptr<Pipelines::Slot>> Pipelines::slots_of(std::span<gpu::Pipeline* const> wanted) {
  std::vector<std::shared_ptr<Slot>> slots;
  for (gpu::Pipeline* p : wanted)
    if (auto* slot = dynamic_cast<Slot*>(p)) slots.push_back(slot->shared_from_this());
  return slots;
}

void Pipelines::first(std::span<gpu::Pipeline* const> wanted, std::function<void(const std::string&)> then, bool edit) const {
  if (!maker_) return then({});
  maker_->wait(slots_of(wanted), true, edit, std::move(then));
}

void Pipelines::later(std::span<gpu::Pipeline* const> wanted) const {
  if (maker_) maker_->later(slots_of(wanted));
}

std::string Pipelines::await_all() const {
  std::vector<gpu::Pipeline*> all;
  for (const auto& [_, e] : body_->entries)
    for (const auto& slot : e.slots) all.push_back(slot.get());
  return await(all);
}

std::string Pipelines::await(std::span<gpu::Pipeline* const> wanted) const {
  const auto said = std::make_shared<std::promise<std::string>>();  // which the maker's thread may still be in
  first(wanted, [said](const std::string& refused) { said->set_value(refused); });
  return said->get_future().get();
}

const std::vector<gpu::Pipeline*>* Pipelines::of(std::string_view kind, std::string_view id) const {
  const auto it = body_->entries.find(std::pair(std::string(kind), std::string(id)));
  return it == body_->entries.end() ? nullptr : &list(it->second);
}

const std::vector<gpu::Pipeline*>* Pipelines::of(const Implementation& i) const {
  const auto it = body_->entries.find(std::pair(i.kind, i.id));
  return it == body_->entries.end() || it->second.item.get() != &i ? nullptr : &list(it->second);
}

const std::vector<gpu::Pipeline*>* Pipelines::of(const FusedForm& f) const {
  const auto it = body_->entries.find(std::pair(std::string(), f.id));
  return it == body_->entries.end() || it->second.item.get() != &f ? nullptr : &list(it->second);
}

bool Pipelines::stands_in(const gpu::Pipeline* p) { return dynamic_cast<const Slot*>(p) != nullptr; }

bool Pipelines::fill(std::span<gpu::Pipeline*> pipelines) {
  bool all = true;
  for (gpu::Pipeline*& p : pipelines)
    if (const auto* slot = dynamic_cast<const Slot*>(p)) {
      if (gpu::Pipeline* const made = slot->pipeline()) p = made;
      else all = false;
    }
  return all;
}

}  // namespace palladion::graph
