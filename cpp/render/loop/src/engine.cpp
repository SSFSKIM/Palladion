// The frame loop's production driver: engine.h.
#include "palladion/render/loop/engine.h"

#include <algorithm>
#include <cstring>

namespace palladion::render::loop {

namespace {
constexpr std::uint64_t kNoSurface = ~std::uint64_t(0);
std::uint64_t pk(JobId j, std::uint32_t s, std::uint32_t p) { return Core::positionKey(j, s, p); }
}  // namespace

// ---- State --------------------------------------------------------------------------------------------------------

// The capacity table the loop owns (L6; the cold route's interim: demands written into it, `capacities` on), read and
// learned from pool threads.
class Engine::Capacities final : public graph::CapacityTable {
 public:
  std::optional<std::uint64_t> get(const graph::CapacityId& id) const override {
    std::lock_guard l(m_);
    return t_.get(id);
  }
  void learn(const graph::CapacityId& id, std::uint64_t demand) override {
    std::lock_guard l(m_);
    t_.learn(id, demand);
  }

 private:
  mutable std::mutex m_;
  graph::LocalCapacityTable t_;
};

// One unit's recording in one round: what its hooks write and post.
struct Engine::UnitTrack {
  std::mutex m;
  AttemptId att = 0;
  JobId job = 0;
  std::uint32_t pos = 0, unit = 0, round = 0;
  std::shared_ptr<const graph::Instance> inst;  // held until the recording is done (its hooks judge with it)
  std::shared_ptr<gpu::Recording> rec;
  graph::UnitOutcome out;               // per segment, for the retry
  std::set<gpu::Serial> errorsSent;     // a submission's errors go with its first segment event only
  bool recordedPosted = false;
  std::vector<std::pair<gpu::Serial, Event>> held;  // events made before its Recorded was posted
};

struct Engine::AttRt {
  JobId job = 0;
  std::uint32_t stream = 0, pos = 0;
  std::shared_ptr<const Described> described;  // its frame context, held from the attempt's start (S11)
  graph::InstanceContext ctx;
  std::unique_ptr<Resolver> resolver;
  std::vector<std::shared_ptr<const graph::Instance>> rounds;
  std::map<std::pair<std::uint32_t, std::uint32_t>, std::shared_ptr<UnitTrack>> tracks;  // (round, unit)
  std::map<std::pair<std::uint32_t, std::uint32_t>, FrameId> frames;                    // (round, unit)
};

struct Engine::JobRt {
  EngineJob job;
  std::uint32_t firstStream = 0;
  std::map<std::uint32_t, std::shared_ptr<const Described>> described;  // by position (stream 0 in M1)
  // The commit check's state, under the job's lock (S7): written by the scheduler's Guard and Stop effects.
  std::mutex lock;
  bool stopped = false;
  std::map<std::uint64_t, AttemptId> current;
  std::set<AttemptId> cancelled;
  std::set<std::uint64_t> committed;
};

struct Engine::StreamRt {
  JobId job = 0;
  std::uint32_t index = 0, local = 0;
  std::shared_ptr<Sink> sink;
  std::mutex m;
  std::condition_variable cv;
  std::deque<Effect> q;
  bool stop = false;
  std::thread th;
};

struct Engine::RangeRt {
  std::shared_ptr<gpu::ResidentRange> range;
  std::unique_ptr<gpu::Staged> staged;
};

// The resolver an attempt's instantiation asks (S3): the core decides publish or read by generation; the engine makes
// one gpu::Product per generation.
class Engine::Resolver final : public graph::Resolver {
 public:
  Resolver(Engine& e, AttemptId att) : e_(e), att_(att) {}
  graph::Resolution resolve(const graph::ProductRequest& r) override {
    if (r.fresh) return {graph::Answer::Keep, nullptr, {}};
    const Key k = e_.keyOf(r.key);
    Resolved res;
    std::uint64_t gen = 0;
    {
      std::lock_guard l(e_.coreM_);
      res = e_.core_.resolve(att_, k);
      gen = e_.core_.claims().at(k).gen;
    }
    std::lock_guard l(e_.eM_);
    auto& held = e_.products_[{k, gen}];
    if (!held.first) {
      held.first = e_.dev_.product(e_.dev_.derivedBudget(), r.components, r.label);
      held.second = r.split;
    }
    if (res == Resolved::Publish) return {graph::Answer::Publish, held.first, {}};
    return {graph::Answer::Read, held.first, held.second};
  }

