#include "card.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <utility>

namespace palladion::sim {

using gpu::Access;

namespace {

constexpr std::uint32_t kUnderWay = 2;
// The frame's keys. What is written from here and what comes back are of each submission.
constexpr std::uint32_t kState = 1, kSecond = 2, kTurns = 3, kRecord = 4, kFrom = 5, kBack = 6;
constexpr std::uint64_t kTurnsBytes = 64;

gpu::SlotDecl slot(gpu::Memory memory, std::uint32_t key, std::uint64_t bytes) {
  gpu::SlotDecl s;
  s.memory = memory, s.key = key, s.bytes = bytes;
  return s;
}

}  // namespace

std::shared_ptr<gpu::ResidentRange> resident(gpu::Device& device, const std::vector<std::uint8_t>& bytes, const std::string& what) {
  auto range = device.allocate(device.residentBudget(), bytes.size(), what.c_str(), {});
  if (!range || range->state() == gpu::RangeState::Refused) throw std::runtime_error("the card has no room for " + what + ": " + (range ? range->refusal() : std::string()));
  const auto staged = device.stage(range);
  if (!staged || staged->bytes().size() < bytes.size()) throw std::runtime_error("the card has no room for " + what + ": " + (staged ? staged->refusal() : std::string()));
  std::memcpy(staged->bytes().data(), bytes.data(), bytes.size());
  if (!staged->commit()) throw std::runtime_error(what + " could not be brought to the card: " + staged->refusal());
  return range;
}

void Pipelines::all() {
  const bool each = std::getenv("PLD_SIM_EACH") != nullptr;  // as Card has it
  std::atomic<std::size_t> next = 0;
  const auto work = [&] {
    for (std::size_t i; (i = next++) < asked_.size();) {
      const auto from = std::chrono::steady_clock::now();
      const Asked& a = asked_[i];
      *a.into = device_.computePipeline({a.module, a.entry, std::string("sim.") + a.entry});
      if (each) std::fprintf(stderr, "sim.%s: made in %.2f s\n", a.entry, std::chrono::duration<double>(std::chrono::steady_clock::now() - from).count());
    }
  };
  std::vector<std::thread> beside;
  for (std::size_t n = std::min<std::size_t>({std::max(1u, std::thread::hardware_concurrency()), 16, asked_.size()}); n > 1; --n) beside.emplace_back(work);
  work();
  for (std::thread& t : beside) t.join();
  for (const Asked& a : asked_)
    if (!*a.into) throw std::runtime_error("the card made no pipeline of the kernel " + std::string(a.entry) + " (" + whose_ + ")");
  asked_.clear();
}

Card::Card(gpu::Device& device, Sizes sizes, std::shared_ptr<gpu::ResidentRange> constant) : device_(device), sizes_(sizes), constant_(std::move(constant)) { admit(); }

void Card::wait_all() {
  flush();
  wait(0);
}

Card::~Card() {
  for (const auto& [kernel, t] : took_) std::fprintf(stderr, "%s: %.2f ms at most, %.2f at least, %.0f in all %u\n", kernel.c_str(), t.most, t.least, t.all, t.n);
  std::unique_lock lock(done_->m);
  done_->cv.wait(lock, [&] { return done_->under_way == 0; });
  lock.unlock();
  if (frame_) frame_->release();
}

void Card::admit() {
  gpu::PassGraph g;
  g.slots = {slot(gpu::Memory::Scratch, kState, sizes_.state), slot(gpu::Memory::Scratch, kSecond, std::max<std::uint64_t>(sizes_.kept, 4)), slot(gpu::Memory::Scratch, kTurns, kTurnsBytes)};
  for (std::uint32_t i = 0; i < 3; ++i) {
    g.uses.push_back({i, Access::Write, gpu::kStageCopy});
    g.passes.push_back({gpu::PassKind::Fill, i, 1});
  }
  g.lists = {{0, 3}}, g.segments = {{0, 1}};
  gpu::Reservation need = device_.need(g);
  // The records, what is written from here and what comes back, of the submissions under way and of the one being recorded.
  const auto room = [](std::uint64_t bytes) { return (bytes + 65535) / 65536 * 65536 + 65536; };
  need.stream += (kUnderWay + 1) * room(sizes_.record) + room(sizes_.from), need.readback += (kUnderWay + 1) * room(sizes_.back);
  gpu::Admission a = device_.admit(device_.frameBudget(), need);
  for (int i = 0; !a.frame && i < 200; ++i) {  // others' frames end
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
    a = device_.admit(device_.frameBudget(), need);
  }
  if (!a.frame) throw std::runtime_error("the card has no room for the solver: " + a.what);
  frame_ = std::move(a.frame);
}

void Card::run(const std::shared_ptr<gpu::Pipeline>& kernel, std::span<const std::uint8_t> push, Groups groups, bool turns, bool back) {
  Pass p;
  p.kernel = kernel, p.bytes.assign(push.begin(), push.end()), p.groups = groups, p.turns = turns, p.back = back, p.at = side_.record;
  if (p.groups.turns >= 0) p.groups.turns += std::int32_t(side_.turns);
  if (each_) wait_all();
  passes_.push_back(std::move(p));
  if (!each_ || back) return;
  const auto from = std::chrono::steady_clock::now();
  wait_all();
  const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - from).count();
  Took& t = took_[kernel->label()];
  t.most = std::max(t.most, ms), t.least = std::min(t.least, ms), t.all += ms, ++t.n;
}
void Card::fill(std::uint64_t at, std::uint64_t bytes, std::uint32_t value) {
  Pass p;
  p.kind = Pass::Kind::Fill, p.at = at, p.size = bytes, p.value = value;
  passes_.push_back(std::move(p));
}
void Card::save() {
  Pass p;
  p.kind = Pass::Kind::Save;
  passes_.push_back(std::move(p));
}
void Card::load() {
  Pass p;
  p.kind = Pass::Kind::Load;
  passes_.push_back(std::move(p));
}
void Card::write(std::uint64_t at, std::span<const std::uint8_t> bytes) {
  while (!bytes.empty()) {
    if (written_ + 16 > sizes_.from) flush();
    const std::span<const std::uint8_t> now = bytes.first(std::min<std::uint64_t>(bytes.size(), (sizes_.from - written_) / 16 * 16));
    Pass p;
    p.kind = Pass::Kind::Write, p.at = at, p.size = now.size(), p.from = written_, p.bytes.assign(now.begin(), now.end());
    written_ += (now.size() + 15) / 16 * 16;
    passes_.push_back(std::move(p));
    at += now.size(), bytes = bytes.subspan(now.size());
  }
}
void Card::read(std::uint64_t at, std::uint64_t bytes) {
  if (bytes == 0) return;
  Pass p;
  p.kind = Pass::Kind::Read, p.at = at, p.size = bytes, p.from = asked_;
  asked_ += bytes;
  passes_.push_back(std::move(p));
}

