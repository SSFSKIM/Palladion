// The model (model.h): the layer's and the sinks' contracts as a world the core runs in, and its exhaustive driver.
#include "model.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <numeric>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

namespace palladion::render::loop::model {

const char* name(Action::Kind k) {
  switch (k) {
    case Action::Kind::CoreStep: return "core-step";
    case Action::Kind::Sched: return "sched";
    case Action::Kind::SchedEarlyRoom: return "sched-early-room";
    case Action::Kind::Pool: return "pool";
    case Action::Kind::PoolEnd: return "pool-end";
    case Action::Kind::Stream: return "stream";
    case Action::Kind::Deliver: return "deliver";
    case Action::Kind::Finalize: return "finalize";
    case Action::Kind::InjectSubmission: return "inject-submission";
    case Action::Kind::InjectLate: return "inject-late";
    case Action::Kind::InjectRecording: return "inject-recording";
    case Action::Kind::InjectIdle: return "inject-idle";
    case Action::Kind::InjectDone: return "inject-done";
    case Action::Kind::ConsumerRelease: return "consumer-release";
    case Action::Kind::Revoke: return "revoke";
    case Action::Kind::CancelAttempt: return "cancel-attempt";
    case Action::Kind::AddJob: return "add-job";
    case Action::Kind::CancelJob: return "cancel-job";
    case Action::Kind::LetGoIdle: return "let-go-idle";
    case Action::Kind::LoadHigh: return "load-high";
    case Action::Kind::ReturnInWindow: return "return-in-window";
    case Action::Kind::LoadCalm: return "load-calm";
    case Action::Kind::Wake: return "wake";
    case Action::Kind::FreeDone: return "free-done";
    case Action::Kind::Spin: return "spin";
    case Action::Kind::DeviceLost: return "device-lost";
    case Action::Kind::ExpireReserve: return "expire-reserve";
    case Action::Kind::EndQuiet: return "end-quiet";
    case Action::Kind::EvictProduct: return "evict-product";
    case Action::Kind::Learn: return "learn";
    case Action::Kind::ForeignResident: return "foreign-resident";
    case Action::Kind::WorkerReturn: return "worker-return";
    case Action::Kind::ReclaimStep: return "reclaim-step";
    case Action::Kind::SchedIdlePoint: return "sched-idle-point";
    case Action::Kind::SchedOutgrown: return "sched-outgrown";
    case Action::Kind::Extend: return "extend";
    case Action::Kind::Close: return "close";
    case Action::Kind::OthersReturn: return "others-return";
    case Action::Kind::AskAgain: return "ask-again";
  }
  return "?";
}

void Witness::merge(const Witness& o) {
  std::uint64_t* a = &gateRefusals;
  const std::uint64_t* b = &o.gateRefusals;
  const std::size_t n = (reinterpret_cast<const char*>(&editSubmitsWhileMasterRecorded) - reinterpret_cast<const char*>(&gateRefusals)) /
                            sizeof(std::uint64_t) + 1;
  for (std::size_t i = 0; i < n; ++i) a[i] = std::max(a[i], b[i]);
  ends.insert(o.ends.begin(), o.ends.end());
}

namespace {
Core::PositionKey pk(JobId j, std::uint32_t stream, std::uint32_t pos) { return Core::positionKey(j, stream, pos); }
Core::PositionKey positionOf(const Core& core, AttemptId att) {
  const AttemptRecord& r = core.attemptRecords().at(att);
  return pk(r.job, r.stream, r.pos);
}
// A position key as one digest word (the worlds' job ids and streams are small).
std::uint64_t hk(const Core::PositionKey& k) {
  return (std::uint64_t(std::get<0>(k)) << 40 | std::uint64_t(std::get<1>(k)) << 32 | std::get<2>(k)) ^
         std::uint64_t(std::get<0>(k) >> 24) << 24;  // a job id's top byte, which the shift drops
}
constexpr std::uint64_t kNone = ~std::uint64_t(0);
// Whether an event carries a tag the core reads: a count read, or a commit check that got as far as reading the count
// (Done, Gate). A Stale or Stopped answer's tag is never set nor read: its 0 is no clock value, and must not order one.
bool readsTag(const Event& e) {
  return e.kind == Event::Kind::CountRead ||
         (e.kind == Event::Kind::Committed && (e.commit == CommitResult::Done || e.commit == CommitResult::Gate));
}

// The claim of a generation that has not ended: null once it failed, was abandoned or passed, its claim gone or not.
const Claim* standing(const Core& core, const std::pair<Key, std::uint64_t>& kg) {
  const auto it = core.claims().find(kg.first);
  if (it == core.claims().end() || it->second.gen != kg.second || it->second.state == ClaimState::Abandoned ||
      it->second.state == ClaimState::Failed)
    return nullptr;
  return &it->second;
}

}  // namespace

World::World(const WorldConfig& config) : cfg(config) {
  std::uint32_t streams = 0;
  for (const JobPlan& j : cfg.jobs) {
    if (!j.late) {
      Event e;
      e.kind = Event::Kind::AddJob;
      e.spec = j.spec;
      e.job = j.spec.id;
      events.push_back(e);
    }
    for (const StreamSpec& s : j.spec.streams) {
      if (s.open) open[{j.spec.id, std::uint32_t(&s - j.spec.streams.data())}] = {s.positions};
      surfaces.emplace_back(s.ring);
      ++streams;
    }
    guards[j.spec.id];
  }
  streamQ.resize(streams);
  foreignResident = cfg.foreignResident;
  others = cfg.othersBytes;
  if (cfg.pooled) {
    idle3 = cfg.initialIdle;
    pendingDevice = cfg.initialPending;
  }
}

const JobPlan& World::jobPlan(JobId j) const {
  for (const JobPlan& p : cfg.jobs)
    if (p.spec.id == j) return p;
  return cfg.jobs.front();
}

// The core numbers the streams of all jobs in one row, as the jobs arrive: in their order here.
const PositionPlan& World::planOf(const Effect& e) const {
  std::uint32_t before = 0;
  for (const JobPlan& p : cfg.jobs) {
    if (p.spec.id == e.job) break;
    before += std::uint32_t(p.spec.streams.size());
  }
  return positionPlan(e.job, e.stream - before, e.pos);
}

const PositionPlan& World::positionPlan(JobId j, std::uint32_t stream, std::uint32_t pos) const {
  const JobPlan& p = jobPlan(j);
  const auto own = p.own.find(stream);
  return p.positions.at(own == p.own.end() ? pos : own->second.at(pos));
}

bool World::makesAhead(const Core::PositionKey& k) const {
  const auto& streams = jobPlan(std::get<0>(k)).spec.streams;
  return std::get<1>(k) < streams.size() && streams[std::get<1>(k)].makesFor;
}

Core::PositionKey World::frameOf(const Core& core, const Core::PositionKey& k) const {
  const auto [job, stream, pos] = k;
  if (!makesAhead(k)) return k;
  return pk(job, *jobPlan(job).spec.streams[stream].makesFor, core.turnOf(core.streamOf(job, stream), pos).pos);
}

const PositionPlan& World::planOf(const Core& core, const Core::PositionKey& k) const {
  const Core::PositionKey f = frameOf(core, k);
  return positionPlan(std::get<0>(f), std::get<1>(f), std::get<2>(f));
}

const PositionPlan& World::planOf(const Core& core, AttemptId att) const { return planOf(core, positionOf(core, att)); }

Event World::description(const Effect& e) const {
  const PositionPlan& pp = planOf(e);
  Event d;
  d.kind = Event::Kind::Described;
  d.stream = e.stream;
  d.pos = e.pos;
  d.job = e.job;
  d.set = setOf(pp), d.shape = pp.shape;
  d.wants = wantsOf(pp);
  d.ahead = pp.ahead;
  return d;
}

std::uint32_t World::streamOfJob(JobId j) const {
  std::uint32_t s = 0;
  for (const JobPlan& p : cfg.jobs) {
    if (p.spec.id == j) return s;
    s += std::uint32_t(p.spec.streams.size());
  }
  return 0;
}

void World::post(Event e) {
  e.ns = steps;  // the record's clock: no state (the digests leave it out)
  events.push_back(std::move(e));
}

void World::absorb(std::vector<Effect>& out) {
  if (recordEffects) lastEffects.insert(lastEffects.end(), out.begin(), out.end());
  for (Effect& e : out) {
    switch (e.lane) {
      case Lane::Scheduler: {
        if (e.kind == Effect::Kind::Grow && e.frame) {
          const auto mine = std::make_tuple(e.att, e.round, e.unit);
          auto [it, fresh] = placing.emplace(e.frame, mine);
          if (!fresh && it->second != mine && violation.empty())
            violation = "placement: frame " + std::to_string(e.frame) + " has two placements open at once";
        }
        // The guard is read only by commit checks: with none queued, a guard write commutes with every other action.
        bool commitQueued = false;
        for (const auto& q : streamQ)
          for (const Effect& x : q) commitQueued |= x.kind == Effect::Kind::Commit;
        const bool guardOnly = e.kind == Effect::Kind::Guard || e.kind == Effect::Kind::Stop ||
                               e.kind == Effect::Kind::Attribute;
        if (guardOnly && !commitQueued && sched.empty() && eagerGuards) {
          applyGuard(e);
          break;
        }
        sched.push_back(std::move(e));
        break;
      }
      case Lane::Pool:
        if (e.kind == Effect::Kind::Record && e.frame) {
          const auto mine = std::make_tuple(e.att, e.round, e.unit);
          auto [it, fresh] = placing.emplace(e.frame, mine);
          if (!fresh && it->second != mine && violation.empty())
            violation = "placement: frame " + std::to_string(e.frame) + " has two placements open at once";
        }
        if (e.kind == Effect::Kind::Describe && !planOf(e).describedLate) {
          // The demand pass runs ahead of the window: a description is there when the core asks (a modelling choice).
          post(description(e));
          break;
        }
        pool.push_back(std::move(e));
        break;
      case Lane::Stream:
        if (e.stream < streamQ.size()) streamQ[e.stream].push_back(std::move(e));
        break;
    }
  }
  out.clear();
}

// ---- The pool's third form ---------------------------------------------------------------------------------------

std::vector<Part> World::partsOf(AttemptId att, std::uint32_t unit, std::uint64_t bytes) const {
  std::vector<Part> parts;
  const auto it = insts.find(att);
  if (it != insts.end() && unit < it->second.plans.size()) parts = it->second.plans[unit].parts;
  if (parts.empty()) return {{0, bytes}};
  // A cold retry asks its learned demand: the difference is its first part's.
  std::uint64_t sum = 0;
  for (const Part& p : parts) sum += p.second;
  if (sum < bytes) parts[0].second += bytes - sum;
  return parts;
}

std::uint64_t World::held3() const {
  std::uint64_t b = 0;
  for (const Part& c : idle3) b += c.second;
  for (const Part& c : freeing) b += c.second;
  for (const auto& [id, f] : frames)
    for (const Part& c : f.phys) b += c.second;
  for (const auto& [key, h] : outHolds)
    if (h.finished) b += h.charge();
  return b;
}

bool World::credit3(std::uint64_t charge, bool master) const {
  return frameUsed + charge <= cfg.core.frameLimit && (!master || masterUsed() + charge <= masterLim());
}

// Per part, in its order: an exact idle chunk (the same kind and class), else fresh memory while the held bytes stay
// within the root's limit (a grant rests on real held bytes: started frees still count), else a larger idle chunk of
// the kind, the smallest, lent (never for a no-loan admission).
std::optional<std::vector<std::pair<Part, int>>> World::dry3(const std::vector<Part>& parts, bool noLoan) const {
  std::vector<std::pair<Part, int>> out;
  std::vector<bool> taken(idle3.size(), false);
  std::uint64_t held = held3();
  for (const Part& p : parts) {
    int at = -1;
    for (std::size_t i = 0; i < idle3.size() && at < 0; ++i)
      if (!taken[i] && idle3[i] == p) at = int(i);
    if (at >= 0) {
      taken[std::size_t(at)] = true;
      out.emplace_back(p, at);
      continue;
    }
    if (held + p.second <= cfg.core.frameLimit) {
      held += p.second;
      out.emplace_back(p, -1);
      continue;
    }
    if (noLoan) return std::nullopt;
    for (std::size_t i = 0; i < idle3.size(); ++i)
      if (!taken[i] && idle3[i].first == p.first && idle3[i].second > p.second &&
          (at < 0 || idle3[i].second < idle3[std::size_t(at)].second))
        at = int(i);
    if (at < 0) return std::nullopt;
    taken[std::size_t(at)] = true;
    out.emplace_back(idle3[std::size_t(at)], at);
  }
  return out;
}

World::NeedKey World::ownerOf(AttemptId att, std::uint32_t unit, JobId* job) const {
  std::uint64_t role = ~std::uint64_t(0);  // the frame's own unit
  if (const auto it = insts.find(att); it != insts.end() && unit < it->second.units.size() && it->second.units[unit].producer)
    role = it->second.units[unit].writes.front().first;
  for (const auto& [j, g] : guards)
    for (const auto& [p, a] : g.current)
      if (a == att) {
        if (job) *job = j;
        return {0, p, role};
      }
  if (job) *job = 0;
  return {0, Core::PositionKey{~JobId(0), ~std::uint32_t(0), att}, role};  // no guard written yet: keyed by the attempt
}

// L4's rules (graph/instance.h): what reads a product that is not trusted hosts nothing, so a frame that others wait for
// waits for no claim; and a product that a unit of its own reads has one too.
bool World::mayHost(const Core& core, AttemptId att, const Inst& inst) const {
  return std::ranges::all_of(inst.reads, [&](const Generation& g) {
    const auto c = core.claims().find(g.first);
    return inst.makes(g.first) ||
           (c != core.claims().end() && c->second.gen == g.second &&
            (c->second.state == ClaimState::Trusted || core.madeAhead(att, g.first)));
  });
}

bool World::host(const Core& core, AttemptId att, Inst& inst, const PositionPlan::Hosting& h) const {
  if (inst.units.size() < 2 || h.unit.bytes > cfg.core.frameLimit || !mayHost(core, att, inst)) return false;
  std::set<Key> own = h.own;
  for (bool grew = true; grew;) {
    grew = false;
    for (const Key k : std::set(own))
      if (const auto in = cfg.productInputs.find(k); inst.makes(k) && in != cfg.productInputs.end())
        for (const Key i : in->second) grew |= own.insert(i).second;
  }
  Inst out = inst;
  out.plans.clear(), out.units.clear(), out.continues.clear();
  Inst::Made frame;
  for (std::size_t u = 0; u + 1 < inst.units.size(); ++u) {
    if (own.contains(inst.units[u].writes.front().first)) out.add(inst.plans[u], inst.units[u]);
    else frame.writes.push_back(inst.units[u].writes.front());
  }
  if (frame.writes.empty()) return false;
  out.add(h.unit, std::move(frame));
  inst = std::move(out);
  return true;
}

// What unit `u` binds and does not write: the frame's unit, all that its frame reads but a root beside it; a producer's,
// the inputs of its product (unitReads).
std::vector<World::Generation> World::unitReads(const Core& core, AttemptId att, const Inst& inst, std::uint32_t u) const {
  std::vector<Generation> reads;
  const std::vector<Generation>& writes = inst.units[u].writes;
  const auto& beside = planOf(core, att).beside;
  for (const Generation& g : inst.reads) {
    const bool binds = u + 1 == inst.plans.size() ? !std::ranges::count(beside, g.first)
                                                  : cfg.unitReads && std::ranges::any_of(writes, [&](const Generation& w) {
                                                      const auto in = cfg.productInputs.find(w.first);
                                                      return in != cfg.productInputs.end() && std::ranges::count(in->second, g.first);
                                                    });
    if (binds && !std::ranges::count(writes, g)) reads.push_back(g);
  }
  return reads;
}

void World::ownUnits(Inst& inst) const {
  const UnitPlan plan = inst.plans.back();
  const Inst::Made frame = inst.units.back();
  const std::int32_t on = inst.continues.back();
  inst.plans.pop_back(), inst.units.pop_back(), inst.continues.pop_back();
  for (const Generation& g : frame.writes) {
    UnitPlan own = cfg.products.at(g.first);
    own.overflow = false;
    inst.add(own, {true, {g}});
  }
  inst.add(plan, {}, on);
}

void World::openNeed(const NeedKey& k, JobId job, std::vector<Part> parts, std::uint64_t charge, bool master) {
  Need& n = needs[k];  // a differing retry restates it in place
  n.job = job;
  n.parts = std::move(parts);
  n.charge = charge;
  n.master = master;
  n.fresh = true;
  ++witness_.needsOpened;
}

// The stall rule (gpu.h, Stalls): with `refused` refused now, every frame holding memory waits,
// two at least, and nothing else can give room: no free started, no idle chunk (the pool or the pressure step would
// use it), no readback hold. One root's pool is the only scope the model has, so every refusal links them.
bool World::closesStall(FrameId refused) const {
  if (!freeing.empty() || !idle3.empty() || pendingDevice || !outHolds.empty()) return false;
  std::uint32_t holders = 0;
  for (const auto& [id, f] : frames) {
    if (f.released || (f.phys.empty() && !f.bytes)) continue;
    if (f.held) return false;
    if (!f.waiting && !f.growReq && id != refused) return false;
    ++holders;
  }
  return holders >= 2;
}

// A placement past what the frame's chunks hold: an idle chunk of the part's kind and class, else fresh memory under
// the bound, else at the bound the smallest larger idle chunk of the kind, lent; else refused (a need opens, owned by
// the refused placement's frame).
bool World::place3(Frame& f, Part p) {
  std::uint64_t holds = 0;
  for (const Part& c : f.phys)
    if (c.first == p.first) holds += c.second;
  if (holds >= f.placed[p.first] + p.second) {
    f.placed[p.first] += p.second;  // the room of a chunk it holds (one lent larger)
    return true;
  }
  const auto d = dry3({p}, false);
  if (!d) return false;
  const auto& [c, at] = d->front();
  if (at >= 0) idle3.erase(idle3.begin() + at);
  if (at >= 0 && c != p) {
    ++witness_.loans;
    ++witness_.arenaLends;
  }
  if (at < 0) ++witness_.arenaFresh;
  f.phys.push_back(c);
  f.placed[p.first] += p.second;
  return true;
}

// gpu.h "Needs": with H the held bytes less those whose free has started, I the idle bytes, L the limit and T a need's
// whole demand, a need is eligible when its budget has credit for T and (H - I) + T <= L; each eligible need that drives
// starts, while H + M > L (M: T less one exact idle match per part), the free of an idle chunk not one of its matches,
// one that matches no other need's part first, then the least recently used.
void World::planner(const Core& core) {
  for (auto it = needs.begin(); it != needs.end();) {
    const auto& [type, owner, unit] = it->first;
    bool open = true;
    if (type == 0) {
      const JobId j = it->second.job;
      open = !(j && (core.jobDone(j) || guards[j].committed.count(owner)));
    } else {
      const auto fit = frames.find(FrameId(std::get<2>(it->first)));
      open = fit != frames.end() && (type == 1 || fit->second.growReq);
    }
    it = open ? std::next(it) : needs.erase(it);
  }
  const std::uint64_t L = cfg.core.frameLimit;
  for (auto& [key, n] : needs) {
    bool ticket = std::get<0>(key) == 2;  // a waiting growth drives while it waits
    for (const auto& [rq, b] : roomWaiters)
      if (auto w = waits3.find(rq); w != waits3.end() && w->second.owner == key) ticket = true;
    if (!n.fresh && !ticket) continue;
    std::uint64_t T = 0;
    for (const Part& p : n.parts) T += p.second;
    std::uint64_t F = 0, I = 0;
    for (const Part& c : freeing) F += c.second;
    for (const Part& c : idle3) I += c.second;
    std::uint64_t H = held3() - F;
    if (!credit3(n.charge, n.master) || H - I + T > L) continue;
    std::vector<bool> match(idle3.size(), false);
    std::uint64_t M = T;
    for (const Part& p : n.parts)
      for (std::size_t i = 0; i < idle3.size(); ++i)
        if (!match[i] && idle3[i] == p) {
          match[i] = true;
          M -= p.second;
          break;
        }
    const auto other = [&](const Part& c) {
      for (const auto& [k2, n2] : needs)
        if (k2 != key)
          for (const Part& p : n2.parts)
            if (p == c) return true;
      return false;
    };
    while (H + M > L) {
      int pick = -1;
      for (int pass = 0; pass < 2 && pick < 0; ++pass)
        for (std::size_t i = 0; i < idle3.size() && pick < 0; ++i)
          if (!match[i] && (pass == 1 || !other(idle3[i]))) pick = int(i);
      if (pick < 0) break;  // cannot happen while eligible: every chunk not its match retired leaves H + M <= L
      H -= idle3[std::size_t(pick)].second;
      freeing.push_back(idle3[std::size_t(pick)]);
      idle3.erase(idle3.begin() + pick);
      match.erase(match.begin() + pick);
      ++witness_.retirements;
    }
    n.fresh = false;  // its projected fit holds
  }
}

// The device refused memory since the last reclaim step, or a wait on it stands: the next step frees every idle chunk.
bool World::devicePressed() const {
  if (pressure || !deviceAdmits.empty() || !deviceLoads.empty()) return true;
  for (Req r : deviceProducts)
    if (productWaiters.contains(r)) return true;
  for (const auto& [id, f] : frames)
    if (f.placement && f.deviceEntered && !f.onRoot) return true;
  return false;
}

bool World::nothingInFlight() const {
  return std::ranges::all_of(subs, [](const Sub& s) { return s.final; });
}

bool World::liveAnything() const {
  for (const Rec& r : recs)
    if (r.state == Rec::State::Recording || (r.state != Rec::State::Done && r.state != Rec::State::Refused && !r.doneSent))
      return true;
  for (const Sub& s : subs)
    if (!s.final) return true;
  return false;
}

std::vector<Action> World::actions(const Core& core) const {
  std::vector<Action> v;
  if (!violation.empty()) return v;
  // The scheduler thread runs the effects of its step before it takes the next event.
  if (!events.empty() && sched.empty()) v.push_back({Action::Kind::CoreStep, 0});
  if (!sched.empty()) {
    v.push_back({Action::Kind::Sched, 0});
    const Effect& f = sched.front();
    if (usedEarly < cfg.earlyRooms && f.kind == Effect::Kind::Admit) {
      bool growWaiting = false;
      for (const auto& [id, fr] : frames) growWaiting |= bool(fr.growReq);
      if (f.value <= cfg.core.frameLimit && (frameUsed + f.value > cfg.core.frameLimit || growWaiting))
        v.push_back({Action::Kind::SchedEarlyRoom, 0});
    }
    if (f.mayOutgrow && usedResizes < cfg.resizes) v.push_back({Action::Kind::SchedOutgrown, 0});
    if (f.kind == Effect::Kind::Reclaim && cfg.idlePoint && !idle3.empty() && nothingInFlight())
      v.push_back({Action::Kind::SchedIdlePoint, 0});
  }
  for (std::uint32_t i = 0; i < pool.size(); ++i)
    if (workerRuns(core, pool[i])) v.push_back({Action::Kind::Pool, i});
  // Plan holdings :202, residency :354. A store MAY evict after the last
  // reader. Never rely on this optional action to satisfy a winner's wait.
  for (std::uint32_t i = 0; i < workerTails.size(); ++i) v.push_back({Action::Kind::WorkerReturn, i});
  if (!cfg.learnedSizes.empty() && !learned) v.push_back({Action::Kind::Learn, 0});
  if (foreignResident) v.push_back({Action::Kind::ForeignResident, 0});
  if (others && cfg.othersReturn) v.push_back({Action::Kind::OthersReturn, 0});
  if (core.dueNs() && std::ranges::none_of(events, [](const Event& e) { return e.kind == Event::Kind::Tick; }))
    v.push_back({Action::Kind::AskAgain, 0});
  if (cfg.productBytes) {
    std::uint32_t i = 0;
    for (const auto& [kg, product] : products) {
      const Claim* c = standing(core, kg);
      bool free = !c || c->state == ClaimState::Trusted;
      if (free)
        for (const auto& [id, inst] : insts)
          if (core.needsInstance(id) && std::ranges::find(inst.reads, kg) != inst.reads.end()) free = false;
      if (free && c) {
        // A resolver can already own a read before publishing its instance.
        // Offer no action for an entry whose store pin check still refuses it.
        Core trial = core;
        free = trial.evictProduct(kg.first, kg.second);
      }
      if (free && !workerPin(kg)) v.push_back({Action::Kind::EvictProduct, i});
      ++i;
    }
  }
  for (std::uint32_t i = 0; i < preparing.size(); ++i) v.push_back({Action::Kind::PoolEnd, i});
  for (std::uint32_t i = 0; i < ready.size(); ++i) v.push_back({Action::Kind::Wake, i});
  if (cfg.pooled && cfg.core.reclaimThread && !freeing.empty()) v.push_back({Action::Kind::FreeDone, 0});
  if (pendingDevice) v.push_back({Action::Kind::FreeDone, 1});
  if (cfg.pooled && cfg.core.reclaimThread && !idle3.empty() &&
      (devicePressed() || (cfg.idlePoint && nothingInFlight())))
    v.push_back({Action::Kind::ReclaimStep, 0});
  if (cfg.spin) v.push_back({Action::Kind::Spin, 0});
  for (std::uint32_t s = 0; s < streamQ.size(); ++s)
    if (!streamQ[s].empty()) v.push_back({Action::Kind::Stream, s});
  // The completion thread: one submission at a time, in serial order (hooks, then the final re-read and onComplete).
  for (std::uint32_t i = 0; i < subs.size(); ++i) {
    const Sub& s = subs[i];
    if (s.final) continue;
    if (cfg.deliveryWithheld && !s.hooks && s.errors == 0) {  // hung: only the watchdog's verdict moves it
      if (cfg.watchdog) v.push_back({Action::Kind::DeviceLost, i});
      break;
    }
    v.push_back({s.hooks ? Action::Kind::Finalize : Action::Kind::Deliver, 0});
    break;
  }
  if (usedSubmissionFaults < cfg.submissionFaults)
    for (std::uint32_t i = 0; i < subs.size(); ++i)
      if (!subs[i].hooks && !subs[i].final && !subs[i].segs.empty()) v.push_back({Action::Kind::InjectSubmission, i});
  if (usedLateFaults < cfg.lateFaults)
    for (std::uint32_t i = 0; i < subs.size(); ++i)
      if (subs[i].hooks && !subs[i].final) v.push_back({Action::Kind::InjectLate, i});
  if (usedRecordingErrors < cfg.recordingErrors)
    for (std::uint32_t i = 0; i < recs.size(); ++i)
      if (recs[i].state == Rec::State::Recording) v.push_back({Action::Kind::InjectRecording, i});
  if (usedIdle < cfg.idleErrors && !liveAnything()) v.push_back({Action::Kind::InjectIdle, 0});
  if (usedDone < cfg.doneFaults && doneWindow) v.push_back({Action::Kind::InjectDone, std::uint32_t(doneWindow)});
  for (std::uint32_t s = 0; s < surfaces.size(); ++s) {
    std::uint32_t si = 0;
    const JobPlan* jp = nullptr;
    for (const JobPlan& p : cfg.jobs) {
      if (si == s) jp = &p;
      si += std::uint32_t(p.spec.streams.size());
    }
    if (!jp || jp->consumer != Consumer::Eager) continue;
    for (std::uint32_t k = 0; k < surfaces[s].size(); ++k)
      if (surfaces[s][k].state == Surface::State::Consumer) {
        v.push_back({Action::Kind::ConsumerRelease, s << 8 | k});
        break;
      }
  }
  {
    std::uint32_t late = 0;
    for (std::uint32_t i = 0; i < cfg.jobs.size(); ++i)
      if (cfg.jobs[i].late && late++ == lateAdded) {
        if (cfg.spikesBeforeArrival < 0 || lateAdded > 0 || usedLoadSpikes == std::uint32_t(cfg.spikesBeforeArrival))
          v.push_back({Action::Kind::AddJob, i});
        break;
      }
  }
  for (std::uint32_t i = 0; i < cfg.jobs.size(); ++i)
    for (std::uint32_t s = 0; s < cfg.jobs[i].spec.streams.size(); ++s) {
      const auto o = open.find({cfg.jobs[i].spec.id, s});
      if (o == open.end() || o->second.closed || core.jobDone(o->first.first)) continue;
      const auto own = cfg.jobs[i].own.find(s);
      if (o->second.positions < (own == cfg.jobs[i].own.end() ? cfg.jobs[i].positions.size() : own->second.size())) v.push_back({Action::Kind::Extend, i << 8 | s});
      v.push_back({Action::Kind::Close, i << 8 | s});
    }
  // The load: a spike is an injection; while the load is high a calmer sample is an ordinary action (the load falls
  // again in every run, so a paused master is not a final state).
  const bool spikeAllowed = cfg.spikesBeforeArrival < 0 || lateAdded > 0 || !lateToCome() ||
                            usedLoadSpikes < std::uint32_t(cfg.spikesBeforeArrival);
  if (usedLoadSpikes < cfg.loadSpikes && !loadHigh && spikeAllowed) v.push_back({Action::Kind::LoadHigh, 0});
  // A range of a frame comes back between its growth's dry run and its record: its earlier round's recording ending
  // there (the layer returns its ranges before that recording's onDone, which the core sees later). Injected at any
  // point of an open window of a frame whose carried unit plans such a refusal.
  for (const auto& [id, f] : frames)
    if (f.window && !f.returned && f.windowShortfall) v.push_back({Action::Kind::ReturnInWindow, std::uint32_t(id)});
  if (loadHigh) v.push_back({Action::Kind::LoadCalm, 0});
  if (usedLetGoes < cfg.letGoes) v.push_back({Action::Kind::LetGoIdle});
  if (usedJobCancels < cfg.jobCancels) {
    std::uint32_t late = 0;
    for (const JobPlan& jp : cfg.jobs) {
      if (jp.late && late++ >= lateAdded) continue;  // not arrived
      if (cfg.cancelOnly && jp.spec.id != cfg.cancelOnly) continue;
      if (!core.jobDone(jp.spec.id)) v.push_back({Action::Kind::CancelJob, jp.spec.id});
    }
  }
  if (usedRevokes < cfg.revokes || usedCancels < cfg.cancels)
    for (const auto& [j, g] : guards)
      for (const auto& [p, att] : g.current)
        if (att && !g.cancelled.count(att) && !g.committed.count(p) && !core.attemptDead(att)) {
          if (usedRevokes < cfg.revokes) v.push_back({Action::Kind::Revoke, att});
          if (usedCancels < cfg.cancels) v.push_back({Action::Kind::CancelAttempt, att});
        }
  if (quiet && std::ranges::none_of(events, [](const Event& e) { return e.kind == Event::Kind::Tick; }) &&
      std::ranges::any_of(cfg.jobs, [&](const JobPlan& j) { return j.spec.cls == Class::Master && !core.jobDone(j.spec.id); }))
    v.push_back({Action::Kind::EndQuiet, 0});
  if (v.empty() && cfg.core.reserveLingerNs && masterLim() < cfg.core.frameLimit &&
      std::ranges::all_of(cfg.jobs, [&](const JobPlan& j) { return j.spec.cls != Class::Edit || core.jobDone(j.spec.id); }))
    v.push_back({Action::Kind::ExpireReserve, 0});
  return v;
}

bool World::lateToCome() const {
  std::uint32_t late = 0;
  for (const JobPlan& jp : cfg.jobs) late += jp.late;
  return lateAdded < late;
}

// What a run may do without: no state is left unfinished for it.
static bool injection(Action::Kind k) {
  switch (k) {
    case Action::Kind::InjectSubmission:
    case Action::Kind::InjectLate:
    case Action::Kind::InjectRecording:
    case Action::Kind::InjectIdle:
    case Action::Kind::InjectDone:
    case Action::Kind::Revoke:
    case Action::Kind::CancelAttempt:
    case Action::Kind::CancelJob:
    case Action::Kind::LetGoIdle:
    case Action::Kind::LoadHigh:
    case Action::Kind::EvictProduct:
    case Action::Kind::Learn:
    case Action::Kind::ReturnInWindow: return true;
    default: return false;  // a late job yet to arrive is not a final state, nor is an open stream
  }
}

bool World::final(const Core& core) const {
  if (cfg.spikesBeforeArrival >= 0 && lateAdded == 0 && lateToCome()) return false;  // its arrival is still to come
  return std::ranges::all_of(actions(core), [](const Action& a) { return injection(a.kind); });
}

// ---- Memory ----------------------------------------------------------------------------------------------------

void World::releaseFrame(FrameId id) {
  placing.erase(id);
  auto it = frames.find(id);
  if (it != frames.end()) {
    Frame& f = it->second;
    f.released = true;
    f.waiting = false;
    if (f.growReq) {
      Event d;
      d.kind = Event::Kind::GrowDone;
      d.req = f.growReq;
      d.flag = false;
      f.growReq = Req{};
      post(d);
    }
    if (f.placement) {
      Event room;
      room.kind = Event::Kind::Room;
      room.req = f.placement;
      post(room);
      f.placement = {};
    }
  }
  // A credit that calls a Device waiter does so inside release(), before the engine reports Released.
  // Leave ordinary growth service in its original order.
  if (cfg.deviceLimit && it != frames.end() && !it->second.liveRecs)
    for (auto& [fid, other] : frames)
      if (other.deviceEntered && other.placement) {
        Event wake;
        wake.kind = Event::Kind::Room;
        wake.req = other.placement;
        other.placement = {};
        other.waiting = other.deviceEntered = false;
        post(wake);
      }
  Event r;
  r.kind = Event::Kind::Released;
  r.frame = id;
  for (auto& [key, h] : outHolds)
    if (key.second == id) {
      h.announced = true;
      r.att = key.first;
      r.value = announcedCharge(h);
    }
  post(r);
  if (it != frames.end() && !it->second.liveRecs) finishFrame(id);
}

void World::finishFrame(FrameId f) {
  auto it = frames.find(f);
  if (it == frames.end() || it->second.finished) return;
  moved(FrameRoot, &it->second.position);
  if (it->second.master) moved(MasterChild, &it->second.position);
  moved(Device, &it->second.position);
  const std::uint64_t before = sharesUsed(false);
  it->second.share = it->second.chunkSize = 0;
  if (const std::uint64_t c = std::exchange(it->second.chunk, 0); c && std::ranges::none_of(frames, [&](const auto& x) { return x.second.chunk == c; }))
    if (c == sharedChunk) sharedChunk = sharedBytes = 0;
  frameUsed -= it->second.bytes + before - sharesUsed(false);
  for (auto& [key, h] : outHolds)
    if (key.second == f) {  // the held chunks stay charged, for themselves
      frameUsed += h.charge();
      if (cfg.pooled)
        for (auto c = h.chunks.rbegin(); c != h.chunks.rend(); ++c)
          it->second.phys.erase(it->second.phys.begin() + c->first);
      h.finished = true;
    }
  for (const Part& c : it->second.phys) idle3.push_back(c);  // the third form: its chunks, most recently used last
  frames.erase(it);
  memoryReturned();
}

// The readback holds of an output's hook (gpu.h, Recording::holdReadback): each chunk is charged whole while it is held.
bool World::holdOutputs(const Rec& r, Frame& f) {
  for (const auto& [at, charged] : r.outputs) {
    const Part chunk = cfg.pooled ? f.phys.at(at) : Part{2, charged};
    const std::uint64_t rest = f.topped >> at & 1 ? 0 : chunk.second - charged;
    bool growWaiting = false;
    for (const auto& [id, o] : frames) growWaiting |= bool(o.growReq);
    if (cfg.refuseHolds || (rest && (growWaiting || !credit3(rest, f.master)))) {
      ++witness_.holdRefusals;
      if (f.noLoan) ++witness_.unlentHoldRefusals;
      return false;
    }
    f.topped |= std::uint64_t(1) << at;
    f.bytes += rest;
    frameUsed += rest;
    if (rest) ++witness_.holdTopUps;
    OutHold& h = outHolds[{r.att, r.frame}];
    h.position = f.position;
    h.master = f.master;
    h.chunks[at] = chunk;
    ++h.holds;
  }
  return true;
}

// What the engine tells the core with Released (Engine::chargeOf): each chunk's charge once.
std::uint64_t World::announcedCharge(const OutHold& h) const {
  return h.charge() * (cfg.core.mutation == Mutation::HoldSummedPerHold ? h.holds : 1);
}

// The holds' drop: a real return once their frame has finished (gpu.h, ReadbackHold), reported to the core after it.
bool World::keepsOutput(AttemptId att) const {
  const auto it = outHolds.lower_bound({att, 0});
  return it != outHolds.end() && it->first.first == att;
}

void World::dropHolds(AttemptId att, std::optional<FrameId> of) {
  for (auto it = outHolds.lower_bound({att, 0}); it != outHolds.end() && it->first.first == att;) {
    const FrameId frame = it->first.second;
    if (of && frame != *of) {
      ++it;
      continue;
    }
    const OutHold h = std::move(it->second);
    it = outHolds.erase(it);
    if (h.finished) {
      moved(FrameRoot, &h.position);
      if (h.master) moved(MasterChild, &h.position);
      moved(Device, &h.position);
      frameUsed -= h.charge();
      if (cfg.pooled)
        for (const auto& [at, c] : h.chunks) idle3.push_back(c);
      memoryReturned();
    }
    if (!h.announced) continue;
    Event r;
    r.kind = Event::Kind::HoldReleased;
    r.att = att;
    r.frame = frame;
    r.value = announcedCharge(h);
    post(r);
  }
}

void World::memoryReturned(bool elsewhere) {
  // Product tickets on Device, unlike those on Derived, also wake on
  // independent frame or resident returns.
  for (Req req : deviceProducts)
    if (productWaiters.erase(req)) {
      Event r;
      r.kind = Event::Kind::Room;
      r.req = req;
      post(r);
    }
  std::set<Req> called = std::exchange(deviceAdmits, {});
  called.merge(std::exchange(deviceLoads, {}));
  for (Req req : called) {
    Event r;
    r.kind = Event::Kind::Room;
    r.req = req;
    post(r);
  }
  // Root tickets resolve on a marked return, not on the placement's own rollback.
  for (auto& [id, f] : frames) {
    f.deviceEntered = false;
    if (!f.placement || (elsewhere && f.onRoot)) continue;
    Event r;
    r.kind = Event::Kind::Room;
    r.req = f.placement;
    f.placement = {};
    f.waiting = false;
    f.onRoot = false;
    post(r);
  }
  if (cfg.pooled) {
    serveDue = true;  // served at the action's end, after the planner has run on the change (gpu.h: before any callback)
    return;
  }
  serveReturned();
}

void World::serveReturned() {
  // A growth that waits is served before any new admission on its budget, the oldest frame's first.
  std::vector<std::pair<std::uint64_t, FrameId>> growers;
  for (const auto& [id, f] : frames)
    if (f.growReq) growers.emplace_back(f.order, id);
  std::sort(growers.begin(), growers.end());
  for (const auto& [o, id] : growers) {
    Frame& f = frames[id];
    if (frameUsed + f.growBytes > cfg.core.frameLimit) break;
    if (f.master && masterUsed() + f.growBytes > masterLim()) break;  // the layer's chain order: it blocks the rest
    f.bytes += f.growBytes;
    frameUsed += f.growBytes;
    Event e;
    e.kind = Event::Kind::GrowDone;
    e.req = f.growReq;
    e.frame = id;
    e.flag = true;
    f.growReq = Req{};
    post(e);
  }
  bool growWaiting = false;
  for (const auto& [id, f] : frames) growWaiting |= bool(f.growReq);
  if (cfg.pooled) {
    // A waiter whose retry the pool now serves is called; the calls are actions of their own, in no order.
    for (auto it = roomWaiters.begin(); it != roomWaiters.end();) {
      const auto w = waits3.find(it->first);
      // gpu.h, Refusals ("its root's room ... on a marked change under its root since the
      // refusal"): any marked root credit calls the registered
      // ticket, even after the position ended and its need disappeared.
      const bool retired = w != waits3.end() && !needs.contains(w->second.owner);
      const bool further = retired || (!growWaiting && w != waits3.end() && credit3(it->second, w->second.master) &&
                                       dry3(w->second.parts, w->second.noLoan).has_value());
      if (!further) {
        ++it;
        continue;
      }
      ready.push_back(it->first);
      masterWaiters.erase(it->first);
      it = roomWaiters.erase(it);
    }
    return;
  }
  for (auto it = roomWaiters.begin(); it != roomWaiters.end();) {
    const auto ask = shareAsks.find(it->first);
    const bool further = !growWaiting && shareFits(it->second, ask == shareAsks.end() ? ShareAsk{} : ask->second, masterWaiters.count(it->first));
    if (!further) {
      ++it;
      continue;
    }
    Event e;
    e.kind = Event::Kind::Room;
    e.req = it->first;
    post(e);
    masterWaiters.erase(it->first);
    shareAsks.erase(it->first);
    it = roomWaiters.erase(it);
  }
}

std::uint64_t World::chunkCharge(std::uint64_t chunk, bool master) const {
  std::uint64_t most = 0;
  for (const auto& [id, f] : frames)
    if (f.chunk == chunk && (!master || f.master)) most = std::max(most, f.share);
  return most;
}

std::uint64_t World::sharesUsed(bool master) const {
  std::uint64_t b = 0;
  std::set<std::uint64_t> seen{0};
  for (const auto& [id, f] : frames)
    if (seen.insert(f.chunk).second) b += chunkCharge(f.chunk, master);
  return b;
}

std::uint64_t World::joins(const ShareAsk& a) const {
  if (!a.share) return 0;
  const auto serves = [&](std::uint64_t size) { return a.noLoan ? size == a.share : size >= a.share; };
  std::uint64_t own = 0, size = 0;
  for (const auto& [id, f] : frames)
    if (f.att == a.att && f.chunk && serves(f.chunkSize) && (!own || f.chunkSize < size)) own = f.chunk, size = f.chunkSize;
  return own ? own : sharedChunk && serves(sharedBytes) ? sharedChunk : 0;
}

std::uint64_t World::added(std::uint64_t bytes, const ShareAsk& a, bool master) const {
  const std::uint64_t c = joins(a);
  return bytes - (c ? std::min(a.share, chunkCharge(c, master)) : 0);
}

bool World::lent(std::uint64_t bytes, const ShareAsk& a) const {
  if (!cfg.sharesLend) return false;
  std::uint64_t held = joins(a) ? bytes - a.share : bytes;
  std::set<std::uint64_t> seen{0};
  for (const auto& [id, f] : frames) held += f.bytes + (seen.insert(f.chunk).second ? f.chunkSize : 0);
  return held > cfg.core.frameLimit;
}

bool World::shareFits(std::uint64_t bytes, const ShareAsk& a, bool master) const {
  return !lent(bytes, a) && frameUsed + added(bytes, a, false) <= cfg.core.frameLimit && (!master || masterUsed() + added(bytes, a, true) <= masterLim());
}

// What the core counts the frames at, once it has heard of all of them: each chunk once, as the layer charges it.
std::string World::shareCheck(const Core& core) const {
  if (!nextChunk || cfg.core.mutation == Mutation::SharesUncounted || std::ranges::any_of(frames, [](const auto& f) { return f.second.released; }))
    return {};
  for (const Event& e : events)
    if (e.kind == Event::Kind::Admitted || e.kind == Event::Kind::Released) return {};
  if (core.heldBytes() == frameUsed && core.childHeldBytes() == (cfg.core.reserveForm == ReserveForm::None ? 0 : masterUsed())) return {};
  return "charge: the core counts " + std::to_string(core.heldBytes()) + " bytes of frames, " + std::to_string(core.childHeldBytes()) +
         " of masters, and the layer charges " + std::to_string(frameUsed) + " and " + std::to_string(masterUsed());
}

std::uint64_t World::masterUsed() const {
  std::uint64_t b = sharesUsed(true);
  for (const auto& [id, f] : frames)
    if (f.master) b += f.bytes;
  for (const auto& [key, h] : outHolds)
    if (h.master && h.finished) b += h.charge();
  return b;
}

void World::residentReturned() {
  for (Req r : residentWaiters) {
    Event e;
    e.kind = Event::Kind::Room;
    e.req = r;
    post(e);
  }
  residentWaiters.clear();
}

void World::fireMarks() {
  for (auto it = markTrusts.begin(); it != markTrusts.end();) {
    bool done = true;
    for (Serial s = 1; s <= it->second && s <= subs.size(); ++s) done &= subs[s - 1].final;
    if (done) {
      Event e;
      e.kind = Event::Kind::TrustCount;
      e.req = it->first;
      e.value = errorCount;
      post(e);
      if (const auto m = markRanges.find(it->first); m != markRanges.end()) {
        if (const auto r = ranges.find(m->second); r != ranges.end()) r->second.counted = true;
        markRanges.erase(m);
      }
      it = markTrusts.erase(it);
    } else {
      ++it;
    }
  }
}

// ---- Effects -----------------------------------------------------------------------------------------------------

void World::applyGuard(const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Guard: {
      Guard& g = guards[e.job];
      if (e.flag) {
        g.cancelled.insert(e.att);
      } else {
        g.current[pk(e.job, e.stream, e.pos)] = e.att;
      }
      break;
    }
    case Effect::Kind::Stop: guards[e.job].stopped = true; break;
    case Effect::Kind::Attribute: attributed = std::max(attributed, e.value); break;
    default: break;
  }
}

