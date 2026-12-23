// The pipelines of a device's implementations (exec.h, Pipelines): made before the frames, or beside them.
#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <mutex>
#include <system_error>
#include <thread>
#include <type_traits>
#include <utility>

#if defined(__linux__)
#include <sys/resource.h>
#elif defined(__APPLE__)
#include <pthread/qos.h>
#endif

#include "palladion/graph/exec.h"
#include "palladion/graph/preset.h"
#include "palladion/graph/registry.h"

namespace palladion::graph {
namespace {

using Desc = std::variant<gpu::ComputePipelineDesc, gpu::RenderPipelineDesc>;

std::shared_ptr<gpu::Pipeline> create(gpu::Device& device, const Desc& desc) {
  return std::visit(
      [&](const auto& d) -> std::shared_ptr<gpu::Pipeline> {
        if constexpr (std::is_same_v<std::decay_t<decltype(d)>, gpu::ComputePipelineDesc>) return device.computePipeline(d);
        else return device.renderPipeline(d);
      },
      desc);
}

// A thread that makes what no frame waits for gives way to every other of the process, and of the machine.
void give_way() {
#if defined(__linux__)
  setpriority(PRIO_PROCESS, 0, 19);  // of the calling thread alone, on Linux
#elif defined(__APPLE__)
  pthread_set_qos_class_self_np(QOS_CLASS_UTILITY, 0);
#endif
}

// Who waits for several slots. Under the maker's lock.
struct Asker {
  std::size_t left = 0;
  std::size_t first = ~std::size_t(0);  // the place of the first refused one
  std::string refused;
  std::function<void(const std::string&)> then;
};

}  // namespace

struct Pipelines::Slot final : gpu::Pipeline, std::enable_shared_from_this<Slot> {
  enum class State : std::uint8_t { Waiting, Making, Made, Refused };

  const std::shared_ptr<const void> item;  // holds `desc`
  const Desc& desc;
  const std::string owner;  // what a refusal says of it
  bool usual = false;       // Executable::usual. Written before the slot is a maker's
  std::atomic<State> state{State::Waiting};  // changed under the maker's lock
  std::shared_ptr<gpu::Pipeline> made;       // written before `state`
  std::string refused;                       // the same
  std::vector<std::pair<std::shared_ptr<Asker>, std::size_t>> askers;  // and the place each gave it. Under the maker's lock

  Slot(std::shared_ptr<const void> i, const Desc& d, std::string o) : item(std::move(i)), desc(d), owner(std::move(o)) {}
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
};

struct Pipelines::Maker {
  // Its threads hold it too, so that the last of them may still leave it when the maker goes.
  struct State {
    explicit State(gpu::Device& d) : device(d) {}
    gpu::Device& device;
    std::mutex m;
    std::condition_variable cv;
    std::deque<std::shared_ptr<Slot>> hurried, rest;
    std::uint32_t hurrying = 0, resting = 0;  // threads on either
    // What the sets have begun, by the registered item: the newest set's that has it. For as long as somebody holds either.
    struct Begun {
      std::weak_ptr<const void> item;
      std::vector<std::weak_ptr<Slot>> slots;
    };
    std::map<const void*, Begun> begun;
    bool stop = false;
  };
  const std::shared_ptr<State> s;

  explicit Maker(gpu::Device& d) : s(std::make_shared<State>(d)) {}
  Maker(const Maker&) = delete;
  Maker& operator=(const Maker&) = delete;
  ~Maker() {
    std::unique_lock l(s->m);
    s->stop = true;
    s->cv.notify_all();
    s->cv.wait(l, [&] { return !s->hurrying && !s->resting; });
  }

  static std::shared_ptr<Slot> take(std::deque<std::shared_ptr<Slot>>& from) {
    while (!from.empty()) {
      const std::shared_ptr<Slot> slot = std::move(from.front());
      from.pop_front();
      if (slot->state == Slot::State::Waiting) return slot;  // not one that was hurried, or that a base's queue had too
    }
    return nullptr;
  }