 private:
  Engine& e_;
  AttemptId att_;
};

// ---- Life ---------------------------------------------------------------------------------------------------------

namespace {
Config configFor(gpu::Device& d, Config c) {
  if (!c.frameLimit) c.frameLimit = d.frameBudget().limit();
  if (!c.residentLimit) c.residentLimit = d.residentBudget().limit();
  c.log = true;
  return c;
}
}  // namespace

Engine::Engine(gpu::Device& device, EngineOptions options)
    : dev_(device),
      options_(std::move(options)),
      start_(std::chrono::steady_clock::now()),
      core_(configFor(device, options_.core)),
      rng_(options_.shuffleSeed),
      capacities_(std::make_unique<Capacities>()) {
  scheduler_ = std::thread([this] { schedulerLoop(); });
  for (std::uint32_t i = 0; i < std::max(1u, options_.poolThreads); ++i) pool_.emplace_back([this] { poolLoop(); });
}

Engine::~Engine() {
  {
    std::lock_guard l(qM_);
    stopping_ = true;
  }
  qCv_.notify_all();
  scheduler_.join();
  {
    std::lock_guard l(pM_);
    poolStop_ = true;
  }
  pCv_.notify_all();
  for (std::thread& t : pool_) t.join();
  std::vector<StreamRt*> ss;
  {
    std::lock_guard l(eM_);
    for (auto& s : streams_) ss.push_back(s.get());
  }
  for (StreamRt* s : ss) {
    {
      std::lock_guard l(s->m);
      s->stop = true;
    }
    s->cv.notify_all();
    if (s->th.joinable()) s->th.join();
  }
  // What the layer made for us goes before the device does (gpu.h, Device): recordings, frames, products, ranges.
  std::lock_guard l(eM_);
  atts_.clear();
  frames_.clear();
  products_.clear();
  ranges_.clear();
}

void Engine::add(EngineJob job) {
  Event e;
  e.kind = Event::Kind::AddJob;
  {
    std::lock_guard l(eM_);
    auto rt = std::make_unique<JobRt>();
    rt->firstStream = std::uint32_t(streams_.size());
    for (std::uint32_t s = 0; s < job.spec.streams.size(); ++s) {
      auto st = std::make_unique<StreamRt>();
      st->job = job.spec.id;
      st->index = std::uint32_t(streams_.size());
      st->local = s;
      st->sink = s < job.sinks.size() ? job.sinks[s] : nullptr;
      job.spec.streams[s].ring = st->sink ? st->sink->ring() : 0;
      StreamRt* raw = st.get();
      if (st->sink)
        st->sink->onRelease([this, idx = st->index](std::uint32_t i) {
          Event r;
          r.kind = Event::Kind::SurfaceReleased;
          r.stream = idx;
          r.value = i;
          post(r);
        });
      st->th = std::thread([this, raw] { streamLoop(raw); });
      streams_.push_back(std::move(st));
    }
    e.spec = job.spec;
    rt->job = std::move(job);
    jobs_[e.spec.id] = std::move(rt);
  }
  post(e);
}

void Engine::cancel(JobId job) {
  Event e;
  e.kind = Event::Kind::Cancel;
  e.job = job;
  post(e);
}

bool Engine::wait(JobId job, std::chrono::milliseconds bound) {
  std::unique_lock l(coreM_);
  return coreCv_.wait_for(l, bound, [&] { return core_.jobDone(job); });
}

bool Engine::settle(std::chrono::milliseconds bound) {
  std::unique_lock l(coreM_);
  return coreCv_.wait_for(l, bound, [&] { return core_.quiescent(); });
}

void Engine::read(const std::function<void(const Core&)>& f) const {
  std::lock_guard l(coreM_);
  f(core_);
}

std::uint64_t Engine::now() const {
  return std::uint64_t(
             std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - start_).count()) +
         1;
}

// ---- Events -------------------------------------------------------------------------------------------------------

void Engine::post(Event e) {
  if (!e.ns) e.ns = now();
  {
    std::lock_guard l(qM_);
    q_.push_back(std::move(e));
  }
  qCv_.notify_one();
}

void Engine::postSerial(gpu::Serial serial, Event e) {
  if (!e.ns) e.ns = now();
  {
    std::lock_guard l(qM_);
    if (serial && !announced_.count(serial)) {
      early_[serial].push_back(std::move(e));
      return;
    }
    const bool last = e.kind == Event::Kind::SerialFinal;
    q_.push_back(std::move(e));
    if (last) announced_.erase(serial);  // nothing of it comes after its final completion
  }
  qCv_.notify_one();
}

void Engine::announce(gpu::Serial serial, Event submitted) {
  if (!submitted.ns) submitted.ns = now();
  {
    std::lock_guard l(qM_);
    q_.push_back(std::move(submitted));
    announced_.insert(serial);
    if (auto it = early_.find(serial); it != early_.end()) {
      for (Event& x : it->second) {
        const bool last = x.kind == Event::Kind::SerialFinal;
        q_.push_back(std::move(x));
        if (last) announced_.erase(serial);
      }
      early_.erase(it);
    }
  }
  qCv_.notify_one();
}

void Engine::postAfterRecorded(const std::shared_ptr<UnitTrack>& t, gpu::Serial serial, Event e) {
  {
    std::lock_guard l(t->m);
    if (!t->recordedPosted) {
      t->held.emplace_back(serial, std::move(e));
      return;
    }
  }
  postSerial(serial, std::move(e));
}