// S1: no pool task waits for room. A resolver lease is an independent
// return because the worker posts even a refusal, without waiting on its ticket.
bool World::workerRuns(const Core& core, const Effect& x) const {
  // The scheduler has run what the core emitted ahead of a load: a range goes before it is loaded again.
  if (x.kind == Effect::Kind::Load && std::ranges::any_of(sched, [&](const Effect& y) {
        return y.kind == Effect::Kind::RetireRange && std::ranges::count(x.ranges, y.range) > 0;
      }))
    return false;
  return cfg.core.mutation != Mutation::BlockedResolver || !resolving.contains(x.req) ||
         x.att == core.winnerAttempt() || productWaiters.empty();
}

std::uint64_t World::productSize(Key key, bool large, bool spare) const {
  if (spare)
    if (const auto it = cfg.spareSizes.find(key); it != cfg.spareSizes.end()) return it->second;
  if (large)
    if (const auto it = cfg.learnedSizes.find(key); it != cfg.learnedSizes.end()) return it->second;
  const auto it = cfg.productSizes.find(key);
  return it != cfg.productSizes.end() ? it->second : cfg.productBytes;
}

std::uint64_t World::heldBytes(Generation kg, std::uint64_t otherwise) const {
  const auto it = products.find(kg);
  return it != products.end() ? it->second.bytes : otherwise;
}

std::uint64_t World::productUsed() const {
  std::uint64_t total = 0;
  for (const auto& [kg, p] : products) total += p.bytes;
  return total;
}

// A generation left for another layout: the store gives its handle up before the new one is asked for. Its charge comes
// back then, or when the last instance reading it goes (collectProducts).
void World::leaveProduct(Generation kg) {
  for (const auto& [att, inst] : insts)
    if (std::ranges::find(inst.reads, kg) != inst.reads.end()) return;
  if (workerPin(kg)) return;
  products.erase(kg);
  moved(Derived);
  moved(Device);
  witness_.leftBesideDeviceWait +=
      !deviceAdmits.empty() || std::ranges::any_of(frames, [](const auto& f) { return f.second.placement && !f.second.onRoot; });
  for (Req req : std::exchange(productWaiters, {})) {
    Event x;
    x.kind = Event::Kind::Room;
    x.req = req;
    post(x);
  }
  memoryReturned(true);
}

bool World::workerPin(Generation kg) const {
  for (const auto& [q, handles] : workerTails)
    if (std::ranges::find(handles, kg) != handles.end()) return true;
  return false;
}

// S4 :117 and the wait table :218. Pressure MUST evict unpinned generations,
// whether the winner needs the derived root or the device. A passed generation
// is distinct from its replacement: it is not a holding of the new producer.
bool World::collectProducts(Core& core, std::optional<std::uint32_t> spontaneous) {
  bool returned = false;
  std::uint32_t index = 0;
  for (auto it = products.begin(); it != products.end();) {
    if (spontaneous && index++ != *spontaneous) {
      ++it;
      continue;
    }
    const auto [key, gen] = it->first;
    const bool passed = !standing(core, it->first);
    bool live = false;
    for (const auto& [att, inst] : insts)
      if (core.needsInstance(att) && std::ranges::find(inst.reads, it->first) != inst.reads.end()) live = true;
    if (workerPin(it->first) ||
        (passed ? live && cfg.core.mutation != Mutation::UnpinResolving : !core.evictProduct(key, gen))) {
      if (!spontaneous && !productWaiters.empty()) ++witness_.pinnedDuringPressure;
      ++it;
      continue;
    }
    if (live) violation = "product: pressure evicted a live instance's read";
    const Product& p = it->second;
    if (p.state == Product::State::Complete && !p.tainted && p.by && subs[p.by - 1].final)
      evictedTrusted.insert(it->first);  // commit needs evidence, not the handle
    // A passed predecessor is a distinct generation, no longer pinned or read.
    // A *completed* compatible return moves the frontier regardless of
    // who initiated it. A merely possible spontaneous eviction never counts.
    moved(Derived);
    moved(Device);
    it = products.erase(it);
    if (!passed && !spontaneous) ++witness_.productEvictions;
    returned = true;
  }
  if (returned) {
    for (Req req : productWaiters) {
      Event x;
      x.kind = Event::Kind::Room;
      x.req = req;
      post(x);
    }
    productWaiters.clear();
  }
  return returned;
}

void World::execSched(Core& core, const Effect& e, bool earlyRoom, bool idlePoint, bool outgrown) {
  switch (e.kind) {
    case Effect::Kind::Guard:
    case Effect::Kind::Stop:
    case Effect::Kind::Attribute: applyGuard(e); break;
    case Effect::Kind::Admit: {
      Event a;
      a.kind = Event::Kind::Admitted;
      a.unit = e.unit;
      a.req = e.req;
      a.att = e.att;
      if (e.mayOutgrow) {
        if (remade.contains(e.att)) violation = "turn: an instance may be made again twice in one turn for memory";
        for (const auto& [id, f] : frames)
          if (f.att == e.att && !f.released) violation = "turn: an instance may be made again while it holds a frame";
      }
      if (outgrown) {
        ++usedResizes;
        ++witness_.resizes;
        remade.insert(e.att);
        a.outgrown = true;
        post(a);
        break;
      }
      remade.erase(e.att);
      bool growWaiting = false;
      for (const auto& [id, f] : frames) growWaiting |= bool(f.growReq);
      if (cfg.pooled) {
        const bool master = e.flag;
        const std::vector<Part> parts = partsOf(e.att, e.unit, e.value);
        JobId job = 0;
        const NeedKey owner = ownerOf(e.att, e.unit, &job);
        const auto d = growWaiting || !credit3(e.value, master) ? std::nullopt : dry3(parts, e.noLoan);
        if (e.value > cfg.core.frameLimit || (master && e.value > masterLim())) {
          a.answer = Answer::Never;
          a.text = "larger than the frame budget could ever hold";
        } else if (d && cfg.deviceLimit &&
                   held3() + residentUsed + pendingDevice + productUsed() + outside() +
                           std::accumulate(d->begin(), d->end(), std::uint64_t(0),
                                           [](std::uint64_t s, const auto& x) {
                                             return s + (x.second < 0 ? x.first.second : 0);
                                           }) > cfg.deviceLimit) {
          // The layer's plan makes new chunks, and the device refuses one: the call is undone, its ticket the device's.
          a.answer = Answer::Wait;
          a.obstacle = Obstacle::Device;
          a.value = e.value;
          deviceAdmits.insert(e.req);
          pressure = true;
          needs.erase(owner);
          ++witness_.deviceAdmitWaits;
        } else if (d) {
          // Overtaking: a live older waiter of another position still waits (asleep, or called and not yet retried).
          const auto older = [&](Req r) {
            const auto w = waits3.find(r);
            if (r >= e.req || w == waits3.end() || w->second.owner == owner || core.attemptDead(w->second.att)) return;
            ++witness_.overtakes;
            overtaken.insert(w->second.owner);
          };
          for (const auto& [r, b] : roomWaiters) older(r);
          for (Req r : ready) older(r);
          if (overtaken.erase(owner)) ++witness_.overtakenServed;  // an overtaken waiter served at last
          if (cfg.deviceLimit && e.att != core.winnerAttempt())
            for (const auto& [id, f] : frames)
              if (f.att == core.winnerAttempt() && f.waiting && f.deviceEntered) ++witness_.admittedBesideDeviceWait;
          a.answer = Answer::Granted;
          a.frame = ++nextFrame;
          a.value = e.value;
          Frame f;
          f.att = e.att;
          f.noLoan = e.noLoan;
          f.position = std::get<1>(owner);
          f.bytes = e.value;
          f.master = master;
          f.order = nextFrame;
          // Taken from the back, so the idle indices before each stay valid.
          std::vector<std::pair<Part, int>> picks = *d;
          std::sort(picks.begin(), picks.end(), [](const auto& x, const auto& y) { return x.second > y.second; });
          for (const auto& [c, at] : picks)
            if (at >= 0) idle3.erase(idle3.begin() + at);
          for (std::size_t i = 0; i < d->size(); ++i) {
            f.phys.push_back((*d)[i].first);
            f.placed[parts[i].first] += parts[i].second;
            if ((*d)[i].first != parts[i]) ++witness_.loans;
          }
          acquisition(core, e);
          frames[a.frame] = f;
          frameUsed += e.value;
          needs.erase(owner);  // served: the handle's need is consumed
        } else {
          a.answer = Answer::Wait;
          a.obstacle = growWaiting ? Obstacle::Other : Obstacle::Root;
          if (!growWaiting && !idle3.empty() && credit3(e.value, master)) ++witness_.idleWaits;
          if (!growWaiting) a.value = e.value;  // Bound or Budget: the whole charge
          if (witness_.silentCharges) ++witness_.admitAfterCharge;
          if (e.noLoan) ++witness_.noLoanRefusals;
          openNeed(owner, job, parts, e.value, master);
          if (earlyRoom) {
            ++usedEarly;
            ++witness_.earlyRooms;
            Event r;
            r.kind = Event::Kind::Room;
            r.req = e.req;
            post(r);
          } else {
            roomWaiters.emplace_back(e.req, e.value);
            waits3[e.req] = Wait3{parts, e.noLoan, master, owner, e.att};
            if (master) masterWaiters.insert(e.req);
          }
        }
        post(a);
        break;
      }
      // Plain budget: releases credit immediately, with no physical pool.
      const bool master = e.flag;  // admitted on the master class's child budget
      const ShareAsk ask{insts.contains(e.att) && e.unit < insts.at(e.att).plans.size() ? insts.at(e.att).plans[e.unit].share : 0, e.noLoan, e.att};
      if (e.value > cfg.core.frameLimit || (master && e.value > masterLim())) {
        a.answer = Answer::Never;
        a.text = "larger than the frame budget could ever hold";
      } else if (!growWaiting && shareFits(e.value, ask, master) &&
                 !(cfg.waitsBesideOwn &&
                   std::ranges::any_of(frames, [&](const auto& f) { return f.second.att == e.att && !f.second.released; }))) {
        a.answer = Answer::Granted;
        a.frame = ++nextFrame;
        const std::uint64_t charged = e.value;
        a.value = charged;
        Frame f;
        f.att = e.att;
        f.position = std::get<1>(ownerOf(e.att, e.unit, nullptr));
        f.bytes = charged - ask.share;
        f.noLoan = e.noLoan;
        if (ask.share) {
          f.share = ask.share, f.chunk = joins(ask), f.chunkSize = ask.share;
          if (f.chunk) {
            for (const auto& [id, o] : frames)
              if (o.chunk == f.chunk) f.chunkSize = o.chunkSize;
            witness_.sharesOwn += f.chunk != sharedChunk;
          } else {
            f.chunk = ++nextChunk;
            if (ask.noLoan && sharedBytes > ask.share) ++witness_.sharesApart;
            else sharedChunk = f.chunk, sharedBytes = ask.share;
          }
          a.shares[0] = {f.chunk, f.share, f.chunkSize, f.chunk == sharedChunk};
        }
        f.master = master;
        f.order = nextFrame;
        acquisition(core, e);
        const std::uint64_t before = sharesUsed(false);
        frames[a.frame] = f;
        frameUsed += f.bytes + sharesUsed(false) - before;
        if (f.chunk)
          witness_.sharesTogether = std::max<std::uint64_t>(witness_.sharesTogether, std::ranges::count_if(frames, [&](const auto& x) { return x.second.chunk == f.chunk; }));
      } else {
        a.answer = Answer::Wait;
        if (ask.share) {
          if (!earlyRoom) shareAsks[e.req] = ask;
          a.obstacle = Obstacle::Root;
          witness_.sharesLent += !growWaiting && lent(e.value, ask) && frameUsed + added(e.value, ask, false) <= cfg.core.frameLimit;
          a.value = std::max(added(e.value, ask, false), master ? added(e.value, ask, true) : 0);
        }
        if (earlyRoom) {
          // The ticket is one the layer no longer keeps: the waiter is called at once, inside whenRoom.
          ++usedEarly;
          ++witness_.earlyRooms;
          Event r;
          r.kind = Event::Kind::Room;
          r.req = e.req;
          post(r);
        } else {
          roomWaiters.emplace_back(e.req, e.value);
          if (master) masterWaiters.insert(e.req);
        }
      }
      post(a);
      break;
    }
    case Effect::Kind::SetLimit: {
      // Budget::setLimit on the master class's child: raising it is a real return; lowering it answers a master waiter
      // whose reservation is now larger than the limit (its retry is answered never).
      const bool raised = e.value > masterLim();
      masterLimit = e.value;
      masterLimited = true;
      if (raised) {
        moved(MasterChild);
        memoryReturned();
      } else {
        // A waiting master growth larger than the new limit is refused; one the lowering leaves every master frame
        // holding memory waiting on closes the circle, and the youngest is refused.
        bool all = true;
        FrameId youngest = 0;
        std::uint64_t yo = 0;
        for (auto& [id, fr] : frames) {
          if (!fr.master || fr.released || fr.bytes == 0) continue;
          if (fr.growReq && fr.bytes + fr.growBytes > masterLim()) {  // everFits(reserved + growth)
            Event d;
            d.kind = Event::Kind::GrowDone;
            d.req = fr.growReq;
            d.flag = false;
            fr.growReq = Req{};
            post(d);
          }
          if (!fr.growReq) all = false;
          if (fr.growReq && fr.order >= yo) {
            yo = fr.order;
            youngest = id;
          }
        }
        if (all && youngest) {
          Frame& y = frames[youngest];
          if (masterUsed() + y.growBytes > masterLim()) {
            Event d;
            d.kind = Event::Kind::GrowDone;
            d.req = y.growReq;
            d.flag = false;
            y.growReq = Req{};
            post(d);
          }
        }
        for (auto it = roomWaiters.begin(); it != roomWaiters.end();) {
          if (!masterWaiters.count(it->first) || it->second <= masterLim()) {
            ++it;
            continue;
          }
          Event r;
          r.kind = Event::Kind::Room;
          r.req = it->first;
          post(r);
          masterWaiters.erase(it->first);
          waits3.erase(it->first);
          shareAsks.erase(it->first);
          it = roomWaiters.erase(it);
        }
      }
      ++witness_.limitChanges;
      break;
    }
    case Effect::Kind::Reclaim: {
      // Device::reclaim() on the scheduler thread: idle chunks freed, every waiter woken by the room it made.
      ++witness_.reclaims;
      Event r;
      r.kind = Event::Kind::Reclaimed;
      r.req = e.req;
      if (cfg.pooled) {  // the reclaim step completes the frees the planner started
        bool evicted = false, delayed = false;
        const bool pressed = devicePressed();
        pressure = false;
        if (e.flag || e.productPressure) {
          DeviceRoom room;
          if (cfg.delayFreeCallback && pendingDevice) {
            moved(Device);
            pendingDevice = 0;  // another thread released it under the lock, then paused before calling us
            ++witness_.delayedCallbacks;
            delayed = true;
          }
          room.pendingFrees = pendingDevice || cfg.freeStream;
          room.makersInFlight = cfg.makerStream;
          if (cfg.productBytes) {
            evicted = collectProducts(core);
            room.pinnedProducts = productUsed();
          }
          room.residentUsed = residentUsed + outside();
          room.card = cfg.othersBytes ? cfg.deviceLimit : 0, room.others = others;
          room.used = held3() + residentUsed + pendingDevice + productUsed() + cfg.foreignBytes;
          r.returning = room.pendingFrees || room.makersInFlight;
          if (e.flag) r.room = room;
          if (pendingDevice) ++witness_.deviceWhileFreeing;
        }
        // The device's pressure, or the time with nothing in flight (WorldConfig::idlePoint), frees idle memory too.
        if ((pressed || idlePoint) && !idle3.empty()) {
          idle3.clear();
          r.flag = true;
        }
        r.flag |= !freeing.empty();
        if (r.flag) moved(FrameRoot);
        freeing.clear();
        if (evicted && !r.flag) ++witness_.evictionOnly;
        // Eviction is the owner's drop before reclaim: a ticket wake, not bytes the step freed.
        // A worker still between posting Recorded and registering would miss the drop until after
        // Reclaimed. Likewise a queued callback loses that race without the late registration.
        const bool registered = cfg.core.mutation != Mutation::RecordedBeforeRegister;
        bool rechecked =
            deviceProducts.contains(e.probe) || deviceAdmits.contains(e.probe) || deviceLoads.contains(e.probe);
        if (registered && e.probe && r.room && !r.room->outstanding())
          for (const auto& [id, f] : frames) rechecked |= f.placement == e.probe;
        const bool wake = r.flag || (evicted && registered) || (delayed && rechecked);
        if (wake) memoryReturned();
        for (Req q : e.detach) {
          if (deviceAdmits.erase(q) || deviceLoads.erase(q)) {
            if (auto t = tickets.find(q); t != tickets.end() && !core.attemptDead(t->second.att) &&
                (!t->second.load || core.loadWaitOf(t->second.att) == q))  // its set was completed by another
              
              violation = "return: stranded wait: detached a live admission or load";
            r.detached.push_back(q);
            continue;
          }
          if (!productWaiters.erase(q)) continue;  // Room already in the FIFO
          if (!deviceProducts.erase(q)) violation = "return: detached a non-Device product";
          if (auto t = tickets.find(q); t != tickets.end() && !core.attemptDead(t->second.att) &&
              std::ranges::all_of(asked.at(q), [&](const auto& kg) { return standing(core, kg); }))  // nothing replaced
            violation = "return: stranded wait: detached a live product";
          lateAccess = cfg.core.mutation == Mutation::RawProductCallback ? LateAccess::Borrowed : LateAccess::Weak;
          r.detached.push_back(q);
        }
        // A trust mark's callback can finish posting after the snapshot but before
        // the scheduler posts its answer. No frame is left to give this ticket room.
        if (cfg.delayTrust && !markTrusts.empty() && e.probe && rechecked && !wake && r.room && r.room->pinnedProducts) {
          fireMarks();
          if (markTrusts.empty()) ++witness_.lateTrust;
        }
        // The room of the frame budget that the layer's own thread made, and its call is still to come: the ticket named here
        // is registered again before the answer is posted, and is called there and then.
        const auto called = std::ranges::find(ready, e.probe);
        if (e.probe && called != ready.end()) {
          Event room;
          room.kind = Event::Kind::Room;
          room.req = e.probe;
          waits3.erase(e.probe);
          ready.erase(called);
          ++witness_.lateRooms;
          post(room);
        }
        for (const Req q : ready)
          if (const auto w = waits3.find(q); !r.flag && w != waits3.end() && w->second.att == core.winnerAttempt()) besideRoom[e.req] = w->second.att;
        post(r);
        if (!wake && (evicted || delayed)) memoryReturned();
        break;
      }
      post(r);
      break;
    }
    case Effect::Kind::Grow: {
      Event a;
      a.kind = Event::Kind::GrowAnswer;
      a.unit = e.unit;
      a.req = e.req;
      a.att = e.att;
      a.frame = e.frame;
      auto it = frames.find(e.frame);
      if (it == frames.end() || it->second.released) {
        a.answer = Answer::Never;
        post(a);
        break;
      }
      Frame& f = it->second;
      // The layer refuses at once a growth whose frame could never hold it (everFits(reserved + growth)), on every
      // budget of its chain.
      if (f.bytes + e.value > cfg.core.frameLimit || (f.master && f.bytes + e.value > masterLim())) {
        a.answer = Answer::Never;
        post(a);
        break;
      }
      {
        // The dry run: the window to its record opens.
        const auto ii = insts.find(e.att);
        const UnitPlan* up = ii != insts.end() && e.unit < ii->second.plans.size() ? &ii->second.plans[e.unit] : nullptr;
        f.window = true;
        f.windowShortfall = up && up->returnShortfall && f.returnsUsed < up->returnRefusals;
        f.returned = f.windowShortfall && up->returnPersistent;
      }
      // Blocked on the master class's child (a master frame's chain) rather than on the frame budget: the circle is
      // judged over the frames that hold memory on that child.
      const bool childBlocks = f.master && masterUsed() + e.value > masterLim();
      // Granted against the budgets' room (a growth reserves bytes; the pool's chunks are placement's, at record).
      if (!childBlocks && frameUsed + e.value <= cfg.core.frameLimit) {
        f.bytes += e.value;
        frameUsed += e.value;
        a.answer = Answer::Granted;
        if (auto ap = core.jobOf(e.att)) {
          const auto& g = guards[ap];
          for (const auto& [p, att] : g.current)
            if (att == e.att && planOf(core, e.att).bindRefusedAfterGrowth)
              f.fragmented = true;  // room in aggregate, no contiguous arena of the kind
        }
        post(a);
        break;
      }
      f.growReq = e.req;
      f.growBytes = e.value;
      a.answer = Answer::Wait;
      if (cfg.pooled)
        openNeed({2, {}, e.frame}, 0, {{partsOf(e.att, e.unit, e.value).front().first, e.value}}, e.value, f.master);
      // The circle: every frame holding memory waits to grow; the youngest's growth is refused for good. A readback hold
      // is another holder, whose drop gives room.
      bool all = outHolds.empty();
      FrameId youngest = 0;
      std::uint64_t yo = 0;
      for (const auto& [id, fr] : frames) {
        if (fr.released || fr.bytes == 0 || (childBlocks && !fr.master)) continue;
        if (!fr.growReq) all = false;
        if (fr.growReq && fr.order >= yo) {
          yo = fr.order;
          youngest = id;
        }
      }
      // The contract's allowance the loop's worlds no longer reach by the circle (only the winner waits to grow): a
      // growth refused synchronously, before grow returns Waiting (cfg.syncGrowRefusals, at most that many a run).
      if (usedSyncGrow < cfg.syncGrowRefusals) {
        ++usedSyncGrow;
        all = true;
        youngest = e.frame;
      }
      if (all && youngest) {
        Frame& y = frames[youngest];
        Event d;
        d.kind = Event::Kind::GrowDone;
        d.req = y.growReq;
        d.flag = false;
        y.growReq = Req{};
        if (youngest == e.frame) {
          ++witness_.growBeforeReturn;  // refused inside grow, before it returns
          post(d);
          post(a);
        } else {
          post(a);
          post(d);
        }
      } else {
        post(a);
      }
      break;
    }
    case Effect::Kind::Release: releaseFrame(e.frame); break;
    case Effect::Kind::Drop: {
      for (std::uint32_t i = 0; i < recs.size(); ++i) {
        Rec& r = recs[i];
        if (r.att != e.att || r.unit != e.unit || r.round != e.round) continue;
        if (r.state != Rec::State::Recording) break;
        r.state = Rec::State::Dropped;
        if (r.submitted == 0 && !r.doneSent) {
          r.doneSent = true;
          Event d;
          d.kind = Event::Kind::RecordingDone;
          d.att = r.att;
          d.unit = r.unit;
          d.round = r.round;
          d.errors = r.pendingErrors;
          d.outcome = r.pendingErrors ? Outcome::Failed : Outcome::Completed;
          r.pendingErrors = 0;
          post(d);
          auto fit = frames.find(r.frame);
          if (fit != frames.end() && fit->second.liveRecs && --fit->second.liveRecs == 0 && fit->second.released)
            finishFrame(r.frame);
        }
        break;
      }
      break;
    }
    case Effect::Kind::ReadCount: {
      Event c;
      c.kind = Event::Kind::CountRead;
      c.value = errorCount;
      c.tag = core.processed();
      if (final_()) {
        c.incidents = unread;
        unread.clear();
      }
      post(c);
      break;
    }
    case Effect::Kind::MarkTrust: {
      markTrusts.emplace_back(e.req, Serial(subs.size()));
      if (e.range) markRanges[e.req] = e.range;
      if (!cfg.delayTrust) fireMarks();
      break;
    }
    case Effect::Kind::CommitCopy: {
      Range& r = ranges[e.range];
      Event q;
      q.kind = Event::Kind::CopyQueued;
      q.req = e.req;
      q.value = errorCount;
      if (!r.staged || r.copy || usedUncommittable < cfg.uncommittableCopies) {
        if (r.staged && !r.copy) ++usedUncommittable;
        q.flag = false;
        ++witness_.uncommittedCopies;
      } else {
        q.flag = true;
        r.copy = e.req;
        creditBound(copyEstimate(e.req), true);
        if (cfg.core.transferQueue) {
          Sub s;
          s.serial = Serial(subs.size() + 1);
          s.copies.push_back(e.req);
          s.errors += idlePending;  // a non-mark submission: a pending incident rides it, not counted again
          if (idlePending)
            for (Incident& inc : incidents)
              if (inc.idle && !inc.carried) inc.carried = true;
          idlePending = 0;
          subs.push_back(s);
          r.carrier = s.serial;
          q.serial = s.serial;
          subs.back().estimate += copyEstimate(e.req);
          ++witness_.transferCopies;
        } else {
          r.queued = true;
          queuedCopies.push_back(e.req);
        }
      }
      post(q);
      break;
    }
    case Effect::Kind::Flush: {
      Event f;
      f.kind = Event::Kind::Flushed;
      f.req = e.req;
      if (!queuedCopies.empty()) {
        Sub s;
        s.serial = Serial(subs.size() + 1);
        s.copies = queuedCopies;
        for (Req c : queuedCopies) s.estimate += copyEstimate(c);
        s.errors += idlePending;
        if (idlePending)
          for (Incident& inc : incidents)
            if (inc.idle && !inc.carried) inc.carried = true;
        idlePending = 0;
        for (Req c : queuedCopies)
          for (auto& [id, r] : ranges)
            if (r.copy == c) {
              r.queued = false;
              r.carrier = s.serial;
            }
        queuedCopies.clear();
        f.serial = s.serial;
        f.copies = s.copies;
        subs.push_back(s);
        ++witness_.flushes;
      }
      post(f);
      break;
    }
    case Effect::Kind::RetireRange: {
      auto it = ranges.find(e.range);
      if (it == ranges.end()) break;
      Range& r = it->second;
      if (r.queued || (r.carrier && !subs[r.carrier - 1].final)) {
        violation = "lease: a range retired while its copy is queued or in flight";
        break;
      }
      for (const Rec& rec : recs)
        if ((rec.state == Rec::State::Recording || rec.state == Rec::State::Submitted) && !rec.doneSent &&
            std::ranges::count(rec.ranges, std::pair(e.range, r.gen)))
          violation = "lease: a range retired under a recording that reads it";
      if (cfg.noWaste && !r.read) violation = "resident: evicted what no frame had read";
      witness_.evictions += e.att != 0;
      if (cfg.deviceLimit) {
        moved(Device);
        ++witness_.deviceRevokedRange;
        waitingForRetryAnswer = cfg.checkDeviceTurn;
        if (cfg.checkDeviceTurn && !splitReturn) {
          splitReturn = true;
          pendingDevice = r.bytes;  // staging returned now, the range is still on the retire list
        }
        memoryReturned();
      }
      residentUsed -= r.bytes + r.staging;
      ranges.erase(it);
      residentReturned();
      break;
    }
    case Effect::Kind::ReturnSurface: {
      if (e.stream >= surfaces.size() || e.value >= surfaces[e.stream].size()) break;
      Surface& s = surfaces[e.stream][e.value];
      if (s.state == Surface::State::Consumer) break;  // given: the consumer's now
      if ((s.state == Surface::State::Bound || s.state == Surface::State::Finished) && s.by &&
          !subs[s.by - 1].final) {
        violation = "surface: returned before the serial that finished it completed";
        break;
      }
      if (s.state == Surface::State::Bound && !s.by) {
        // Bound by a recording never submitted: it returns once that recording is gone.
        bool live = false;
        for (const Rec& r : recs)
          if (r.att == s.att && r.surface == std::int32_t(e.value) && r.state == Rec::State::Submitted && !r.doneSent)
            live = true;
        if (live) {
          violation = "surface: returned while a submitted recording binds it";
          break;
        }
      }
      s = Surface{};
      break;
    }
    default: break;
  }
}