void Card::wait(std::uint32_t most) {
  std::unique_lock lock(done_->m);
  done_->cv.wait(lock, [&] { return done_->under_way <= most; });
  if (done_->failed.empty()) return;
  std::string why = done_->failed;
  const std::uint64_t incident = done_->incident;
  lock.unlock();
  if (incident)
    for (const gpu::Incident& i : device_.errors(incident - 1).incidents)
      if (i.id == incident) why = i.text;
  throw std::runtime_error("the card did not finish a step: " + why);
}

void Card::flush() {
  if (passes_.empty()) return;
  wait(kUnderWay - 1);
  while (live_.size() >= kUnderWay) live_.pop_front();

  gpu::PassGraph g;
  const auto add = [&](gpu::SlotDecl s) {
    g.slots.push_back(s);
    return std::uint32_t(g.slots.size() - 1);
  };
  gpu::SlotDecl s = slot(gpu::Memory::Scratch, kState, sizes_.state);
  s.carried = begun_, s.kept = true;
  const std::uint32_t state = add(s);
  s = slot(gpu::Memory::Scratch, kSecond, std::max<std::uint64_t>(sizes_.kept, 4)), s.carried = begun_, s.kept = true;
  const std::uint32_t second = add(s);
  s = slot(gpu::Memory::Scratch, kTurns, kTurnsBytes), s.carried = begun_, s.kept = true;
  const std::uint32_t turns = add(s);
  const bool runs = std::any_of(passes_.begin(), passes_.end(), [](const Pass& p) { return p.kind == Pass::Kind::Run; });
  std::uint32_t rec = 0, from = 0, back = 0;
  if (runs) s = slot(gpu::Memory::Stream, kRecord, sizes_.record), s.recorded = true, rec = add(s);
  if (written_) {
    from = add(slot(gpu::Memory::Stream, kFrom, sizes_.from));
    wait(0);  // who read it before has done
    const gpu::Frame::StreamAnswer at = frame_->stream(kFrom, sizes_.from);
    if (at.bytes.empty()) throw std::runtime_error("the card has no room for a solver's state");
    for (const Pass& p : passes_)
      if (p.kind == Pass::Kind::Write) std::memcpy(at.bytes.data() + p.from, p.bytes.data(), p.bytes.size());
  }
  const bool packs = std::any_of(passes_.begin(), passes_.end(), [](const Pass& p) { return p.back; }), brings = asked_ || packs;
  if (brings) back = add(slot(gpu::Memory::Readback, kBack, packs ? sizes_.back : asked_));

  const auto pass = [&](gpu::PassKind kind, std::initializer_list<gpu::UseDecl> uses) {
    gpu::PassDecl d;
    d.kind = kind, d.firstUse = std::uint32_t(g.uses.size()), d.useCount = std::uint32_t(uses.size());
    g.uses.insert(g.uses.end(), uses.begin(), uses.end());
    g.passes.push_back(d);
  };
  std::uint32_t first = 0;
  if (!begun_) {  // no byte is read that nobody wrote
    for (const std::uint32_t i : {state, second, turns}) pass(gpu::PassKind::Fill, {{i, Access::Write, gpu::kStageCopy}});
    first = 3;
  }
  constexpr auto kRun = gpu::kStageCompute, kCopy = gpu::kStageCopy;
  for (const Pass& p : passes_) switch (p.kind) {
      case Pass::Kind::Run:
        if (p.turns) pass(gpu::PassKind::Compute, {{state, Access::ReadWrite, kRun}, {rec, Access::Read, kRun}, {turns, Access::ReadWrite, kRun}});
        else if (p.groups.turns >= 0) pass(gpu::PassKind::Compute, {{state, Access::ReadWrite, kRun}, {rec, Access::Read, kRun}, {turns, Access::Read, gpu::kStageIndirect}});
        else if (p.back) pass(gpu::PassKind::Compute, {{state, Access::ReadWrite, kRun}, {rec, Access::Read, kRun}, {back, Access::Write, kRun}});
        else pass(gpu::PassKind::Compute, {{state, Access::ReadWrite, kRun}, {rec, Access::Read, kRun}});
        break;
      case Pass::Kind::Fill: pass(gpu::PassKind::Fill, {{state, Access::Write, kCopy}}); break;
      case Pass::Kind::Save: pass(gpu::PassKind::Copy, {{state, Access::Read, kCopy}, {second, Access::Write, kCopy}}); break;
      case Pass::Kind::Load: pass(gpu::PassKind::Copy, {{second, Access::Read, kCopy}, {state, Access::Write, kCopy}}); break;
      case Pass::Kind::Write: pass(gpu::PassKind::Copy, {{from, Access::Read, kCopy}, {state, Access::Write, kCopy}}); break;
      case Pass::Kind::Read: pass(gpu::PassKind::Copy, {{state, Access::Read, kCopy}, {back, Access::Write, kCopy}}); break;
    }
  g.lists = {{0, std::uint32_t(g.passes.size())}}, g.segments = {{0, 1}};

  const std::shared_ptr<gpu::Recording> r = device_.record(frame_, g);
  const auto stopped = [&](const char* where) { return std::runtime_error(std::string("the card refused a solver's step (") + where + "): " + r->refusal()); };
  if (r->state() != gpu::RecordingState::Recording) throw stopped("its graph");
  Places places;
  const gpu::Pin pin = r->pin(constant_);
  places.constant = pin.address;
  gpu::List* l = r->list(0);
  if (first) {
    l->fill(0, 0, sizes_.state / 4 * 4, 0), l->fill(1, 0, std::max<std::uint64_t>(sizes_.kept / 4 * 4, 4), 0), l->fill(2, 0, kTurnsBytes, 0);
  }
  std::size_t last_run = 0;
  for (std::size_t i = 0; i < passes_.size(); ++i)
    if (passes_[i].kind == Pass::Kind::Run) last_run = i;
  bool good = pin.ok();
  for (std::size_t i = 0; i < passes_.size() && good; ++i) {
    Pass& p = passes_[i];
    const std::uint32_t at = first + std::uint32_t(i);
    switch (p.kind) {
      case Pass::Kind::Run: {
        gpu::PassEncoder* e = l->compute(at);
        if (!e) {
          good = false;
          break;
        }
        places.state = e->address(0);
        if (p.turns) places.turns = e->address(2);
        if (p.back) places.back = e->address(2);
        places.record = e->address(1);
        const std::uint64_t scene = places.record + p.at;
        std::memcpy(p.bytes.data(), &scene, sizeof scene);
        if (p.groups.turns >= 0) e->dispatchIndirect(p.kernel.get(), p.bytes.data(), std::uint32_t(p.bytes.size()), 2, 16u * std::uint32_t(p.groups.turns));
        else e->dispatch(p.kernel.get(), p.bytes.data(), std::uint32_t(p.bytes.size()), p.groups.x, p.groups.y);
        if (i == last_run) {
          record(e->stream(1), places);
        }
        e->end();
        break;
      }
      case Pass::Kind::Fill: good = l->fill(at, p.at, p.size, p.value); break;
      case Pass::Kind::Save: good = l->copy(at, 0, 0, sizes_.kept); break;
      case Pass::Kind::Load: good = l->copy(at, 0, 0, sizes_.kept); break;
      case Pass::Kind::Write: good = l->copy(at, p.from, p.at, p.size); break;
      case Pass::Kind::Read: good = l->copy(at, p.at, p.from, p.size); break;
    }
  }
  if (!good || !l->end()) throw stopped("a pass");
  if (brings) {
    r->onSegment([done = done_, of = r.get(), back](gpu::SegmentEvent& e) {
      if (e.completion().outcome != gpu::Outcome::Completed) return;
      const std::span<const std::byte> bytes = of->readback(back);
      const std::lock_guard lock(done->m);
      done->back.resize(bytes.size());
      std::memcpy(done->back.data(), bytes.data(), bytes.size());
    });
  }
  {
    const std::lock_guard lock(done_->m);
    ++done_->under_way;
  }
  r->onDone([done = done_](const gpu::Completion& c) {
    const std::lock_guard lock(done->m);
    if (c.outcome != gpu::Outcome::Completed && done->failed.empty()) {
      done->failed = c.what.empty() ? "it was lost" : c.what;
      if (!c.incidents.empty()) done->incident = c.incidents.front();
    }
    --done->under_way;
    done->cv.notify_all();
  });
  const gpu::SegmentRef segment{r, 0};
  if (device_.submit({&segment, 1}) == 0) throw stopped("its submission");
  live_.push_back(r);
  passes_.clear(), written_ = asked_ = 0, begun_ = true;
}

std::vector<std::uint8_t> Card::finish() {
  flush();
  wait(0);
  live_.clear();
  const std::lock_guard lock(done_->m);
  return std::exchange(done_->back, {});
}

}  // namespace palladion::sim