void Engine::schedulerLoop() {
  for (;;) {
    Event e;
    {
      std::unique_lock l(qM_);
      qCv_.wait(l, [&] { return stopping_ || !q_.empty(); });
      if (q_.empty()) return;  // stopping, and nothing left
      e = std::move(q_.front());
      q_.pop_front();
    }
    std::vector<Effect> out;
    {
      std::lock_guard l(coreM_);
      core_.step(e, out);
    }
    coreCv_.notify_all();
    for (Effect& f : out) dispatch(std::move(f));
  }
}

void Engine::dispatch(Effect e) {
  switch (e.lane) {
    case Lane::Scheduler: execSched(e); return;
    case Lane::Pool: {
      {
        std::lock_guard l(pM_);
        pq_.push_back(std::move(e));
      }
      pCv_.notify_one();
      return;
    }
    case Lane::Stream: {
      StreamRt* s = nullptr;
      {
        std::lock_guard l(eM_);
        if (e.stream < streams_.size()) s = streams_[e.stream].get();
      }
      if (!s) return;
      {
        std::lock_guard l(s->m);
        s->q.push_back(std::move(e));
      }
      s->cv.notify_one();
      return;
    }
  }
}

void Engine::poolLoop() {
  for (;;) {
    Effect e;
    {
      std::unique_lock l(pM_);
      pCv_.wait(l, [&] { return poolStop_ || !pq_.empty(); });
      if (poolStop_) return;
      std::size_t i = 0;
      if (options_.shuffleSeed) {
        rng_ = rng_ * 6364136223846793005ull + 1442695040888963407ull;  // a schedule test's order, from its seed
        i = std::size_t((rng_ >> 33) % pq_.size());
      }
      e = std::move(pq_[i]);
      pq_.erase(pq_.begin() + std::ptrdiff_t(i));
    }
    execPool(e);
  }
}

void Engine::streamLoop(StreamRt* s) {
  for (;;) {
    Effect e;
    {
      std::unique_lock l(s->m);
      s->cv.wait(l, [&] { return s->stop || !s->q.empty(); });
      if (s->stop) return;
      e = std::move(s->q.front());
      s->q.pop_front();
    }
    execStream(*s, e);
  }
}

bool Engine::dead(AttemptId att) const {
  std::lock_guard l(coreM_);
  return core_.attemptDead(att);
}

Key Engine::keyOf(const ir::Hash& h) {
  std::lock_guard l(eM_);
  auto [it, fresh] = keys_.try_emplace(h, Key(keys_.size() + 1));
  return it->second;
}

// ---- Scheduler-lane effects -----------------------------------------------------------------------------------------