void World::execPool(Core& core, const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Guard:
    case Effect::Kind::Stop: applyGuard(e); return;  // the mutant StopOutsideLock's writes, in no order
    case Effect::Kind::Describe: post(description(e)); break;
    case Effect::Kind::Load: {
      Event a;
      a.kind = Event::Kind::Loaded;
      a.req = e.req;
      a.att = e.att;
      if (cfg.effectsReadMark && core.attemptDead(e.att)) {
        post(a);
        break;
      }
      for (const RangeId id : e.ranges) {
        const RangeNeed& n = needOf(id);
        const std::uint64_t staging = n.staged ? n.bytes : 0, bytes = n.bytes + staging;
        if (core.jobOf(e.att) == cfg.badWriter && id == cfg.badRange) {
          a.flag = true;
          a.text = "the loader failed";
          ++witness_.badWrites;
          break;
        }
        if (residentUsed + foreignResident + bytes > cfg.core.residentLimit) {
          const bool returning = std::ranges::any_of(sched, [](const Effect& x) { return x.kind == Effect::Kind::RetireRange; });
          if (!cfg.foreignResident && !returning) violation = "room: the budget refused a load the core said fits";
          a.answer = Answer::Wait;
          a.demand = bytes;
          ++witness_.budgetLoadWaits;
          if (foreignResident || returning) residentWaiters.push_back(e.req);
          else {  // it came back meanwhile: the waiter runs inside whenRoom
            Event rr;
            rr.kind = Event::Kind::Room;
            rr.req = e.req;
            post(rr);
          }
          break;
        }
        if (cfg.pooled && cfg.deviceLimit &&
            held3() + residentUsed + pendingDevice + productUsed() + outside() + bytes > cfg.deviceLimit) {
          a.answer = Answer::Wait;
          a.obstacle = Obstacle::Device;
          a.demand = bytes;
          deviceLoads.insert(e.req);
          pressure = true;
          ++witness_.deviceLoadWaits;
          break;
        }
        if (ranges.contains(id)) {
          violation = "single flight: a range loaded while it is there";
          break;
        }
        residentUsed += bytes;
        Range& r = ranges[id];
        r.bytes = n.bytes;
        r.staging = staging;
        r.staged = n.staged;
        r.published = !n.staged;
        r.gen = ++loadedTimes[id];
        witness_.reloads += r.gen > 1;
        ++a.value;
      }
      post(a);
      break;
    }
    case Effect::Kind::Instantiate:
    case Effect::Kind::Retry: {
      Event d;
      d.kind = Event::Kind::Instantiated;
      d.req = e.req;
      d.att = e.att;
      const bool resume = cfg.splitProducts && resolving.erase(e.req);
      if (cfg.effectsReadMark && core.attemptDead(e.att)) {
        post(d);
        break;
      }
      if (e.lastAsk) ++witness_.lastAsks;
      else if (e.kind == Effect::Kind::Instantiate) notLastAsks.insert(e.att);
      const PositionPlan& pp = planOf(core, e.att);
      const bool ahead = !e.makes.empty();  // products alone, and no frame
      if (cfg.walksAtMost && e.kind == Effect::Kind::Instantiate && !cfg.splitProducts &&
          ++walked[positionOf(core, e.att)] > cfg.walksAtMost && violation.empty())
        violation = "walks: position " + std::to_string(e.pos) + " is instantiated again and again";
      if (e.kind == Effect::Kind::Instantiate) d.enough = pp.enough;
      Inst inst;
      ProductWalk state;
      state.epoch = e.req;
      std::vector<Generation> accepted;
      const bool large = resume ? insts.at(e.att).learned : learned;
      inst.learned = large;
      if (!cfg.spareSizes.empty() && e.lastAsk) bare.insert({e.stream, e.pos});
      const bool spare = !bare.contains({e.stream, e.pos});
      const auto ask = [&](Key key) {
        const auto again = e.kind == Effect::Kind::Retry ? cfg.retrySizes.find(key) : cfg.retrySizes.end();
        const std::uint64_t size = again != cfg.retrySizes.end() ? again->second : productSize(key, large, spare);
        d.flag |= spare && cfg.spareSizes.contains(key);
        const auto once = [&] {
          ProductOffer offer;
          if (auto c = core.claims().find(key); c != core.claims().end())
            if (auto p = products.find({key, c->second.gen}); p != products.end()) {
              offer.stored = c->second.gen;
              offer.sameLayout = p->second.bytes == size;
            }
          return core.productAsk(e.att, state, key, offer);
        };
        auto step = once();
        while (step.reopened) {
          leaveProduct({key, step.reopened});
          step = once();
        }
        if (step.explain) d.text = "a product held at another layout";
        const auto gen = step.gen;
        if (step.acquire && (cfg.derivedLimit || (cfg.deviceLimit && cfg.productBytes))) {
          const auto total = productUsed() + size;
          const bool root = cfg.derivedLimit && total > cfg.derivedLimit;
          if (root || (cfg.deviceLimit && held3() + residentUsed + pendingDevice + outside() + total > cfg.deviceLimit)) {
            const auto why = root ? Obstacle::Root : Obstacle::Device;
            if (!root) deviceProducts.insert(e.req), pressure = cfg.pooled;
            const bool never = root && size > cfg.derivedLimit;  // no return makes room for it (gpu.h, Product::refused)
            step = core.productRefused(e.att, state, key, step, !never, why, size);
            if (never) d.text = "a product larger than the store";
            if (step.takeTicket) {
              ++witness_.productWaits;
              productWaiters.insert(e.req);
              asked[e.req] = accepted;
              asked[e.req].emplace_back(key, gen);
              refusedBytes[e.req] = size;
            }
            return step;
          }
          acquisition(core, e, true);
          products[{key, gen}].bytes = size;
        }
        if (!step.pin) return step;
        core.productAccepted(state, key, step, {heldBytes({key, gen}, size)}, 1);
        accepted.emplace_back(key, gen);
        return step;
      };
      const auto keeps = [&](Key key) {
        if (!std::ranges::count(pp.kept, key)) return false;
        const auto c = core.claims().find(key);
        return c == core.claims().end() || c->second.state == ClaimState::Failed || c->second.state == ClaimState::Abandoned;
      };
      if (e.kind == Effect::Kind::Instantiate) {
        inst.cold = e.flag;
        roundsOf[e.att] = 0;
        if (resume) inst = insts.at(e.att);
        else if (cfg.core.mutation != Mutation::KeepOldRead) insts.erase(e.att);
        // N3 L2: start at the frame's roots. A hit prunes its inputs;
        // a published product queues its producer unit. Keep continues
        // through the inputs in this unit. Each shared key is asked once.
        std::vector<Key> walk = ahead ? e.makes : pp.reads;
        if (ahead) std::erase_if(walk, [&](Key k) { return std::ranges::count(pp.notAhead, k) > 0; });
        if (!resume && !ahead) {
          // The engine's list of what the position may read is Described's: all it draws, also what is under a product.
          std::vector<Key> all = pp.reads;
          all.insert(all.end(), pp.alsoWants.begin(), pp.alsoWants.end());
          for (std::size_t i = 0; i < all.size(); ++i)
            if (const auto in = cfg.productInputs.find(all[i]); in != cfg.productInputs.end())
              for (const Key k : in->second)
                if (std::ranges::find(all, k) == all.end()) all.push_back(k);
          const auto gens = core.readAhead(e.att, state, all);
          for (std::size_t i = 0; i < all.size(); ++i)
            if (gens[i]) inst.ahead.emplace(all[i], gens[i]);
        }
        std::set<Key> seen;
        accepted = inst.reads;
        for (const auto& [k, gen] : inst.reads) {
          seen.insert(k);
          core.productAccepted(state, k, ProductStep{Resolved::Read, gen, false, true}, {heldBytes({k, gen}, 0)}, 1);
          if (inst.makes(k)) {
            if (auto it = cfg.productInputs.find(k); it != cfg.productInputs.end())
              walk.insert(walk.end(), it->second.begin(), it->second.end());
          }
        }
        for (std::size_t i = inst.reads.size(); i < walk.size(); ++i) {
          if (cfg.splitProducts && !resume && i && !inst.reads.empty()) {
            resolving.insert(e.req);
            insts[e.att] = inst;
            pool.push_back(e);
            return;
          }
          const Key key = walk[i];
          if (!seen.insert(key).second) continue;
          const auto inputs = [&](bool keep) {
            if (const auto children = cfg.productInputs.find(key); children != cfg.productInputs.end())
              walk.insert(keep ? walk.begin() + i + 1 : walk.end(), children->second.begin(), children->second.end());
          };
          if (!ahead && keeps(key)) {
            core.keptOwn(e.att, key);
            inputs(true);
            continue;
          }
          ProductStep step;
          if (const auto a = state.waiting ? inst.ahead.end() : inst.ahead.find(key); a != inst.ahead.end()) {
            step = {.answer = Resolved::Read, .gen = a->second, .pin = true};
            core.productAccepted(state, key, step, {heldBytes({key, a->second}, 0)}, 1);
            accepted.emplace_back(key, a->second);
            inst.ahead.erase(a);
            ++witness_.readAhead;
          } else step = ask(key);
          const auto gen = step.gen;
          if (cfg.makersInOrder && step.answer == Resolved::Read && violation.empty()) {
            const Claim& c = core.claims().at(key);
            const auto of = core.attemptRecords().find(c.producer);
            if (c.state <= ClaimState::Bound && of != core.attemptRecords().end() && of->second.job == e.job &&
                of->second.stream == core.attemptRecords().at(e.att).stream && of->second.pos > e.pos)
              violation = "order: position " + std::to_string(e.pos) + " waits for product " + std::to_string(key) +
                          ", which the later position " + std::to_string(of->second.pos) + " is to make";
          }
          if (!step.pin) {
            inputs(true);
            continue;
          }
          if (step.answer == Resolved::Publish) {
            if (cfg.onlyAhead && !ahead && violation.empty() &&
                std::ranges::any_of(jobPlan(e.job).positions, [&](const PositionPlan& p) {
                  return std::ranges::any_of(p.ahead, [&](const Ahead& x) { return std::ranges::count(x.makes, key) > 0; });
                }))
              violation = "ahead: the frame at " + std::to_string(e.pos) + " makes product " + std::to_string(key) + ", which is to be made ahead";
            inputs(false);
            UnitPlan up = cfg.products.at(key);
            if ((e.flag || e.value) && !cfg.overflowsAnew && !untaught.contains(positionOf(core, e.att))) up.overflow = false;
            inst.add(up, {true, {{key, gen}}});
          }
          inst.reads.emplace_back(key, gen);
          inst.external.push_back(step.answer == Resolved::Read && core.claims().at(key).producer != e.att);
        }
        if (cfg.delayWorkerReturn)
          workerTails[e.req] = cfg.core.mutation == Mutation::HandlesAfterPost ? inst.reads : std::vector<Generation>{};
        for (const auto& [k, gen] : std::exchange(inst.ahead, {})) d.leftOut.push_back(k), ++witness_.leftOut;
        if (core.productResult(state, cfg.derivedLimit, d) != Answer::Granted) {
          if (resume) insts.erase(e.att);  // the resolver returned no instance
          post(d);
          break;
        }
        UnitPlan fp = e.lastAsk && pp.least ? *pp.least : pp.frame;
        const auto teach = [&](UnitPlan& p) {
          if (!(e.flag || e.value >= p.demand) || untaught.contains(positionOf(core, e.att))) return;
          if (p.overflow) p.bytes = std::max(p.bytes, p.demand);
          p.overflow = false;
        };
        teach(fp);
        if (cfg.unitReads) {  // what a product is made of was asked for after it, and is made before it
          std::ranges::reverse(inst.plans), std::ranges::reverse(inst.units), std::ranges::reverse(inst.continues);
        }
        if (!ahead) inst.add(fp, {});
        if (!ahead && pp.hosting && e.lastAsk >= pp.hosting->atLast && host(core, e.att, inst, *pp.hosting)) {
          for (const Generation& g : inst.reads)
            if (const Claim& c = core.claims().at(g.first); c.producer != e.att && c.state != ClaimState::Trusted) {
              ++witness_.hostedAhead;
              if (const AttemptRecord& by = core.attemptRecords().at(c.producer);
                  by.job != e.job || by.stream != e.stream || by.pos >= e.pos)
                violation = "hosting: position " + std::to_string(e.pos) + " hosts, and waits for what is not an earlier frame's";
            }
          UnitPlan& hp = inst.plans.back();
          teach(hp);
          ++witness_.hostings;
        }
      } else {
        // The retry: each unit with a cutoff again on its frame, sized at its demand; the rest done and gone.
        const Inst& prev = insts[e.att];
        const std::uint32_t round = roundsOf[e.att];
        untaught.erase(positionOf(core, e.att));
        const auto cutOff = [&](std::uint32_t u) {
          const Rec* rec = nullptr;
          for (const Rec& r : recs)
            if (r.att == e.att && r.unit == u && r.round == round) rec = &r;
          return std::pair{rec, rec && (rec->overflow || rec->failed)};
        };
        // The frame made again asks for what its earlier round kept to itself, where somebody has claimed it since.
        std::vector<std::pair<Generation, bool>> since;
        if (!prev.units.back().producer && cutOff(std::uint32_t(prev.plans.size()) - 1).second)
          for (const Key key : pp.kept) {
            if (keeps(key) || std::ranges::count(prev.reads, key, &Generation::first)) continue;
            const std::uint64_t taken = counters(core).takeovers;
            const auto step = ask(key);
            if (!step.pin) continue;
            witness_.takenByRetry += counters(core).takeovers - taken;
            if (step.answer == Resolved::Publish) inst.add(cfg.products.at(key), {true, {{key, step.gen}}});
            since.push_back({{key, step.gen}, step.answer == Resolved::Read});
          }
        for (std::uint32_t u = 0; u < prev.plans.size(); ++u) {
          const auto [rec, cutoff] = cutOff(u);
          if (!cutoff) {
            // graph::retry asks the resolver again for the inputs it shares: a clean producer of this attempt is read;
            // one quarantined with its submission is claimed again and produced again, on its frame.
            if (!rec) continue;
            for (const Generation& g : prev.units[u].writes) {
              if (ask(g.first).answer != Resolved::Publish) continue;
              // graph::retry carries only cut-off units: a fresh unit, admitted whole. What a frame's unit that is done
              // hosted has no unit left to write it, but one of its own.
              UnitPlan again = prev.units[u].producer ? prev.plans[u] : cfg.products.at(g.first);
              again.overflow = false;
              inst.add(again, {true, {{g.first, core.claims().at(g.first).gen}}});
            }
            continue;
          }
          UnitPlan up = prev.plans[u];
          const std::uint64_t growth =
              rec->overflow ? (up.carryGrowth ? up.carryGrowth : (up.demand > up.bytes ? up.demand - up.bytes : 0)) : 0;
          up.bytes = growth;
          up.overflow = false;
          // The retry asks the resolver again: a product now another attempt's is read, not produced here.
          Inst::Made made{prev.units[u].producer, {}};
          for (const Generation& g : prev.units[u].writes)
            if (ask(g.first).answer == Resolved::Publish) made.writes.emplace_back(g.first, core.claims().at(g.first).gen);
          if (made.producer && made.writes.empty()) continue;
          inst.add(up, std::move(made), std::int32_t(u));
        }
        if (core.productResult(state, cfg.derivedLimit, d) != Answer::Granted) {
          post(d);
          break;
        }
        for (std::size_t k = 0; k < prev.reads.size(); ++k) {
          auto [key, gen] = prev.reads[k];
          bool external = k < prev.external.size() && prev.external[k];
          if (core.claims().count(key)) {
            const Claim& c = core.claims().at(key);
            if (c.producer == e.att) {
              gen = c.gen;
              external = false;
            } else if (!external) {
              gen = c.gen;  // its own product is another attempt's now
              external = true;
            }
          }
          inst.reads.emplace_back(key, gen);
          inst.external.push_back(external);
        }
        for (const auto& [generation, external] : since) {
          inst.reads.push_back(generation);
          inst.external.push_back(external);
        }
        if (!inst.units.empty() && !inst.units.back().producer && !inst.units.back().writes.empty()) {
          if (mayHost(core, e.att, inst)) ++witness_.hostedAgain;
          else ownUnits(inst), ++witness_.hostsNothingAgain;
        }
        roundsOf[e.att] = round + 1;
      }
      for (std::uint32_t u = 0; u < inst.plans.size(); ++u) {
        UnitSpec s;
        s.bytes = inst.plans[u].bytes;
        s.share[0] = inst.plans[u].share;
        s.segments = inst.plans[u].segments;
        s.estimate = inst.plans[u].estimate;
        s.producer = inst.units[u].producer;
        for (const Generation& g : inst.units[u].writes) s.publishes.push_back(g.first);
        s.unjudged = !inst.plans[u].judged;
        for (std::uint32_t before = 0; before < u; ++before)
          if (std::ranges::any_of(unitReads(core, e.att, inst, u),
                                  [&](const Generation& g) { return std::ranges::count(inst.units[before].writes, g) > 0; }))
            s.after.push_back(before);
        s.continues = inst.continues[u];
        d.units.push_back(s);
      }
      if (e.kind == Effect::Kind::Instantiate && inst.plans.size() > 1 && !makesAhead(positionOf(core, e.att)) && planOf(e).hosting)  // Engine::fitsLater
        d.over = std::accumulate(inst.plans.begin(), inst.plans.end(), std::uint64_t(0),
                                 [](std::uint64_t s, const UnitPlan& p) { return s + p.bytes; }) > cfg.core.frameLimit &&
                 !mayHost(core, e.att, inst);
      inst.learned = false;
      insts[e.att] = inst;
      post(d);
      break;
    }
    case Effect::Kind::Prepare: {
      if (cfg.effectsReadMark && core.attemptDead(e.att)) {
        Event p;
        p.kind = Event::Kind::Prepared;
        p.req = e.req;
        p.att = e.att;
        p.refusal = Refusal::Skipped;
        post(p);
        break;
      }
      auto it = frames.find(e.frame);
      if (it == frames.end() || it->second.released) {
        violation = "lease: prepare was given stream spans of a released frame";
        break;
      }
      // N3's prepare checks its reads (L5.read): every earlier unit of the round, a producer of what later units read,
      // is recorded first, or prepare refuses (an Empty product).
      if (const auto ii = insts.find(e.att); ii != insts.end())
        for (std::uint32_t k = 0; k < e.unit && k < ii->second.units.size(); ++k) {
          if (ii->second.units[k].writes.empty()) continue;
          bool recorded = false;
          for (const Rec& rr : recs)
            recorded |= rr.att == e.att && rr.round == e.round && rr.unit == k && rr.state != Rec::State::Refused;
          if (!recorded && violation.empty()) violation = "order: a unit prepared before its round's producer unit recorded";
        }
      // graph::prepare writes what the frame's passes read on the GPU, and the layer waits for nobody.
      for (const Rec& rr : recs)
        if (rr.frame == e.frame && rr.submitted > rr.delivered && violation.empty())
          violation = "frame data: a unit is prepared on a frame whose submitted work has not completed";
      preparing.push_back(e);
      break;
    }
    case Effect::Kind::Record: {
      placing.erase(e.frame);
      Event r;
      r.kind = Event::Kind::Recorded;
      r.unit = e.unit;
      r.round = e.round;
      r.req = e.req;
      r.att = e.att;
      if (cfg.effectsReadMark && core.attemptDead(e.att)) {
        r.refusal = Refusal::Skipped;
        post(r);
        break;
      }
      auto it = frames.find(e.frame);
      Inst& inst = insts[e.att];
      if (it == frames.end() || it->second.released) {
        // The layer refuses a recording on a released frame, and counts it. The effect held its lease: the core
        // released the frame under it.
        if (violation.empty()) violation = "lease: a frame was released while a record effect held it";
        ++errorCount;
        r.refusal = Refusal::Counted;
        r.text = "the frame was released";
        post(r);
        Event d;
        d.kind = Event::Kind::RecordingDone;
        d.att = e.att;
        d.unit = e.unit;
        d.round = e.round;
        d.errors = 1;
        d.outcome = Outcome::Failed;
        post(d);
        break;
      }
      const bool carried = e.unit < inst.continues.size() && inst.continues[e.unit] >= 0;
      Frame& fr = it->second;
      if (fr.refused) ++witness_.placementRetries;
      fr.waiting = fr.onRoot = false;
      if (e.remake) {
        ++witness_.passOpenRemakes;
        if (!e.waitOnRefusal || !fr.passOpens) violation = "pass-open: retry lost its frame or policy";
        for (Generation& g : inst.units[e.unit].writes) {
          const Generation old = g;
          if (products.at(old).state != Product::State::Failed) violation = "product: remake of a live product";
          g.second = core.renewFailedProducer(e.att, g.first);
          if (cfg.core.mutation != Mutation::ReaderKeepsFailedBinding)
            for (auto& kg : inst.reads)
              if (kg == old) kg = g;
          ++witness_.renewedProducts;
        }
      }
      // Form B: policy belongs to the call. Even a Yield has lineage on this frame, but it cannot
      // close a stall. Only a Wait retry can do that, and then only if another frame also waits.
      const auto placementRefusal = [&](Refusal refusal = Refusal::Bind, Obstacle obstacle = Obstacle::Root,
                                        std::uint64_t bytes = 0) {
        // Recovery calls an entrant once. An unchanged retry meets the standing Device refusal instead of
        // losing lineage; residents and products still count toward the layer's nothing-back test.
        const bool recovery = obstacle == Obstacle::Device && !fr.deviceEntered;
        if (obstacle == Obstacle::Device) {
          ++witness_.deviceRefusals;
          if (frames.size() == 1) ++witness_.deviceWhileLone;
          if (core.winnerAttempt() != e.att && frames.size() == 1) ++witness_.deviceNonWinner;
          for (const auto& sub : subs)
            if (!sub.final) ++witness_.deviceWhileDraining;
          if (!recovery) ++witness_.deviceStanding;
          fr.deviceEntered = true;
          pressure = cfg.pooled;
        }
        ++witness_.bindRefusals;
        r.refusal = refusal;
        r.frame = e.frame;
        const bool winner = core.winnerAttempt() == e.att;
        if (refusal == Refusal::Bind) {
          const bool otherWait = !winner && (cfg.core.mutation == Mutation::NonWinnerWait ||
                                               cfg.core.mutation == Mutation::TwoWaiting);
          fr.waiting = e.waitOnRefusal || otherWait;
          fr.onRoot = fr.waiting && obstacle == Obstacle::Root;
          r.obstacle = obstacle;
          r.placementBytes = bytes;
          if (fr.waiting && (!fr.refused || !winner) && cfg.core.mutation != Mutation::TwoWaiting && violation.empty())
            violation = "non-yielding placement: a call other than a winner's kept retry started waiting";
          if (fr.waiting && closesStall(e.frame)) {
            ++witness_.holderEndsAnswers;
            if (winner && violation.empty()) violation = "winner closes stall: the kept frame received AHolderEnds";
            r.refusal = Refusal::HolderEnds;
            r.obstacle = Obstacle::None;
            r.placementBytes = 0;
          } else if (winner) {
            ++witness_.keptPlacements;
          } else if (!fr.waiting) {
            for (const auto& [fid, f] : frames)
              if (f.att == core.winnerAttempt() && f.waiting) {
                ++witness_.yieldedBesideWinner;
                const auto& here = core.attemptRecords().at(e.att);
                for (const auto& [id, prev] : core.attemptRecords())
                  if (id < e.att && prev.job == here.job && prev.stream == here.stream && prev.pos == here.pos &&
                      prev.cause == Cause::BindRefused) {
                    ++witness_.readmittedBesideWinner;
                    break;
                  }
              }
          }
          fr.refused = true;
          r.flag = r.refusal == Refusal::Bind &&
                   (e.waitOnRefusal || (winner && cfg.core.mutation == Mutation::WaitOnYield) ||
                    (!winner && cfg.core.mutation == Mutation::ReleasedTicket));
          if (r.flag) fr.placement = e.req;
        }
        post(r);
        // A view has no recovery cohort. E6 calls a live frame's Device ticket if only that frame remains.
        const bool nothingBack = frames.size() == 1 && outHolds.empty() && !residentUsed && !pendingDevice && idle3.empty() &&
                                 freeing.empty() && (!cfg.productBytes || products.empty());
        if (r.flag && ((recovery && !r.passOpen) || (r.passOpen && nothingBack))) {
          Event wake;
          wake.kind = Event::Kind::Room;
          wake.req = fr.placement;
          fr.placement = {};
          fr.waiting = false;
          post(wake);
        }
        Event d;
        d.kind = Event::Kind::RecordingDone;
        d.att = e.att;
        d.unit = e.unit;
        d.round = e.round;
        post(d);
      };
      {
        Frame& fr = it->second;
        const UnitPlan* up = e.unit < inst.plans.size() ? &inst.plans[e.unit] : nullptr;
        const bool inWindow = fr.window && fr.returned;
        fr.window = false;
        fr.windowShortfall = false;
        if (carried && up && up->returnShortfall && inWindow && fr.returnsUsed < up->returnRefusals) {
          ++fr.returnsUsed;
          ++witness_.budgetRefusals;
          r.refusal = Refusal::BindBudget;
          r.demand = up->returnShortfall;
          post(r);
          Event d;
          d.kind = Event::Kind::RecordingDone;
          d.att = e.att;
          d.unit = e.unit;
          d.round = e.round;
          post(d);
          break;
        }
      }
      // The layer looks at what a recording reads before it places anything (gpu.h, ProductState): of a product that has
      // failed there is no producer to wait for, and nothing is counted.
      if (e.unit < inst.plans.size())
        if (const auto reads = unitReads(core, e.att, inst, e.unit); std::ranges::any_of(reads, [&](const Generation& g) {
              const auto p = products.find(g);
              if (p == products.end() || p->second.state != Product::State::Failed) return false;
              if (const auto k = std::ranges::find(inst.reads, g) - inst.reads.begin(); !inst.external[std::size_t(k)])
                violation = cfg.passOpen != WorldConfig::PassOpen::None ? "product: reader kept the rejected instance's failed binding"
                                                                        : "product: a frame reads a product of its own that failed";
              return true;
            })) {
          ++witness_.sourceLostAtRecord;
          r.refusal = Refusal::SourceLost;
          post(r);
          Event d;
          d.kind = Event::Kind::RecordingDone;
          d.att = e.att;
          d.unit = e.unit;
          d.round = e.round;
          post(d);
          break;
        }
      // A carried retry's growth was granted on the budget's room; its new arena is placed now, from the pool: with the
      // pool at its bound (idle chunks of other sizes and lent chunks counted), the placement is refused, uncounted, of
      // the physical kind (allocBlock's takeChunk).
      // In the layer's order (takeChunk): the frame's lent chunk when its room holds the arena; else an idle chunk of
      // the arena's size; else a new one while the pool's bound allows; else, at the bound, the smallest idle chunk that
      // holds it, lent beyond its charge. Each new arena stays its own chunk.
      if (carried && cfg.pooled && e.unit < inst.plans.size() && inst.plans[e.unit].bytes) {
        // The third form: the growth's grant was a charge; its arena's chunk is taken now (place3), or the placement is
        // refused at the pool's bound and its need opens, owned by the frame.
        const Part g{partsOf(e.att, e.unit, 0).front().first, inst.plans[e.unit].bytes};
        if (!place3(it->second, g)) {
          openNeed({1, {}, e.frame}, 0, {g}, 0, it->second.master);  // its growth's charge was granted
          placementRefusal();
          break;
        }
      }
      // A carried retry's readback on a frame holding an earlier chunk: refused at record, uncounted, unless the
      // reservation has room for its need beside the held chunk.
      const bool heldShort = carried && it->second.held && e.unit < inst.plans.size() &&
                             it->second.bytes < std::max(inst.plans[e.unit].demand, inst.plans[e.unit].bytes) + it->second.held;
      if (heldShort) ++witness_.heldRefusals;
      if (heldShort && core.winnerAttempt() == e.att) {
        // A frame-local deficit: only growing, not waiting on its own ticket, gives it new room.
        r.refusal = Refusal::BindBudget;
        r.obstacle = Obstacle::Frame;
        r.demand = std::max(inst.plans[e.unit].demand, inst.plans[e.unit].bytes) + fr.held - fr.bytes;
        post(r);
        Event d;
        d.kind = Event::Kind::RecordingDone;
        d.att = e.att;
        d.unit = e.unit;
        d.round = e.round;
        post(d);
        break;
      }
      if ((it->second.fragmented || heldShort) && carried) {
        // This carried shape has no route with the old holdings. A fresh cold instance does.
        placementRefusal(Refusal::BindNever);
        break;
      }
      if (cfg.refusePlacedTexture && e.unit + 1 == inst.plans.size()) {
        placementRefusal(Refusal::Bind, Obstacle::Device, fr.bytes);
        break;
      }
      const std::uint64_t extra = e.unit >= inst.plans.size() ? 0
                                  : carried                  ? inst.plans[e.unit].carryCharge
                                                             : inst.plans[e.unit].bindCharge;
      if (extra) {
        // allocBlock: refused when the pool has no room for the new chunk, when its frame's child cannot pay for it,
        // or while a growth waits on its chain (every frame's chain shares the root).
        bool growthWaits = false;
        for (const auto& [fid, fr] : frames) growthWaits |= bool(fr.growReq);
        const Part chunk{partsOf(e.att, e.unit, 0).front().first, extra};
        if (cfg.deviceLimit && !growthWaits && credit3(extra, fr.master) &&
            held3() + residentUsed + pendingDevice + outside() + productUsed() + extra > cfg.deviceLimit) {
          placementRefusal(Refusal::Bind, Obstacle::Device, fr.bytes + extra);
          break;
        }
        bool atBound = false;
        if (frameUsed + extra > cfg.core.frameLimit || growthWaits ||
            (it->second.master && masterUsed() + extra > masterLim()) ||
            (cfg.pooled && (atBound = !place3(it->second, chunk)))) {
          if (atBound) openNeed({1, {}, e.frame}, 0, {chunk}, extra, it->second.master);
          const bool never = it->second.bytes + extra > cfg.core.frameLimit ||
                             (it->second.master && it->second.bytes + extra > masterLim() &&
                              cfg.core.reserveForm == ReserveForm::Standing);
          // A blocked loan of this very frame answers LoansEnd, not Wait. A sibling's loan is invisible
          // to that judgement: it still needs the owner's self-unwind.
          std::uint64_t physical = 0;
          for (const Part& c : fr.phys) physical += c.second;
          bool ownLoan = false;
          if (atBound && physical > fr.bytes)
            for (const Part& c : fr.phys)
              ownLoan |= c.second > fr.placed[c.first] && held3() - c.second + extra <= cfg.core.frameLimit;
          placementRefusal(never ? Refusal::BindNever : ownLoan ? Refusal::LoansEnd : Refusal::Bind,
                           growthWaits ? Obstacle::Other : Obstacle::Root, fr.bytes + extra);
          break;
        }
        it->second.bytes += extra;
        frameUsed += extra;
        ++witness_.silentCharges;
      }
      const auto refusedUnit = cfg.passOpen == WorldConfig::PassOpen::Once ? 1u : 0u;
      if (cfg.passOpen != WorldConfig::PassOpen::None && e.unit == refusedUnit &&
          (cfg.passOpen != WorldConfig::PassOpen::Once || !fr.passOpens)) {
        // The device has accepted the placement and bound the products before the backend opens a pass.
        r.passOpen = true;
        ++fr.passOpens;
        ++witness_.passOpenRefusals;
        for (const Generation& g : inst.units[e.unit].writes) products[g].state = Product::State::Failed;
        if (cfg.passOpen == WorldConfig::PassOpen::MakeOnRetry && fr.passOpens == 2) {
          fr.deviceEntered = false;  // a fresh make was served before the pass's refusal
          ++witness_.makeOnRetry;
        }
        if (fr.deviceEntered && !residentUsed && !pendingDevice && frames.size() == 1 && outHolds.empty() &&
            idle3.empty() && freeing.empty() && (!cfg.productBytes || products.empty())) {
          ++witness_.layerNever;
          r.text = "the pass's memory was refused for good";
          placementRefusal(Refusal::BindNever, Obstacle::None);
        } else {
          placementRefusal(Refusal::Bind, Obstacle::Device, fr.bytes);
        }
        break;
      }
      r.frame = e.frame;
      r.reserved = it->second.bytes;  // the engine's re-read of Frame::reserved() after the record
      Rec rec;
      rec.att = e.att;
      rec.unit = e.unit;
      rec.round = e.round;
      rec.frame = e.frame;
      rec.segments = e.unit < inst.plans.size() ? inst.plans[e.unit].segments : 1;
      rec.overflow = e.unit < inst.plans.size() && inst.plans[e.unit].overflow;
      rec.demand = e.unit < inst.plans.size() ? inst.plans[e.unit].demand : 0;
      rec.overflowAt = std::min(e.unit < inst.plans.size() ? inst.plans[e.unit].overflowAt : ~0u, rec.segments - 1);
      rec.readsFrom = e.unit < inst.plans.size() ? inst.plans[e.unit].readsFrom : 0;
      rec.holdChunk = e.unit < inst.plans.size() && !carried ? inst.plans[e.unit].holdChunk : 0;
      rec.holdRemainder = e.unit < inst.plans.size() && !carried ? inst.plans[e.unit].holdRemainder : 0;
      if (e.unit < inst.plans.size()) rec.outputs = inst.plans[e.unit].outputs;
      // A round that makes the output again drops what an earlier one held of it (the engine, before its placement).
      if (!rec.outputs.empty()) dropHolds(e.att, e.frame);
      if (carried && it->second.held) ++witness_.heldRecorded;
      if (e.unit < inst.units.size()) rec.producer = inst.units[e.unit].producer, rec.writes = inst.units[e.unit].writes;
      rec.stream = e.stream;
      for (const RangeNeed& n : planOf(core, e.att).ranges) {
        const auto rit = ranges.find(n.id);
        if (rit == ranges.end() || !(rit->second.published || rit->second.queued || rit->second.carrier)) {
          if (!failedRanges.contains({n.id, loadedTimes[n.id]})) violation = "resident: recorded with a range not there";
          continue;
        }
        rec.ranges.emplace_back(n.id, rit->second.gen);
        rit->second.read = cfg.noWaste;
      }
      for (const Generation& g : rec.writes) {
        Product& p = products[g];
        if (p.state == Product::State::Producing || p.state == Product::State::Complete) {
          violation = "single flight: a second producer bound a generation already produced";
          break;
        }
        p = Product{.bytes = p.bytes};
        p.state = Product::State::Producing;
      }
      if (e.unit < inst.plans.size()) rec.reads = unitReads(core, e.att, inst, e.unit);
      // S3: a reader in another instance binds a generation only once it is trusted (final and clean), or once its last
      // write is submitted and nothing can end or repeat it any more but a fault.
      for (const Generation& g : e.unit + 1 == inst.plans.size() ? inst.reads : rec.reads) {
        const auto k = std::ranges::find(inst.reads, g) - inst.reads.begin();
        if (std::size_t(k) >= inst.external.size() || !inst.external[std::size_t(k)]) continue;
        const auto pit = products.find(g);
        const bool there = pit != products.end() && pit->second.by;
        if (there && pit->second.state == Product::State::Complete && !pit->second.tainted && subs[pit->second.by - 1].final) continue;
        if (there && pit->second.early) {
          ++witness_.earlyReads;
          continue;
        }
        violation = "trust: a reader in another instance bound a generation before it was trusted";
        break;
      }
      if (e.unit + 1 == inst.plans.size()) {
        if (cfg.derivedLimit)
          for (const auto& kg : rec.reads)
            if (!products.contains(kg) || products.at(kg).state == Product::State::Empty)
              violation = "product: a retry read the generation its failed instantiation never produced";
        if (cfg.passOpen != WorldConfig::PassOpen::None)
          for (const auto& kg : rec.reads)
            if (!products.contains(kg) || products.at(kg).state != Product::State::Producing)
              violation = "product: reader kept the rejected instance's failed binding";
      }
      if (e.value != kNone) {
        rec.surface = std::int32_t(e.value);
        Surface& s = surfaces[rec.stream][e.value];
        if (s.state == Surface::State::Consumer) {
          violation = "surface: bound while its consumer holds it";
          break;
        }
        s.state = Surface::State::Bound;
        s.att = e.att;
        s.by = 0;
      }
      ++it->second.liveRecs;
      recs.push_back(rec);
      r.value = recs.size();
      post(r);
      break;
    }
    case Effect::Kind::Submit: {
      Event s;
      s.kind = Event::Kind::Submitted;
      s.req = e.req;
      bool allDead = true;
      for (const Effect::Entry& en : e.entries) allDead &= core.attemptDead(en.att);
      if (cfg.effectsReadMark && allDead) {
        s.refusal = Refusal::Skipped;
        post(s);
        break;
      }
      Sub sub;
      sub.serial = Serial(subs.size() + 1);
      std::vector<std::uint32_t> ri;
      for (const Effect::Entry& en : e.entries) {
        std::int64_t found = -1;
        for (std::uint32_t i = 0; i < recs.size(); ++i)
          if (recs[i].att == en.att && recs[i].unit == en.unit && recs[i].round == en.round) found = i;
        if (found < 0 || recs[found].state != Rec::State::Recording) {
          // A stopped recording: nothing counted, nothing submitted, no queued copy carried.
          if (!queuedCopies.empty()) ++witness_.refusedCarriers;
          s.refusal = Refusal::Skipped;
          post(s);
          return;
        }
        ri.push_back(std::uint32_t(found));
      }
      // The layer's order checks: a reader's product must have its last writing segment submitted (earlier here
      // counts), and must have been bound while Producing or Complete.
      std::set<std::pair<Key, std::uint64_t>> producedHere;
      for (std::uint32_t i : ri) {
        const Rec& r = recs[i];
        for (const auto& [key, gen] : r.reads) {
          auto pit = products.find({key, gen});
          const bool ok = pit != products.end() &&
                          (pit->second.state == Product::State::Complete ||
                           (pit->second.state == Product::State::Producing &&
                            (producedHere.count({key, gen}) || pit->second.by)));
          bool producerSubmitted = producedHere.count({key, gen}) > 0;
          for (const Rec& o : recs)
            if (std::ranges::count(o.writes, Generation{key, gen}) && o.submitted == o.segments) producerSubmitted = true;
          if (!ok || !producerSubmitted) {
            if (pit != products.end() && pit->second.state == Product::State::Failed && producerSubmitted) continue;
            ++errorCount;  // refused at submit, counted
            s.refusal = Refusal::Counted;
            s.text = "a reader of a product its producer has not submitted or that nothing produced";
            post(s);
            return;
          }
        }
        producedHere.insert(r.writes.begin(), r.writes.end());
      }
      std::set<AttemptId> atts;
      std::uint64_t masterWork = 0;
      std::set<Class> classes;
      for (std::uint32_t i : ri) {
        Rec& r = recs[i];
        classes.insert(jobPlan(core.jobOf(r.att)).spec.cls);
        if (jobPlan(core.jobOf(r.att)).spec.cls == Class::Master && insts.count(r.att) &&
            r.unit < insts[r.att].plans.size()) {
          sub.estimate += insts[r.att].plans[r.unit].estimate;
          sub.master = true;
          masterWork += insts[r.att].plans[r.unit].estimate;
        }
        for (std::uint32_t g = 0; g < r.segments; ++g) sub.segs.push_back(Seg{i, g});
        r.submitted = r.segments;
        r.state = Rec::State::Submitted;
        sub.atts.insert(r.att);
        sub.jobs.insert(core.jobOf(r.att));
        for (const Generation& g : r.writes) products[g].by = sub.serial;
        atts.insert(r.att);
      }
      if (atts.size() > 1) ++witness_.packs;
      creditBound(masterWork, false);  // against the backlog before it, queued debt included
      sub.copies = queuedCopies;
      for (Req c : queuedCopies) sub.estimate += copyEstimate(c);
      for (Req c : queuedCopies)
        for (auto& [id, rg] : ranges)
          if (rg.copy == c) {
            rg.queued = false;
            rg.carrier = sub.serial;
            ++witness_.debtCarriedByOther;
          }
      queuedCopies.clear();
      if (idlePending) {
        sub.errors += idlePending;  // the unscoped idle error rides it, not counted again
        for (Incident& inc : incidents)
          if (inc.idle && !inc.carried) {
            inc.carried = true;
            inc.owners = sub.jobs;
            inc.atts = sub.atts;
            inc.carrier = sub.serial;
            inc.ownersKnown = true;
          }
        // The submit step that carries a pending incident stops its jobs under their locks as it submits (S7: the
        // carrier's attempts are Affected from then); the core's stop when it processes Submitted follows.
        for (JobId j : sub.jobs) guards[j].stopped = true;
        idlePending = 0;
      }
      // S5, judged from the submission itself: under Takeover no master work is lent an edit's class, so a submission
      // that carries both classes granted master work while that edit was not yet submitted.
      if (classes.size() > 1 && cfg.core.editDependency == EditDependency::Takeover && violation.empty())
        violation = "class: one submission carries an edit's work and a master's";
      s.serial = sub.serial;
      s.value = errorCount;
      s.copies = sub.copies;
      subs.push_back(sub);
      post(s);
      break;
    }
    default: break;
  }
}