  // Until its queue is empty. A thread of the rest starts none while a frame waits for one.
  static void run(State& s, bool hurried) {
    std::unique_lock l(s.m);
    for (;;) {
      if (!hurried) s.cv.wait(l, [&] { return s.stop || !s.hurrying; });
      if (s.stop) return;
      const std::shared_ptr<Slot> slot = take(hurried ? s.hurried : s.rest);
      if (!slot) return;
      slot->state = Slot::State::Making;
      l.unlock();
      std::string why;
      std::shared_ptr<gpu::Pipeline> made;
      try {
        made = create(s.device, slot->desc);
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
      l.lock();
    }
  }

  // One more thread, under the lock. False where the host has none to give.
  bool start(bool hurried) {
    std::uint32_t& count = hurried ? s->hurrying : s->resting;
    ++count;
    try {
      std::thread([s = s, hurried] {
        if (!hurried) give_way();
        run(*s, hurried);
        const std::lock_guard l(s->m);
        --(hurried ? s->hurrying : s->resting);
        s->cv.notify_all();
      }).detach();
      return true;
    } catch (const std::system_error&) {
      --count;
      return false;
    }
  }

  std::shared_ptr<Slot> begun(const std::shared_ptr<const void>& item, std::size_t k) {
    const std::lock_guard l(s->m);
    const auto it = s->begun.find(item.get());
    return it == s->begun.end() || it->second.item.lock() != item ? nullptr : it->second.slots[k].lock();
  }

  // The most code first, which takes the longest: a frame that needs several has them when the last is there.
  static void longest_first(std::span<std::shared_ptr<Slot>> slots) {
    std::ranges::stable_sort(slots, std::greater{}, [](const std::shared_ptr<Slot>& x) { return x->code_size(); });
  }

  void begin(const Body& set, std::vector<std::shared_ptr<Slot>> slots, std::uint32_t threads) {
    const auto others = std::ranges::stable_partition(slots, [](const std::shared_ptr<Slot>& x) { return x->usual; });
    longest_first({slots.begin(), others.begin()});
    {
      const std::lock_guard l(s->m);
      std::erase_if(s->begun, [](const auto& x) { return x.second.item.expired(); });
      for (const auto& [_, e] : set.entries) s->begun[e.item.get()] = {e.item, {e.slots.begin(), e.slots.end()}};
      s->rest.insert(s->rest.begin(), slots.begin(), slots.end());
      while (s->resting < std::min<std::size_t>(std::max(threads, 1u), s->rest.size()) && start(false)) {}
      if (s->resting || slots.empty()) return;
    }
    run(*s, false);
  }

  void wait(std::span<const std::shared_ptr<Slot>> slots, bool hurry, std::function<void(const std::string&)> then) {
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
      const std::uint32_t most = std::max(2u, std::thread::hardware_concurrency());
      s->hurried.insert(s->hurried.end(), more.begin(), more.end());
      for (std::size_t k = 0; k < more.size() && s->hurrying < most && start(true); ++k) {}
      alone = !more.empty() && !s->hurrying;
      if (w->left && !alone) return;
    }
    if (alone) run(*s, true);
    else w->then(w->refused);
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
  // What `base` made is shared only for the same registered item: an implementation or fused form is immutable once
  // registered and shared by pointer between every snapshot made from the builder that registered it, so the item is
  // the executable's identity (its modules, entries, render state and pipeline order included). A set holds its items,
  // so an item's address is never another's while a set that names it lives.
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
      const Slot::State state = slot ? slot->state.load() : Slot::State::Refused;
      if (state == Slot::State::Refused || (state != Slot::State::Made && !begun)) {
        const auto it = std::ranges::find_if(all, [&](const auto& x) { return x->desc == e.pipelines[k]; });
        if (it != all.end()) {
          slot = *it;
        } else {
          slot = std::make_shared<Slot>(item, e.pipelines[k], owner + ": its pipeline " + std::to_string(k));
          todo.push_back(slot);
          slot->usual = std::ranges::find(e.usual, k) != e.usual.end();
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
        slot.made = create(device, slot.desc);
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
                                                  std::string* error, std::uint32_t threads, const ResolvedPreset* preset) {
  std::vector<std::shared_ptr<Slot>> todo;
  const auto out = collect(registry, device, base, error, preset, true, todo);
  if (!out) return nullptr;
  out->maker_ = base && base->maker_ ? base->maker_ : std::make_shared<Maker>(device);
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
  maker_->wait(slots, false, std::move(then));
}

void Pipelines::first(std::span<gpu::Pipeline* const> wanted, std::function<void(const std::string&)> then) const {
  if (!maker_) return then({});
  std::vector<std::shared_ptr<Slot>> slots;
  for (gpu::Pipeline* p : wanted)
    if (auto* slot = dynamic_cast<Slot*>(p)) slots.push_back(slot->shared_from_this());
  maker_->wait(slots, true, std::move(then));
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