void Engine::execSched(const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Guard:
    case Effect::Kind::Stop: {
      JobRt* j = nullptr;
      {
        std::lock_guard l(eM_);
        if (auto it = jobs_.find(e.job); it != jobs_.end()) j = it->second.get();
      }
      if (!j) return;
      std::lock_guard l(j->lock);  // the job's lock: the commit check reads these under it (S7)
      if (e.kind == Effect::Kind::Stop) {
        j->stopped = true;
      } else if (e.flag) {
        j->cancelled.insert(e.att);
      } else {
        j->current[pk(e.job, e.stream - j->firstStream, e.pos)] = e.att;
      }
      return;
    }
    case Effect::Kind::Attribute: {
      std::uint64_t cur = attributed_.load();
      while (e.value > cur && !attributed_.compare_exchange_weak(cur, e.value)) {
      }
      return;
    }
    case Effect::Kind::Admit: {
      gpu::Reservation res;
      {
        std::lock_guard l(eM_);
        auto it = atts_.find(e.att);
        if (it == atts_.end() || e.round >= it->second->rounds.size()) return;
        res = it->second->rounds[e.round]->units[e.unit].reservation;
      }
      gpu::Admission adm = dev_.admit(dev_.frameBudget(), res);
      Event a;
      a.kind = Event::Kind::Admitted;
      a.req = e.req;
      a.att = e.att;
      if (adm.frame) {
        std::lock_guard l(eM_);
        a.answer = Answer::Granted;
        a.frame = ++nextFrame_;
        a.value = e.value;
        frames_[a.frame] = adm.frame;
        if (auto it = atts_.find(e.att); it != atts_.end()) it->second->frames[{e.round, e.unit}] = a.frame;
        post(a);
      } else if (adm.never) {
        a.answer = Answer::Never;
        a.text = adm.what;
        post(a);
      } else {
        a.answer = Answer::Wait;
        post(a);
        const Req req = e.req;
        dev_.frameBudget().whenRoom(adm.roomEpoch, [this, req] {
          Event r;
          r.kind = Event::Kind::Room;
          r.req = req;
          post(r);
        });
      }
      return;
    }
    case Effect::Kind::Grow: {
      std::shared_ptr<gpu::Frame> f;
      {
        std::lock_guard l(eM_);
        if (auto it = frames_.find(e.frame); it != frames_.end()) f = it->second;
        if (auto it = atts_.find(e.att); it != atts_.end()) it->second->frames[{e.round, e.unit}] = e.frame;
      }
      Event a;
      a.kind = Event::Kind::GrowAnswer;
      a.req = e.req;
      a.att = e.att;
      if (!f) {
        a.answer = Answer::Never;
        post(a);
        return;
      }
      const Req req = e.req;
      const AttemptId att = e.att;
      // Its answer may come before grow returns (a circle refused on this thread): one more event either way.
      const gpu::Grow g = f->grow(gpu::kWholeFrame, e.value, [this, req, att](bool granted, const std::string&) {
        Event d;
        d.kind = Event::Kind::GrowDone;
        d.req = req;
        d.att = att;
        d.flag = granted;
        post(d);
      });
      a.answer = g == gpu::Grow::Granted ? Answer::Granted : g == gpu::Grow::Waiting ? Answer::Wait : Answer::Never;
      post(a);
      return;
    }
    case Effect::Kind::Release: {
      std::shared_ptr<gpu::Frame> f;
      {
        std::lock_guard l(eM_);
        if (auto it = frames_.find(e.frame); it != frames_.end()) {
          f = std::move(it->second);
          frames_.erase(it);
        }
      }
      if (f) f->release();
      Event r;
      r.kind = Event::Kind::Released;
      r.frame = e.frame;
      post(r);
      return;
    }
    case Effect::Kind::Drop: {
      std::shared_ptr<gpu::Recording> rec;
      {
        std::lock_guard l(eM_);
        if (auto it = atts_.find(e.att); it != atts_.end())
          if (auto t = it->second->tracks.find({e.round, e.unit}); t != it->second->tracks.end()) rec = t->second->rec;
      }
      if (rec) rec->drop();
      return;
    }
    case Effect::Kind::ReadCount: {
      Event c;
      c.kind = Event::Kind::CountRead;
      {
        std::lock_guard l(coreM_);
        c.tag = core_.processed();  // read before the count: what it processed came before the read
      }
      c.value = dev_.errorCount();
      post(c);
      return;
    }
    case Effect::Kind::MarkTrust: {
      // onComplete(mark()): once every submission made so far has finished, the count is read there (S10 interim).
      const Req req = e.req;
      const gpu::Serial m = dev_.mark();
      dev_.onComplete(m, [this, req](const gpu::Completion&) {
        Event t;
        t.kind = Event::Kind::TrustCount;
        t.req = req;
        t.value = dev_.errorCount();
        post(t);
      });
      return;
    }
    case Effect::Kind::Allocate: {
      auto r = dev_.allocate(dev_.residentBudget(), e.value, "loop range " + std::to_string(e.range));
      Event a;
      a.kind = Event::Kind::RangeAnswer;
      a.req = e.req;
      if (r->state() == gpu::RangeState::Refused) {
        a.answer = Answer::Wait;
        post(a);
        const Req req = e.req;
        dev_.residentBudget().whenRoom(r->roomEpoch(), [this, req] {
          Event x;
          x.kind = Event::Kind::Room;
          x.req = req;
          post(x);
        });
        return;
      }
      {
        std::lock_guard l(eM_);
        auto& rt = ranges_[e.range];
        if (!rt) rt = std::make_unique<RangeRt>();
        rt->range = std::move(r);
      }
      post(a);
      return;
    }
    case Effect::Kind::Stage: {
      std::shared_ptr<gpu::ResidentRange> r;
      {
        std::lock_guard l(eM_);
        if (auto it = ranges_.find(e.range); it != ranges_.end()) r = it->second->range;
      }
      Event a;
      a.kind = Event::Kind::StageAnswer;
      a.req = e.req;
      if (!r) {
        a.answer = Answer::Never;
        post(a);
        return;
      }
      std::unique_ptr<gpu::Staged> s = dev_.stage(r);
      if (!s || s->bytes().empty()) {
        a.answer = Answer::Wait;
        post(a);
        const Req req = e.req;
        dev_.residentBudget().whenRoom(s ? s->roomEpoch() : dev_.residentBudget().roomEpoch(), [this, req] {
          Event x;
          x.kind = Event::Kind::Room;
          x.req = req;
          post(x);
        });
        return;
      }
      {
        std::lock_guard l(eM_);
        ranges_[e.range]->staged = std::move(s);
      }
      post(a);
      return;
    }
    case Effect::Kind::CommitCopy: {
      std::unique_ptr<gpu::Staged> s;
      {
        std::lock_guard l(eM_);
        if (auto it = ranges_.find(e.range); it != ranges_.end()) s = std::move(it->second->staged);
      }
      Event q;
      q.kind = Event::Kind::CopyQueued;
      q.req = e.req;
      q.value = dev_.errorCount();
      q.flag = s && s->commit();
      if (q.flag) {
        std::lock_guard l(eM_);
        queuedCopies_.push_back(e.req);  // the next submission made carries it (the trace device has no transfer queue)
      }
      post(q);
      return;
    }
    case Effect::Kind::MappedWrite: {
      std::shared_ptr<gpu::ResidentRange> r;
      {
        std::lock_guard l(eM_);
        if (auto it = ranges_.find(e.range); it != ranges_.end()) r = it->second->range;
      }
      if (r) r->publish();
      return;
    }
    case Effect::Kind::Flush: {
      std::vector<Req> copies;
      {
        std::lock_guard l(eM_);
        copies.swap(queuedCopies_);
      }
      Event f;
      f.kind = Event::Kind::Flushed;
      f.req = e.req;
      if (!copies.empty()) {
        const gpu::Serial s = dev_.flushUploads();
        f.serial = s;
        f.copies = copies;
        dev_.onComplete(s, [this, s](const gpu::Completion& c) {
          Event x;
          x.kind = Event::Kind::SerialFinal;
          x.serial = s;
          x.outcome = Outcome(std::uint8_t(c.outcome));
          x.errors = c.errors;
          postSerial(s, x);
        });
        announce(s, f);
        return;
      }
      post(f);
      return;
    }
    case Effect::Kind::RetireRange: {
      std::unique_ptr<RangeRt> r;
      {
        std::lock_guard l(eM_);
        if (auto it = ranges_.find(e.range); it != ranges_.end()) {
          r = std::move(it->second);
          ranges_.erase(it);
        }
      }
      if (r && r->range) r->range->retire();
      return;
    }
    case Effect::Kind::ReturnSurface: return;  // the ring's state is the core's; nothing was given
    default: return;
  }
}