// The core has taken the event: what it has heard of a shot's units by now, and which products their readers may go
// ahead behind.
void World::goAhead(const Core& core, const Event& e) {
  const auto shot = [&](AttemptId att) -> auto& {
    const auto [job, stream, pos] = positionOf(core, att);
    const auto& starts = jobPlan(job).spec.streams.at(stream).starts;
    return held[{job, stream, std::uint32_t(std::ranges::upper_bound(starts, pos) - starts.begin())}];
  };
  const auto judged = [&](const Rec& r) {
    return insts.contains(r.att) && r.unit < insts[r.att].plans.size() && insts[r.att].plans[r.unit].judged;
  };
  if (e.kind == Event::Kind::SegmentDone || e.kind == Event::Kind::RecordingDone) {
    for (const Rec& r : recs) {
      if (r.att != e.att || r.unit != e.unit || r.round != e.round || r.state == Rec::State::Refused || r.writes.empty() || !judged(r)) continue;
      auto& [n, over] = shot(r.att);
      if (e.reject) n = 0, over = true;
      else if (e.kind == Event::Kind::RecordingDone && !r.failed) n = std::min(n + 1, over ? cfg.core.standsAfterOverflow : cfg.core.standsAfter);
    }
    return;
  }
  if (e.kind != Event::Kind::Submitted || !e.serial) return;
  const auto trusted = [&](const Product& p) {
    return p.state == Product::State::Complete && !p.tainted && p.by && subs[p.by - 1].final;
  };
  for (const Seg& sg : subs.at(e.serial - 1).segs) {
    const Rec& r = recs[sg.rec];
    if (sg.segment || r.writes.empty() || core.attemptDead(r.att)) continue;
    const auto& [n, over] = shot(r.att);
    const bool early = (!judged(r) || n >= (over ? cfg.core.standsAfterOverflow : cfg.core.standsAfter)) &&
                       std::ranges::all_of(r.reads, [&](const Generation& g) {
                         return products.contains(g) && (products.at(g).early || trusted(products.at(g)));
                       });
    if (early && std::ranges::any_of(r.reads, [&](const Generation& g) { return !trusted(products.at(g)); })) ++witness_.earlyOfEarly;
    for (const Generation& g : r.writes) products[g].early = early;
  }
}

void World::endPrepare(Core& core, const Effect& e) {
  Event p;
  p.kind = Event::Kind::Prepared;
  p.req = e.req;
  p.att = e.att;
  auto it = frames.find(e.frame);
  if (it == frames.end() || it->second.released) {
    violation = "lease: a frame was released while a prepare wrote its stream spans";
    return;
  }
  const JobId j = core.jobOf(e.att);
  std::uint32_t pos = 0;
  for (const auto& [k, att] : guards[j].current)
    if (att == e.att) pos = std::get<2>(k);
  const PositionPlan& pp = planOf(core, e.att);
  if (pp.refuseBeforeRecordOnce && !refusedPositions.count(pk(j, 0, pos)) && e.unit == 0) {
    refusedPositions.insert(pk(j, 0, pos));
    ++witness_.prepareRefusals;
    p.refusal = Refusal::BeforeRecord;
    p.text = "prepare short of its reservation";
  }
  post(p);
}

void World::execStream(Core& core, const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Commit: {
      Guard& g = guards[e.job];
      const Core::PositionKey p = pk(e.job, e.stream, e.pos);
      Event c;
      c.kind = Event::Kind::Committed;
      c.req = e.req;
      c.att = e.att;
      c.pos = e.pos;
      const Mutation m = cfg.core.mutation;
      // The commit check, under the job's lock: current and not cancelled; not stopped; the gate open.
      if (g.committed.count(p) ||
          (m != Mutation::CancelledCommits && (g.current[p] != e.att || g.cancelled.count(e.att)))) {
        c.commit = CommitResult::Stale;
        ++witness_.staleRefusals;
      } else if (g.stopped) {
        c.commit = CommitResult::Stopped;
        ++witness_.stopRefusals;
      } else if (m != Mutation::SkipGate && errorCount != attributed) {
        c.commit = CommitResult::Gate;
        c.value = errorCount;
        c.tag = core.processed();
        ++witness_.gateRefusals;
      } else {
        c.commit = CommitResult::Done;
        c.value = errorCount;  // the check's read of the count
        c.tag = core.processed();
        g.committed.insert(p);
        // ---- The invariants that judge a commit ----
        std::uint32_t done = 0;
        for (const Commit& k : commits) done += k.job == e.job && k.stream == e.stream;
        if (done != e.pos) violation = "order: position " + std::to_string(e.pos) + " committed after " + std::to_string(done);
        for (const Incident& inc : incidents) {
          if (inc.owners.count(e.job) && (!inc.idle || inc.ownersKnown))
            violation = "stop: a commit after an incident attributed to its job was counted";
          if (inc.idle && inc.carried && inc.atts.count(e.att))
            violation = "stop: an attempt carrying an idle incident committed";
        }
        if (errorCount != attributed) violation = "gate: a commit while an incident is unattributed";
        if (g.cancelled.count(e.att) || g.current[p] != e.att) violation = "stale: a cancelled or superseded attempt committed";
        if (holdsDiscarded.count(e.att)) violation = "stale: an attempt whose output was discarded committed";
        const Inst& inst = insts[e.att];
        for (const auto& [key, gen] : inst.reads) {
          if (evictedTrusted.contains({key, gen})) continue;
          auto pit = products.find({key, gen});
          if (pit == products.end() || pit->second.state != Product::State::Complete || pit->second.tainted ||
              !pit->second.by || !subs[pit->second.by - 1].final)
            violation = "trust: a commit read a product that was not trusted";
        }
        const std::uint32_t round = roundsOf[e.att];
        for (const Rec& r : recs) {
          if (r.att != e.att || r.round != round) continue;
          for (const auto& at : r.ranges) {
            const auto now = ranges.find(at.first);
            if (failedRanges.contains(at) || (now != ranges.end() && now->second.gen == at.second &&
                 (!now->second.published || (now->second.carrier && !final_() && !now->second.counted))))
              violation = "trust: a commit read a range that was not trusted";
          }
          for (const Sub& s : subs)
            for (const Seg& sg : s.segs) {
              if (&recs[sg.rec] != &r) continue;
              // With keep_clean_pack_segments, a rejection elsewhere in its pack leaves its own clean segments kept.
              const bool keptClean = cfg.core.keepCleanPackSegments && s.final && !s.errors && !r.failed;
              if (!keptClean && (!s.final || s.outcome != Outcome::Completed || s.errors))
                violation = "clean: a commit from a submission that did not end clean";
            }
        }
        // A retry rests on what its earlier rounds' submissions left on its frame.
        for (const Sub& s : subs)
          if (!endedForRetry(s, e.att) &&
              std::ranges::any_of(s.segs, [&](const Seg& sg) { return recs[sg.rec].att == e.att && recs[sg.rec].round < round; }))
            violation = "clean: a commit from a retry whose earlier round shared a submission that something else ended";
        {
          // Positive evidence of the output: the attempt's latest frame recording (whatever round made it), every
          // segment submitted, each in a submission that ended final and clean.
          const Rec* out = nullptr;
          for (const Rec& r : recs)
            if (r.att == e.att && !r.producer && r.state != Rec::State::Refused && r.state != Rec::State::Dropped &&
                (!out || r.round >= out->round))
              out = &r;
          bool ok = out && out->submitted == out->segments && !out->overflow && !out->failed;
          std::uint32_t seen = 0;
          for (const Sub& s : subs)
            for (const Seg& sg : s.segs)
              if (out && &recs[sg.rec] == out) {
                ++seen;
                const bool keptClean = cfg.core.keepCleanPackSegments && s.final && !s.errors && !out->failed;
                ok &= keptClean || (s.final && s.outcome == Outcome::Completed && !s.errors);
              }
          if (!ok || !out || seen != out->segments)
            violation = "clean: a commit whose output recording was not submitted and completed clean";
        }
        if (e.value != kNone) {
          Surface& s = surfaces[e.stream][e.value];
          if (s.state != Surface::State::Finished || s.att != e.att || !s.by || !subs[s.by - 1].final ||
              subs[s.by - 1].outcome != Outcome::Completed)
            violation = "surface: given before its serial completed clean";
          s.state = Surface::State::Consumer;
        }
        // The core's step had cancelled it, or stopped its job, and the guard write was still queued: the check came
        // first, and won.
        for (const Effect& q : sched) {
          if (q.kind == Effect::Kind::Guard && q.flag && q.att == e.att) ++witness_.cancelledButCommitted;
          if (q.kind == Effect::Kind::Stop && q.job == e.job) ++witness_.stoppedButCommitted;
        }
        commits.push_back(Commit{e.job, e.stream, e.pos, e.att, steps});
        ++witness_.commits;
        if (!planOf(e).frame.outputs.empty() && !keepsOutput(e.att))
          violation = "output: a commit with no readback hold of its output";
      }
      post(c);
      if (c.commit == CommitResult::Done && keepsOutput(e.att)) {
        // The sink's I/O, then the holds' drop and its answer: the stream's next act, after any other thread's.
        for (auto& [key, h] : outHolds) h.inIo |= key.first == e.att;
        Effect io = e;
        io.kind = Effect::Kind::DiscardHold;
        io.flag = true;
        streamQ[e.stream].insert(streamQ[e.stream].begin(), io);
        break;
      }
      if (c.commit == CommitResult::Done) {
        Event d;
        d.kind = Event::Kind::Delivered;
        d.att = e.att;
        d.req = e.req;
        post(d);
      }
      break;
    }
    case Effect::Kind::DiscardHold: {
      if (!e.flag) {
        holdsDiscarded.insert(e.att);
        if (keepsOutput(e.att)) ++witness_.holdsDiscarded;
        dropHolds(e.att);
        break;
      }
      dropHolds(e.att);  // the end of a commit's I/O (above)
      Event d;
      d.kind = Event::Kind::Delivered;
      d.att = e.att;
      d.req = e.req;
      post(d);
      break;
    }
    case Effect::Kind::Drain: {
      std::uint32_t si = 0;
      Consumer consumer = Consumer::Eager;
      for (const JobPlan& jp : cfg.jobs) {
        if (si == e.stream) consumer = jp.consumer;
        si += std::uint32_t(jp.spec.streams.size());
      }
      ++witness_.drains;
      Event d;
      d.kind = Event::Kind::DrainAnswer;
      d.req = e.req;
      if (consumer != Consumer::Never) {
        for (std::uint32_t k = 0; k < surfaces[e.stream].size(); ++k)
          if (surfaces[e.stream][k].state == Surface::State::Consumer) {
            surfaces[e.stream][k] = Surface{};
            Event r;
            r.kind = Event::Kind::SurfaceReleased;
            r.stream = e.stream;
            r.value = k;
            post(r);
            d.flag = true;
          }
      } else {
        ++witness_.drainFailures;
      }
      post(d);
      break;
    }
    case Effect::Kind::Finish: {
      Event f;
      f.kind = Event::Kind::Finished;
      f.stream = e.stream;
      post(f);
      break;
    }
    default: break;
  }
}

void World::deliver(Core& core) {
  (void)core;
  for (Sub& s : subs) {
    if (s.final) continue;
    if (s.hooks) return;
    Outcome worst = Outcome::Completed;
    bool subErrorsSent = false;
    std::set<std::uint32_t> firstOf;
    for (const Seg& sg : s.segs) {
      Rec& r = recs[sg.rec];
      Event d;
      d.kind = Event::Kind::SegmentDone;
      d.att = r.att;
      d.unit = r.unit;
      d.round = r.round;
      d.serial = s.serial;
      Outcome o = Outcome::Completed;
      if (s.errors) o = Outcome::Failed;
      if (!firstOf.count(sg.rec)) {
        firstOf.insert(sg.rec);
        if (r.pendingErrors) {
          d.errors += r.pendingErrors;
          r.pendingErrors = 0;
          o = Outcome::Failed;
        }
      }
      if (s.errors && !subErrorsSent) {
        d.errors += s.errors;
        subErrorsSent = true;
      }
      if (r.failed && o == Outcome::Completed) o = Outcome::Invalidated;
      bool dependencyStopped = false;
      if (o == Outcome::Completed && sg.segment >= r.readsFrom)
        for (const auto& [key, gen] : r.reads) {
          auto pit = products.find({key, gen});
          if (pit == products.end() || pit->second.state == Product::State::Failed) {
            o = Outcome::Invalidated;
            dependencyStopped = true;
            ++witness_.dependencyStopped;
          }
        }
      // The layer does this only while the reader has a segment unsubmitted; the model does it at every dependency stop
      // (a superset: in these worlds a reader's segments are all submitted before its dependency's verdict).
      if (dependencyStopped && cfg.dependencyStopFails) {
        o = Outcome::Failed;  // its zero incidents are the only sign it was its dependency's stop
        ++witness_.dependencyStopFailed;
      }
      const bool last = sg.segment + 1 == r.segments;
      if (sg.segment == 0 && !last && r.holdChunk && !s.errors)
        if (auto fit = frames.find(r.frame); fit != frames.end()) {
          fit->second.held = std::max(fit->second.held, r.holdChunk);
          if (r.holdRemainder && !fit->second.toppedUp) {
            // holdReadback tops up a larger lent readback chunk: the frame's reserved() and its budget both rise.
            fit->second.toppedUp = true;
            fit->second.bytes += r.holdRemainder;
            frameUsed += r.holdRemainder;
            ++witness_.silentCharges;
          }
        }
      if (auto fit = frames.find(r.frame); fit != frames.end()) {
        d.frame = r.frame;
        if (o == Outcome::Completed && last && !r.overflow && !fit->second.released && !r.outputs.empty())
          if (!holdOutputs(r, fit->second)) {
            d.holdRefused = true;
            d.text = "position " + std::to_string(std::get<2>(fit->second.position)) + ": a hold (ReadsInHook)";
          }
        d.reserved = fit->second.bytes;  // the engine's re-read at the completion
      }
      if (o == Outcome::Completed && sg.segment == r.overflowAt && r.overflow) {
        d.retry = true;
        d.demand = r.demand;
        if (!r.writes.empty()) {
          d.reject = true;
          s.rejected = true;
          s.rejectedBy.insert(r.att);
          ++witness_.retries;
        }
      }
      if (o != Outcome::Completed || d.reject) r.failed = true;
      d.outcome = o;
      if (o > worst) worst = o;
      for (const Generation& g : r.writes) {
        Product& p = products[g];
        if (last) {
          p.state = o == Outcome::Completed && !d.reject ? Product::State::Complete : Product::State::Failed;
          p.by = s.serial;
        } else if (o != Outcome::Completed) {
          p.state = Product::State::Failed;
        }
      }
      if (r.surface >= 0 && last) {
        Surface& sf = surfaces[r.stream][r.surface];
        if (sf.state == Surface::State::Bound && sf.att == r.att) {
          sf.state = Surface::State::Finished;
          sf.by = s.serial;
        }
      }
      if (d.retry) ++witness_.retries;
      if (core.attemptDead(r.att)) ++witness_.lateVerdicts;
      post(d);
      ++r.delivered;
      const bool allSubmitted = r.state == Rec::State::Submitted;
      if (r.delivered == r.submitted && (allSubmitted || r.state == Rec::State::Dropped) && !r.doneSent) {
        r.doneSent = true;
        r.state = Rec::State::Done;
        Event done;
        done.kind = Event::Kind::RecordingDone;
        done.att = r.att;
        done.unit = r.unit;
        done.round = r.round;
        done.outcome = r.failed ? Outcome::Failed : Outcome::Completed;
        post(done);
        auto fit = frames.find(r.frame);
        if (fit != frames.end() && fit->second.liveRecs && --fit->second.liveRecs == 0 && fit->second.released)
          finishFrame(r.frame);
      }
    }
    if (s.rejected && worst == Outcome::Completed) worst = Outcome::Failed;
    if (s.rejected) ++witness_.packRejections;
    if (s.rejected) {
      std::set<std::uint32_t> rs;
      for (const Seg& sg : s.segs) rs.insert(sg.rec);
      if (rs.size() > 1) ++witness_.sharedRejections;  // a rejection beside another recording's segments
    }
    s.outcome = worst;
    s.hooks = true;
    return;
  }
}

// Clean, or ended by nothing but the attempt's own rejection, which its retry answers.
bool World::endedForRetry(const Sub& s, AttemptId att) const {
  return s.final && !s.errors &&
         (s.outcome == Outcome::Completed || cfg.core.keepCleanPackSegments || s.rejectedBy == std::set<AttemptId>{att});
}

// An attempt the core has just ended as lost: red where its last round's submissions and everything it read are good.
void World::lostCheck(const Core& core, AttemptId att) {
  if (!insts.contains(att)) return;  // it drew nothing yet
  const Inst& inst = insts.at(att);
  const std::uint32_t round = roundsOf.at(att);
  std::set<std::uint32_t> done;
  for (const Rec& r : recs) {
    if (r.att != att || r.round != round || r.state == Rec::State::Refused) continue;
    if (r.state != Rec::State::Done || r.failed || r.submitted != r.segments) return;
    for (const auto& at : r.ranges)
      if (failedRanges.contains(at)) return;
    done.insert(r.unit);
  }
  if (done.empty() || done.size() != inst.plans.size()) return;  // not all of it ran
  for (const Sub& s : subs)
    for (const Seg& sg : s.segs) {
      const Rec& r = recs[sg.rec];
      if (r.att == att && (!endedForRetry(s, att) || (r.round == round && s.outcome != Outcome::Completed))) return;
    }
  for (std::size_t k = 0; k < inst.reads.size(); ++k) {
    const auto p = products.find(inst.reads[k]);
    if (p == products.end() || p->second.state != Product::State::Complete || p->second.tainted || !p->second.by ||
        !subs[p->second.by - 1].final)
      return;
    if (!inst.external[k]) continue;  // its own: its claim went with the attempt
    const auto c = core.claims().find(inst.reads[k].first);
    if (c == core.claims().end() || c->second.gen != inst.reads[k].second || c->second.state != ClaimState::Trusted) return;
  }
  violation = "lost: attempt " + std::to_string(att) + " is judged to have lost a source, and all it submitted and read is good";
}

bool World::drawnClean(AttemptId att) const {
  const auto inst = insts.find(att);
  if (inst == insts.end()) return false;
  std::set<std::uint32_t> done;
  for (std::uint32_t i = 0; i < recs.size(); ++i) {
    const Rec& r = recs[i];
    if (r.att != att || r.round != roundsOf.at(att) || r.state == Rec::State::Refused) continue;
    if (r.state != Rec::State::Done || r.failed || r.overflow || r.submitted != r.segments) return false;
    for (const Sub& s : subs)
      if (std::ranges::any_of(s.segs, [&](const Seg& g) { return g.rec == i; }) && (!s.final || s.outcome != Outcome::Completed)) return false;
    done.insert(r.unit);
  }
  return done.size() == inst->second.plans.size();
}

void World::startStep(const Core& core, const std::vector<Effect>& out) {
  std::uint32_t stream = 0;
  for (const JobPlan& j : cfg.jobs) {
    std::vector<std::uint32_t> starts = j.spec.streams[0].starts;
    starts.insert(starts.end(), j.laterStarts.begin(), j.laterStarts.end());
    for (std::uint32_t s = 0; s < j.spec.streams.size(); ++s, ++stream) {
      if (starts.empty() || j.spec.streams[s].makesFor || core.jobDone(j.spec.id) || core.failure(j.spec.id) != Failure::None) continue;
      const std::uint32_t most = core.positions(j.spec.id, s);  // none before the job has come
      const auto current = [&](std::uint32_t p) { return p < most ? core.current(j.spec.id, s, p) : 0; };
      for (std::size_t i = 0; i < starts.size() && starts[i] < most; ++i) {
        const std::uint32_t start = starts[i];
        if (startsShown.contains({stream, start})) continue;
        const std::uint32_t end = i + 1 < starts.size() ? starts[i + 1] : ~0u;
        const AttemptId now = current(start);
        AttemptId& before = startOf[{stream, start}];
        if (drawnClean(before) || drawnClean(now)) {
          startsShown.insert({stream, start});
          startOf.erase({stream, start});
          continue;
        }
        const bool waits = std::ranges::any_of(described, [&](const auto& k) {
          return std::get<0>(k) == j.spec.id && std::get<1>(k) == s && std::get<2>(k) > start && std::get<2>(k) < end;
        });
        witness_.behindStarts += waits;
        witness_.startsLost += waits && before && before != now;
        before = now;
        const auto older = [&] {  // recorded, and not submitted
          std::uint32_t n = 0;
          for (std::uint32_t p = 0; p < start; ++p) n += current(p) && core.phase(current(p)) == Phase::Recorded;
          return n;
        };
        const bool recorded = core.phase(now) == Phase::Recorded;
        witness_.startsRefused += recorded && older();
        for (const Effect& x : out) {
          if (const Core::PositionKey of = x.kind == Effect::Kind::Instantiate ? frameOf(core, positionOf(core, x.att)) : Core::PositionKey{};
              x.kind == Effect::Kind::Instantiate && of == pk(j.spec.id, s, std::get<2>(of)) && std::get<2>(of) > start && std::get<2>(of) < end)
            violation = "start: position " + std::to_string(x.pos) + " is made before the frame at " + std::to_string(start) + ", which begins its shot, is clean";
          if (x.kind != Effect::Kind::Submit) continue;
          for (const Effect::Entry& g : x.entries) {
            const Core::PositionKey of = frameOf(core, positionOf(core, g.att));
            if (recorded && g.att != core.winnerAttempt() && jobPlan(std::get<0>(of)).spec.cls == j.spec.cls && of != pk(j.spec.id, s, start) &&
                !(std::get<0>(of) == j.spec.id && std::ranges::find(starts, std::get<2>(of)) != starts.end()))
              violation = "start: position " + std::to_string(std::get<2>(of)) + " is submitted before the frame at " + std::to_string(start) + ", which begins a shot and is recorded";
            if (of == pk(j.spec.id, s, start)) witness_.startsAhead += older();
          }
        }
        // While it waits for credit the GPU has work: the backlog, and more than the submissions that may be ahead of it.
        const Ledger& l = core.ledger();
        if (recorded && !l.editWaiting && !core.loadPaused() && violation.empty() &&
            (!l.backlog || (cfg.core.mastersAhead && editsLive.empty() && !quiet && l.submissions() <= cfg.core.mastersAhead)))
          violation = "start: the frame at " + std::to_string(start) + ", which begins a shot, waits for credit with no more than " +
                      std::to_string(l.submissions()) + " submissions ahead of it";
      }
    }
  }
}

void World::finalize(Core& core) {
  (void)core;
  for (Sub& s : subs) {
    if (s.final) continue;
    if (!s.hooks && !s.segs.empty()) return;
    s.hooks = true;
    if (s.errors) s.outcome = Outcome::Failed;
    s.final = true;
    // Truth: what it produced is clean only if it ended clean (the layer rolls nothing back). With
    // keep_clean_pack_segments, N2's written guarantee: in a packed submission with no counted incident, a recording whose
    // segment is Completed is final and its products Complete; only the rejected recording's products are not.
    for (auto& [k, p] : products)
      if (p.by == s.serial &&
          (s.errors || p.state != Product::State::Complete ||
           (s.outcome != Outcome::Completed && !cfg.core.keepCleanPackSegments)))
        p.tainted = true;
    for (auto& [id, r] : ranges) {
      if (r.carrier != s.serial) continue;
      if (cfg.deviceLimit && r.staging) {
        moved(Device);
        memoryReturned();
      }
      residentUsed -= r.staging;
      r.staging = 0;
      r.staged = false;
      if (!s.errors) {  // the layer's rule: by the errors counted, never by a rejection
        r.published = true;
      } else {
        r.failed = true;
        failedRanges.insert({id, r.gen});
      }
    }
    residentReturned();
    Event f;
    f.kind = Event::Kind::SerialFinal;
    f.serial = s.serial;
    f.outcome = s.outcome;
    f.errors = s.errors;
    post(f);
    fireMarks();
    if (final_() && cfg.doneFaults) doneWindow = s.serial;
    return;
  }
}