// ---- Pool-lane effects --------------------------------------------------------------------------------------------

void Engine::execPool(const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Describe: {
      std::shared_ptr<JobSource> src;
      {
        std::lock_guard l(eM_);
        if (auto it = jobs_.find(e.job); it != jobs_.end()) src = it->second->job.source;
      }
      Event d;
      d.kind = Event::Kind::Described;
      d.job = e.job;
      d.stream = e.stream;
      d.pos = e.pos;
      if (src) {
        std::uint32_t local = 0;
        {
          std::lock_guard l(eM_);
          if (e.stream < streams_.size()) local = streams_[e.stream]->local;
        }
        std::shared_ptr<const Described> desc = src->describe(local, e.pos);
        if (desc) d.ranges = desc->ranges;
        std::lock_guard l(eM_);
        jobs_.at(e.job)->described[e.pos] = std::move(desc);
      }
      post(d);
      return;
    }
    case Effect::Kind::Instantiate: doInstantiate(e, false); return;
    case Effect::Kind::Retry: doInstantiate(e, true); return;
    case Effect::Kind::Prepare: {
      Event p;
      p.kind = Event::Kind::Prepared;
      p.req = e.req;
      p.att = e.att;
      if (dead(e.att)) {  // an economy: the core's leases, not this read, keep the frame alive
        p.refusal = Refusal::Skipped;
        post(p);
        return;
      }
      std::shared_ptr<const graph::Instance> inst;
      std::shared_ptr<gpu::Frame> frame;
      graph::InstanceContext ctx;
      {
        std::lock_guard l(eM_);
        auto it = atts_.find(e.att);
        if (it != atts_.end() && e.round < it->second->rounds.size()) {
          inst = it->second->rounds[e.round];
          ctx = it->second->ctx;
        }
        if (auto f = frames_.find(e.frame); f != frames_.end()) frame = f->second;
      }
      std::string err;
      bool ok = inst && frame;
      if (ok) {
        standin::WorkerScope scope;  // S12: around prepare, which runs the unit's sizes and CPU work
        (void)scope;
        ok = graph::prepare(*inst, e.unit, *frame, ctx, &err);
      } else {
        err = "no instance or frame";
      }
      if (!ok) {
        p.refusal = Refusal::BeforeRecord;
        p.text = err;
      }
      post(p);
      return;
    }
    case Effect::Kind::Record: doRecord(e); return;
    case Effect::Kind::Submit: doSubmit(e); return;
    default: return;
  }
}