void World::apply(Core& core, const Action& a) {
  const RecordsBefore before = recordsBefore(core);
  std::optional<std::uint64_t> eventNs;  // a core step's event time: the record's clock
  ++steps;
  lastCoreStep = a.kind == Action::Kind::CoreStep;
  doneWindow = 0;  // a submission's onDone is the moment right after its outcome
  std::vector<Effect> out;
  switch (a.kind) {
    case Action::Kind::CoreStep: {
      Event e = events.front();
      events.pop_front();
      eventNs = e.ns;
      const bool deadBefore = core.attemptDead(e.att);
      const bool committedBefore = core.phase(e.att) == Phase::Committed;
      const JobId jobBefore = e.att ? core.jobOf(e.att) : 0;
      const bool stoppedBefore = jobBefore && core.failure(jobBefore) != Failure::None;
      // The engine reads Frame::reserved() when the scheduler takes the event (readCharge), not when it was posted: a
      // growth granted in between is in the read.
      if (e.frame && (e.reserved || e.kind == Event::Kind::GrowAnswer || e.kind == Event::Kind::GrowDone)) {
        auto fit = frames.find(e.frame);
        e.reserved = fit != frames.end() ? fit->second.bytes : 0;
      }
      // Test a terminal decision against the world immediately BEFORE it retires
      // the job, not against the sampled Outstanding or the resulting cleanup.
      if (!deadBefore) observeWait(core, e);
      std::string badEnd;
      JobId judged = 0;
      bool returnLeft = false;  // ... though another's return could still serve it
      std::optional<std::pair<Core::PositionKey, AttemptId>> quiet;  // its Device refusal stood through a dry reclaim
      if (!tickets.empty() && (e.kind == Event::Kind::Reclaimed || e.kind == Event::Kind::Instantiated)) {
        if (e.kind == Event::Kind::Reclaimed && !e.flag && e.room && !e.room->outstanding())
          for (const auto& [req, t] : tickets)
            if (t.att == core.winnerAttempt() && deviceTicket(t)) {
              quiet.emplace(std::get<1>(t.key), t.att);
              returnLeft = enabled(core, t, true);
            }
        for (const auto& [req, t] : tickets) {
          if (e.kind == Event::Kind::Instantiated ? req != e.req : t.att != core.winnerAttempt()) continue;
          judged = core.jobOf(t.att);
          badEnd = finalError(core, t);
          if (badEnd.empty()) break;  // any one actual impossible need proves the numeric case
        }
      }
      // S4 on the device: the attempts that wait on a Device ticket, or whose ticket's retry is out, and who can
      // lose to one of them that is the winner.
      std::set<AttemptId> onDevice{turnDevice ? turnOf : 0};
      for (const auto* m : {&tickets, &retryTurns})
        for (const auto& [q, t] : *m)
          if (deviceTicket(t)) onDevice.insert(t.att);
      onDevice.erase(0);
      std::vector<AttemptId> rivals;
      if (!onDevice.empty() && !holdOff(cfg.core.mutation))
        for (const auto& [id, r] : core.attemptRecords())
          if (!core.attemptDead(id)) rivals.push_back(id);
      const auto headBefore = winnerPosition(core);
      const AttemptId winnerBefore = core.winnerAttempt();
      const bool inPlacement = core.deviceTurn(), inTurn = core.productTurn();
      const std::uint64_t taken = counters(core).editTakeovers, parks = counters(core).parkUnwinds;
      const std::uint64_t slept = counters(core).othersWaits;
      bool candidateBefore = false;  // a candidate that has not lost to the winner
      if (waitingForRetryAnswer && !holdOff(cfg.core.mutation))
        for (const auto& [id, r] : core.attemptRecords())
          candidateBefore |= id != winnerBefore && !core.attemptDead(id) && core.phase(id) == Phase::Candidate &&
                             !lostOut.contains(pk(r.job, r.stream, r.pos));
      std::vector<AttemptId> atFinal;
      for (const auto& [key, h] : outHolds)
        if (core.phase(key.first) == Phase::Final && core.holdCharged(key.first)) atFinal.push_back(key.first);
      // S4: a free on its way back buys the winner's ticket one more try before anybody is revoked for it.
      bool freeComes = false;
      if (e.kind == Event::Kind::Reclaimed && !e.flag && e.room && e.room->pendingFrees)
        for (const auto& [q, t] : tickets)
          if (deviceTicket(t) && t.att == winnerBefore) freeComes = triedBesideFree.insert(q).second;
      // As sure to come: the frame of a dead attempt, though an effect on it has still to return its lease first.
      const bool frameComes = std::ranges::any_of(frames, [&](const auto& f) { return !f.second.released && core.attemptDead(f.second.att); });
      const std::uint64_t revokedBefore = counters(core).revocations, fallbacksBefore = counters(core).poolFallbacks;
      AttemptId served = 0;  // its room was there before this answer that nothing was freed
      if (const auto b = besideRoom.find(e.req); e.kind == Event::Kind::Reclaimed && b != besideRoom.end()) {
        if (!core.attemptDead(b->second)) served = b->second;
        besideRoom.erase(b);
      }
      core.step(e, out);
      if (served && core.attemptDead(served))
        violation = "room: the winner begins again for want of room that had come";
      if (freeComes && counters(core).revocations != revokedBefore)
        violation = "return: a position was revoked for memory that a free on its way back may give";
      if (frameComes && counters(core).poolFallbacks != fallbacksBefore)
        violation = "return: the pool fallback revoked positions while a dead attempt's frame was on its way back";
      // S4: a later frame leaves the room that one still being made ahead of it is known to need.
      // What a frame already released holds comes back by itself, so it counts as free. A charge that grew at a bind
      // counts from where the core reads it.
      std::uint64_t inUse = frameUsed;
      for (const auto& [id, f] : frames)
        if (f.released) inUse -= f.bytes;
      inUse = std::min(inUse, core.heldBytes());
      for (const Effect& x : out) {
        if (!cfg.core.leaveRoomAhead) break;
        if (x.kind != Effect::Kind::Admit || x.att == core.winnerAttempt() || !core.lastRound(x.att)) continue;
        const Core::PositionKey asks = positionOf(core, x.att);
        // What frames use in turn is taken in the order they ask: of a chunk that serves, only what it isn't charged yet.
        const auto shareOf = [&](AttemptId att, std::uint32_t unit) {
          const auto it = insts.find(att);
          return it != insts.end() && unit < it->second.plans.size() ? it->second.plans[unit].share : 0;
        };
        std::uint64_t ahead = 0, need = inUse, stands = sharedBytes, charged = chunkCharge(sharedChunk, false);
        const auto takes = [&](std::uint64_t bytes, std::uint64_t s) {
          need += bytes - s;
          if (s > stands) stands = s, charged = 0;
          need += s - std::min(s, charged), charged = std::max(charged, s);
        };
        for (const Effect& y : out) {
          if (y.req == x.req) break;
          if (y.kind == Effect::Kind::Admit && y.mayOutgrow && positionOf(core, y.att) < asks && std::get<0>(positionOf(core, y.att)) == std::get<0>(asks) &&
              std::get<1>(positionOf(core, y.att)) == std::get<1>(asks))
            ahead += y.value, takes(y.value, shareOf(y.att, y.unit));
        }
        const ShareAsk own{shareOf(x.att, x.unit), x.noLoan, x.att};
        if (const std::uint64_t c = joins(own); c && c != sharedChunk) need += added(x.value, own, false);  // its other unit's
        else takes(x.value, own.share);
        for (const auto& [o, r] : core.attemptRecords()) {
          const Core::PositionKey at = pk(r.job, r.stream, r.pos);
          if (makesAhead(at) || makesAhead(asks)) continue;
          if (std::get<0>(at) != std::get<0>(asks) || std::get<1>(at) != std::get<1>(asks) || !(at < asks) || core.attemptDead(o) ||
              core.phase(o) != Phase::Instantiating || std::ranges::any_of(tickets, [&](const auto& t) { return t.second.att == o; }) ||
              std::ranges::any_of(frames, [&](const auto& f) { return f.second.att == o && !f.second.released; }))
            continue;
          const UnitPlan& plan = positionPlan(r.job, r.stream, r.pos).frame;  // at most what the core foresees, its share apart
          const std::uint64_t s = std::min(plan.share, core.lastRoundShare(o)), bytes = s + std::min(plan.bytes - plan.share, core.lastRound(o) - core.lastRoundShare(o));
          ahead += bytes, takes(bytes, s);
        }
        if (ahead && need > cfg.core.frameLimit)
          violation = "turn: a later frame asks for the memory that one still being made ahead of it needs";
      }
      if (e.kind == Event::Kind::Described) described.insert(core.keyOf(e.stream, e.pos));
      goAhead(core, e);
      // Trust runs along the chain: none is given to what was made from a product not trusted yet.
      for (const Effect& x : out)
        if (x.kind == Effect::Kind::MarkTrust && !x.range)
          for (const Rec& r : recs)
            if (r.att == x.att && r.unit == x.unit && r.round == x.round)
              for (const Generation& g : r.reads)
                if (const auto c = core.claims().find(g.first); c == core.claims().end() || c->second.gen != g.second ||
                                                                (c->second.producer != x.att && c->second.state != ClaimState::Trusted))
                  violation = "trust: a product's trust was asked for ahead of what it was made from";
      loadChecks(core, out);
      if (e.kind == Event::Kind::SerialFinal && violation.empty())  // a count that moved withholds trust from good work too
        for (const Effect& x : out) {
          if (x.kind != Effect::Kind::Guard || !x.flag) continue;
          const AttemptRecord& r = core.attemptRecords().at(x.att);
          if (r.cause == Cause::LostSource) lostCheck(core, x.att);
          if (r.cause == Cause::PackRejection && std::ranges::none_of(subs, [&](const Sub& s) { return s.rejected && s.atts.contains(x.att); }))
            violation = "lost: attempt " + std::to_string(x.att) + " was rejected in no submission, and is taken for one that was";
          if (r.cause == Cause::PackRejection &&
              std::ranges::any_of(recs, [&](const Rec& c) { return c.att == x.att && c.overflow; }))
            untaught.insert(positionOf(core, x.att));
        }
      for (AttemptId att : atFinal) witness_.revokedAtFinal += core.attemptRecords().at(att).cause == Cause::Revoked;
      // The core counts a kept hold's chunks at what the layer keeps charged for them, each once, from its frame's
      // Released on (the mutant that leaves them out is caught by what it costs).
      if (((e.kind == Event::Kind::Released && e.value) || e.kind == Event::Kind::HoldReleased) &&
          cfg.core.mutation != Mutation::HoldUncounted && violation.empty()) {
        // Of the frames whose Released it has handled, and whose holds' drop it has not.
        const auto handled = [&](FrameId f) {
          return std::ranges::none_of(events, [&](const Event& q) { return q.kind == Event::Kind::Released && q.frame == f; });
        };
        std::uint64_t kept = 0;
        for (const auto& [key, h] : outHolds)
          if (key.first == e.att && h.announced && handled(key.second)) kept += h.charge();
        for (const Event& q : events)
          if (q.kind == Event::Kind::HoldReleased && q.att == e.att && handled(q.frame)) kept += q.value;
        if (core.holdCharged(e.att) != kept)
          violation = "charge: the core counts the holds attempt " + std::to_string(e.att) + " keeps at " +
                      std::to_string(core.holdCharged(e.att)) + ", and the layer charges " + std::to_string(kept);
      }
      if (quiet && core.attemptDead(quiet->second)) {  // judged: it asks afresh
        quietAt.insert(*quiet);
        if (returnLeft && violation.empty())
          violation = "return: false Device judgement: an independent return remains";
      }
      for (Req q : e.detached) {
        tickets.erase(q);
        asked.erase(q);
        refusedBytes.erase(q);
      }
      if (e.kind == Event::Kind::Room) {
        asked.erase(e.req);
        refusedBytes.erase(e.req);
        deviceProducts.erase(e.req);
      }
      if (judged && !badEnd.empty() && core.failure(judged) == Failure::Impossible && violation.empty())
        violation = badEnd;
      if (!tickets.empty() || !retryTurns.empty() || turnOf) retryTurn(core, e, out);
      if (inTurn && e.kind == Event::Kind::AddJob && winnerPosition(core) != headBefore)
        ++(turnDevice ? witness_.leadPassedInDeviceCreation : witness_.leadPassedInCreation);
      if (inPlacement && e.kind == Event::Kind::AddJob && winnerPosition(core) != headBefore)
        ++(turnFrame ? witness_.leadPassedInPlacement : witness_.leadPassedInAdmission);
      if (turnOf && (core.attemptDead(turnOf) || turnOf != core.winnerAttempt())) endTurn();
      // A creation the derived root refused keeps its room from the step the core learns of it: whatever a walk makes,
      // that budget has too little for both.
      if (!turnOf)
        for (const auto& [q, t] : tickets)
          if (t.att == core.winnerAttempt() && t.generation && !deviceTicket(t) &&
              std::ranges::none_of(events, [&](const Event& o) { return o.req == q; }))
            beginTurn(t);
      // The winner of this step's pump: the one before it, whatever became of its attempt, or the one that took its
      // place, whose wait stands from before. What another edit took over in this step it lost to that edit.
      const auto head = winnerPosition(core);
      const AttemptId placing = head == headBefore ? winnerBefore : core.winnerAttempt();
      if (!onDevice.contains(placing) || counters(core).editTakeovers != taken) rivals.clear();
      std::erase(rivals, placing);
      for (AttemptId id : rivals) {
        const AttemptRecord& r = core.attemptRecords().at(id);
        const bool refused = e.kind == Event::Kind::Recorded && e.att == id && e.refusal != Refusal::None &&
                             (r.cause == Cause::BindRefused || r.cause == Cause::HolderEnds);
        const bool revoked = r.cause == Cause::Revoked && !(e.kind == Event::Kind::Revoke && e.att == id);
        const bool parked = r.cause == Cause::OverflowGrowth && counters(core).parkUnwinds != parks;
        // Gone with its stream's head, which waits for what other programs hold: it lost to nobody.
        if (counters(core).othersWaits != slept && headBefore && r.job == std::get<0>(*headBefore) &&
            std::get<1>(frameOf(core, pk(r.job, r.stream, r.pos))) == std::get<1>(*headBefore))
          continue;
        if (!core.attemptDead(id) || !(refused || revoked || parked)) continue;
        if (lostTo != head) lostOut.clear();
        lostTo = head;
        lostOut.insert(pk(r.job, r.stream, r.pos));
        ++(refused ? witness_.heldAtBind : parked ? witness_.heldParked : witness_.heldRevoked);
        if (cfg.countRevocations && revoked) {
          auto& by = revokedFor[pk(r.job, r.stream, r.pos)];
          if (by.contains(core.jobOf(placing))) ++witness_.revokedAgain;
          by.insert(core.jobOf(placing));
          witness_.mostRevocations = std::max<std::uint64_t>(witness_.mostRevocations, by.size());
        }
      }
      settleLost(core);
      for (const Effect& x : out)
        if (x.kind == Effect::Kind::Instantiate && violation.empty() && lostOut.contains(pk(x.job, x.stream, x.pos)))
          violation = "hold: attempt " + std::to_string(x.att) +
                      " starts a walk before the winner its position lost to on the device is served";
      if (!tickets.empty()) {
        if (e.kind == Event::Kind::Room || e.kind == Event::Kind::GrowDone) tickets.erase(e.req);
        std::erase_if(tickets, [&](const auto& v) { return core.attemptDead(v.second.att); });
      }
      if (cfg.revokes || cfg.cancels || cfg.jobCancels) {
        // Eligibility can go straight to Committing in this step. Commit and discard need the
        // output, never the source instance. Even a re-armed commit cannot record on it again.
        for (const auto& [id, inst] : insts) {
          const Phase p = core.phase(id);
          if (p >= Phase::Eligible && p <= Phase::Committed) retiredInstances.insert(id);
          if (!retiredInstances.contains(id)) continue;
          if (p < Phase::Eligible) violation = "retired instance: its attempt returned to frame work";
          const auto& old = core.attemptRecords().at(id);
          if (core.failure(old.job) != Failure::None && core.attemptDead(id)) ++witness_.stoppedPastReader;
          for (const Effect& x : out) {
            if (x.att == id && (x.kind == Effect::Kind::Instantiate || x.kind == Effect::Kind::Retry ||
                               x.kind == Effect::Kind::Prepare || x.kind == Effect::Kind::Record ||
                               x.kind == Effect::Kind::Drop))
              violation = "retired instance: an effect uses a finished reader";
            if (x.kind != Effect::Kind::Instantiate || x.att == id || !x.flag) continue;
            const auto& fresh = core.attemptRecords().at(x.att);
            if (fresh.job != old.job || fresh.stream != old.stream || fresh.pos != old.pos) continue;
            if (old.cause == Cause::Revoked) ++witness_.freshAfterRevoke;
            if (old.cause == Cause::Cancelled) ++witness_.freshAfterCancel;
          }
        }
      }
      if (cfg.freeStream && e.kind == Event::Kind::Reclaimed && e.room) {
        // The unrelated free just sampled finishes. Its successor is already pending (a
        // continuous stream), whether recovery happened to call the ticket first or not.
        ++witness_.foreignReturns;
        memoryReturned();
      }
      if (cfg.checkReplayOrder) {
        // The replay world has one stream. A later failed replay does not erase the older waiter's age.
        const auto key = [&](AttemptId id) {
          const auto& r = core.attemptRecords().at(id);
          return pk(r.job, r.stream, r.pos);
        };
        if (e.kind == Event::Kind::Recorded && !deadBefore) {
          if (e.refusal == Refusal::Bind && core.attemptDead(e.att)) unserved.try_emplace(key(e.att), e.att);
          if (e.refusal == Refusal::None) unserved.erase(key(e.att));
        }
        for (const Effect& x : out) {
          if (x.kind != Effect::Kind::Admit || x.att == core.winnerAttempt()) continue;
          auto mine = unserved.find(key(x.att));
          if (mine == unserved.end()) continue;
          for (const auto& [k, age] : unserved)
            if (age < mine->second && violation.empty())
              violation = "progress: a younger replay overtook the oldest unserved refusal";
        }
      }
      if (waitingForRetryAnswer && candidateBefore && e.kind == Event::Kind::Recorded &&
          e.att == core.winnerAttempt()) {
        waitingForRetryAnswer = false;
        if (e.flag && e.obstacle == Obstacle::Device) {
          bool started = false;
          for (const Effect& x : out)
            started |= x.kind == Effect::Kind::Instantiate && x.att != e.att;
          if (started) ++witness_.reopenedOnWait;
          else if (violation.empty())
            violation = "device turn: a standing Wait kept out a candidate that has not lost to it";
        }
      }
      if (cfg.core.mastersAhead) editStep(core, e, out);
      if (cfg.core.firstAlone && violation.empty())
        for (const Effect& x : out) {
          if (x.kind == Effect::Kind::Instantiate && !x.pos && jobPlan(x.job).spec.cls == Class::Master && attemptsBegun.count(x.att) == 0) {
            const auto next = [&](const auto& y, auto kind) { return y.kind == kind && y.stream == x.stream && y.pos == 1; };
            if (std::ranges::any_of(pool, [&](const Effect& y) { return next(y, Effect::Kind::Describe); }) ||
                std::ranges::any_of(events, [&](const Event& y) { return next(y, Event::Kind::Described); }))
              violation = "order: the first position walks before the next has said what it wants";
          }
          if (x.kind != Effect::Kind::Guard || x.flag) continue;
          const auto [head, phase] = core.head(x.stream);
          std::uint32_t& begun = begunTo[x.stream];
          if (x.pos && !head && !begun && (phase < Phase::Final || phase > Phase::Committed)) {
            violation = "window: position " + std::to_string(x.pos) + " begins before the first of its stream is clean";
            break;
          }
          begun = std::max(begun, x.pos);
        }
      for (const Effect& x : out) {
        if (x.kind == Effect::Kind::Instantiate && x.makes.empty() && makesAhead(positionOf(core, x.att)) && violation.empty())
          violation = "ahead: position " + std::to_string(x.pos) + " of what makes ahead is not told what to make";
        if (x.kind != Effect::Kind::Instantiate || !attemptsBegun.insert(x.att).second || !violation.empty()) continue;
        // What is made ahead waits for what has begun alone, and a nearer one may have begun after it in this step.
        if (x.makes.empty() && core.enoughBefore(x.stream, x.pos))
          violation = "window: position " + std::to_string(x.pos) + " begins though those before it keep the GPU busy";
        if (!x.makes.empty() || !makesAhead(positionOf(core, x.att)))
          for (const JobPlan& j : cfg.jobs)
            for (std::uint32_t s = 0; s < j.spec.streams.size(); ++s)
              if (j.spec.streams[s].makesFor && j.spec.id == x.job && x.makes.empty())
                for (std::uint32_t p = 0; p < core.positions(j.spec.id, s); ++p)
                  if (const auto r = core.positionRecords().find(pk(j.spec.id, s, p));
                      std::get<2>(frameOf(core, pk(j.spec.id, s, p))) < x.pos && (r == core.positionRecords().end() || r->second.end == End::None)) {
                    ++witness_.passedAhead;
                    break;
                  }
        // By its frame's distance from the head, what is made ahead of a frame before the frame.
        const auto near = [&](AttemptId id) {
          const Core::PositionKey mine = positionOf(core, id), f = frameOf(core, mine);
          const std::uint32_t head = core.head(core.streamOf(std::get<0>(f), std::get<1>(f))).pos;
          return 2 * (std::get<2>(f) - std::min(head, std::get<2>(f))) + (f == mine);
        };
        if (!cfg.begunAtMost || near(x.att) == 1) continue;
        std::uint32_t nearer = 0;
        for (const auto& [id, r] : core.attemptRecords()) {
          if (id == x.att || jobPlan(r.job).spec.cls != jobPlan(x.job).spec.cls || core.attemptDead(id) || core.phase(id) >= Phase::Final) continue;
          if (!x.makes.empty() && core.phase(id) == Phase::Candidate) continue;  // it may wait for what is made ahead, and holds nothing
          nearer += near(id) < near(x.att);
        }
        if (nearer >= cfg.begunAtMost)
          violation = "window: position " + std::to_string(x.pos) + " begins with " + std::to_string(nearer) + " of its class unfinished before it";
      }
      if (e.kind == Event::Kind::Described) witness_.heldByEnough += core.enoughBefore(e.stream, e.pos);
      if (violation.empty()) violation = shareCheck(core);
      if (violation.empty()) startStep(core, out);
      absorb(out);
      // A cancel counts as first only if it came before its job's stop; after it, the stop decides.
      if (e.kind == Event::Kind::CancelAttempt && !deadBefore && !committedBefore) {
        if (!stoppedBefore) cancelTaken.insert(e.att);
        else ++witness_.stopThenCancel;
      }
      // A commit's delivery taken ends its position Delivered. Judged here, not only at quiescence: the records are not
      // digested, so a final state reached first by a path whose delivery came before its job's stop would hide one
      // whose delivery came after it.
      if (e.kind == Event::Kind::Delivered && violation.empty())
        for (const auto& [k, pr] : core.positionRecords())
          if (pr.by == e.att && pr.end == End::Committed)
            violation = "delivered: position " + std::to_string(std::get<2>(k)) + " of job " +
                        std::to_string(std::get<0>(k)) + ", committed by attempt " + std::to_string(e.att) +
                        ", does not end Delivered when its delivery is taken";
      if (e.kind == Event::Kind::Committed && e.commit != CommitResult::Done && !deadBefore && jobBefore &&
          core.failure(jobBefore) != Failure::None) {
        if (std::string v = refusedEnd(core, e.att); !v.empty() && violation.empty()) violation = v;
      }
      if (e.kind == Event::Kind::Committed && e.commit == CommitResult::Gate && cancelTaken.count(e.att) && !deadBefore &&
          !stoppedBefore && jobBefore && core.failure(jobBefore) != Failure::None)
        ++witness_.cancelGateStops;
      // N2's named exception: a budget-kind refusal after a grant is grown again at its shortfall (at most 3 times a
      // unit) before the attempt goes cold.
      if (e.kind == Event::Kind::Recorded && e.refusal == Refusal::BindBudget && !deadBefore &&
          core.attemptDead(e.att) && violation.empty()) {
        std::uint32_t used = 0;
        for (const auto& [fid, fr] : frames) used = std::max(used, fr.att == e.att ? fr.returnsUsed : 0u);
        if (used <= 3) violation = "regrow: a refusal at record after a grant went cold before it was grown again";
      }
      if (e.kind == Event::Kind::Recorded && e.refusal == Refusal::BindBudget && !core.attemptDead(e.att) &&
          violation.empty()) {
        std::uint32_t used = 0;
        for (const auto& [fid, fr] : frames) used = std::max(used, fr.att == e.att ? fr.returnsUsed : 0u);
        if (used > 3) violation = "regrow: a unit was grown again past its bound of 3";
      }
      // The core accounts from the re-read charge: once it has processed a read, it counts the frame at least that much
      // (while the frame is its; one it already released is no longer counted).
      if (e.reserved && e.frame && violation.empty()) {
        const std::uint64_t counted = core.frameCharged(e.frame);
        if (counted && counted < e.reserved)
          violation = "charge: the core counts frame " + std::to_string(e.frame) + " at " + std::to_string(counted) +
                      ", below the " + std::to_string(e.reserved) + " the layer charged";
        // Nor above it: a growth the read already includes is not added again.
        if (auto fit = frames.find(e.frame); counted && fit != frames.end() && counted > fit->second.bytes + fit->second.share)
          violation = "charge: the core counts frame " + std::to_string(e.frame) + " at " + std::to_string(counted) +
                      ", above the " + std::to_string(fit->second.bytes) + " the layer charged";
      }
      break;
    }
    case Action::Kind::Sched:
    case Action::Kind::SchedEarlyRoom:
    case Action::Kind::SchedOutgrown:
    case Action::Kind::SchedIdlePoint: {
      Effect e = sched.front();
      sched.erase(sched.begin());
      if (cfg.core.mutation == Mutation::OvertakeAdmission && e.kind == Effect::Kind::Admit &&
          retryTurns.contains(e.req) && !sched.empty() && sched.front().kind == Effect::Kind::Admit &&
          sched.front().att != e.att) {
        // The retry has started but has not yet taken its reservation.
        const Effect other = sched.front();
        sched.erase(sched.begin());
        execSched(core, other, false);
      }
      execSched(core, e, a.kind == Action::Kind::SchedEarlyRoom, a.kind == Action::Kind::SchedIdlePoint,
                a.kind == Action::Kind::SchedOutgrown);
      if (e.kind == Effect::Kind::Admit) retryTurns.erase(e.req);  // synchronous: credit is already held
      break;
    }
    case Action::Kind::Pool: {
      Effect e = pool[a.index];
      pool.erase(pool.begin() + a.index);
      if (e.kind == Effect::Kind::Submit && core.processed() > 0) ++witness_.parkedSubmits;
      execPool(core, e);
      break;
    }
    case Action::Kind::PoolEnd: {
      Effect e = preparing[a.index];
      preparing.erase(preparing.begin() + a.index);
      ++witness_.parkedPrepares;
      endPrepare(core, e);
      break;
    }
    case Action::Kind::Stream: {
      Effect e = streamQ[a.index].front();
      streamQ[a.index].erase(streamQ[a.index].begin());
      execStream(core, e);
      break;
    }
    case Action::Kind::Deliver:
      deliver(core);
      // With no late fault to inject, nothing needs the gap between a submission's hooks and its final completion.
      if (cfg.lateFaults == 0) finalize(core);
      break;
    case Action::Kind::Finalize: finalize(core); break;
    case Action::Kind::InjectSubmission:
    case Action::Kind::InjectLate:
    case Action::Kind::DeviceLost: {
      Sub& s = subs[a.index];
      ++s.errors;
      ++errorCount;
      ++injected;
      if (a.kind == Action::Kind::DeviceLost) {
        ++witness_.deviceLosts;
      } else if (a.kind == Action::Kind::InjectSubmission) {
        ++usedSubmissionFaults;
        ++witness_.countBeforeDelivery;
      } else {
        ++usedLateFaults;
      }
      incidents.push_back(Incident{s.jobs, s.atts, steps, false, false});
      if (final_()) unread.push_back(IncidentNote{0, {s.serial}, false});
      break;
    }
    case Action::Kind::InjectRecording: {
      Rec& r = recs[a.index];
      ++r.pendingErrors;
      ++errorCount;
      ++injected;
      ++usedRecordingErrors;
      incidents.push_back(Incident{{core.jobOf(r.att)}, {r.att}, steps, false, false});
      if (final_()) unread.push_back(IncidentNote{r.att, {}, false});
      break;
    }
    case Action::Kind::InjectIdle: {
      ++idlePending;
      ++errorCount;
      ++injected;
      ++usedIdle;
      incidents.push_back(Incident{{}, {}, steps, true, false});
      if (final_()) unread.push_back(IncidentNote{0, {}, true});
      break;
    }
    case Action::Kind::InjectDone: {
      // Counted inside a submission's onDone, after its outcome: it does not land in that submission. It is counted
      // against whatever is still outstanding, or the next non-mark submission carries it (N2's M3d).
      ++errorCount;
      ++injected;
      ++usedDone;
      doneFaulted.insert(Serial(a.index));
      Incident inc{{}, {}, steps, false, false};
      IncidentNote note;
      for (Sub& o : subs)
        if (!o.final && !o.segs.empty()) {
          ++o.errors;
          inc.owners.insert(o.jobs.begin(), o.jobs.end());
          inc.atts.insert(o.atts.begin(), o.atts.end());
          note.serials.push_back(o.serial);
        }
      if (note.serials.empty()) {
        ++idlePending;
        inc.idle = true;
        note.pendingNext = true;
        ++witness_.donePendingNext;
      } else {
        ++witness_.doneOutstanding;
      }
      incidents.push_back(inc);
      unread.push_back(note);
      break;
    }
    case Action::Kind::ConsumerRelease: {
      const std::uint32_t s = a.index >> 8, k = a.index & 0xff;
      surfaces[s][k] = Surface{};
      Event r;
      r.kind = Event::Kind::SurfaceReleased;
      r.stream = s;
      r.value = k;
      post(r);
      break;
    }
    case Action::Kind::AddJob: {
      const JobPlan& jp = cfg.jobs[a.index];
      Event e;
      e.kind = Event::Kind::AddJob;
      e.spec = jp.spec;
      e.job = jp.spec.id;
      post(e);
      ++lateAdded;
      ++witness_.lateJobs;
      break;
    }
    case Action::Kind::Revoke:
    case Action::Kind::CancelAttempt: {
      {
        // Witnesses only (no state of the world changes here): the dying attempt's surface, and another death's.
        auto holds = [&](AttemptId id) {
          for (const auto& ring : surfaces)
            for (const Surface& s : ring)
              if (s.att == id && (s.state == Surface::State::Bound || s.state == Surface::State::Finished)) return true;
          return false;
        };
        const bool held = holds(a.index);
        if (held && a.kind == Action::Kind::CancelAttempt) ++witness_.cancelledHoldingSurface;
        const bool otherKindUsed = a.kind == Action::Kind::Revoke ? usedCancels > 0 : usedRevokes > 0;
        bool otherHolds = false;
        for (const auto& ring : surfaces)
          for (const Surface& s : ring)
            otherHolds |= s.att && s.att != a.index && core.attemptDead(s.att) &&
                          (s.state == Surface::State::Bound || s.state == Surface::State::Finished);
        if (held && otherKindUsed && otherHolds) ++witness_.ringRace;
      }
      if (a.kind == Action::Kind::Revoke) {
        ++usedRevokes;
      } else {
        ++usedCancels;
      }
      Event r;
      r.kind = a.kind == Action::Kind::Revoke ? Event::Kind::Revoke : Event::Kind::CancelAttempt;
      r.att = a.index;
      post(r);
      break;
    }
    case Action::Kind::ReturnInWindow:
      if (auto it = frames.find(a.index); it != frames.end()) it->second.returned = true;
      break;
    case Action::Kind::LoadHigh:
    case Action::Kind::LoadCalm: {
      loadHigh = a.kind == Action::Kind::LoadHigh;
      if (loadHigh) ++usedLoadSpikes;
      Event l;
      l.kind = Event::Kind::LoadSampled;
      l.value = loadHigh ? cfg.core.loadCeiling + 100 : 0;
      post(l);
      break;
    }
    case Action::Kind::Extend:
    case Action::Kind::Close: {
      const JobId j = cfg.jobs[a.index >> 8].spec.id;
      Open& o = open.at({j, a.index & 0xff});
      Event x;
      x.kind = Event::Kind::Extend;
      x.job = j;
      x.stream = a.index & 0xff;
      const bool dry = core.committed(j, x.stream) == o.positions;
      (a.kind == Action::Kind::Close ? witness_.closedDry : witness_.extendedDry) += dry;
      if (a.kind == Action::Kind::Close) o.closed = x.flag = true;
      else ++o.positions;
      x.value = o.positions;
      if (const auto& later = cfg.jobs[a.index >> 8].laterStarts;
          a.kind == Action::Kind::Extend && std::ranges::find(later, o.positions - 1) != later.end())
        x.starts = {o.positions - 1};
      post(x);
      break;
    }
    case Action::Kind::LetGoIdle: {
      ++usedLetGoes;
      Event g;
      g.kind = Event::Kind::LetGoIdle;
      post(g);
      break;
    }
    case Action::Kind::CancelJob: {
      ++usedJobCancels;
      Event c;
      c.kind = Event::Kind::Cancel;
      c.job = a.index;
      post(c);
      break;
    }
    case Action::Kind::Wake: {
      Event r;
      r.kind = Event::Kind::Room;
      r.req = ready[a.index];
      waits3.erase(r.req);
      ready.erase(ready.begin() + a.index);
      ++witness_.wakes;
      post(r);
      break;
    }
    case Action::Kind::FreeDone:
      if (a.index) {
        pendingDevice = 0;
        moved(Device);
      } else {
        freeing.clear();
        moved(FrameRoot);
      }
      memoryReturned(a.index);
      break;
    case Action::Kind::ReclaimStep:
      ++witness_.ownSteps;
      if (!devicePressed()) ++witness_.idlePoints;
      idle3.clear();
      freeing.clear();
      pressure = false;
      moved(FrameRoot);
      memoryReturned();
      break;
    case Action::Kind::WorkerReturn:
      workerTails.erase(std::next(workerTails.begin(), a.index));
      break;
    case Action::Kind::Learn: learned = true; break;
    case Action::Kind::ForeignResident:
      foreignResident = 0;
      residentReturned();
      break;
    case Action::Kind::EvictProduct:
      if (collectProducts(core, a.index)) memoryReturned();
      break;
    case Action::Kind::OthersReturn:
      others = 0;
      moved(Device);
      break;
    case Action::Kind::AskAgain: {
      Event e;
      e.kind = Event::Kind::Tick;
      e.ns = core.dueNs();
      events.push_back(e);
      moved(Device);  // a time passed in which the others could have given it back
      break;
    }
    case Action::Kind::EndQuiet:
    case Action::Kind::ExpireReserve: {
      Event e;
      e.kind = Event::Kind::Tick;
      e.ns = steps + (a.kind == Action::Kind::EndQuiet ? cfg.core.editQuietNs : cfg.core.reserveLingerNs);
      events.push_back(e);
      break;
    }
    case Action::Kind::Spin:
      spun = !spun;
      break;
  }
  for (const Effect& x : pool)
    if (resolving.contains(x.req) && !core.needsInstance(x.att))
      violation = "lease: a partial instance retired under its resolver";
  // The third form's planner runs at every change, before any callback; what came back is served after it, and the
  // planner runs again on what the service granted.
  if (cfg.pooled) {
    planner(core);
    if (serveDue) {
      serveDue = false;
      serveReturned();
      planner(core);
    }
  }
  if (a.kind == Action::Kind::CoreStep) {
    // Effects parked when their attempt died: a prepare begun after its spans were given; a submit granted and not made.
    for (const Effect& e : preparing)
      if (core.attemptDead(e.att)) ++witness_.revokedWhilePreparing;
    for (const Effect& e : pool)
      if (e.kind == Effect::Kind::Submit)
        for (const Effect::Entry& en : e.entries)
          if (core.attemptDead(en.att)) ++witness_.revokedAfterGrant;
  }
  if (violation.empty()) violation = recordStep(core, before, eventNs);
  if (violation.empty()) violation = passedStep(core, before);
  const Core::Counters& c = counters(core);
  witness_.takeovers = std::max(witness_.takeovers, c.takeovers);
  witness_.runnableWaits = std::max(witness_.runnableWaits, c.runnableWaits);
  witness_.parkTakeovers = std::max(witness_.parkTakeovers, c.parkTakeovers);
  witness_.chainTakeovers = std::max(witness_.chainTakeovers, c.chainTakeovers);
  witness_.siblingWaits = std::max(witness_.siblingWaits, c.siblingWaits);
  witness_.abandoned = std::max(witness_.abandoned, c.abandoned);
  witness_.colds = std::max(witness_.colds, c.cold);
  witness_.revocations = std::max(witness_.revocations, c.revocations);
  witness_.trustWithheld = std::max(witness_.trustWithheld, c.trustWithheld);
  witness_.idleSettled = std::max(witness_.idleSettled, c.idleSettled);
  witness_.failClosed = std::max(witness_.failClosed, c.failClosedStops);
  witness_.flushes = std::max(witness_.flushes, c.flushes);
  witness_.editTakeovers = std::max(witness_.editTakeovers, c.editTakeovers);
  witness_.inheritedSubmits = std::max(witness_.inheritedSubmits, c.inheritedSubmits);
  witness_.inheritedEstimate = std::max(witness_.inheritedEstimate, c.inheritedEstimate);
  witness_.droppedUnits = std::max(witness_.droppedUnits, c.droppedUnits);
  witness_.droppedEstimate = std::max(witness_.droppedEstimate, c.droppedEstimate);
  witness_.loadPauses = std::max(witness_.loadPauses, c.loadPauses);
  witness_.poolFallbacks = std::max(witness_.poolFallbacks, c.poolFallbacks);
  witness_.reserveLowers = std::max(witness_.reserveLowers, c.reserveLowers);
  witness_.bindWaits = std::max(witness_.bindWaits, c.bindWaits);
  witness_.bindWakes = std::max(witness_.bindWakes, c.bindWakes);
  witness_.regrows = std::max(witness_.regrows, c.regrows);
  for (const JobPlan& jp : cfg.jobs) {
    const JobCounts k = jobCounts(core, jp.spec.id);
    witness_.bindBlocks = std::max(witness_.bindBlocks, k.bindBlocks);
    witness_.selfUnwinds = std::max(witness_.selfUnwinds, k.selfUnwinds);
    witness_.recordTooLarge = std::max(witness_.recordTooLarge, k.recordTooLarge);
    witness_.bindParks = std::max(witness_.bindParks, k.bindParks);
    witness_.parkUnwinds = std::max(witness_.parkUnwinds, k.parkUnwinds);
    witness_.revokedForEdit = std::max(witness_.revokedForEdit, c.revokedForEdit);
  }
  std::uint64_t done = 0, left = 0;
  for (const auto& [k, r] : core.positionRecords())
    if (makesAhead(k) && core.failure(std::get<0>(k)) == Failure::None) done += r.end == End::Committed, left += r.end == End::Abandoned;
  witness_.madeAhead = std::max(witness_.madeAhead, done);
  witness_.leftAhead = std::max(witness_.leftAhead, left);
  witness_.coverDeferrals = std::max(witness_.coverDeferrals, c.coverDeferrals);
  witness_.cancelsLostToCommit = std::max(witness_.cancelsLostToCommit, c.cancelsLostToCommit);
  witness_.noLoanAdmits = std::max(witness_.noLoanAdmits, c.noLoanAdmits);
  witness_.coverEndsRoom = std::max(witness_.coverEndsRoom, c.coverEndsRoom);
  witness_.coverEndsNeed = std::max(witness_.coverEndsNeed, c.coverEndsNeed);
  witness_.coverEndsWinner = std::max(witness_.coverEndsWinner, c.coverEndsWinner);
  witness_.coverReasks = std::max(witness_.coverReasks, c.coverReasks);
  witness_.coverReasksNeed = std::max(witness_.coverReasksNeed, c.coverReasksNeed);
  witness_.coverNeedsAbove = std::max(witness_.coverNeedsAbove, c.coverNeedsAbove);
  witness_.displacedUnwinds = std::max(witness_.displacedUnwinds, c.displacedUnwinds);
  witness_.lossesAtBind = std::max(witness_.lossesAtBind, c.lossesAtBind);
  witness_.lostReadmitsRevoked = std::max(witness_.lostReadmitsRevoked, c.lostReadmitsRevoked);
  witness_.coverStalePasses = std::max(witness_.coverStalePasses, c.coverStalePasses);
  witness_.staleRecorded = std::max(witness_.staleRecorded, c.staleRecorded);
  witness_.staleRevoked = std::max(witness_.staleRevoked, c.staleRevoked);
  witness_.staleWaited = std::max(witness_.staleWaited, c.staleWaited);
  witness_.staleOther = std::max(witness_.staleOther, c.staleOther);
  witness_.coverExclusionPasses = std::max(witness_.coverExclusionPasses, c.coverExclusionPasses);
  witness_.coverLostAsksTogether = std::max(witness_.coverLostAsksTogether, c.coverLostAsksTogether);
  witness_.generationsResized = std::max(witness_.generationsResized, c.generationsResized);
  witness_.maxLive = std::max<std::uint64_t>(witness_.maxLive, core.liveAttempts());
  for (const auto& [kg, p] : products)
    if (doneFaulted.count(p.by) && !p.tainted)
      if (auto it = core.claims().find(kg.first); it != core.claims().end() && it->second.gen == kg.second &&
                                                  it->second.state == ClaimState::Trusted)
        ++witness_.trustedPastDone;
  for (const auto& [k, cl] : core.claims()) witness_.readerWaits = std::max<std::uint64_t>(witness_.readerWaits, cl.waiters.size());
}

// S4's cover, checked as a property after each core step (the coordinator's condition): whenever the progress winner
// waits for room and an attempt that is not the winner still holds a frame while it can be revoked (alive, nothing of
// it submitted), the winner's need is covered by the frame budget free now and the returns already in flight (frames of
// dead attempts, and of attempts whose work is submitted), each read from the layer's frames as the core has been told
// of them (a grant the core has not yet processed is neither free nor a holding: its answer is the next step's). Under
// the edit reserve a master winner's need is covered on the master class's child too. The pool's idle and lent bytes are
// out of it: a wait the pool's physical bound makes is the pool fallback's (a liveness rule, not this arithmetic).
std::string World::coverCheck(const Core& core) const {
  const std::vector<std::uint64_t> needs = core.winnerRoomNeeds();
  if (needs.empty()) return {};
  // An answer the layer has already posted for the winner's wait (a growth served, a room waiter called) and the core
  // not yet processed: that wait is not stranded, whatever the layer's frames show meanwhile (a growth served from a release the core has not
  // seen either).
  // Only the wait so answered is skipped (by its request): another callback posted meanwhile proves nothing of it.
  const std::vector<Req> reqs = core.winnerWaitReqs();  // in the order of `needs`
  const auto answered = [&](std::size_t i) {
    for (const Event& e : events)
      if ((e.kind == Event::Kind::GrowDone || e.kind == Event::Kind::Room) && i < reqs.size() && e.req == reqs[i])
        return true;
    return false;
  };
  const AttemptId w = core.winnerAttempt();
  const auto inFlight = [&](AttemptId att) {
    if (core.attemptDead(att)) return true;
    const Phase ph = core.phase(att);
    if (ph >= Phase::Submitted && ph != Phase::Eligible) return true;
    for (const Rec& r : recs)
      if (r.att == att && r.submitted > 0 && !r.doneSent) return true;
    return false;
  };
  const bool child = cfg.core.reserveForm != ReserveForm::None && core.jobOf(w) &&
                     [&] {
                       for (const JobPlan& jp : cfg.jobs)
                         if (jp.spec.id == core.jobOf(w)) return jp.spec.cls == Class::Master;
                       return false;
                     }();
  std::uint64_t held = 0, heldC = 0, flight = 0, flightC = 0, parked = 0;
  for (const auto& [id, f] : frames) {
    const std::uint64_t c = core.frameCharged(id);
    if (!c) continue;
    held += c;
    if (f.master) heldC += c;
    if (f.att == w) continue;
    if (inFlight(f.att)) {
      flight += c;
      if (f.master) flightC += c;
    } else {
      parked += c;
    }
  }
  // A readback hold an attempt keeps for its output (S4): a holding while its attempt is Final or Eligible, a return
  // under way once its commit is out or it is dead.
  std::uint64_t parkedHolds = 0;
  for (const auto& [id, a] : core.attemptRecords()) {
    const std::uint64_t c = core.holdCharged(id);
    if (!c) continue;
    const bool onChild = cfg.core.reserveForm != ReserveForm::None && jobPlan(a.job).spec.cls == Class::Master;
    held += c;
    if (onChild) heldC += c;
    if (id == w) continue;
    if (core.attemptDead(id) || (core.phase(id) != Phase::Final && core.phase(id) != Phase::Eligible)) {
      flight += c;
      if (onChild) flightC += c;
    } else {
      parked += c;
      if (onChild) parkedHolds += c;
    }
  }
  if (!parked) return {};
  if (nextChunk) return sharesCovered(core, inFlight, answered, child);
  const std::uint64_t limit = cfg.core.frameLimit, limitC = masterLim();
  const std::uint64_t free = limit > held ? limit - held : 0;
  // The child's room once `back` of its charge has returned: a lowered limit can sit below its charge, and returns pay
  // that overage first.
  const std::uint64_t parkedC = [&] {
    std::uint64_t b = 0;
    for (const auto& [id, f] : frames)
      if (const std::uint64_t c = core.frameCharged(id); c && f.master && f.att != w && !inFlight(f.att)) b += c;
    return b + parkedHolds;
  }();
  const auto roomC = [&](std::uint64_t back) {
    const std::uint64_t left = heldC > back ? heldC - back : 0;
    return limitC > left ? limitC - left : 0;
  };
  // A need that revoking every holder would not cover either is the layer's to answer (never, or after a grant the
  // core has not yet seen), not the cover's: the core revokes nothing for it.
  for (std::size_t i = 0; i < needs.size(); ++i)
    if (const std::uint64_t need = needs[i]; !answered(i) && free + flight + parked >= need && (!child || roomC(flightC + parkedC) >= need) &&
        (free + flight < need || (child && roomC(flightC) < need)))
      return "cover: the winner (attempt " + std::to_string(w) + ") waits for " + std::to_string(need) +
             " bytes, " + std::to_string(free) + " free and " + std::to_string(flight) +
             " in flight, while revocable holders keep " + std::to_string(parked);
  return {};
}