void Engine::doInstantiate(const Effect& e, bool retry) {
  Event d;
  d.kind = Event::Kind::Instantiated;
  d.req = e.req;
  d.att = e.att;
  if (dead(e.att)) {
    post(d);
    return;
  }
  AttRt* a = nullptr;
  std::shared_ptr<const graph::Instance> prev;
  std::vector<graph::UnitOutcome> outcomes;
  std::vector<std::shared_ptr<gpu::Frame>> prevFrames;
  graph::InstanceContext ctx;
  {
    std::lock_guard l(eM_);
    auto it = atts_.find(e.att);
    if (!retry && it == atts_.end()) {
      JobRt& j = *jobs_.at(e.job);
      auto rt = std::make_unique<AttRt>();
      rt->job = e.job;
      rt->stream = e.stream;
      rt->pos = e.pos;
      rt->described = j.described.at(e.pos);
      rt->resolver = std::make_unique<Resolver>(*this, e.att);
      const Described& ds = *rt->described;
      graph::InstanceContext& c = rt->ctx;
      c.graph = ds.graph.get();
      c.canonical = ds.canonical.get();
      c.plan = ds.plan.get();
      c.registry = j.job.registry;
      c.preset = j.job.preset.get();
      c.resolver = rt->resolver.get();
      c.chooser = &chooser_;
      c.capacities = capacities_.get();
      c.render_epoch = j.job.renderEpoch;
      c.frame = ds.context ? ds.context->context() : nullptr;
      c.pipelines = j.job.pipelines;
      c.device = &dev_;
      it = atts_.emplace(e.att, std::move(rt)).first;
    }
    if (it == atts_.end()) {
      d.text = "a retry of an attempt the engine does not hold";
      post(d);
      return;
    }
    a = it->second.get();
    ctx = a->ctx;
    if (retry && !a->rounds.empty()) {
      prev = a->rounds.back();
      const std::uint32_t r = std::uint32_t(a->rounds.size() - 1);
      for (std::uint32_t u = 0; u < prev->units.size(); ++u) {
        auto t = a->tracks.find({r, u});
        if (t == a->tracks.end()) {
          outcomes.emplace_back(prev->units[u].graph.segments.size(), graph::SegmentOutcome{false, gpu::Outcome::Completed, {}});
        } else {
          std::lock_guard tl(t->second->m);
          outcomes.push_back(t->second->out);
        }
        auto f = a->frames.find({r, u});
        prevFrames.push_back(f != a->frames.end() && frames_.count(f->second) ? frames_[f->second] : nullptr);
      }
    }
  }
  graph::Instantiated made;
  {
    standin::WorkerScope scope;  // S12: around instantiate and retry, which run sizes
    (void)scope;
    if (retry) {
      if (!prev) {
        d.text = "a retry with no earlier instance";
        post(d);
        return;
      }
      made = graph::retry(*prev, outcomes, ctx);
    } else {
      made = graph::instantiate(ctx);
    }
  }
  if (!made.instance) {
    d.text = made.error.empty() ? "the instance could not be made" : made.error;
    post(d);
    return;
  }
  // The cold route's interim (L6): what the retry asked for is learned into the loop's table.
  for (const auto& [id, demand] : made.instance->demands) capacities_->learn(id, demand);
  auto inst = std::make_shared<const graph::Instance>(std::move(*made.instance));
  for (std::uint32_t u = 0; u < inst->units.size(); ++u) {
    const graph::Unit& unit = inst->units[u];
    UnitSpec s;
    s.segments = std::uint32_t(unit.graph.segments.size());
    {
      std::lock_guard l(eM_);
      s.estimate = jobs_.at(a->job)->job.estimateNs;
    }
    if (unit.continues) {
      s.continues = std::int32_t(*unit.continues);
      const auto& f = *unit.continues < prevFrames.size() ? prevFrames[*unit.continues] : nullptr;
      s.bytes = f ? graph::growth(unit, *f) : unit.reservation.total();
    } else {
      s.bytes = unit.reservation.total();
    }
    if (unit.kind == graph::Unit::Kind::Producer && unit.product) s.publishes = keyOf(inst->answers[*unit.product].key);
    d.units.push_back(s);
  }
  {
    std::lock_guard l(eM_);
    if (retry) {
      a->rounds.push_back(inst);
    } else {
      a->rounds.assign(1, inst);  // a fresh instantiation (a re-resolution starts it again)
      a->tracks.clear();
      a->frames.clear();
    }
  }
  post(d);
}