// The same where frames use memory in turn: what others leave is judged together, since a chunk goes with its last holder.
std::string World::sharesCovered(const Core& core, const std::function<bool(AttemptId)>& inFlight, const std::function<bool(std::size_t)>& answered,
                                 bool child) const {
  const AttemptId w = core.winnerAttempt();
  const std::vector<std::uint64_t> needs = core.winnerRoomNeeds();
  const std::vector<Req> reqs = core.winnerWaitReqs();
  const auto fits = [&](bool parkedToo, std::uint64_t need, const ShareAsk& ask, bool onChild) {
    std::uint64_t used = need - ask.share, own = 0, size = ~0ull;
    bool stands = false;
    std::map<std::uint64_t, std::uint64_t> chunks;
    const auto serves = [&](std::uint64_t bytes) { return ask.noLoan ? bytes == ask.share : bytes >= ask.share; };
    for (const auto& [id, f] : frames) {
      if (!core.frameCharged(id) || (onChild && !f.master) || (f.att != w && (inFlight(f.att) || !parkedToo))) continue;
      used += f.bytes;
      if (!f.chunk) continue;
      std::uint64_t& c = chunks[f.chunk];
      c = std::max(c, f.share);
      stands |= f.chunk == sharedChunk && serves(sharedBytes);
      if (f.att == w && serves(f.chunkSize) && f.chunkSize < size) own = f.chunk, size = f.chunkSize;
    }
    for (const auto& [id, a] : core.attemptRecords()) {  // what the outputs keep, as above
      if (onChild && jobPlan(a.job).spec.cls != Class::Master) continue;
      const bool parked = !core.attemptDead(id) && (core.phase(id) == Phase::Final || core.phase(id) == Phase::Eligible);
      if (id == w || (parked && parkedToo)) used += core.holdCharged(id);
    }
    for (const auto& [id, bytes] : chunks) used += bytes;
    const std::uint64_t joined = own ? own : stands ? sharedChunk : 0;
    used += ask.share - (joined ? std::min(ask.share, chunks[joined]) : 0);
    return used <= (onChild ? masterLim() : cfg.core.frameLimit);
  };
  for (std::size_t i = 0; i < needs.size() && i < reqs.size(); ++i) {
    if (answered(i)) continue;
    const auto asked = shareAsks.find(reqs[i]);
    const ShareAsk ask = asked == shareAsks.end() ? ShareAsk{} : asked->second;
    if (fits(false, needs[i], ask, false) && (!child || fits(false, needs[i], ask, true)) &&
        !(fits(true, needs[i], ask, false) && (!child || fits(true, needs[i], ask, true))))
      return "cover: the winner (attempt " + std::to_string(w) + ") waits for " + std::to_string(needs[i]) + " bytes, " +
             std::to_string(ask.share) + " of them its share of what frames use in turn, while revocable holders keep it out";
  }
  return {};
}

// M2 "Admission deferral to the winner's answer": a registered Room
// queues the retry. Record the actual request, not a controller's claim
// to have reserved the turn. A new Wait itself answers the prior turn.
void World::retryTurn(const Core& core, const Event& e, const std::vector<Effect>& out) {
  retryTurns.erase(e.req);
  const bool answered = turnLoad ? e.kind == Event::Kind::Loaded
                        : turnFrame ? e.kind == Event::Kind::Recorded && e.frame == turnFrame
                        : walksOnly ? e.kind == Event::Kind::Instantiated : e.kind == Event::Kind::Admitted;
  if (turnOf && e.att == turnOf && answered) endTurn();
  if (!retryTurns.empty()) std::erase_if(retryTurns, [&](const auto& v) { return core.attemptDead(v.second.att); });
  if (e.kind != Event::Kind::Room) return;
  const auto it = tickets.find(e.req);
  if (it == tickets.end() || it->second.att != core.winnerAttempt()) return;
  const auto& t = it->second;
  // The retry is queued now, though it goes out only once its refused recording is done too.
  if (t.generation || deviceTicket(t)) {
    witness_.deviceTurns += deviceTicket(t);
    beginTurn(t);
  }
  for (const auto& x : out)
    if (x.att == t.att && ((t.frame && x.frame == t.frame && x.kind == Effect::Kind::Record) ||
                           (t.load ? x.kind == Effect::Kind::Load : !t.frame && x.kind == Effect::Kind::Admit) ||
                           (t.generation &&
                            (x.kind == Effect::Kind::Instantiate || x.kind == Effect::Kind::Retry))))
      retryTurns.emplace(x.req, t);
}

// The Device tickets S4's hold is about: a kept placement's, a product creation's, or an admission's.
bool World::deviceTicket(const Ticket& t) {
  return std::get<0>(t.key) == Device && !t.growth;
}

std::optional<Core::PositionKey> World::winnerPosition(const Core& core) {
  const auto h = core.winnerHead();
  return h ? std::optional(core.keyOf(h->first, h->second)) : std::nullopt;
}

// A position that lost on the device is held out until its winner's round is recorded or the winner is another.
void World::settleLost(const Core& core) {
  if (lostOut.empty()) return;
  std::erase_if(lostOut, [&](const auto& k) { return core.failure(std::get<0>(k)) != Failure::None; });
  const AttemptId w = core.winnerAttempt();
  const bool same = winnerPosition(core) == lostTo;
  if (same && !(w && !core.attemptDead(w) && core.phase(w) >= Phase::Recorded)) return;
  if (!lostOut.empty()) {
    if (same)
      for (const auto& [k, c] : core.claims())
        witness_.madeByWinner += c.producer == w && std::ranges::count(core.readers(), k, &ReaderCount::key) > 1;
    const Failure f = core.failure(std::get<0>(*lostTo));
    ++(same ? witness_.holdsServed : f == Failure::Cancelled ? witness_.holdsCancelled :
       f == Failure::Impossible ? witness_.holdsEndedByName : f != Failure::None ? witness_.holdsStopped :
       witness_.holdsDisplaced);
  }
  lostOut.clear();
  lostTo.reset();
}

bool World::inSetOf(const Core& core, AttemptId att, RangeId id) const {
  const auto it = core.attemptRecords().find(att);
  return it != core.attemptRecords().end() &&
         std::ranges::count(planOf(core, att).ranges, id, &RangeNeed::id);
}

// What a load may take, and what may go for it, judged from the world's own order of the described positions: the
// winner's first, then by class, distance from the stream's head and the job's age. A range that a position ahead of the
// asker's needs stays, and so does the room of what it still misses.
void World::loadChecks(const Core& core, const std::vector<Effect>& out) {
  if (!violation.empty()) return;
  const auto winner = winnerPosition(core);
  const auto rank = [&](const Core::PositionKey& p) {
    const JobPlan& jp = jobPlan(std::get<0>(p));
    const auto age = std::size_t(&jp - cfg.jobs.data());
    const Core::PositionKey f = frameOf(core, p);  // what is made ahead of a frame comes just before it
    const std::uint32_t head = core.committed(std::get<0>(f), std::get<1>(f));
    return std::make_tuple(winner == p ? 0 : 1, jp.spec.cls, 2 * (std::get<2>(f) - (f == p ? head : std::min(head, std::get<2>(f)))) + (f == p), age,
                           std::get<1>(p));
  };
  for (const Effect& x : out) {
    if (x.kind != Effect::Kind::RetireRange && x.kind != Effect::Kind::Load) continue;
    if (!x.att || !core.attemptRecords().contains(x.att)) continue;
    const AttemptRecord& a = core.attemptRecords().at(x.att);
    const Core::PositionKey mine = pk(a.job, a.stream, a.pos);
    if (x.kind == Effect::Kind::RetireRange) {
      for (const auto& p : described) {
        const auto rec = core.positionRecords().find(p);
        if (rec != core.positionRecords().end() && rec->second.end != End::None) continue;
        if (std::get<2>(p) < core.committed(std::get<0>(p), std::get<1>(p))) continue;
        if (core.failure(std::get<0>(p)) != Failure::None || !(rank(p) < rank(mine))) continue;
        if (std::ranges::count(positionPlan(std::get<0>(p), std::get<1>(p), std::get<2>(p)).ranges, x.range, &RangeNeed::id))
          violation = "evict: a range went that a position ahead of the one it went for needs";
      }
    } else {
      std::map<RangeId, std::uint64_t> missing;  // of what the positions ahead need, neither there nor on its way
      for (const auto& p : described) {
        const auto rec = core.positionRecords().find(p);
        if (rec != core.positionRecords().end() && rec->second.end != End::None) continue;
        if (std::get<2>(p) < core.committed(std::get<0>(p), std::get<1>(p))) continue;
        if (core.failure(std::get<0>(p)) != Failure::None || !(rank(p) < rank(mine))) continue;
        for (const RangeNeed& n : positionPlan(std::get<0>(p), std::get<1>(p), std::get<2>(p)).ranges) {
          bool there = ranges.contains(n.id);
          for (const auto* lane : std::initializer_list<const std::vector<Effect>*>{&pool, &out})
            for (const Effect& y : *lane) there |= y.kind == Effect::Kind::Load && std::ranges::count(y.ranges, n.id) > 0;
          if (!there) missing[n.id] = n.bytes;
        }
      }
      std::uint64_t claimed = 0;
      for (const auto& [id, b] : missing) claimed += b;
      if (claimed && core.residentHeld() + claimed > cfg.core.residentLimit)
        violation = "evict: a load took the room of what a position ahead still misses";
    }
  }
}

void World::beginTurn(const Ticket& t) {
  turnOf = t.att;
  turnDevice = deviceTicket(t);
  turnFrame = t.frame;
  turnLoad = t.load;
  walksOnly = t.generation;
  walksBefore.clear();
  for (const Effect& walk : pool)
    if (walk.kind == Effect::Kind::Instantiate || walk.kind == Effect::Kind::Retry) walksBefore.insert(walk.req);
}

void World::endTurn() {
  turnOf = 0;
  turnDevice = false;
  turnFrame = 0;
  turnLoad = false;
  walksOnly = false;
  walksBefore.clear();
}

// S4 :115–117: a position that lost to the winner may re-enter beside
// a standing wait only with room for both. Reconstruct the two charges
// from the layer, excluding the placement's existing reservation.
void World::acquisition(const Core& core, const Effect& x, bool product) {
  if ((tickets.empty() && retryTurns.empty() && !turnOf) || !violation.empty()) return;
  const AttemptId winner = core.winnerAttempt();
  if (!winner || x.att == winner || core.attemptDead(x.att)) return;
  const auto conflict = [&](const Ticket& t, bool queued) {
    if (t.att != winner) return false;
    const auto scope = std::get<0>(t.key);
    if (scope == Derived) return false;
    if (queued) return true;
    if (scope == MasterChild && !x.flag) return false;
    const auto held = t.frame && !t.growth && frames.contains(t.frame) ? frames.at(t.frame).bytes : 0;
    const auto add = t.load ? 0 : t.bytes - std::min(t.bytes, held);
    return frameUsed + x.value + add > cfg.core.frameLimit ||
           (t.child && x.flag && masterUsed() + x.value + add > masterLim());
  };
  // A creation is judged by its walk: one started in the winner's turn makes its products in the winner's room, one
  // already out when the turn began makes them as it was started.
  if (product) {
    if (turnOf == winner && !walksBefore.contains(x.req))
      violation = "return: non-winner's product walk started in the winner's turn";
    return;
  }
  for (const auto& [q, t] : retryTurns)
    if (conflict(t, true)) {
      violation = "return: non-winner admitted into the winner's room during the queued retry";
      return;
    }
  for (const auto& [q, t] : tickets)
    if (conflict(t, false)) {
      violation = "return: non-winner admitted into the winner's room without cover";
      return;
    }
}

// S4, "The winner never waits on itself". The oracle uses the model's holdings
// and the actual calls, never the core's forecasts, its probe sample or its mode.
// A return advances only the compatible frontiers. Releasing and re-acquiring
// one's own frames on a cold restart is not progress.
void World::moved(Scope scope, const Core::PositionKey* from) {
  if (frontier.empty()) return;
  std::erase_if(frontier, [&](const auto& item) {
    return std::get<0>(item.first) == scope && (!from || *from != std::get<1>(item.first));
  });
}

// Frame-loop plan S4 "The cold route", M2 "A replay without loans": warm,
// then cold, then a fresh cold set admitted without loans. Within a set,
// "the winner alone retries ... with Wait" and the bounded Frame shortfall
// correction (S4 "Growth") are the only escalations. A new Req is not one.
unsigned World::mode(const Ticket& t) const {
  const auto inst = insts.find(t.att);
  const bool cold = inst != insts.end() && inst->second.cold;
  bool exact = cold && (!roundsOf.at(t.att) || !notLastAsks.contains(t.att));  // a last ask's frames are all without loans
  unsigned correction = 0;
  for (const auto& [id, f] : frames) {
    if (f.att != t.att) continue;
    exact &= f.noLoan;
    if (id == t.frame) correction = std::min(f.returnsUsed, 3u);
  }
  return (exact ? 16u : cold ? 8u : 0u) + (t.frame && !t.growth ? 4u : 0u) + correction;
}

void World::observeWait(const Core& core, const Event& e) {
  const bool product = e.kind == Event::Kind::Instantiated && e.answer == Answer::Wait;
  const bool admit = e.kind == Event::Kind::Admitted && e.answer == Answer::Wait;
  const bool grow = e.kind == Event::Kind::GrowAnswer && e.answer == Answer::Wait;
  const bool place = e.kind == Event::Kind::Recorded && e.refusal == Refusal::Bind && e.flag;
  const bool load = e.kind == Event::Kind::Loaded && e.answer == Answer::Wait && e.obstacle == Obstacle::Device;
  if (!(product || admit || grow || place || load)) return;
  // A callback before the answer, including one already in the inbox, has
  // discharged this exact ticket. It says nothing about a different ticket.
  if (admit && e.obstacle != Obstacle::Device &&
      std::ranges::none_of(roomWaiters, [&](auto p) { return p.first == e.req; })) return;
  if (grow && (!frames.contains(e.frame) || frames.at(e.frame).growReq != e.req)) return;
  if (place && !frames.contains(e.frame)) return;
  const auto& a = core.attemptRecords().at(e.att);
  const auto pos = pk(a.job, a.stream, a.pos);
  if (load) {
    if (core.loadWaitOf(e.att)) return;  // it waits on another of its loads'
    const Ticket t{e.att, {Device, pos, 0x5a5a00000000ull}, 0, e.demand, false, false, 0, e.req, true};
    tickets.emplace(e.req, t);
    if (deviceLoads.contains(e.req)) stranded(core, t, a.cold ? 8u : 0u, a.cold);
    return;
  }
  const auto role = product ? asked.at(e.req).back().first : std::get<2>(ownerOf(e.att, e.unit, nullptr));
  const bool child = admit ? masterWaiters.contains(e.req) : e.frame && frames.at(e.frame).master;
  const auto bytes = product ? refusedBytes.at(e.req) : admit ? insts.at(e.att).plans.at(e.unit).bytes :
                     grow ? frames.at(e.frame).growBytes : e.placementBytes;
  const auto added = place ? bytes - std::min(bytes, frames.at(e.frame).bytes) : bytes;
  const bool deviceProduct = product && deviceProducts.contains(e.req);
  if (product && e.obstacle != (deviceProduct ? Obstacle::Device : Obstacle::Root))
    violation = "return: wrong product ticket arm";
  const Scope scope = product ? (deviceProduct ? Device : Derived) : e.obstacle == Obstacle::Device ? Device :
                      child && masterUsed() + added > masterLim() ? MasterChild : FrameRoot;
  const Ticket t{e.att, {scope, pos, role}, e.frame, bytes, child, grow, product ? asked.at(e.req).back().second : 0, e.req};
  tickets.emplace(e.req, t);
  if (place && frames.at(e.frame).placement != e.req) return;
  if (product && !productWaiters.contains(e.req)) return;
  if (admit && e.obstacle == Obstacle::Device && !deviceAdmits.contains(e.req)) return;
  // A refused creation has no Instance. Its attempt record still tells
  // whether this was the one fresh cold walk, unlike an ordinary retry.
  stranded(core, t, product && a.cold ? 8u : mode(t), a.cold);
}

// A wait nothing independent of its attempt can end must be a rung above the position's last one on that ticket.
void World::stranded(const Core& core, const Ticket& t, unsigned rung, bool cold) {
  if (t.att != core.winnerAttempt() || enabled(core, t, false)) return;
  const auto scope = std::get<0>(t.key);
  const bool told = !notLastAsks.contains(t.att);
  const auto [it, first] = frontier.emplace(t.key, Rung{rung, t.att, false, told});
  Rung& was = it->second;
  // The owner's verdict wants the refusal to repeat on a fresh ask: a position that was cold already asks once more. So
  // does any, on the first ask the engine was told is its last.
  if (!first && (scope == Device || (told && !was.told)) && cold && rung == was.at && t.att != was.att && !was.again) {
    was.again = true;
    was.att = t.att;
  } else if (!first && rung <= was.at && violation.empty()) {
    const char* kind = t.generation ? "product" : scope == Device ? "Device" : "frame";
    violation = std::string("return: stranded ") + kind + " ticket: repeated Wait without an independent return or escalation";
  }
  if (first || rung > was.at) was = Rung{rung, t.att, false, told};
}

// A submitted serial, a releasing victim or a posted trust/commit can drain
// without a new grant. Close over every producer and predecessor required by
// a holder; a chain back to the winner, or a cycle, has no such root.
// Revocation, and eviction of unpinned store entries, are levers on OTHER
// holders only. Neither the winner's own products nor its own work count.
bool World::enabled(const Core& core, const Ticket& t, bool judging) const {
  const auto scope = std::get<0>(t.key);
  const auto winner = t.att;
  const auto probe = [&](bool product) {
    for (const Effect& x : sched)
      if (x.kind == Effect::Kind::Reclaim && (!product || x.productPressure || x.flag)) return true;
    return false;
  };
  if (scope != Derived) {
    if (!freeing.empty() && (cfg.core.reclaimThread || probe(false))) return true;
    if (!judging && (cfg.sharesLend || !(freeing.empty() && idle3.empty())))
      for (const Event& e : events)
        if (e.kind == Event::Kind::Released || e.kind == Event::Kind::HoldReleased ||
            (e.kind == Event::Kind::SerialFinal && e.serial && !subs.at(e.serial - 1).atts.contains(winner)))
          return true;  // a posted return still gates the reclaim of retired chunks, and brings one of idle ones (or a judgement)
    if (scope == MasterChild && cfg.core.reserveForm == ReserveForm::WhileLive && masterLim() < cfg.core.frameLimit)
      return true;
    if (scope == Device) {
      if (pendingDevice || !idle3.empty() || !freeing.empty()) return true;
      // What another's set holds comes back, and so does what nobody's does; of its own, a copy's staging alone.
      for (const auto& [id, r] : ranges)
        if (!inSetOf(core, winner, id) || (r.staging && r.copy)) return true;
      for (const Effect& x : sched)
        if (x.kind == Effect::Kind::RetireRange) return true;
    }
    for (const auto& [id, f] : frames) {
      if (f.att == winner || (scope == MasterChild && !f.master)) continue;
      const auto p = core.phase(f.att);
      if (judging || f.released || core.attemptDead(f.att) || p == Phase::Submitted || p == Phase::Final) return true;
    }
    // A kept hold returns by itself once its commit is out or its attempt is dead; before, only a revocation returns it.
    for (const auto& [key, h] : outHolds) {
      const AttemptId id = key.first;
      if (id == winner || (scope == MasterChild && !h.master)) continue;
      if (judging || h.inIo || core.attemptDead(id) || core.phase(id) == Phase::Committing) return true;
      for (const Event& e : events)  // the core has not heard that its frame went and left it
        if (e.kind == Event::Kind::Released && e.att == id) return true;
    }
    if (scope != Device) return false;
  }
  if (scope == Device) {
    // Commit is issued at the stream head only. A pending check or an
    // answer already in the FIFO closes without the blocked position.
    for (const auto& [id, a] : core.attemptRecords()) {
      if (id == winner) continue;
      // A worker holds a lease until it posts its result, including refusals.
      // Workers do not themselves wait on the winner's room or commit.
      if (core.attemptLeases(id) && std::ranges::none_of(pool, [&](const Effect& x) {
            return x.att == id && !workerRuns(core, x);
          })) return true;
      if (core.phase(id) != Phase::Committing) continue;
      if (core.committed(a.job, a.stream) == a.pos) return true;
    }
  }
  if (!cfg.productBytes || products.empty()) return false;

  std::set<AttemptId> path;
  const auto drains = [&](auto&& self, AttemptId id) -> bool {
    if (id == winner || !path.insert(id).second) return false;
    const auto done = [&](bool ok) { path.erase(id); return ok; };
    const auto p = core.phase(id);
    if (p == Phase::Gone || p == Phase::Draining || p == Phase::Committed || p == Phase::Committing ||
        p == Phase::Submitted || p == Phase::Final) return done(true);
    const auto& a = core.attemptRecords().at(id);
    if (p == Phase::Eligible) {
      for (auto i = core.committed(a.job, a.stream); i < a.pos; ++i)
        if (const auto pred = core.current(a.job, a.stream, i); !pred || !self(self, pred)) return done(false);
      return done(true);
    }
    if (p == Phase::Candidate || p == Phase::Instantiating) return done(false);
    for (const auto& [q, wait] : tickets)
      if (wait.att == id) return done(false);
    if (jobPlan(a.job).spec.cls == Class::Master && jobPlan(core.jobOf(winner)).spec.cls == Class::Edit) return done(false);
    if (const auto ii = insts.find(id); ii != insts.end())
      for (const auto& [key, gen] : ii->second.reads) {
        const Claim* c = standing(core, {key, gen});
        if (c && c->producer != id && c->state != ClaimState::Trusted && !self(self, c->producer))
          return done(false);
      }
    return done(true);
  };
  for (const auto& [kg, product] : products) {
    const Claim* claim = standing(core, kg);
    if (!claim) {
      for (const auto& [id, inst] : insts)
        if (core.phase(id) == Phase::Draining && std::ranges::find(inst.reads, kg) != inst.reads.end() &&
            std::ranges::none_of(pool, [&](const Effect& x) { return x.att == id && !workerRuns(core, x); }))
          return true;
      for (const auto& x : pool) {
        if (x.kind != Effect::Kind::Instantiate || !workerRuns(core, x)) continue;
        if (auto i = insts.find(x.att); i != insts.end() &&
            std::ranges::find(i->second.reads, kg) != i->second.reads.end()) return true;
      }
      // A posted result is a lease return too: the core has not yet
      // processed the end of this worker's pin and re-armed eviction.
      for (const auto& e : events)
        if (e.kind == Event::Kind::Instantiated && e.att != winner && core.attemptLeases(e.att)) return true;
      // What its own instance names goes with it.
      if (const auto i = insts.find(winner); core.needsInstance(winner) && i != insts.end() &&
          std::ranges::find(i->second.reads, kg) != i->second.reads.end())
        continue;
      if (judging || probe(true)) return true;
      continue;
    }
    if (claim->producer == winner) continue;
    bool pinned = false, retiring = false;
    for (const auto& [id, inst] : insts) {
      if (!core.needsInstance(id) || std::ranges::find(inst.reads, kg) == inst.reads.end()) continue;
      // A walk that had begun when the winner came to wait: the core hears of what it reads by its answer, and decides again.
      if (id != winner && core.phase(id) == Phase::Instantiating && core.attemptLeases(id)) return true;
      if (!drains(drains, id)) {
        pinned = true;
        break;
      }
      retiring = true;
    }
    if (pinned) continue;
    if (claim->state == ClaimState::Trusted) {
      if (judging || probe(true) || retiring) return true;
    } else if (drains(drains, claim->producer)) return true;
  }
  return false;
}

std::string World::returnCheck(const Core& core) const {
  const AttemptId w = core.winnerAttempt();
  for (const auto& [q, t] : tickets) {
    if (t.att != w) continue;
    if (std::ranges::find(ready, q) != ready.end()) continue;
    if (std::ranges::any_of(events, [&](const Event& e) {
          return (e.kind == Event::Kind::Room || e.kind == Event::Kind::GrowDone) && e.req == q;
        })) continue;
    if (enabled(core, t, false)) continue;
    // A decision still out is not a return: observeWait checks its finite
    // escalation. An empty probe already answered does not excuse a park.
    const auto scope = std::get<0>(t.key);
    const bool product = t.generation != 0;
    const bool deciding = std::ranges::any_of(sched, [&](const Effect& x) {
      return x.kind == Effect::Kind::Reclaim && (!product || x.productPressure);
    }) || std::ranges::any_of(events, [](const Event& e) { return e.kind == Event::Kind::Reclaimed; });
    if (deciding) continue;
    const char* kind = product ? "product" : scope == Device ? "Device" : "frame";
    return std::string("return: stranded ") + kind + " ticket: no independent return enabled";
  }
  return {};
}

std::string World::finalError(const Core& core, const Ticket& t) const {
  const auto& [scope, pos, role] = t.key;
  if (scope == Derived) {
    std::uint64_t sum = 0;
    for (const auto& [key, gen] : asked.at(t.request)) {
      if (const auto c = core.claims().find(key); c == core.claims().end() || c->second.gen != gen) return "return: false product finality: superseded resolution";
      sum += heldBytes({key, gen}, 0);
    }
    if (sum + refusedBytes.at(t.request) <= cfg.derivedLimit)
      return "return: false product finality: the required generations fit";
    return {};
  }
  if (scope == Device) {
    if (enabled(core, t, true)) return "return: false Device finality: an independent return remains";
    if ((t.generation || t.load) && !core.attemptRecords().at(t.att).cold)
      return "return: false Device finality: a warm product walk or load";
    return {};
  }
  if (cfg.waitsBesideOwn) return {};  // which no charge explains
  std::uint64_t root = t.bytes, child = t.child ? t.bytes : 0;
  for (const auto& [id, f] : frames) {
    if (f.att != t.att || id == t.frame || f.released) continue;
    root += f.bytes;
    if (f.master) child += f.bytes;
  }
  for (const auto& [key, h] : outHolds) {
    if (key.first != t.att || key.second == t.frame) continue;
    if (const auto f = frames.find(key.second); f != frames.end() && !f->second.released) continue;  // in its frame's
    root += h.charge();
    if (h.master) child += h.charge();
  }
  if (root <= cfg.core.frameLimit &&
      !(t.child && cfg.core.reserveForm == ReserveForm::Standing &&
        child > cfg.core.frameLimit - std::min(cfg.core.frameLimit, cfg.core.reserveBytes)))
    return "return: false frame finality: the simultaneous charges fit";
  if (mode(t) < 16) return "return: false frame finality: this was not a cold no-loan round";
  return {};
}

std::string World::check(const Core& core) const {
  if (!violation.empty()) return violation;
  {
    bool placement = false, grow = false;
    for (const auto& [id, f] : frames)
      if (!f.released && f.att == core.winnerAttempt()) {
        placement |= f.waiting;
        grow |= bool(f.growReq);
      }
    if (placement && grow) return "two waits: the layer holds the winner's growth and placement";
  }
  if (std::string v = core.waitHolds(); !v.empty()) return v;  // S4's waits
  for (const auto& [id, r] : core.attemptRecords())
    if (core.pinsSet(id) && core.phase(id) >= Phase::Eligible && core.phase(id) <= Phase::Committed)
      return "resident: attempt " + std::to_string(id) + " is finished and still holds its set";
  if (std::string v = core.indexFault(); !v.empty()) return "index: " + v + " are not what a step walks";
  if (std::string v = checkDry(core); !v.empty()) return v;
  if (const auto left = core.finishedClaims(); !left.empty())
    return "claims: key " + std::to_string(left.front()) + "'s generation has ended and no attempt names it, and its claim stands";
  for (const auto& [id, inst] : insts)
    for (const Key k : core.waitsOn(id))
      if (std::ranges::find(inst.reads, k, &Generation::first) == inst.reads.end())
        return "reads: attempt " + std::to_string(id) + " waits for key " + std::to_string(k) + ", which its instance doesn't read";
  if (const auto left = core.unmadeClaims(); !left.empty())
    return "claims: key " + std::to_string(left.front()) + " is held by an instance that doesn't make it";
  if (cfg.requireKeptRetry && counters(core).cold) return "device retry: judged final before a completed return's Room";
  if (errorCount != injected) return "no refusal: the layer counted an error no world injected";
  // A commit cannot be recalled once its check has run: a position whose commit won is delivered by an attempt that
  // nothing ended. Its record names no cause, and while the core holds it, it is not dead.
  for (const auto& [k, pr] : core.positionRecords()) {
    if ((pr.end != End::Committed && pr.end != End::Delivered) || !pr.by) continue;
    const auto ar = core.attemptRecords().find(pr.by);
    const std::string which = "delivered: position " + std::to_string(std::get<2>(k)) + " of job " +
                              std::to_string(std::get<0>(k)) + " was delivered by attempt " + std::to_string(pr.by);
    if (ar != core.attemptRecords().end() && ar->second.cause != Cause::None)
      return which + ", whose record names the cause " + name(ar->second.cause);
    if (core.phase(pr.by) != Phase::Gone && core.attemptDead(pr.by)) return which + ", which the core holds dead";
  }
  // A cancel the core took while its attempt lived ends it Cancelled, unless its commit won (a pending cancel's answer
  // decides): whatever else ends it after the cancel, its job's stop included, the cancel is the first cause.
  for (AttemptId att : cancelTaken) {
    bool won = false;
    for (const Commit& c : commits) won |= c.att == att;
    if (won) continue;
    const auto ar = core.attemptRecords().find(att);
    const Cause c = ar == core.attemptRecords().end() ? Cause::None : ar->second.cause;
    if (c != Cause::None && c != Cause::Cancelled)
      return "cancel: attempt " + std::to_string(att) + ", cancelled while it lived, is recorded " + name(c);
    if (c == Cause::None && core.attemptDead(att))
      return "cancel: attempt " + std::to_string(att) + ", cancelled while it lived, ended with no cause";
  }
  // The third form: the pool never holds more than its root's limit, idle and freeing chunks counted.
  if (cfg.pooled && held3() > cfg.core.frameLimit)
    return "pool-bound: the frame pool holds " + std::to_string(held3()) + " bytes, above its limit of " +
           std::to_string(cfg.core.frameLimit);
  // S5 (B17): no master item admitted while an edit item is admissible; no master unit granted while an edit attempt is
  // not yet submitted (a master lent an edit's class is edit work).
  if (counters(core).masterAdmitsUnderEdit)
    return "class: a master asked for admission while an edit item was admissible";
  if (counters(core).masterSubmitsUnderEdit)
    return "class: a master unit was granted while an edit attempt was not yet submitted";
  // S5's load guard: no master admission or submission asked while it pauses master work.
  if (counters(core).masterAdmitsPaused || counters(core).masterSubmitsPaused)
    return "load: master work was admitted or submitted while the load guard paused it";
  if (lastCoreStep)
    if (std::string v = coverCheck(core); !v.empty()) return v;
  // S4's winner's room: an attempt parked behind a refused bind ahead of it holds no frame (it waits for a position whose
  // record may need that frame, and that position cannot take it).
  if (const std::vector<AttemptId> h = core.parkedHolders(); !h.empty())
    return "park: attempt " + std::to_string(h.front()) + " is parked behind a refused bind holding a frame";
  // S4's cover rule: a readmission it defers is judged again at every step, so none sleeps past the room covering both
  // needs, its becoming the winner, or the winner ending or its need changing.
  if (counters(core).coverNeedsAbove)
    return "cover-need: a refused bind's learned need is above the limit of the budget that refused it";
  if (const std::vector<AttemptId> d = core.staleCoverDeferrals(); !d.empty())
    return "cover-wait: attempt " + std::to_string(d.front()) + " is deferred by the cover rule past its end";
  // S3, S5: trust that can be asked is asked, and a loss is acted on, at the step that makes it so.
  // (A walk takes a claim over between two steps, and its end is one.)
  if (lastCoreStep) {
    if (const std::vector<AttemptId> d = core.unaskedTrust(); !d.empty())
      return "due: attempt " + std::to_string(d.front()) + " made a product that could be asked about and is not";
    if (const std::vector<AttemptId> d = core.unheardLosses(); !d.empty())
      return "due: attempt " + std::to_string(d.front()) + " read a product that is lost, and goes on as if it were not";
  }
  // S4: what a position has for being the winner ends when it is the winner no more, whatever passed the lead.
  for (const auto& [pos, what] : core.leadHolds())
    if (std::optional(pos) != winnerPosition(core))
      return "lead: " + what + " stays with position " + std::to_string(std::get<2>(pos)) + " of job " +
             std::to_string(std::get<0>(pos)) + ", which is not the winner";
  // S4: a device turn has an end. It stands only from its winner's placement ticket's Room to that retry's answer.
  if (const AttemptId turn = core.deviceTurn(); turn && turn != turnOf)
    return "device turn: attempt " + std::to_string(turn) + " holds it past its retry's answer";
  if (const AttemptId turn = core.productTurn(); turn && core.phase(turn) != Phase::Instantiating)
    return "device turn: attempt " + std::to_string(turn) + " holds it with no walk of its own out";
  // S4's hold is for the current winner only, holds exactly those that lost to it on the device, or by its frame budget once it
  // has begun again there, and what it holds has nothing the winner could wait for.
  if (const auto held = core.heldOut(); !held.empty() || !lostOut.empty()) {
    if (core.heldFor() && core.heldFor() != winnerPosition(core))
      return "hold: a position is held for one that is not the current winner";
    std::set<Core::PositionKey> now(held.begin(), held.end());
    // By the frame budget: one of its attempts was made to let go of what it held.
    if (core.winnerStarved())
      std::erase_if(now, [&](const auto& at) {
        return !lostOut.contains(at) && std::ranges::any_of(core.attemptRecords(), [&](const auto& r) {
          return pk(r.second.job, r.second.stream, r.second.pos) == at && r.second.cause != Cause::None;
        });
      });
    if (now != lostOut)
      return "hold: the positions held are not those that lost to the winner (" + std::to_string(held.size()) +
             " held, " + std::to_string(lostOut.size()) + " lost on the device)";
    for (const auto& [j, st, pos] : held) {
      const AttemptId id = core.current(j, st, pos);
      if (id && !core.attemptDead(id) && core.phase(id) != Phase::Candidate)
        return "hold: attempt " + std::to_string(id) + " of a held position is past its candidate step";
    }
  }
  if (!tickets.empty())
    if (std::string v = returnCheck(core); !v.empty()) return v;
  // Progress inside a run: every attempt id is new, so a cycle of attempts that makes no progress never revisits a
  // state; it shows here as a position that keeps taking attempts.
  {
    std::map<std::tuple<JobId, std::uint32_t, std::uint32_t>, std::uint32_t> perPos;
    for (const auto& [id, r] : core.attemptRecords())
      if (++perPos[{r.job, r.stream, r.pos}] > cfg.attemptBound)
        return "progress: position " + std::to_string(r.pos) + " of job " + std::to_string(r.job) + " took more than " +
               std::to_string(cfg.attemptBound) + " attempts" + [&] {
                 // Every attempt with its position and cause (built only on a violation: it reads the path).
                 std::string l = "\n  attempts:";
                 for (const auto& [i, a] : core.attemptRecords())
                   l += " " + std::to_string(i) + "=job" + std::to_string(a.job) + "/pos" + std::to_string(a.pos) +
                        (a.cold ? "/cold" : "") + ":" + name(a.cause);
                 return l;
               }();
  }
  // Single flight: one live producer of a key's current generation at a time.
  for (const auto& [key, c] : core.claims()) {
    std::uint32_t live = 0;
    for (const Rec& r : recs)
      if (std::ranges::count(r.writes, Generation{key, c.gen}) && !r.doneSent && r.state != Rec::State::Refused) ++live;
    if (live > 1) return "single flight: two live producers of one generation";
  }
  // Credit: the ledger's backlog covers every master act on the queue, its grants and its debts (S6).
  std::uint64_t outstanding = 0;
  for (const Sub& s : subs)
    if (!s.final) outstanding += s.estimate;
  for (Req c : queuedCopies) outstanding += copyEstimate(c);
  if (core.ledger().backlog < outstanding)
    return "credit: the backlog (" + std::to_string(core.ledger().backlog) + ") is below the master work on the queue (" +
           std::to_string(outstanding) + ")";
  return {};
}

std::string World::refusedEnd(const Core& core, AttemptId att) const {
  const auto ar = core.attemptRecords().find(att);
  if (ar == core.attemptRecords().end()) return "stopped: attempt " + std::to_string(att) + ", refused at its job's stop, has no record";
  const AttemptRecord& r = ar->second;
  const Cause want = cancelTaken.count(att) || core.failure(r.job) == Failure::Cancelled ? Cause::Cancelled : Cause::Stopped;
  const std::string which = "stopped: attempt " + std::to_string(att) + " of job " + std::to_string(r.job) +
                            ", its commit refused at the job's stop,";
  if (r.cause != want) return which + " is recorded " + name(r.cause) + ", not " + name(want);
  if (!core.attemptDead(att)) return which + " still lives";
  const auto pr = core.positionRecords().find(Core::positionKey(r.job, r.stream, r.pos));
  if (pr == core.positionRecords().end() || pr->second.end != End::Abandoned)
    return which + " left position " + std::to_string(r.pos) + " unabandoned";
  return {};
}

std::string World::checkFinal(const Core& core) const {
  for (const JobPlan& jp : cfg.jobs) {
    const JobId j = jp.spec.id;
    if (!core.jobDone(j)) return "progress: job " + std::to_string(j) + " never finished (a wait with no exit)";
    const Failure f = core.failure(j);
    switch (f) {
      case Failure::None:
        for (std::uint32_t s = 0; s < jp.spec.streams.size(); ++s) {
        const auto o = open.find({j, s});
        if (o != open.end() && !o->second.closed) return "progress: job " + std::to_string(j) + " finished with a stream open";
        if (jp.spec.streams[s].makesFor) {
          for (std::uint32_t p = 0; p < core.positions(j, s); ++p) {
            const auto it = core.positionRecords().find(Core::positionKey(j, s, p));
            if (it == core.positionRecords().end() || it->second.end == End::None)
              return "progress: job " + std::to_string(j) + " finished with something still to be made ahead";
          }
          continue;
        }
        const std::uint32_t planned = o == open.end() ? jp.spec.streams[s].positions : o->second.positions;
        if (core.committed(j, s) != planned)
          return "progress: job " + std::to_string(j) + " finished without every position committed";
        // The record: each position delivered by the attempt that committed it, its GPU completion, its commit check
        // and its sink's completion all recorded (their order is judged as each is written: recordStep).
        for (std::uint32_t p = 0; p < planned; ++p) {
          const auto it = core.positionRecords().find(Core::positionKey(j, s, p));
          if (it == core.positionRecords().end()) return "record: a committed position has no record";
          const PositionRecord& r = it->second;
          if (r.end != End::Delivered || !r.by) return "record: a committed position does not end delivered";
          if (!core.attemptRecords().count(r.by)) return "record: the committing attempt has no record";
          if (core.attemptRecords().at(r.by).job != j)
            return "record: position " + std::to_string(p) + " of job " + std::to_string(j) +
                   " is recorded as committed by an attempt of job " +
                   std::to_string(core.attemptRecords().at(r.by).job) + " (position keys collided)";
          if (!r.gpuDoneNs || !r.commitNs || !r.sinkDoneNs)
            return "record: position " + std::to_string(p) + " of job " + std::to_string(j) +
                   ": its GPU completion, commit and sink completion are not all recorded (" +
                   std::to_string(r.gpuDoneNs) + ", " + std::to_string(r.commitNs) + ", " +
                   std::to_string(r.sinkDoneNs) + ")";
        }
        }
        break;
      case Failure::Incident:
        if (!injected) return "progress: a job failed by an incident no world injected";
        break;
      case Failure::Impossible:  // its judgement's text and its attempts are judged where it fails (deviceFinality)
        if (!cfg.impossibleAllowed) return "progress: a job failed as impossible: " + core.failureText(j);
        break;
      case Failure::OthersHold:
        if (!cfg.othersBytes) return "progress: a job gave up waiting for memory that no other program held";
        break;
      case Failure::DrainFailed:
        if (!cfg.drainFailAllowed) return "progress: a drain failed whose consumer releases";
        break;
      case Failure::HoldRefused:
        if (!cfg.refuseHolds) return "progress: a job failed by a hold's refusal: " + core.failureText(j);
        break;
      case Failure::Cancelled: break;
      case Failure::RetryLimit:
        if (cfg.retriesRunOut) break;
        return "progress: a job failed by the retry bound";
      case Failure::Instantiation:
        if (j == cfg.badWriter) break;
        [[fallthrough]];
      default: return std::string("progress: a job failed by ") + name(f) + ": " + core.failureText(j);
    }
    // A stopped job at quiescence: each attempt that won a commit delivered its position (Delivered: every event has
    // run), with no cause and no death; every position no commit won is abandoned. (A live attempt whose commit was
    // refused at the stop is judged in that step, refusedEnd: what it reads is final from then on, recordStep.)
    if (f != Failure::None) {
      for (std::uint32_t s = 0; s < jp.spec.streams.size(); ++s)
        for (std::uint32_t p = 0; p < core.positions(j, s); ++p) {
          const Commit* won = nullptr;
          for (const Commit& c : commits)
            if (c.job == j && c.stream == streamOfJob(j) + s && c.pos == p) won = &c;
          const auto it = core.positionRecords().find(Core::positionKey(j, s, p));
          const std::string which = "stopped: position " + std::to_string(p) + " of job " + std::to_string(j);
          if (jp.spec.streams[s].makesFor) {
            if (it == core.positionRecords().end() || it->second.end == End::None) return which + ", which makes products ahead, has no end";
          } else if (won) {
            const std::string by = which + ", committed by attempt " + std::to_string(won->att);
            if (it == core.positionRecords().end() || it->second.end != End::Delivered || it->second.by != won->att)
              return by + ", does not end delivered by it";
            const auto ar = core.attemptRecords().find(won->att);
            if (ar == core.attemptRecords().end()) return by + ", has no record of that attempt";
            if (ar->second.cause != Cause::None) return by + ", names the cause " + name(ar->second.cause);
            if (core.phase(won->att) != Phase::Gone && core.attemptDead(won->att)) return by + ", which the core holds dead";
          } else if (it == core.positionRecords().end() || it->second.end != End::Abandoned) {
            return which + " was never committed and does not end abandoned";
          }
        }
    }
  }
  if (std::string v = checkNothingHeld(core); !v.empty()) return v;
  std::uint64_t loads = 0;
  for (const auto& [id, n] : loadedTimes) loads += n;
  if (loads > cfg.loadsAtMost) return "resident: loaded again what was there";
  // Shutdown can precede the device owner's last resident release. This
  // late delivery is no longer an action on the scheduler's FIFO.
  if (residentUsed && lateAccess == LateAccess::Borrowed)
    return "lifetime: use-after-free of the retired inbox by a late product callback";
  return {};
}

// An open stream with nothing left to draw: a state that only more of it, its end or an injection leaves. All it was
// given is drawn, and nothing is held for it.
std::string World::checkDry(const Core& core) const {
  if (open.empty()) return {};
  bool waits = false;
  for (const Action& a : actions(core)) {
    if (a.kind == Action::Kind::Extend || a.kind == Action::Kind::Close) waits = true;
    else if (!injection(a.kind)) return {};
  }
  if (!waits) return {};
  for (const JobPlan& jp : cfg.jobs)
    for (std::uint32_t s = 0; s < jp.spec.streams.size(); ++s) {
      const auto o = open.find({jp.spec.id, s});
      if (core.jobDone(jp.spec.id) || (o != open.end() && core.committed(jp.spec.id, s) == o->second.positions)) continue;
      if (o == open.end() && core.committed(jp.spec.id, s) == (jp.spec.streams[s].makesFor ? core.positions(jp.spec.id, s) : jp.spec.streams[s].positions))
        continue;
      return "progress: stream " + std::to_string(s) + " of job " + std::to_string(jp.spec.id) + " stands with a position to draw";
    }
  return checkNothingHeld(core);
}

std::string World::checkNothingHeld(const Core& core) const {
  if (!frames.empty()) return "no leak: a frame was never released";
  if (!outHolds.empty()) return "no leak: a readback hold was never dropped";
  for (const auto& ss : surfaces)
    for (const Surface& s : ss)
      if (s.state == Surface::State::Bound || s.state == Surface::State::Finished)
        return "no leak: a surface was never returned";
  if (!queuedCopies.empty()) return "no leak: a queued copy was never carried";
  if (!roomWaiters.empty() || !residentWaiters.empty() || !productWaiters.empty() || !deviceAdmits.empty() ||
      !deviceLoads.empty())
    return "no leak: a room waiter the layer keeps was never called";
  if (core.ledger().backlog || !core.ledger().grants.empty()) return "no leak: credit was never returned";
  if (!core.atRest()) return "no leak: an attempt still holds something";
  if (core.liveSets()) return "no leak: a set nobody names or holds is live";
  if (core.residentHeld() != residentUsed) return "charge: the core counts other resident bytes than the budget";
  for (const Rec& r : recs)
    if (!r.doneSent && r.state != Rec::State::Refused) return "no leak: a recording never ended";
  return {};
}

// ---- The record's checks ----------------------------------------------------------------------------------------
//
// The core's record (its position and attempt records, a failed job's text) is left out of Core::digest: its decisions
// read it in two places only (digestRecord). The checks read it, and the exploration judges checkFinal once per digested final state and expands the
// descendants of a merged state once, so a check that read a record value an earlier step wrote would judge whichever
// of two merged paths came first. Each check reads only what the digest keeps of the record (digestRecord, a compact
// projection) and what the action under judgement wrote (recordStep, against the record as the action found it).

World::RecordsBefore World::recordsBefore(const Core& core) const {
  RecordsBefore b;
  for (const auto& [k, r] : core.positionRecords())
    b.positions.emplace(k, Stamps{r.gpuDoneNs, r.commitNs, r.sinkDoneNs});
  b.attempts.assign(core.attemptRecords().begin(), core.attemptRecords().end());
  for (const JobPlan& jp : cfg.jobs) b.failures.push_back(core.failure(jp.spec.id));
  for (const auto& [key, c] : core.claims())
    if (standing(core, {key, c.gen})) b.standing.emplace_back(key, c.gen);
  return b;
}

// What the core names as passed in this action is what a store has to look at, and all of it: every generation that stood
// before the action and stands no more, and none that stands.
std::string World::passedStep(Core& core, const RecordsBefore& before) const {
  const std::vector<Generation> named = core.takePassed();
  const auto which = [](const Generation& kg) {
    return "passed: generation " + std::to_string(kg.second) + " of key " + std::to_string(kg.first);
  };
  for (const Generation& kg : before.standing)
    if (!standing(core, kg) && std::ranges::count(named, kg) != 1) return which(kg) + " passed and was not named once";
  for (const Generation& kg : named)
    if (standing(core, kg)) return which(kg) + " was named and stands";
  return {};
}

std::string World::recordStep(const Core& core, const RecordsBefore& before, std::optional<std::uint64_t> eventNs) const {
  // A position's three timestamps: each written from the event of the core step that writes it (the record's clock:
  // events are taken in the order they were posted, so a later write is never earlier), the GPU completion before the
  // commit and the commit before the sink's completion. Which of them are present is digested; their order is judged
  // here, as each is written.
  for (const auto& [k, r] : core.positionRecords()) {
    const auto bi = before.positions.find(k);
    const Stamps p = bi == before.positions.end() ? Stamps{} : bi->second;
    const bool gpu = r.gpuDoneNs != p.gpuDoneNs, commit = r.commitNs != p.commitNs, sink = r.sinkDoneNs != p.sinkDoneNs;
    if (!gpu && !commit && !sink) continue;
    const std::string which = "record: position " + std::to_string(std::get<2>(k)) + " of job " +
                              std::to_string(std::get<0>(k)) + ": its GPU completion, commit and sink completion ";
    const std::string at = " (" + std::to_string(r.gpuDoneNs) + ", " + std::to_string(r.commitNs) + ", " +
                           std::to_string(r.sinkDoneNs) + ")";
    if ((gpu && r.gpuDoneNs != eventNs) || (commit && r.commitNs != eventNs) || (sink && r.sinkDoneNs != eventNs))
      return which + "are not stamped with their step's event time" + at;
    if ((gpu && (p.commitNs || p.sinkDoneNs)) || (commit && (!r.gpuDoneNs || p.sinkDoneNs)) ||
        (sink && (!r.gpuDoneNs || !r.commitNs)))
      return which + "are out of order" + at;
  }
  // An attempt's record: who it is never changes, and its first cause, once stamped, is final. The cancel check and a
  // refusal at the stop (refusedEnd) judge a cause where it is stamped and rely on this from then on.
  for (const auto& [id, b] : before.attempts) {
    const auto it = core.attemptRecords().find(id);
    if (it == core.attemptRecords().end()) return "record: attempt " + std::to_string(id) + " lost its record";
    const AttemptRecord& r = it->second;
    if (r.job != b.job || r.stream != b.stream || r.pos != b.pos || r.cold != b.cold)
      return "record: attempt " + std::to_string(id) + "'s record changed its position or its mode";
    if (b.cause != Cause::None && r.cause != b.cause)
      return "cause: attempt " + std::to_string(id) + ", recorded " + name(b.cause) + ", is restamped " + name(r.cause) +
             " (a first cause is final)";
  }
  // A job failed as impossible: its judgement's text is the step's (a failed job's text is not digested).
  for (std::size_t i = 0; i < cfg.jobs.size(); ++i)
    if (before.failures[i] == Failure::None && core.failure(cfg.jobs[i].spec.id) == Failure::Impossible)
      if (std::string v = deviceFinality(core, cfg.jobs[i]); !v.empty()) return v;
  return {};
}

// The owner's judgement of a job failed as impossible under device pressure, in the step that fails it: it names the
// holdings and the device's report, and its position's refusal repeated on exactly one fresh ask.
std::string World::deviceFinality(const Core& core, const JobPlan& jp) const {
  if (!cfg.impossibleAllowed || !cfg.deviceLimit ||
      (cfg.passOpen != WorldConfig::PassOpen::None && jp.positions.front().ranges.empty()))
    return {};
  const JobId j = jp.spec.id;
  const std::string why = core.failureText(j);
  if (why.find("device") == std::string::npos || why.find("resident") == std::string::npos ||
      why.find("pinned product") == std::string::npos)
    return "device finality: missing holdings in the owner's judgement: " + why;
  const auto& report = cfg.core.reportedBudget;
  const auto budget =
      report ? std::to_string(report) + " bytes (as the device reported it at open)" : "not reported by the device";
  if (why.find(budget) == std::string::npos) return "device finality: missing device report: " + why;
  // Its refusal stood through a dry reclaim, and repeated on the one fresh ask after it: a cold round's. Rounds the
  // position lost to another in between count for nothing.
  const auto failed = core.committed(j, 0);
  const auto quiet = quietAt.find(pk(j, 0, failed));
  if (quiet == quietAt.end()) return "device finality: no refusal of the position stood through a dry reclaim";
  std::size_t asks = 0;
  for (const auto& [id, a] : core.attemptRecords())
    asks += a.job == j && a.pos == failed && id > quiet->second && a.cold && a.cause != Cause::Revoked &&
            a.cause != Cause::BindRefused && a.cause != Cause::HolderEnds;
  if (asks != 1) return "device finality: the position did not have exactly one fresh ask after its judgement";
  for (const auto& [id, r] : ranges)
    if (!std::ranges::count(jp.positions.at(failed).ranges, id, &RangeNeed::id))
      return "device finality: range " + std::to_string(id) + " still stood, which its position does not need";
  AttemptId last = 0;
  for (const auto& [id, a] : core.attemptRecords())
    if (a.job == j && a.pos == failed) last = std::max(last, id);
  if (notLastAsks.contains(last)) return "device finality: the engine was not told that its refusal ends the job";
  return {};
}

// What the checks read of the record after the step that wrote it. Per position record: its end, the attempt that
// committed it and which of its timestamps are present (their values are judged as each is written, recordStep). Per
// attempt record: who it is (its position and mode) and its cause. That is every attempt ever admitted, gone ones too:
// the progress bound and device finality count a position's attempts, the core reads whether a position had one (a
// re-admission is cold) and a published range's maker's job (the owner's judgement), and the world reads the job of a
// recording's attempt; digesting only the attempts not gone would save 0.19% of the model's states and leave each
// of those reads to an argument. And the cancels taken of attempts not gone (a gone one's cause is final, recordStep).
void World::digestRecord(std::vector<std::uint64_t>& w, const Core& core) const {
  w.push_back(0x5e00);
  for (const auto& [k, r] : core.positionRecords())
    w.insert(w.end(), {hk(k) ^ 0x5e02000000000000ull,
                       std::uint64_t(r.end) | std::uint64_t(r.gpuDoneNs != 0) << 4 | std::uint64_t(r.commitNs != 0) << 5 |
                           std::uint64_t(r.sinkDoneNs != 0) << 6 | std::uint64_t(r.by) << 8});
  for (const auto& [id, a] : core.attemptRecords())
    w.insert(w.end(), {id ^ 0x5e03000000000000ull, hk(pk(a.job, a.stream, a.pos)),
                       std::uint64_t(a.cold) | std::uint64_t(a.cause) << 1});
  for (AttemptId a : cancelTaken)
    if (core.phase(a) != Phase::Gone) w.push_back(a ^ 0x5e04000000000000ull);
}

static void digestEffect(const Effect& e, std::vector<std::uint64_t>& w, std::vector<std::size_t>& reqAt) {
  w.push_back(std::uint64_t(e.kind) | std::uint64_t(e.flag) << 8 | std::uint64_t(e.noLoan) << 9 |
              std::uint64_t(e.waitOnRefusal) << 10 | std::uint64_t(e.remake) << 11 | std::uint64_t(e.productPressure) << 12);
  reqAt.push_back(w.size());
  w.push_back(rawOf(e.req));
  if (e.kind == Effect::Kind::Reclaim) {
    reqAt.push_back(w.size());
    w.push_back(rawOf(e.probe));
    w.push_back(e.detach.size());
    for (Req q : e.detach) {
      reqAt.push_back(w.size());
      w.push_back(rawOf(q));
    }
  }
  w.push_back(std::uint64_t(e.att) << 32 | e.unit << 16 | e.round);
  w.push_back(e.frame ^ e.range << 20);
  for (const RangeId id : e.ranges) w.push_back(id ^ 0x10ad00000000ull);
  w.push_back(e.value);
  w.push_back(std::uint64_t(e.stream) << 32 | e.pos);
  for (const Effect::Entry& en : e.entries) w.push_back(std::uint64_t(en.att) << 32 | en.unit << 16 | en.round);
}

void World::digest(std::vector<std::uint64_t>& w, std::vector<std::size_t>& reqAt, const Core& core) const {
  // A request token: its value now, ranked by hashOf among every token present in core and world (core.h's Req).
  const auto R = [&](Req r) {
    reqAt.push_back(w.size());
    w.push_back(rawOf(r));
  };
  if (cfg.digestTally) TallyView(core.tally()).words(w);
  // An event's tag (the processed count when it read the error count) matters only by its order against the core's
  // attribution marks and the other tags: hash its rank among them, not its value (which grows every step).
  // A job's lastLive is read only against attributedTag_, which only ever takes a tag's value; tags are the queued
  // events' (those the core reads: readsTag) or sampled later from the clock (processed). A lastLive below all of those
  // reads below every value it will ever meet: it is hashed as none (0), as a job that was never live is, or a new
  // job's 0 would rank apart from it.
  std::vector<std::uint64_t> clocks = core.attributionMarks();
  std::uint64_t floor = std::min(clocks[0], core.processed());
  for (const Event& e : events)
    if (readsTag(e)) floor = std::min(floor, e.tag);
  for (std::size_t i = 1; i < clocks.size(); ++i)
    if (clocks[i] < floor) clocks[i] = 0;
  std::vector<std::uint64_t> marks = clocks;
  // The clock future tags are sampled from: a job's lastLive can equal it (the job went idle on the last step), and a
  // tag taken now then compares equal, not greater. Its rank, not its value.
  marks.push_back(core.processed());
  for (const Event& e : events)
    if (readsTag(e)) marks.push_back(e.tag);
  std::sort(marks.begin(), marks.end());
  marks.erase(std::unique(marks.begin(), marks.end()), marks.end());
  const auto rank = [&](std::uint64_t t) {
    return std::uint64_t(std::lower_bound(marks.begin(), marks.end(), t) - marks.begin());
  };
  for (std::uint64_t m : clocks) w.push_back(rank(m) ^ 0x3300000000ull);
  w.push_back(rank(core.processed()) ^ 0x3400000000ull);
  auto ev = [&](const Event& e) {
    w.push_back(std::uint64_t(e.kind) | std::uint64_t(e.answer) << 8 | std::uint64_t(e.refusal) << 12 |
                std::uint64_t(e.outcome) << 16 | std::uint64_t(e.commit) << 20 | std::uint64_t(e.flag) << 24 |
                std::uint64_t(e.retry) << 25 | std::uint64_t(e.reject) << 26 | std::uint64_t(e.holdRefused) << 27 |
                std::uint64_t(e.over) << 28);
    R(e.req);
    w.push_back(std::uint64_t(e.att) << 32 | e.unit << 16 | e.round);
    w.push_back(e.serial);
    w.push_back(e.value);
    w.push_back(e.errors);
    w.push_back(e.frame);
    w.push_back(std::uint64_t(e.stream) << 32 | e.pos);
    w.push_back(e.job);  // a cancel names only its job
    w.push_back(e.reserved);
    if (e.kind == Event::Kind::Instantiated && e.answer == Answer::Wait)
      w.insert(w.end(), {std::uint64_t(e.obstacle), e.productHeld, e.productLimit, e.demand});
    if (e.kind == Event::Kind::Recorded) {
      w.push_back(e.passOpen);
      w.push_back(std::uint64_t(e.obstacle));
      w.push_back(e.placementBytes);
    }
    if (e.returning) w.push_back(0x5a17800000000000ull);
    if (e.shares[0].chunk) w.insert(w.end(), {0x5a17900000000000ull ^ e.shares[0].chunk, e.shares[0].bytes, e.shares[0].size << 1 | e.shares[0].stands});
    if (e.room) {
      const auto& d = *e.room;
      w.insert(w.end(), {0x5a17000000000000ull, d.pendingFrees, d.makersInFlight, d.idleBytes, d.stagingBytes,
                         d.spareRanges, d.pinnedProducts});
    }
    w.push_back(e.units.size());
    for (const UnitSpec& u : e.units) {
      w.push_back(u.bytes << 8 ^ u.continues);
      if (u.share[0]) w.push_back(u.share[0] ^ 0x4057200000000000ull);
      if (u.unjudged) w.push_back(0x4057300000000000ull);
      if (!u.producer)
        for (const Key k : u.publishes) w.push_back(k ^ 0x4057100000000000ull);
    }
    for (Req c : e.copies) R(c);
    for (Req q : e.detached) w.push_back(0x7793), R(q);
    if (readsTag(e)) w.push_back(rank(e.tag) ^ 0x4400000000ull);
    for (const IncidentNote& n : e.incidents) {
      w.insert(w.end(), {0x6666, n.recording, std::uint64_t(n.pendingNext)});
      for (Serial s : n.serials) w.push_back(s);
    }
  };
  auto ef = [&](const Effect& e) { digestEffect(e, w, reqAt); };
  if (cfg.core.mastersAhead) w.push_back(quiet);  // editsLive: the core's jobs say it
  w.push_back(0x1111);
  for (const Event& e : events) ev(e);
  w.push_back(0x2222);
  for (const Effect& e : sched) ef(e);
  w.push_back(0x3333);
  {  // the pool is a multiset: order its digests
    // Sorted by their words with the tokens raw: the rank keeps every order between tokens (0 included), and a token
    // sits at the same index in every effect's words, so the order is the one the ranked words would give.
    std::vector<std::pair<std::vector<std::uint64_t>, std::vector<std::size_t>>> ps;
    for (const Effect& e : pool) {
      std::vector<std::uint64_t> one;
      std::vector<std::size_t> at;
      std::swap(one, w);
      std::swap(at, reqAt);
      ef(e);
      std::swap(one, w);
      std::swap(at, reqAt);
      ps.emplace_back(std::move(one), std::move(at));
    }
    std::sort(ps.begin(), ps.end());
    for (const auto& [p, at] : ps) {
      for (std::size_t k : at) reqAt.push_back(w.size() + k);
      w.insert(w.end(), p.begin(), p.end());
    }
  }
  w.push_back(0x4444);
  for (const Effect& e : preparing) ef(e);
  for (const auto& q : streamQ) {
    w.push_back(0x5555);
    for (const Effect& e : q) ef(e);
  }
  w.push_back(0x6666);
  for (const auto& [id, f] : frames) {
    w.insert(w.end(), {id, f.att, f.bytes, std::uint64_t(f.released | f.fragmented << 1 | f.toppedUp << 2 | f.master << 3 | f.window << 4 | f.returned << 5 | f.windowShortfall << 6 |
                                    std::uint64_t(f.returnsUsed) << 8), f.liveRecs,
                       f.growBytes, f.held});
    if (f.noLoan) w.push_back(0x5a1b000000000000ull);
    if (f.chunk) w.insert(w.end(), {0x5a1b800000000000ull ^ f.chunk, f.share, f.chunkSize});
    if (f.topped) w.push_back(0x5a21000000000000ull ^ f.topped);
    R(f.growReq);
    R(f.placement);
    if (f.passOpens) w.push_back(0x5a1a000000000000ull | f.passOpens);
    if (f.refused) w.push_back(0x5a16000000000000ull | std::uint64_t(f.deviceEntered) | std::uint64_t(f.onRoot) << 32 |
                                std::uint64_t(f.waiting) << 1);
  }
  for (const auto& [key, h] : outHolds) {
    w.insert(w.end(), {0x5a22000000000000ull ^ key.first, key.second, hk(h.position),
                       std::uint64_t(h.master | h.announced << 1 | h.inIo << 2 | h.finished << 3) |
                           std::uint64_t(h.holds) << 8});
    for (const auto& [at, c] : h.chunks) w.insert(w.end(), {at, c.first, c.second});
  }
  w.push_back(nextFrame);
  w.push_back(frameUsed);
  if (nextChunk) w.insert(w.end(), {0x5a1b900000000000ull ^ sharedChunk, sharedBytes, nextChunk});
  for (const auto& [r, a] : shareAsks) R(r), w.insert(w.end(), {a.share << 1 | a.noLoan, a.att});
  if (cfg.deviceLimit) w.push_back(pendingDevice);
  if (cfg.checkDeviceTurn) w.push_back(waitingForRetryAnswer | splitReturn << 1);
  for (const auto& [req, t] : tickets) {
    R(req);
    const auto& [scope, pos, role] = t.key;
    w.insert(w.end(), {0x5a1cull, t.att, scope, hk(pos), role, t.frame, t.bytes, t.child, t.growth, t.generation});
  }
  for (const auto& [q, t] : retryTurns) {
    R(q);
    w.insert(w.end(), {0x5a1eull, t.att, std::get<0>(t.key), std::get<2>(t.key), t.generation});
  }
  if (turnLoad) w.push_back(0x5a31000000000000ull);
  if (turnOf) w.insert(w.end(), {0x5a1full, turnOf, turnFrame, std::uint64_t(turnDevice) | std::uint64_t(walksOnly) << 1});
  for (Req r : walksBefore) w.push_back(0x5a2full), R(r);
  if (lostTo) w.push_back(hk(*lostTo) ^ 0x5a21000000000000ull);
  for (const auto& k : lostOut) w.push_back(hk(k) ^ 0x5a22000000000000ull);
  for (const auto& [k, by] : revokedFor) {
    w.push_back(hk(k) ^ 0x5a30000000000000ull);
    for (JobId j : by) w.push_back(j);
  }
  for (const auto& [k, rung] : frontier) {
    const auto& [scope, pos, role] = k;
    w.insert(w.end(), {0x5a1dull, scope, hk(pos), role, rung.at | std::uint64_t(rung.again) << 32 | std::uint64_t(rung.told) << 33, rung.att});
  }
  for (const auto& [k, age] : unserved) w.push_back(hk(k) ^ 0x5a20000000000000ull), w.push_back(age);
  if (cfg.pooled) {
    if (pressure) w.push_back(0x1d29000000000000ull);
    const auto part = [](const Part& c, std::uint64_t tag) { return tag ^ std::uint64_t(c.first) << 48 ^ c.second; };
    for (const Part& c : idle3) w.push_back(part(c, 0x1d1f000000000000ull));
    for (const Part& c : freeing) w.push_back(part(c, 0x1d20000000000000ull));
    for (const auto& [id, f] : frames) {
      w.push_back(id ^ 0x1d21000000000000ull);
      for (const Part& c : f.phys) w.push_back(part(c, 0x1d22000000000000ull));
      for (std::uint64_t b : f.placed) w.push_back(b);
    }
    for (const auto& [k, n] : needs) {
      w.insert(w.end(), {std::uint64_t(std::get<0>(k)) ^ 0x1d23000000000000ull, hk(std::get<1>(k)), std::get<2>(k),
                         std::uint64_t(n.master) | std::uint64_t(n.fresh) << 1, n.job, n.charge});
      for (const Part& c : n.parts) w.push_back(part(c, 0x1d24000000000000ull));
    }
    for (const auto& [r, x] : waits3) {
      w.push_back(0x1d25000000000000ull);
      R(r);
      w.insert(w.end(), {std::uint64_t(x.noLoan) | std::uint64_t(x.master) << 1,
                         std::uint64_t(std::get<0>(x.owner)), hk(std::get<1>(x.owner)), std::get<2>(x.owner), x.att});
      for (const Part& c : x.parts) w.push_back(part(c, 0x1d26000000000000ull));
    }
    for (Req r : ready) w.push_back(0x1d27000000000000ull), R(r);
    for (const auto& [r, att] : besideRoom) w.push_back(0x1d28000000000000ull ^ att), R(r);
    for (const NeedKey& k : overtaken)
      w.insert(w.end(), {std::uint64_t(std::get<0>(k)) ^ 0x1d28000000000000ull, hk(std::get<1>(k)), std::get<2>(k)});
  }
  w.push_back(masterLimit);
  for (const auto& [f, o] : placing)
    w.insert(w.end(), {f ^ 0x91ac0000000ull, std::get<0>(o), std::uint64_t(std::get<1>(o)) << 32 | std::get<2>(o)});
  for (Req r : masterWaiters) w.push_back(0x3a5000000000ull), R(r);
  w.push_back(lateAdded);
  for (const auto& [k, o] : open) w.push_back(std::uint64_t(o.positions) << 1 | o.closed);
  for (const auto& [r, b] : roomWaiters) R(r), w.push_back(b);
  w.push_back(0x7777);
  for (Req r : residentWaiters) R(r);
  for (const auto& [at, n] : held)
    if (n.first || n.second)
      w.insert(w.end(), {0x7789, std::uint64_t(std::get<0>(at)) << 32 | std::uint64_t(std::get<1>(at)) << 16 | std::get<2>(at), n.first << 1 | std::uint64_t(n.second)});
  if (cfg.walksAtMost)
    for (const auto& [at, n] : walked)
      w.push_back(0x77a6), w.push_back(std::get<0>(at)), w.push_back(std::get<1>(at)), w.push_back(std::get<2>(at)), w.push_back(n);
  for (Req r : resolving) w.push_back(0x7787), R(r);
  for (const auto& [req, keys] : asked) {
    w.push_back(0x7790);
    R(req);
    for (const auto& [key, gen] : keys) w.insert(w.end(), {key, gen});
    w.push_back(refusedBytes.at(req));
  }
  for (const auto& [req, keys] : workerTails) {
    w.push_back(0x7791);
    R(req);
    for (const auto& [key, gen] : keys) w.insert(w.end(), {key, gen});
  }
  for (Req r : productWaiters) w.push_back(0x7788), R(r);
  for (Req r : deviceAdmits) w.push_back(0x77a1), R(r);
  for (Req r : deviceLoads) w.push_back(0x77a2), R(r);
  for (const auto& [k, att] : quietAt) w.push_back(hk(k) ^ 0x5a23000000000000ull), w.push_back(att);
  for (Req r : deviceProducts) w.push_back(0x7792), R(r);
  if (lateAccess != LateAccess::None) w.push_back(0x7794 + unsigned(lateAccess));
  for (AttemptId id : retiredInstances) w.push_back(0x7799000000000000ull ^ id);
  for (const auto& [k, gen] : evictedTrusted) w.insert(w.end(), {0x7789, k, gen});
  for (const Rec& r : recs)
    w.insert(w.end(), {std::uint64_t(r.att) << 32 | r.unit << 16 | r.round, r.frame,
                       std::uint64_t(r.submitted) | std::uint64_t(r.delivered) << 8 | std::uint64_t(r.state) << 16 |
                           std::uint64_t(r.failed) << 24 | std::uint64_t(r.doneSent) << 25,
                       r.pendingErrors, r.producer ? r.writes.front().second : 0, std::uint64_t(r.surface + 1)});
  for (const Rec& r : recs)
    if (!r.producer)
      for (const Generation& g : r.writes) w.push_back((g.first << 32 | g.second) ^ 0x4057200000000000ull);
  if (learned) w.push_back(0x77a0);
  for (AttemptId att : remade) w.push_back(0x77a5000000000000ull ^ att);
  for (const auto& [job, stream, pos] : untaught) w.insert(w.end(), {0x77a4, job, std::uint64_t(stream) << 32 | pos});
  for (const auto& [stream, pos] : bare) w.push_back(0x77a1), w.push_back(std::uint64_t(stream) << 32 | pos);
  w.push_back(0x8888);
  for (const Sub& s : subs)
    w.insert(w.end(), {s.serial, s.errors, std::uint64_t(s.hooks | s.final << 1 | s.rejected << 2) | std::uint64_t(s.outcome) << 4,
                       s.copies.size()});
  for (const Sub& s : subs) {
    for (Req c : s.copies) R(c);
    for (AttemptId att : s.rejectedBy) w.push_back(0x77a3000000000000ull ^ att);
  }
  for (const auto& [k, p] : products) w.insert(w.end(), {k.first, k.second, std::uint64_t(p.state) | p.tainted << 4 | p.early << 5, p.by, p.bytes});
  w.push_back(0x9999);
  for (const auto& ss : surfaces)
    for (const Surface& s : ss) w.insert(w.end(), {std::uint64_t(s.state), s.att, s.by});
  for (const auto& [id, r] : ranges) {
    w.insert(w.end(), {id, std::uint64_t(r.counted | r.staged << 1 | r.published << 2 | r.failed << 3 | r.queued << 5 | r.read << 6), r.gen,
                       r.staging, r.carrier});
    R(r.copy);
  }
  for (const auto& [id, n] : loadedTimes) w.push_back(id << 8 ^ n ^ 0x10ad100000000000ull);
  for (const auto& [id, gen] : failedRanges) w.push_back(id << 8 ^ gen ^ 0x10ad200000000000ull);
  for (const auto& p : described) w.push_back(hk(p) ^ 0x10ad300000000000ull);
  w.push_back(residentUsed);
  w.push_back(foreignResident);
  if (cfg.othersBytes) w.push_back(others);
  for (const Req q : triedBesideFree) R(q);
  for (Req c : queuedCopies) R(c);
  w.insert(w.end(), {errorCount, injected, idlePending, attributed});
  for (const Incident& i : incidents) {
    w.push_back(i.idle | i.carried << 1 | i.ownersKnown << 2);
    w.push_back(i.carrier);
    for (JobId j : i.owners) w.push_back(j);
    for (AttemptId a : i.atts) w.push_back(a ^ 0xaa00000000ull);
  }
  for (const auto& [j, g] : guards) {
    w.push_back(j << 1 | g.stopped);
    for (const auto& [p, a] : g.current) w.insert(w.end(), {hk(p), a});
    for (AttemptId a : g.cancelled) w.push_back(a ^ 0xcc00000000ull);
    for (const Core::PositionKey& p : g.committed) w.push_back(hk(p) ^ 0xdd00000000ull);
  }
  for (const Commit& c : commits) w.push_back(hk(pk(c.job, c.stream, c.pos)) ^ std::uint64_t(c.att) << 50);
  for (const auto& [a, i] : insts) {
    w.push_back(a | std::uint64_t(i.cold) << 60 | std::uint64_t(i.learned) << 61);
    for (const auto& [k, g] : i.reads) w.push_back(k << 32 | g);
    for (const auto& [k, g] : i.ahead) w.push_back((k << 32 | g) ^ 0xa4ead00000000000ull);
    for (const UnitPlan& p : i.plans) w.push_back(p.bytes | std::uint64_t(p.overflow) << 60);
    if (!i.units.empty() && !i.units.back().producer)
      for (const Generation& g : i.units.back().writes) w.push_back((g.first << 32 | g.second) ^ 0x4057000000000000ull);
  }
  for (const auto& [a, r] : roundsOf) w.push_back(std::uint64_t(a) << 32 | r);
  for (const Core::PositionKey& p : refusedPositions) w.push_back(hk(p));
  for (AttemptId a : holdsDiscarded) w.push_back(a ^ 0xee00000000ull);
  for (const auto& [r, s] : markTrusts) R(r), w.push_back(s), w.push_back(markRanges.contains(r) ? markRanges.at(r) : 0);
  w.insert(w.end(), {usedSubmissionFaults, usedLateFaults, usedRecordingErrors, usedIdle, usedEarly, usedResizes, usedRevokes,
                     usedCancels, usedUncommittable, usedDone, doneWindow, usedJobCancels, usedLetGoes, usedLoadSpikes, usedSyncGrow,
                     std::uint64_t(loadHigh), std::uint64_t(spun)});
  for (const IncidentNote& n : unread) {
    w.insert(w.end(), {0x7777, n.recording, std::uint64_t(n.pendingNext)});
    for (Serial s : n.serials) w.push_back(s);
  }
  for (Serial s : doneFaulted) w.push_back(s ^ 0x5500000000ull);
  digestRecord(w, core);
}