void Engine::doRecord(const Effect& e) {
  Event r;
  r.kind = Event::Kind::Recorded;
  r.req = e.req;
  r.att = e.att;
  if (dead(e.att)) {
    r.refusal = Refusal::Skipped;
    post(r);
    return;
  }
  std::shared_ptr<const graph::Instance> inst;
  std::shared_ptr<gpu::Frame> frame;
  graph::InstanceContext ctx;
  auto t = std::make_shared<UnitTrack>();
  {
    std::lock_guard l(eM_);
    auto it = atts_.find(e.att);
    if (it != atts_.end() && e.round < it->second->rounds.size()) {
      AttRt& a = *it->second;
      inst = a.rounds[e.round];
      ctx = a.ctx;
      t->job = a.job;
      t->pos = a.pos;
      a.tracks[{e.round, e.unit}] = t;
      a.frames[{e.round, e.unit}] = e.frame;
    }
    if (auto f = frames_.find(e.frame); f != frames_.end()) frame = f->second;
  }
  if (!inst || !frame || e.unit >= inst->units.size()) {
    r.refusal = Refusal::Skipped;
    post(r);
    return;
  }
  const graph::Unit& u = inst->units[e.unit];
  t->att = e.att;
  t->unit = e.unit;
  t->round = e.round;
  t->inst = inst;
  t->out.assign(u.graph.segments.size(), graph::SegmentOutcome{false, gpu::Outcome::Completed, {}});
  const std::uint64_t before = dev_.errorCount();
  std::shared_ptr<gpu::Recording> rec = dev_.record(frame, u.graph, u.bindings, u.labels);
  {
    std::lock_guard l(t->m);
    t->rec = rec;
  }
  // The hooks (S2): onSegment judges and rejects, writes the outcome the retry reads and posts one event; onDone and
  // onComplete post one event.
  gpu::Recording* raw = rec.get();
  std::weak_ptr<UnitTrack> wt = t;
  rec->onSegment([this, wt, raw](gpu::SegmentEvent& ev) {
    auto tr = wt.lock();
    if (!tr) return;
    const gpu::Completion& c = ev.completion();
    graph::SegmentOutcome so{true, c.outcome, {}};
    if (c.outcome == gpu::Outcome::Completed) {
      so.verdict = graph::judge(*tr->inst, tr->unit, ev.segment(), *raw);
      if (so.verdict.reject) ev.reject("overflowed");
    }
    Event d;
    d.kind = Event::Kind::SegmentDone;
    d.att = tr->att;
    d.unit = tr->unit;
    d.round = tr->round;
    d.serial = c.serial;
    d.outcome = Outcome(std::uint8_t(c.outcome));
    d.retry = so.verdict.retry;
    d.reject = so.verdict.reject;
    for (std::uint8_t k = 0; k < so.verdict.count; ++k) d.demand = std::max(d.demand, so.verdict.demands[k].second);
    {
      std::lock_guard l(tr->m);
      if (ev.segment() < tr->out.size()) tr->out[ev.segment()] = so;
      if (c.errors && tr->errorsSent.insert(c.serial).second) d.errors = c.errors;
    }
    postAfterRecorded(tr, c.serial, d);
  });
  rec->onDone([this, wt](const gpu::Completion& c) {
    auto tr = wt.lock();
    if (!tr) return;
    Event d;
    d.kind = Event::Kind::RecordingDone;
    d.att = tr->att;
    d.unit = tr->unit;
    d.round = tr->round;
    d.outcome = Outcome(std::uint8_t(c.outcome));
    d.errors = c.errors;
    postAfterRecorded(tr, c.serial, d);
  });
  std::string err;
  bool ok = rec->state() != gpu::RecordingState::Refused;
  if (ok) {
    ok = graph::record(*inst, e.unit, *rec, dev_, ctx, &err);
  } else {
    err = rec->refusal();
  }
  if (!ok) {
    // Refused: a counted error (its onDone delivers it), or uncounted (a bind the growth's aggregate could not place).
    r.refusal = dev_.errorCount() != before ? Refusal::Counted : Refusal::Bind;
    r.text = err.empty() ? rec->refusal() : err;
  } else {
    r.value = rec->id();
  }
  post(r);
  std::vector<std::pair<gpu::Serial, Event>> held;
  {
    std::lock_guard l(t->m);
    t->recordedPosted = true;
    held.swap(t->held);
  }
  for (auto& [s, x] : held) postSerial(s, std::move(x));
}