// S6's bound, from above: master work is granted only onto an empty backlog or within T_q of it (no backfill). The
// backlog the world sees when the act is executed is at most the one its grant was decided on (acts of the scheduler
// lane execute in order, and completions only lower it), so an act over the bound here was granted over it.
void World::creditBound(std::uint64_t work, bool copy) {
  if (!work || !violation.empty()) return;
  std::uint64_t outstanding = 0, copies = work;
  std::uint32_t masters = 0;
  for (const Sub& s : subs) {
    if (s.final) continue;
    outstanding += s.estimate;
    masters += s.master;
    for (Req c : s.copies) copies += copyEstimate(c);
  }
  for (Req c : queuedCopies) outstanding += copyEstimate(c), copies += copyEstimate(c);
  if (!outstanding || outstanding + work <= cfg.core.tq) return;
  // mastersAhead: that many other submissions, whatever the estimates; the copies ahead are bounded by themselves.
  if (cfg.core.mastersAhead && masters <= cfg.core.mastersAhead && (!copy || copies == work || copies <= cfg.core.tq)) {
    ++(copy ? witness_.copiesPastBound : witness_.waitsPastBound);
    return;
  }
  violation = std::string("credit: ") + (copy ? "a copy's commit" : "a submission's master work") + " of " +
              std::to_string(work) + " was granted over a backlog of " + std::to_string(outstanding) + " in " +
              std::to_string(masters) + " submissions (T_q " + std::to_string(cfg.core.tq) + ")";
}

// While an edit job is live, and until the quiet after the last one is over, nothing is granted past T_q. Judged as the
// step that decides it emits it, against what is outstanding in truth or queued before it.
void World::editStep(const Core& core, const Event& e, const std::vector<Effect>& out) {
  if (e.kind == Event::Kind::AddJob && e.spec.cls == Class::Edit) {
    editsLive.insert(e.spec.id);
    quiet = false;
    std::uint32_t masters = 0;
    for (const Sub& s : subs) masters += s.master && !s.final;
    witness_.editsBehindTwo += masters > 1;
  }
  if (e.kind == Event::Kind::Tick && editsLive.empty()) quiet = false;
  const bool held = !editsLive.empty() || quiet;
  if (std::erase_if(editsLive, [&](JobId j) { return core.jobDone(j); }) && editsLive.empty()) quiet = true;
  if (!held || !violation.empty()) return;
  const auto workOf = [&](const Effect& x) {
    std::uint64_t w = 0;
    if (x.kind == Effect::Kind::Submit)
      for (const Effect::Entry& en : x.entries)
        if (const auto it = insts.find(en.att); it != insts.end() && en.unit < it->second.plans.size() &&
                                                jobPlan(core.jobOf(en.att)).spec.cls == Class::Master)
          w += it->second.plans[en.unit].estimate;
    if (x.kind == Effect::Kind::CommitCopy) w = rangeEstimate(x.range);
    return w;
  };
  std::uint64_t outstanding = 0;
  for (const Sub& s : subs) outstanding += s.final ? 0 : s.estimate;
  for (Req c : queuedCopies) outstanding += copyEstimate(c);
  for (const auto* lane : {&sched, &pool})  // granted, and not yet executed
    for (const Effect& x : *lane) outstanding += workOf(x);
  for (const Effect& x : out) {
    const std::uint64_t w = workOf(x);
    if (w && outstanding && outstanding + w > cfg.core.tq)
      violation = "credit: " + std::to_string(w) + " was granted over a backlog of " + std::to_string(outstanding) +
                  " beside an edit, or before the quiet after it was over";
    outstanding += w;
  }
}

std::uint64_t World::copyEstimate(Req c) const {
  if (c)
    for (const auto& [id, r] : ranges)
      if (r.copy == c) return rangeEstimate(id);
  return 0;
}

const RangeNeed& World::needOf(RangeId id) const {
  for (const JobPlan& jp : cfg.jobs)
    for (const PositionPlan& pp : jp.positions)
      for (const RangeNeed& n : pp.ranges)
        if (n.id == id) return n;
  std::abort();  // a load names what a plan does
}

std::vector<Key> World::wantsOf(const PositionPlan& pp) const {
  if (!cfg.saysWants) return {};
  std::vector<Key> wants = pp.reads;
  wants.insert(wants.end(), pp.alsoWants.begin(), pp.alsoWants.end());
  for (std::size_t i = 0; i < wants.size(); ++i)
    if (const auto in = cfg.productInputs.find(wants[i]); in != cfg.productInputs.end())
      for (const Key k : in->second)
        if (!std::ranges::count(wants, k)) wants.push_back(k);
  return wants;
}

std::shared_ptr<const RangeSet> World::setOf(const PositionPlan& pp) const {
  if (pp.ranges.empty()) return nullptr;
  auto s = std::make_shared<RangeSet>();
  for (const RangeNeed& n : pp.ranges) s->id |= SetId(1) << n.id;  // equal sets, one id
  s->needs = pp.ranges;
  return s;
}

std::uint64_t World::rangeEstimate(RangeId id) const {
  std::uint64_t est = 0;
  for (const JobPlan& jp : cfg.jobs)
    for (const PositionPlan& pp : jp.positions)
      for (const RangeNeed& rn : pp.ranges)
        if (rn.id == id && jp.spec.cls == Class::Master) est = rn.estimate;
  return est;
}

std::string World::describe(const Core& core) const {
  std::ostringstream o;
  o << "errorCount " << errorCount << " injected " << injected << " attributed(world) " << attributed
    << " attributed(core) " << core.attributed() << " frameUsed " << frameUsed << "/" << cfg.core.frameLimit
    << " residentUsed " << residentUsed << "\n";
  for (const auto& [j, g] : guards) {
    o << "job " << j << (g.stopped ? " stopped" : "") << " failure " << name(core.failure(j)) << " ("
      << core.failureText(j) << ") committed " << core.committed(j, 0) << " done " << core.jobDone(j) << "\n";
    for (const auto& [p, a] : g.current)
      o << "  pos " << std::get<2>(p) << " current " << a << " phase " << name(core.phase(a)) << " leases "
        << core.attemptLeases(a) << (core.attemptDead(a) ? " dead" : "") << "\n";
  }
  for (const auto& [k, c] : core.claims())
    o << "claim " << k << " gen " << c.gen << " " << name(c.state) << " by " << c.producer << " waiters "
      << c.waiters.size() << "\n";
  for (const auto& [id, f] : frames)
    o << "frame " << id << " att " << f.att << " bytes " << f.bytes << (f.released ? " released" : "") << " recs "
      << f.liveRecs << (f.growReq ? " growing" : "") << "\n";
  for (const auto& [key, h] : outHolds)
    o << "hold att " << key.first << " frame " << key.second << (h.finished ? " (finished)" : "") << " charge " << h.charge() << (h.announced ? " announced" : "")
      << (h.inIo ? " in I/O" : "") << "\n";
  if (cfg.pooled) {
    const auto parts = [&](const std::vector<Part>& v) {
      for (const Part& c : v) o << " " << int(c.first) << ":" << c.second;
    };
    o << "pool held " << held3() << " idle";
    parts(idle3);
    o << " freeing";
    parts(freeing);
    o << "\n";
    for (const auto& [id, f] : frames) {
      o << "  frame " << id << " holds";
      parts(f.phys);
      o << "\n";
    }
    for (const auto& [k, n] : needs) {
      o << "  need " << int(std::get<0>(k)) << "/" << (std::get<0>(k) == 0 ? std::get<2>(std::get<1>(k)) : std::get<2>(k)) << "/" << std::get<2>(k)
        << (n.fresh ? " fresh" : "");
      parts(n.parts);
      o << "\n";
    }
    o << "  room waiters " << roomWaiters.size() << " ready " << ready.size() << "\n";
  }
  o << "ledger backlog " << core.ledger().backlog << " grants " << core.ledger().grants.size() << "\n";
  o << "events " << events.size() << " sched " << sched.size() << " pool " << pool.size() << " preparing "
    << preparing.size() << " subs " << subs.size() << "\n";
  return o.str();
}

// ---- The exploration ---------------------------------------------------------------------------------------------

namespace {

struct Hash2 {
  std::uint64_t a = 0, b = 0;
  bool operator==(const Hash2&) const = default;
};
struct Hash2Hasher {
  std::size_t operator()(const Hash2& h) const { return std::size_t(h.a ^ (h.b * 0x9e3779b97f4a7c15ull)); }
};

// Request tokens by rank (core.h's Req): each token word becomes 1 + its index among the distinct tokens present in
// core and world together; the none token (0) stays 0, below every rank. Two states equal but
// for an order-preserving renaming of their tokens digest alike, and their successors do too: next() issues above every
// token present, and no rule reads a token but by ==, < and as a key (the type holds it).
void rankRequests(std::vector<std::uint64_t>& w, const std::vector<std::size_t>& at) {
  std::vector<std::uint64_t> ids;
  ids.reserve(at.size());
  for (std::size_t k : at)
    if (w[k]) ids.push_back(w[k]);
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  for (std::size_t k : at)
    if (w[k]) w[k] = 1 + std::uint64_t(std::lower_bound(ids.begin(), ids.end(), w[k]) - ids.begin());
}

Hash2 hashWords(const std::vector<std::uint64_t>& w) {
  Hash2 h{0xcbf29ce484222325ull, 0x84222325cbf29ce4ull};
  for (std::uint64_t x : w) {
    h.a = (h.a ^ x) * 0x100000001b3ull;
    std::uint64_t z = h.b + x + 0x9e3779b97f4a7c15ull;
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    h.b = z ^ (z >> 31);
  }
  return h;
}

Hash2 hashOf(const Core& core, const World& world) {
  std::vector<std::uint64_t> w;
  w.reserve(1024);
  std::vector<std::size_t> at;
  core.digest(w, at);
  w.push_back(0xfeedfacecafebeefull);
  world.digest(w, at, core);
  rankRequests(w, at);
  return hashWords(w);
}


// The rank check's view of one state: what each enabled action does from it, independent of the order actions are
// listed in and of the tokens' values. Per action: its kind, the effects the core emitted, every check's verdict (the
// check's name: its text names attempts) and the successor's digest, the tokens of all of it ranked together.
struct RankView {
  Hash2 sig;
  bool zero = false;          // a none token beside present tokens
  bool gap = false;           // the issue counter past the largest token present
  Hash2 raw;                  // the digest with tokens raw
  std::uint64_t issued = 0;
  std::string first;          // the first action's view, for a mismatch's report
  std::vector<std::string> lines;
};

std::string verdictName(const std::string& v) { return v.substr(0, v.find(':')); }
std::uint32_t transitionKind(const World& w, const Action& a);

// One action from a state, as the rank check sees it: its kind, the effects the core emitted, the successor's digest and
// every check's verdict, the tokens of all of it ranked together.
std::vector<std::uint64_t> successorWords(const Core& core, const World& world, const Action& a, std::string* verdict,
                                          std::size_t* effects) {
  Core c = core;
  World x = world;
  x.recordEffects = true;
  x.lastEffects.clear();
  x.apply(c, a);
  std::vector<std::uint64_t> w{transitionKind(world, a)};
  std::vector<std::size_t> at;
  for (const Effect& e : x.lastEffects) digestEffect(e, w, at);
  if (effects) *effects = x.lastEffects.size();
  w.push_back(0xeffec7ull);
  c.digest(w, at);
  w.push_back(0xfeedfacecafebeefull);
  x.recordEffects = false;
  x.lastEffects.clear();
  x.digest(w, at, c);
  std::string v = verdictName(x.check(c));
  if (v.empty() && x.final(c)) v = verdictName(x.checkFinal(c));
  for (char ch : v) w.push_back(std::uint64_t(ch));
  if (verdict) *verdict = v;
  rankRequests(w, at);
  return w;
}

// A mismatch's detail: the two states' actions paired by kind, and where each pair's words first differ.
std::string rankDetail(const Core& ca, const World& wa, const Core& cb, const World& wb) {
  std::ostringstream o;
  const auto clocks = [](const Core& c, const World& w) {
    std::ostringstream m;
    m << "marks";
    for (std::uint64_t x : c.attributionMarks()) m << " " << x;
    m << " processed " << c.processed() << " tags";
    for (const Event& e : w.events)
      if (readsTag(e)) m << " " << e.tag;
    m << " events";
    for (const Event& e : w.events) {
      m << " " << name(e.kind);
      if (e.kind == Event::Kind::Committed)
        m << (e.commit == CommitResult::Done ? "/done" : e.commit == CommitResult::Gate ? "/gate" :
              e.commit == CommitResult::Stale ? "/stale" : "/stopped");
    }
    return m.str();
  };
  o << "first: " << clocks(ca, wa) << "\nlater: " << clocks(cb, wb) << "\n";
  const auto words = [](const Core& c, const World& w, bool rank) {
    std::vector<std::uint64_t> v;
    std::vector<std::size_t> at;
    c.digest(v, at);
    v.push_back(0xfeedfacecafebeefull);
    w.digest(v, at, c);
    if (rank) rankRequests(v, at);
    return v;
  };
  const auto window = [&](const std::vector<std::uint64_t>& v, std::size_t i) {
    std::ostringstream s;
    for (std::size_t k = i >= 6 ? i - 6 : 0; k < std::min(v.size(), i + 6); ++k) s << (k == i ? " [" : " ") << std::hex << v[k] << std::dec << (k == i ? "]" : "");
    return s.str();
  };
  const auto firstDiff = [](const std::vector<std::uint64_t>& x, const std::vector<std::uint64_t>& y) {
    std::size_t i = 0;
    while (i < x.size() && i < y.size() && x[i] == y[i]) ++i;
    return i;
  };
  {
    const auto ra = words(ca, wa, false), rb = words(cb, wb, false);
    const std::size_t i = firstDiff(ra, rb);
    o << "the states' raw words (" << ra.size() << ", " << rb.size() << ") first differ at " << i << ":\n  first " << window(ra, i)
      << "\n  later " << window(rb, i) << "\n";
  }
  const auto aa = wa.actions(ca), ab = wb.actions(cb);
  std::vector<bool> used(ab.size());
  for (const Action& x : aa) {
    const auto va = successorWords(ca, wa, x, nullptr, nullptr);
    std::size_t best = ab.size(), bestAt = 0;
    for (std::size_t j = 0; j < ab.size(); ++j) {
      if (used[j] || transitionKind(wb, ab[j]) != va[0]) continue;
      const auto vb = successorWords(cb, wb, ab[j], nullptr, nullptr);
      if (vb == va) { best = j; bestAt = ~std::size_t(0); break; }
      const std::size_t d = firstDiff(va, vb);
      if (best == ab.size() || d > bestAt) best = j, bestAt = d;
    }
    if (best == ab.size()) { o << name(x.kind) << " " << x.index << ": no action of its kind in the later state\n"; continue; }
    used[best] = true;
    if (bestAt == ~std::size_t(0)) continue;
    const auto vb = successorWords(cb, wb, ab[best], nullptr, nullptr);
    o << name(x.kind) << " " << x.index << " / " << ab[best].index << ": successors' words (" << va.size() << ", " << vb.size()
      << ") first differ at " << bestAt << ":\n  first " << window(va, bestAt) << "\n  later " << window(vb, bestAt) << "\n";
    Core c1 = ca, c2 = cb;
    World w1 = wa, w2 = wb;
    w1.apply(c1, x);
    w2.apply(c2, ab[best]);
    o << "  first's successor: " << clocks(c1, w1) << "\n  later's successor: " << clocks(c2, w2) << "\n";
    o << "  first's successor:\n" << w1.describe(c1) << "  later's successor:\n" << w2.describe(c2);
  }
  for (std::size_t j = 0; j < ab.size(); ++j)
    if (!used[j]) o << name(ab[j].kind) << " " << ab[j].index << ": no action of its kind in the first state\n";
  return o.str();
}

RankView rankView(const Core& core, const World& world, bool explain) {
  RankView rv;
  {
    std::vector<std::uint64_t> w;
    std::vector<std::size_t> at;
    core.digest(w, at);
    w.push_back(0xfeedfacecafebeefull);
    world.digest(w, at, core);
    rv.raw = hashWords(w);
    std::uint64_t maxPresent = 0;
    bool none = false;
    for (std::size_t k : at) maxPresent = std::max(maxPresent, w[k]), none |= w[k] == 0;
    rv.zero = none && maxPresent > 0;
    rv.issued = core.issuedRequests();
    rv.gap = rv.issued > maxPresent;
  }
  std::vector<std::pair<Hash2, std::string>> per;
  for (const Action& a : world.actions(core)) {
    std::string verdict;
    std::size_t effects = 0;
    const std::vector<std::uint64_t> w = successorWords(core, world, a, &verdict, &effects);
    std::string line;
    if (explain)
      line = std::string(name(a.kind)) + " kind " + std::to_string(w[0]) + " effects " + std::to_string(effects) +
             " verdict '" + verdict + "'";
    per.emplace_back(hashWords(w), line);
  }
  std::sort(per.begin(), per.end(), [](const auto& p, const auto& q) {
    return std::tie(p.first.a, p.first.b) < std::tie(q.first.a, q.first.b);
  });
  std::vector<std::uint64_t> all;
  for (const auto& [h, line] : per) {
    all.push_back(h.a);
    all.push_back(h.b);
    if (explain) rv.lines.push_back(line);
  }
  rv.sig = hashWords(all);
  return rv;
}

struct Node {
  Core core;
  World world;
  std::vector<Action> acts;
  std::size_t next = 0;
  Action via;
  std::uint32_t tree = 0;  // the rank check's: its index in the tree of first arrivals
  Hash2 hash{};            // its digest (the states on the stack are the run being extended)
};

// An action's kind with the event (a core step) or the effect (an executor's step) it carries.
std::uint32_t transitionKind(const World& w, const Action& a) {
  std::uint32_t sub = 0;
  switch (a.kind) {
    case Action::Kind::CoreStep:
      if (!w.events.empty()) sub = 1 + std::uint32_t(w.events.front().kind);
      break;
    case Action::Kind::Sched:
    case Action::Kind::SchedEarlyRoom:
    case Action::Kind::SchedOutgrown:
    case Action::Kind::SchedIdlePoint:
      if (!w.sched.empty()) sub = 1 + std::uint32_t(w.sched.front().kind);
      break;
    case Action::Kind::Pool:
      if (a.index < w.pool.size()) sub = 1 + std::uint32_t(w.pool[a.index].kind);
      break;
    case Action::Kind::Stream:
      if (a.index < w.streamQ.size() && !w.streamQ[a.index].empty()) sub = 1 + std::uint32_t(w.streamQ[a.index].front().kind);
      break;
    default: break;
  }
  return std::uint32_t(a.kind) << 8 | sub;
}

}  // namespace

static bool on(const char* name) {
  const char* v = std::getenv(name);
  return v && std::string(v) == "1";
}
bool rankCheckRun() { return on("PLD_LOOP_MODEL_RANK_CHECK"); }
bool wholeRun() {
  return on("PALLADION_LOOP_MODEL_WHOLE") || std::getenv("PLD_LOOP_MODEL_STATES") || std::getenv("PLD_LOOP_MODEL_LONG") ||
         std::getenv("PLD_LOOP_MODEL_KINDS_WRITE") || rankCheckRun();
}
bool coverageRun() { return on("PLD_LOOP_MODEL_COVERAGE") || !wholeRun(); }
bool mutantsRun() { return !on("PLD_LOOP_MODEL_COVERAGE"); }
std::uint64_t coverageStates() {
  const char* v = std::getenv("PLD_LOOP_MODEL_COVERAGE_STATES");
  return v ? std::strtoull(v, nullptr, 10) : 30'000;
}
std::uint32_t coverageWalks() {
  const char* v = std::getenv("PLD_LOOP_MODEL_COVERAGE_WALKS");
  return v ? std::uint32_t(std::strtoul(v, nullptr, 10)) : 300;
}
std::uint32_t starvedWalks() { return mutantsRun() ? 1'000 : 0; }

namespace {

std::string endOf(const WorldConfig& config, const Core& core) {
  std::string end;
  for (const JobPlan& jp : config.jobs) end += std::string(name(core.failure(jp.spec.id))) + ";";
  return end;
}

// The coverage run's seeded walks from `root`: each step picks among the enabled actions by its seed's sequence, until
// no action is left or (at a final state, by the sequence) it stops; every step is checked as the exploration checks.
// `late`: more walks, in which each late event (a job's arrival, a size learned) comes at a step drawn below it. An even
// pick takes one, always enabled, within a few steps, so what one does deep in a run goes unseen.
// `starved`: each step takes the action that an order drawn from the seed puts first, so whoever is last in it stands
// still until the order is drawn again, after 24, 96 or 384 steps on the mean. An even pick gives everybody a turn within
// a few steps, so what needs one attempt, one effect or one completion to be late for long goes unseen by it.
void walks(const WorldConfig& config, const std::vector<Action>& prefix, const Core& root, const World& rootWorld,
           std::uint32_t count, Result& res, std::uint64_t late = 0, bool starved = false) {
  const auto arrival = [](const Action& a) { return a.kind == Action::Kind::AddJob || a.kind == Action::Kind::Learn; };
  for (std::uint32_t seed = 1; seed <= count; ++seed) {
    Core core = root;
    World world = rootWorld;
    std::vector<Action> trace = prefix;
    std::uint64_t x = 0x9e3779b97f4a7c15ull * seed;
    const auto next = [&] {
      std::uint64_t z = (x += 0x9e3779b97f4a7c15ull);
      z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
      z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
      return z ^ (z >> 31);
    };
    std::uint64_t order = starved ? next() : 0;
    // Three ways to tell the actors apart, by the seed: an effect's kind and its place in the queue, its kind and its
    // attempt, or its attempt alone.
    const auto rank = [&](const Action& a) {
      std::uint64_t who = a.index;
      if (seed % 3 && a.kind == Action::Kind::Pool) who = world.pool[a.index].att;
      if (seed % 3 && a.kind == Action::Kind::PoolEnd) who = world.preparing[a.index].att;
      const std::uint64_t what = seed % 3 < 2 ? transitionKind(world, a) : std::uint32_t(a.kind);
      std::uint64_t z = (order ^ (what << 32 | who)) * 0xbf58476d1ce4e5b9ull;
      return (z ^ (z >> 31)) * 0x94d049bb133111ebull;
    };
    std::uint64_t at = late ? next() % late : 0;  // the next late event's step
    for (std::uint32_t depth = 0;; ++depth) {
      std::vector<Action> acts = world.actions(core);
      if (late && std::ranges::any_of(acts, arrival) && !std::ranges::all_of(acts, arrival)) {
        const bool now = depth >= at;
        std::erase_if(acts, [&](const Action& a) { return arrival(a) != now; });
        if (now) at = depth + 1 + next() % late;
      }
      if (world.final(core)) {
        ++res.finals;
        if (std::string v = world.checkFinal(core); !v.empty()) {
          res.ok = false;
          res.violation = v + " (walk seed " + std::to_string(seed) + ")\n" + world.describe(core) + replay(config, trace);
          return;
        }
        res.witness.ends.insert(endOf(config, core));
        if (acts.empty() || (next() & 1)) break;
      }
      if (acts.empty()) break;
      if (depth >= config.maxDepth) {
        res.ok = false;
        res.violation = "progress: a walk reached the depth bound (" + std::to_string(config.maxDepth) +
                        " steps) without finishing (walk seed " + std::to_string(seed) + ")\n" + world.describe(core) +
                        replay(config, trace);
        return;
      }
      // Half the steps (by the seed) prefer an action of a transition kind no step has taken yet: rare kinds are what a
      // budget misses.
      std::vector<std::size_t> fresh;
      for (std::size_t i = 0; i < acts.size(); ++i)
        if (!res.kinds.count(transitionKind(world, acts[i]))) fresh.push_back(i);
      const std::uint64_t r = next();
      if (starved && (r >> 8) % (std::uint64_t(24) << seed / 3 % 3 * 2) == 0) order = r;
      const Action a = starved                          ? *std::ranges::max_element(acts, {}, rank)
                       : !fresh.empty() && (r & 1) ? acts[fresh[(r >> 1) % fresh.size()]]
                                                   : acts[(r >> 1) % acts.size()];
      res.kinds.insert(transitionKind(world, a));
      world.apply(core, a);
      trace.push_back(a);
      ++res.states;
      res.maxDepth = std::max<std::uint64_t>(res.maxDepth, depth + 1);
      res.witness.merge(world.witness());
      if (std::string v = world.check(core); !v.empty()) {
        res.ok = false;
        res.violation = v + " (walk seed " + std::to_string(seed) + ")\n" + world.describe(core) + replay(config, trace);
        return;
      }
    }
  }
  res.walks += count;
}

}  // namespace

// The plain budget holds no chunks but those of the queue's memory. Every world that lends has no-loan replay.
Config coreConfig(const WorldConfig& w) {
  Config c = w.core;
  c.noLoanAdmission = w.pooled || w.sharesLend;
  return c;
}

Result explore(const WorldConfig& config, const std::vector<Action>& prefix) {
  Result res;
  const bool coverage = coverageRun() && config.core.mutation == Mutation::None;
  const std::uint64_t maxStates =
      coverage ? std::min(config.maxStates, config.coverageStates ? config.coverageStates : coverageStates())
               : config.maxStates;
  std::unordered_map<Hash2, std::uint32_t, Hash2Hasher> seen;
  std::vector<std::unique_ptr<Node>> stack;
  // The run the stack holds, by digest. A step back to one of its states is a cycle: a run that can go round it for ever
  // never finishes. Tokens are hashed by rank, so a cycle that issues fresh tokens returns to the same digest (before the
  // rank, each turn was a new state and the run met the depth bound instead).
  std::unordered_set<Hash2, Hash2Hasher> onStack;
  // The rank check: per digest, the first state's view (rankView), and every later arrival compared with it.
  const bool rankCheck = rankCheckRun() && config.core.mutation == Mutation::None && !coverage;
  struct Kept {
    Hash2 sig, raw;
    std::uint64_t issued = 0;
    bool gap = false;
    std::uint32_t tree = 0;
  };
  std::unordered_map<Hash2, Kept, Hash2Hasher> views;
  std::vector<std::pair<std::uint32_t, Action>> tree;  // per first arrival: its parent's index and the action to it
  const auto keep = [&](const Hash2& h, Node& n, std::uint32_t parent) {
    if (!rankCheck) return;
    const RankView v = rankView(n.core, n.world, false);
    n.tree = std::uint32_t(tree.size());
    tree.emplace_back(parent, n.via);
    views[h] = Kept{v.sig, v.raw, v.issued, v.gap, n.tree};
  };
  std::optional<Core> rootCore;
  std::optional<World> rootWorld;
  {
    auto n = std::make_unique<Node>(Node{Core(coreConfig(config)), World(config), {}, 0, {}});
    for (const Action& a : prefix) {
      res.kinds.insert(transitionKind(n->world, a));
      n->world.apply(n->core, a);
      res.witness.merge(n->world.witness());
      if (std::string v = n->world.check(n->core); !v.empty()) {
        res.ok = false;
        res.violation = v + " (in the prefix)\n" + n->world.describe(n->core) + replay(config, prefix);
        return res;
      }
    }
    n->acts = n->world.actions(n->core);
    const Hash2 h0 = hashOf(n->core, n->world);
    seen[h0] = 0;
    n->hash = h0;
    onStack.insert(h0);
    keep(h0, *n, 0);
    if (config.core.mutation == Mutation::None) rootCore.emplace(n->core), rootWorld.emplace(n->world);
    stack.push_back(std::move(n));
  }
  bool closed = true;  // set on the result only when the traversal ends: a failed run is never reported closed
  const auto traceOf = [&](const Action& last) {
    std::vector<Action> t = prefix;  // a run from a walk replays the walk first
    for (std::size_t i = 1; i < stack.size(); ++i) t.push_back(stack[i]->via);
    t.push_back(last);
    return t;
  };
  while (!stack.empty()) {
    Node& top = *stack.back();
    if (top.next >= top.acts.size()) {
      onStack.erase(top.hash);
      stack.pop_back();
      continue;
    }
    const Action a = top.acts[top.next++];
    auto child = std::make_unique<Node>(Node{top.core, top.world, {}, 0, a});
    res.kinds.insert(transitionKind(child->world, a));
    child->world.apply(child->core, a);
    ++res.states;
    res.witness.merge(child->world.witness());
    if (std::string v = child->world.check(child->core); !v.empty()) {
      res.ok = false;
      res.violation = v + "\n" + child->world.describe(child->core) + replay(config, traceOf(a));
      return res;
    }
    const std::uint32_t depth = std::uint32_t(stack.size());
    res.maxDepth = std::max<std::uint64_t>(res.maxDepth, depth);
    const Hash2 h = hashOf(child->core, child->world);
    // Each state is expanded once. A state cut by the depth bound makes the run bounded, never closed.
    if (!seen.emplace(h, depth).second) {
      if (onStack.count(h)) {
        res.ok = false;
        res.violation = "progress: a run returns to a state it passed, so it can go round for ever without finishing\n" +
                        child->world.describe(child->core) + replay(config, traceOf(a));
        return res;
      }
      if (rankCheck) {
        const Kept& k = views.at(h);
        const RankView v = rankView(child->core, child->world, false);
        ++res.rankMerges;
        if (v.raw != k.raw) {
          ++res.rankRenamed;
          if (v.zero) ++res.rankSentinel;
          if (v.issued != k.issued && (v.gap || k.gap)) ++res.rankRetired;
        }
        if (v.sig != k.sig) {
          res.ok = false;
          std::string lines;
          for (const std::string& l : rankView(child->core, child->world, true).lines) lines += "  " + l + "\n";
          // The first state, rebuilt from its path in the tree of first arrivals.
          std::vector<Action> path;
          for (std::uint32_t i = k.tree; i != 0; i = tree[i].first) path.push_back(tree[i].second);
          std::reverse(path.begin(), path.end());
          Core fc(coreConfig(config));
          World fw(config);
          for (const Action& x : prefix) fw.apply(fc, x);
          for (const Action& x : path) fw.apply(fc, x);
          res.violation = "rank: a state merged with an earlier one by its digest differs from it through its actions (" +
                          std::string(v.raw != k.raw ? "renamed" : "raw-equal") + ", issued " + std::to_string(k.issued) +
                          " and " + std::to_string(v.issued) + ")\n" + lines +
                          rankDetail(fc, fw, child->core, child->world) + "the later state:\n" +
                          child->world.describe(child->core) + replay(config, traceOf(a)) + "the first state's path:\n" +
                          replay(config, [&] { std::vector<Action> t = prefix; t.insert(t.end(), path.begin(), path.end()); return t; }());
          return res;
        }
      }
      continue;
    }
    ++res.unique;
    keep(h, *child, top.tree);
    child->acts = child->world.actions(child->core);
    if (child->world.final(child->core)) {
      ++res.finals;
      if (std::string v = child->world.checkFinal(child->core); !v.empty()) {
        res.ok = false;
        res.violation = v + "\n" + child->world.describe(child->core) + replay(config, traceOf(a));
        return res;
      }
      res.witness.ends.insert(endOf(config, child->core));
    }
    if (depth >= config.maxDepth && !child->acts.empty() && !child->world.final(child->core)) {
      // No legitimate run of these small worlds comes near the depth bound: one that reaches it is a cycle whose turns
      // differ in what the digest keeps (a cycle back to the same digest is caught where it closes, above).
      res.ok = false;
      res.violation = "progress: a run reached the depth bound (" + std::to_string(config.maxDepth) +
                      " steps) without finishing\n" + child->world.describe(child->core) + replay(config, traceOf(a));
      return res;
    }
    if (depth >= config.maxDepth || res.states >= maxStates) {
      if (!child->acts.empty()) closed = false;
      continue;
    }
    if (!child->acts.empty()) {
      child->hash = h;
      onStack.insert(h);
      stack.push_back(std::move(child));
    }
  }
  res.complete = closed && !coverage;  // under coverage a budget, never a closure
  if (coverage) {
    const std::uint32_t count = config.coverageWalks ? config.coverageWalks : coverageWalks();
    const std::uint64_t explored = res.states;
    walks(config, prefix, *rootCore, *rootWorld, count, res);
    const std::uint32_t starved = std::max(config.starvedWalks, starvedWalks());
    if (res.ok && starved) walks(config, prefix, *rootCore, *rootWorld, starved, res, 0, true);
    if (res.ok && count && (!config.learnedSizes.empty() || std::ranges::any_of(config.jobs, &JobPlan::late)))
      walks(config, prefix, *rootCore, *rootWorld, coverageWalks(), res, (res.states - explored) / count + 1);  // a walk's length
  } else if (!closed && rootCore) {  // past the bound, for what breaks there: what the world takes and reaches is the search's to say
    Result past;
    walks(config, prefix, *rootCore, *rootWorld, starvedWalks(), past, 0, true);
    if (!past.ok) res.ok = false, res.violation = std::move(past.violation);
  }
  return res;
}

std::optional<std::vector<Action>> steer(const WorldConfig& config, const Pick& pick, const Goal& goal,
                                         std::uint32_t maxSteps) {
  Core core(coreConfig(config));
  World world(config);
  std::vector<Action> trace;
  const auto lost = [&](const char* why) -> std::optional<std::vector<Action>> {
    if (std::getenv("PLD_LOOP_STEER_DEBUG"))
      std::printf("steer: %s\n%s%s", why, world.describe(core).c_str(), replay(config, trace).c_str());
    return std::nullopt;
  };
  for (std::uint32_t step = 0; step < maxSteps; ++step) {
    if (goal(world, core)) return trace;
    const std::vector<Action> acts = world.actions(core);
    if (acts.empty()) return lost("no action left");
    const std::size_t i = pick(world, core, acts);
    if (i >= acts.size()) return lost("no action the walk takes");
    trace.push_back(acts[i]);
    world.apply(core, acts[i]);
    if (const std::string broke = world.check(core); !broke.empty()) return lost(("a check broke: " + broke).c_str());
  }
  return lost("out of steps");
}

std::string replay(const WorldConfig& config, const std::vector<Action>& trace) {
  std::ostringstream o;
  Core core(coreConfig(config));
  World world(config);
  o << "trace (" << trace.size() << " actions):\n";
  for (std::size_t i = 0; i < trace.size(); ++i) {
    const Action& a = trace[i];
    o << "  " << i << " " << name(a.kind) << " " << a.index;
    switch (a.kind) {
      case Action::Kind::CoreStep:
        if (!world.events.empty()) {
          const Event& e = world.events.front();
          o << " [" << name(e.kind) << " att " << e.att << " req " << rawOf(e.req) << " serial " << e.serial << "]";
        }
        break;
      case Action::Kind::Sched:
      case Action::Kind::SchedEarlyRoom:
      case Action::Kind::SchedOutgrown:
      case Action::Kind::SchedIdlePoint:
        if (!world.sched.empty())
          o << " [" << name(world.sched.front().kind) << " att " << world.sched.front().att << "]";
        break;
      case Action::Kind::Pool:
        if (a.index < world.pool.size()) o << " [" << name(world.pool[a.index].kind) << " att " << world.pool[a.index].att << "]";
        break;
      case Action::Kind::Stream:
        if (!world.streamQ[a.index].empty()) o << " [" << name(world.streamQ[a.index].front().kind) << "]";
        break;
      default: break;
    }
    o << "\n";
    world.apply(core, a);
  }
  return o.str();
}

}  // namespace palladion::render::loop::model