void Engine::doSubmit(const Effect& e) {
  Event s;
  s.kind = Event::Kind::Submitted;
  s.req = e.req;
  bool allDead = true;
  for (const Effect::Entry& en : e.entries) allDead &= dead(en.att);
  if (allDead) {
    s.refusal = Refusal::Skipped;
    post(s);
    return;
  }
  std::vector<gpu::SegmentRef> refs;
  std::vector<SubmittedSegment> info;
  std::vector<std::shared_ptr<UnitTrack>> tracks;
  {
    std::lock_guard l(eM_);
    for (const Effect::Entry& en : e.entries) {
      std::shared_ptr<UnitTrack> t;
      if (auto it = atts_.find(en.att); it != atts_.end())
        if (auto tt = it->second->tracks.find({en.round, en.unit}); tt != it->second->tracks.end()) t = tt->second;
      std::shared_ptr<gpu::Recording> rec;
      if (t) {
        std::lock_guard tl(t->m);
        rec = t->rec;
      }
      if (!rec || rec->state() == gpu::RecordingState::Refused || rec->state() == gpu::RecordingState::Dropped) {
        s.refusal = Refusal::Skipped;  // a stopped recording: nothing counted, nothing submitted
        break;
      }
      const graph::Unit& u = t->inst->units[en.unit];
      for (std::uint32_t g = 0; g < rec->segments(); ++g) {
        refs.push_back({rec, g});
        SubmittedSegment ss{en.att, t->job, t->pos, en.unit, en.round, g, u.kind == graph::Unit::Kind::Producer, rec, {}};
        for (const graph::JudgedSegment& j : u.judged)
          if (j.segment == g) ss.readbacks.insert(ss.readbacks.end(), j.readbacks.begin(), j.readbacks.end());
        info.push_back(std::move(ss));
      }
      tracks.push_back(t);
    }
  }
  if (s.refusal == Refusal::Skipped) {
    post(s);
    return;
  }
  for (auto& t : tracks) {
    std::lock_guard l(t->m);
    for (graph::SegmentOutcome& o : t->out) o.submitted = true;
  }
  std::vector<Req> copies;
  {
    std::lock_guard l(eM_);
    copies.swap(queuedCopies_);  // the queued copies ride the next submission made, whatever its job (S6)
  }
  const std::uint64_t before = dev_.errorCount();
  const gpu::Serial serial = dev_.submit(refs);
  if (!serial) {
    for (auto& t : tracks) {
      std::lock_guard l(t->m);
      for (graph::SegmentOutcome& o : t->out) o.submitted = false;
    }
    {
      std::lock_guard l(eM_);
      queuedCopies_.insert(queuedCopies_.begin(), copies.begin(), copies.end());  // carried nothing: still queued
    }
    s.refusal = dev_.errorCount() != before ? Refusal::Counted : Refusal::Skipped;
    s.text = refs.empty() ? "" : refs.front().recording->refusal();
    post(s);
    return;
  }
  dev_.onComplete(serial, [this, serial](const gpu::Completion& c) {
    Event f;
    f.kind = Event::Kind::SerialFinal;
    f.serial = serial;
    f.outcome = Outcome(std::uint8_t(c.outcome));
    f.errors = c.errors;
    postSerial(serial, f);
  });
  s.serial = serial;
  s.value = before;
  s.copies = copies;
  announce(serial, s);
  if (options_.onSubmitted) options_.onSubmitted(serial, info);
}

// ---- Stream-lane effects ------------------------------------------------------------------------------------------

void Engine::execStream(StreamRt& s, const Effect& e) {
  switch (e.kind) {
    case Effect::Kind::Commit: doCommit(s, e); return;
    case Effect::Kind::DiscardHold: return;  // interim: no hold is taken (R1), so none to drop
    case Effect::Kind::Drain: {
      Event d;
      d.kind = Event::Kind::DrainAnswer;
      d.req = e.req;
      d.flag = s.sink && s.sink->drain();
      post(d);
      return;
    }
    case Effect::Kind::Finish: {
      if (s.sink) s.sink->finish();
      Event f;
      f.kind = Event::Kind::Finished;
      f.stream = e.stream;
      post(f);
      return;
    }
    default: return;
  }
}

// The commit (S7): one check under the job's lock (current and not cancelled; not stopped; the gate open), then the
// sink's I/O outside it. An incident counted before the check prevents the commit; one counted after is ordered after.
void Engine::doCommit(StreamRt& s, const Effect& e) {
  JobRt* j = nullptr;
  std::uint64_t frameKey = 0;
  {
    std::lock_guard l(eM_);
    if (auto it = jobs_.find(e.job); it != jobs_.end()) {
      j = it->second.get();
      if (auto d = j->described.find(e.pos); d != j->described.end() && d->second) frameKey = d->second->frameKey;
    }
  }
  Event c;
  c.kind = Event::Kind::Committed;
  c.req = e.req;
  c.att = e.att;
  c.pos = e.pos;
  if (!j) {
    c.commit = CommitResult::Stale;
    post(c);
    return;
  }
  {
    std::lock_guard l(j->lock);
    const std::uint64_t p = pk(e.job, s.local, e.pos);
    auto cur = j->current.find(p);
    if (j->committed.count(p) || cur == j->current.end() || cur->second != e.att || j->cancelled.count(e.att)) {
      c.commit = CommitResult::Stale;
    } else if (j->stopped) {
      c.commit = CommitResult::Stopped;
    } else {
      {
        std::lock_guard cl(coreM_);
        c.tag = core_.processed();  // before the count's read, as ReadCount's
      }
      c.value = dev_.errorCount();
      if (c.value != attributed_.load()) {
        c.commit = CommitResult::Gate;
      } else {
        c.commit = CommitResult::Done;
        j->committed.insert(p);
      }
    }
  }
  c.ns = now();
  post(c);
  if (c.commit != CommitResult::Done) return;
  if (s.sink) {
    Output o;
    o.position = e.pos;
    o.attempt = e.att;
    o.surface = e.value == kNoSurface ? -1 : std::int32_t(e.value);
    o.frameKey = frameKey;
    s.sink->commit(o);
  }
  Event d;
  d.kind = Event::Kind::Delivered;
  d.req = e.req;
  d.att = e.att;
  post(d);
}

}  // namespace palladion::render::loop
