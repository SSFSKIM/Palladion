// Reuse equals rendering again (palladion/graph/check/reuse.h).
#include "palladion/graph/check/reuse.h"

#include <algorithm>
#include <cstdio>
#include <set>

#include "frame_admit.h"
#include "palladion/graph/key.h"

namespace palladion::graph::check::reuse {

// ---- The gate ------------------------------------------------------------------------------------------------------

void Gate::open() {
  {
    std::lock_guard<std::mutex> l(m_);
    open_ = true;
  }
  cv_.notify_all();
}

void Gate::pass() {
  std::unique_lock<std::mutex> l(m_);
  if (cv_.wait_for(l, kGateMost, [&] { return open_; })) return;
  open_ = expired_ = true;
  l.unlock();
  cv_.notify_all();
}

bool Gate::expired() const {
  std::lock_guard<std::mutex> l(m_);
  return expired_;
}

// ---- A flight ------------------------------------------------------------------------------------------------------

/// The resolver with what it was asked and answered kept.
class Flight::Log final : public Resolver {
 public:
  explicit Log(Resolver& to) : to_(to) {}
  Resolution resolve(const ProductRequest& r) override {
    Resolution x = to_.resolve(r);
    Answered a;
    a.key = r.key;
    a.answer = x.answer;
    a.elidable = r.elidable;
    a.asked_split = r.split;
    a.stored_split = x.answer == Answer::Read && !x.split.empty() ? x.split : r.split;
    a.held = x.product;
    seen.push_back(std::move(a));
    return x;
  }
  std::vector<Answered> seen;

 private:
  Resolver& to_;
};

class Flight::Pick final : public Chooser {
 public:
  explicit Pick(const Picks& p) : picks_(p) {}
  std::uint32_t choose(std::string_view kind, std::string_view, std::span<const std::string> members) override {
    const auto it = picks_.find(std::string(kind));
    if (it == picks_.end()) return 0;
    const auto m = std::find(members.begin(), members.end(), it->second);
    if (m == members.end()) missing = std::string(kind) + "'s member " + it->second;
    return m == members.end() ? 0 : std::uint32_t(m - members.begin());
  }
  std::string missing;  // a pick the choice did not offer

 private:
  const Picks& picks_;
};

struct Flight::Taken {
  std::mutex m;
  std::vector<std::vector<std::vector<std::uint8_t>>> bytes;  // per unit, per root slot
  std::string error;
};

Flight::Flight(const Bench& bench, const Subject& subject, Resolver& resolver, Tuning tuning, Picks picks)
    : bench_(bench), subject_(subject), resolver_(resolver), tuning_(std::move(tuning)), picks_(std::move(picks)) {}

Flight::~Flight() { drop(); }

bool Flight::fail(std::string what) {
  if (error_.empty()) error_ = subject_.name + ": " + std::move(what);
  drop();
  return false;
}

/// Whatever was submitted completes first; then the recordings and the frames go.
void Flight::drop() {
  for (const auto& r : recordings_)
    if (r && r->state() == gpu::RecordingState::Recording) r->drop();
  if (serial_) {
    if (bench_.settle) {
      bench_.settle();
    } else {
      try {
        bench_.device->wait(serial_);
      } catch (const gpu::SubmissionFailed&) {
      }
    }
  }
  recordings_.clear();
  for (const auto& f : frames_)
    if (f) f->release();
  frames_.clear();
}

bool Flight::instantiate() {
  std::string e;
  preset_ = bench_.preset(tuning_, &e);
  if (!preset_) return fail("the preset did not resolve: " + e);
  canonical_ = graph::canonical(*subject_.graph);
  const Lowered lowered = lower(canonical_.shape, *preset_, *bench_.registry);
  if (!lowered.plan) return fail("not lowered: " + lowered.error);
  plan_ = lowered.plan;
  log_ = std::make_unique<Log>(resolver_);
  pick_ = std::make_unique<Pick>(picks_);
  ctx_ = {};
  ctx_.graph = subject_.graph;
  ctx_.canonical = &canonical_;
  ctx_.plan = plan_.get();
  ctx_.registry = bench_.registry;
  ctx_.pipelines = bench_.pipelines;
  ctx_.device = bench_.device;
  ctx_.preset = &*preset_;
  ctx_.resolver = log_.get();
  ctx_.chooser = pick_.get();
  ctx_.capacities = subject_.capacities;
  ctx_.frame = subject_.data;
  ctx_.frame_at = subject_.data_at;
  ctx_.contexts = subject_.contexts;
  ctx_.render_epoch = bench_.render_epoch;
  ctx_.reuse_scratch = bench_.reuse_scratch;
  ctx_.placed_by_lifetime = bench_.placed_by_lifetime;
  ctx_.lifetime_fill = bench_.lifetime_fill;
  made_ = graph::instantiate(ctx_);
  if (!made_.instance) return fail("not instantiated: " + made_.error);
  if (!pick_->missing.empty()) return fail("the pick " + pick_->missing + " cannot run here or does not fit");
  const Instance& I = *made_.instance;
  // The picks took: every work of a kind they name settled on that member, and lowers it where no form stands in.
  for (const Unit& u : I.units)
    for (const std::uint32_t w : u.works)
      for (const std::uint32_t v : I.works[w].links) {
        const auto it = picks_.find(plan_->nodes[v].shape.kind);
        if (it == picks_.end()) continue;
        const std::string& member = plan_->nodes[v].members[I.picks[v]];
        const std::string& lowered = I.works[w].chain < 0 ? I.works[w].implementation : member;
        if (!I.settled[v].picked || member != it->second || lowered != it->second)
          return fail("it settled " + it->first + " on " + member + " and lowers " + lowered + ", not the pick " + it->second);
      }
  answered_ = std::move(log_->seen);
  for (Answered& a : answered_) {
    a.product = ~0u;
    for (std::uint32_t q = 0; q < I.answers.size(); ++q) {
      if (!I.answers[q].asked || !(I.answers[q].key == a.key)) continue;
      const std::uint32_t n = plan_->products[q].node;
      a.product = q;
      a.kind = plan_->nodes[n].shape.kind;
      a.place = subject_.graph->nodes()[canonical_.graph_node[n]].place;
      a.frame = plan_->nodes[n].frame;
      a.elided = I.answers[q].elided;
      a.hosted = I.hosts(q);
    }
  }
  frames_.resize(I.units.size());
  recordings_.resize(I.units.size());
  prepared_.assign(I.units.size(), 0);
  roots_.resize(I.units.size());
  return true;
}

bool Flight::takeRoom() {
  const Instance& I = *made_.instance;
  HeldOthers held;
  for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) {
    // Without loans, so that no record meets its own loan and has to end the frame and admit it again.
    gpu::Reservation r = I.units[ui].reservation;
    r.noLoan = true;
    Admitted a = admitWaiting(*bench_.device, bench_.device->frameBudget(), r, "unit " + std::to_string(ui), held);
    if (!a.frame) return fail(a.error);
    frames_[ui] = std::move(a.frame);
    ++held.frames, held.bytes += frames_[ui]->reserved();
  }
  for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) {
    if (!check_reads(I, ui).empty()) continue;  // it reads what an earlier unit here has yet to be recorded to produce
    const Prepared p = prepareWaiting(*bench_.device, frames_[ui], PrepareUnit{&I, ui, &ctx_},
                                      "unit " + std::to_string(ui), nullptr, held);
    if (!p.prepared) return fail(p.error);
    prepared_[ui] = 1;
  }
  return true;
}

bool Flight::recordUnits(std::chrono::milliseconds within) {
  const Instance& I = *made_.instance;
  taken_ = std::make_shared<Taken>();
  taken_->bytes.resize(I.units.size());
  HeldOthers held;
  for (const auto& f : frames_) ++held.frames, held.bytes += f->reserved();
  for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) {
    const Unit& u = I.units[ui];
    const std::string what = "unit " + std::to_string(ui);
    if (!prepared_[ui]) {
      const Prepared p =
          prepareWaiting(*bench_.device, frames_[ui], PrepareUnit{&I, ui, &ctx_}, what, nullptr, held, within);
      if (!p.prepared) return fail(p.error);
    }
    // What it reads from the store, and the state each product is in as the recording binds it.
    std::set<std::uint32_t> seen;
    for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
      const gpu::SlotDecl& d = u.graph.slots[s];
      if (d.own != gpu::Ownership::SharedDerived || d.produced || !u.bindings.slots[s].product) continue;
      if (seen.insert(u.slots[s].index).second)
        reads_.push_back({ui, u.slots[s].index, u.bindings.slots[s].product, u.bindings.slots[s].product->state(),
                          gpu::ProductState::Empty});
    }
    if (u.kind == Unit::Kind::Frame)
      for (const Root& root : plan_->roots) {
        if (root.kind != RootKind::Output) continue;
        std::vector<std::pair<std::pair<std::uint32_t, std::uint32_t>, std::uint32_t>> found;
        for (std::uint32_t s = 0; s < u.slots.size(); ++s) {
          const SlotSite& x = u.slots[s];
          if (x.role == SlotSite::Role::Product && !x.shadow && x.index == *plan_->nodes[root.node].main)
            found.push_back({{x.component, x.part}, s});
        }
        std::sort(found.begin(), found.end());
        for (const auto& [at, s] : found) {
          if (u.graph.slots[s].memory != gpu::Memory::Readback) return fail("the output root is not in Readback memory");
          roots_[ui].push_back(s);
        }
      }
    taken_->bytes[ui].resize(roots_[ui].size());
    Recorded r = recordWaiting(*bench_.device, frames_[ui], u.graph, u.bindings, u.labels, what, nullptr, held, within);
    if (!r.rec) return fail(r.error);
    recordings_[ui] = std::move(r.rec);
    std::string e;
    if (!graph::record(I, ui, *recordings_[ui], *bench_.device, ctx_, &e)) return fail(what + ": " + e);
  }
  return true;
}

bool Flight::submit(Gate* gate) {
  const Instance& I = *made_.instance;
  std::vector<gpu::SegmentRef> all;
  for (std::uint32_t ui = 0; ui < I.units.size(); ++ui) {
    gpu::Recording* raw = recordings_[ui].get();
    recordings_[ui]->onSegment([&I, ui, raw, gate, taken = taken_, roots = roots_[ui]](gpu::SegmentEvent& ev) {
      if (gate) gate->pass();
      std::lock_guard<std::mutex> l(taken->m);
      if (ev.completion().outcome != gpu::Outcome::Completed) return;
      const Verdict v = judge(I, ui, ev.segment(), *raw);
      if (v.retry) {
        if (taken->error.empty())
          taken->error = "a judge reported an overflow, and a comparison makes no retry: size the frame's capacities first";
        if (v.reject) ev.reject("overflowed");
        return;
      }
      for (std::size_t k = 0; k < roots.size(); ++k) {
        if (!taken->bytes[ui][k].empty()) continue;
        const std::span<const std::byte> b = raw->readback(roots[k]);
        const auto* p = reinterpret_cast<const std::uint8_t*>(b.data());
        taken->bytes[ui][k].assign(p, p + b.size());
      }
    });
    for (std::uint32_t s = 0; s < I.units[ui].graph.segments.size(); ++s) all.push_back({recordings_[ui], s});
  }
  serial_ = bench_.device->submit(all);
  if (!serial_) {
    std::string why;
    for (const auto& r : recordings_)
      if (!r->refusal().empty()) why += (why.empty() ? "" : "; ") + r->refusal();
    return fail("the frame was not submitted: " + why);
  }
  for (BoundRead& b : reads_)
    if (const auto held = b.held.lock()) b.at_submit = held->state();
  return true;
}

bool Flight::land() {
  std::string failed;
  if (bench_.settle) {
    bench_.settle();
  } else {
    try {
      bench_.device->wait(serial_);
    } catch (const gpu::SubmissionFailed& f) {
      failed = std::string("the submission ") + gpu::outcomeName(f.outcome) + ": " + f.what();
    }
  }
  {
    std::lock_guard<std::mutex> l(taken_->m);
    if (failed.empty()) failed = taken_->error;
    for (const auto& unit : taken_->bytes)
      for (const auto& part : unit) {
        if (part.empty() && failed.empty()) failed = "the output root's bytes were never readable";
        picture_.insert(picture_.end(), part.begin(), part.end());
      }
  }
  if (failed.empty() && picture_.empty()) failed = "the frame has no output root";
  if (!failed.empty()) return fail(failed);
  drop();
  return true;
}

bool Flight::run() { return instantiate() && takeRoom() && recordUnits() && submit() && land(); }

const Answered* Flight::of(std::uint32_t product) const {
  for (const Answered& a : answered_)
    if (a.product == product) return &a;
  return nullptr;
}

std::size_t Flight::count(Answer answer) const {
  return std::size_t(std::count_if(answered_.begin(), answered_.end(), [&](const Answered& a) { return a.answer == answer; }));
}

bool Flight::takes(const std::string& form) const {
  const Instance* I = instance();
  return I && std::any_of(I->chains.begin(), I->chains.end(), [&](std::uint32_t c) { return plan_->chains[c].id == form; });
}

bool Flight::makes(std::uint32_t product) const {
  const Instance* I = instance();
  if (!I) return false;
  const std::uint32_t node = plan_->products[product].node;
  for (const Unit& u : I->units)
    for (std::uint32_t w : u.works)
      if (std::find(I->works[w].links.begin(), I->works[w].links.end(), node) != I->works[w].links.end()) return true;
  return false;
}

std::string Flight::made() const {
  std::string o;
  const Instance* I = instance();
  if (!I) return o;
  for (const Unit& u : I->units) {
    if (!o.empty()) o += " |";
    for (std::uint32_t w : u.works)
      o += (o.empty() ? "" : " ") + (I->works[w].chain >= 0 ? I->works[w].implementation : plan_->nodes[I->works[w].node].shape.kind);
  }
  return o;
}

ir::Hash key_of(const Bench& bench, const Subject& subject, const Flight& flight, std::uint32_t product) {
  const PlanProduct& p = flight.plan()->products[product];
  const ResolvedPreset& preset = *flight.preset();
  return product_key(subject.graph->nodes()[flight.canonical().graph_node[p.node]].hash, p.port, preset.key,
                     bench.render_epoch, stored_layout(p.form, preset.tuning("slot_bytes_limit").value_or(0)));
}

Resolution Substitute::resolve(const ProductRequest& request) {
  const auto it = lies.find(request.key);
  return it == lies.end() ? store_->resolve(request) : it->second;
}

// ---- The comparison ------------------------------------------------------------------------------------------------

std::vector<std::string> forms_across_shared(const RegistrySnapshot& registry, gpu::DeviceClass cls) {
  std::vector<std::string> out;
  for (const FusedForm* f : registry.fused_forms()) {
    if (!f->runs_on(cls)) continue;
    bool across = false;
    for (std::size_t l = 0; l + 1 < f->chain.size(); ++l) {
      const NodeKind* k = registry.kind(f->chain[l].kind);
      across |= k && k->reuse == Reuse::Shared;
    }
    if (across) out.push_back(f->id);
  }
  return out;
}

namespace {

const char* text(gpu::ProductState s) {
  switch (s) {
    case gpu::ProductState::Empty: return "empty";
    case gpu::ProductState::Producing: return "being produced";
    case gpu::ProductState::Complete: return "complete";
    case gpu::ProductState::Failed: return "failed";
    case gpu::ProductState::Refused: return "refused";
  }
  return "?";
}

/// One case's runs.
class Comparison {
 public:
  Comparison(const Bench& b, const Case& c, Compared& out) : b_(b), c_(c), out_(out) {}

  void run() {
    const FusedForm* form = nullptr;
    for (const FusedForm* f : b_.registry->fused_forms())
      if (f->id == c_.form) form = f;
    if (!form) return failed("the registry holds no such fused form");
    // The members the form names; a kind it names none for takes its first.
    for (const ChainLink& l : form->chain)
      if (!l.member.empty()) named_[l.kind] = l.member;

    // The reference, and what the plan says the form elides.
    LocalResolver none = store();
    none.policy = [](const ProductRequest&) { return Answer::Keep; };
    Flight ref(b_, c_.frame, none, {{"unfused", 1}}, named_);
    if (!go(ref, "reference")) return;
    expect(ref, "reference", !ref.takes(c_.form), "took the form under `unfused`");
    reference_ = ref.picture();
    out_.pictures.push_back(reference_);

    Flight kept(b_, c_.frame, none, {}, named_);
    if (!go(kept, "kept and fused")) return;
    for (const PlanChain& ch : kept.plan()->chains)
      if (ch.id == c_.form && !ch.shared.empty() && shared_.empty()) shared_ = ch.shared;
    if (shared_.empty()) return failed("the frame holds no match of the form across a shared product");
    if (!expect(kept, "kept and fused", kept.takes(c_.form), "did not take the form (it may not fit this frame)")) return;
    for (std::uint32_t q : shared_) {
      const Answered* a = kept.of(q);
      expect(kept, "kept and fused", a && a->answer == Answer::Keep && a->elided, "did not keep and elide " + label(kept, q));
      keys_.push_back(key_of(b_, c_.frame, kept, q));
    }
    expect(kept, "kept and fused", !kept.count(Answer::Read), "read a product");
    same(kept, "kept and fused");

    // A kept product is never a hit.
    {
      none.policy = serve(all());
      Flight again(b_, c_.frame, none, {}, named_);
      if (go(again, "again after kept")) {
        published(again, "again after kept", all());
        same(again, "again after kept");
      }
    }

    // The other frame: the same plan, every one of these products another.
    Flight other(b_, c_.other, none, {{"unfused", 1}}, named_);
    none.policy = [](const ProductRequest&) { return Answer::Keep; };
    if (!go(other, "the other frame's reference")) return;
    const std::vector<std::uint8_t> others = other.picture();
    out_.pictures.push_back(others);
    if (!(other.canonical().shape == ref.canonical().shape)) return failed("the other frame has another plan");
    for (std::size_t k = 0; k < shared_.size(); ++k) {
      other_keys_.push_back(key_of(b_, c_.other, other, shared_[k]));
      if (other_keys_.back() == keys_[k]) return failed("the other frame's " + label(other, shared_[k]) + " is the same product");
    }
    if (b_.kernels && others == reference_) return failed("the other frame has the same picture");

    for (const std::vector<std::uint32_t>& s : subsets()) {
      for (const bool hosted : {false, true}) {
        together(s, named_, "published in this submission", hosted);
        earlier(s, true, hosted);
        earlier(s, false, hosted);
      }
    }
    fresh();
    shared_store(others);
    for (std::uint32_t q : shared_) control(q);
    members(*form);
    char line[256];
    std::snprintf(line, sizeof line, "%zu shared product(s) elided; served alone and together, from units of their own and "
                  "hosted, in this submission, in flight%s and complete; kept, fused and not; %u frame(s) so far", shared_.size(),
                  b_.submit_waits ? " (read complete: submit waits here)" : "", out_.frames);
    out_.lines.push_back(c_.form + ": " + line);
  }

 private:
  LocalResolver store(bool hosted = false) const {
    LocalResolver s(*b_.device, b_.device->derivedBudget());
    s.own_unit = [hosted](const ProductRequest&) { return !hosted; };
    return s;
  }
  std::vector<std::uint32_t> all() const { return shared_; }
  /// Each product alone, and all of them.
  std::vector<std::vector<std::uint32_t>> subsets() const {
    std::vector<std::vector<std::uint32_t>> out;
    for (std::uint32_t q : shared_) out.push_back({q});
    if (shared_.size() > 1) out.push_back(shared_);
    return out;
  }
  /// Publishes the products `served` of either frame and keeps every other.
  std::function<Answer(const ProductRequest&)> serve(const std::vector<std::uint32_t>& served) const {
    std::set<ir::Hash> k;
    for (std::size_t i = 0; i < shared_.size(); ++i)
      if (std::find(served.begin(), served.end(), shared_[i]) != served.end()) {
        k.insert(keys_[i]);
        if (i < other_keys_.size()) k.insert(other_keys_[i]);
      }
    return [k](const ProductRequest& r) { return k.count(r.key) ? Answer::Publish : Answer::Keep; };
  }

  static bool one(const std::weak_ptr<gpu::Product>& a, const std::weak_ptr<gpu::Product>& b) {
    const std::shared_ptr<gpu::Product> x = a.lock();
    return x && x == b.lock();
  }
  void failed(const std::string& what) { out_.failures.push_back(c_.form + ": " + what); }
  void failed(const std::string& where, const std::string& what) { failed(c_.frame.name + ", " + where + ": " + what); }
  bool expect(const Flight& f, const std::string& where, bool held, const std::string& what) {
    if (!held) failed(where, "it " + what + " (its works: " + f.made() + ")");
    return held;
  }
  static std::string label(const Flight& f, std::uint32_t q) {
    return "the product of " + f.plan()->nodes[f.plan()->products[q].node].shape.kind;
  }
  void tally(const Flight& f) {
    ++out_.frames;
    out_.read += std::uint32_t(f.count(Answer::Read));
    out_.published += std::uint32_t(f.count(Answer::Publish));
    out_.kept += std::uint32_t(f.count(Answer::Keep));
  }
  bool go(Flight& f, const std::string& where) {
    const bool ok = f.run();
    if (!ok) failed(where, f.error());
    tally(f);
    return ok;
  }
  void equal(const Flight& f, const std::string& where, const std::vector<std::uint8_t>& want) {
    out_.pictures.push_back(f.picture());
    if (f.picture().size() != want.size()) return failed(where, "its picture is of another size than the reference's");
    if (!b_.kernels || f.picture() == want) return;
    const auto at = std::mismatch(want.begin(), want.end(), f.picture().begin()).first - want.begin();
    std::size_t words = 0;
    for (std::size_t i = 0; i + 4 <= want.size(); i += 4) words += !std::equal(&want[i], &want[i] + 4, &f.picture()[i]);
    failed(where, "its picture differs from the reference in " + std::to_string(words) + " words, first at byte " +
                      std::to_string(at) + " (its works: " + f.made() + ")");
  }
  void same(const Flight& f, const std::string& where) { equal(f, where, reference_); }

  /// `f` made and published every product of `served`, each in a unit of its own or, `hosted`, all in the frame's one
  /// unit, kept the form's others and read none.
  void published(const Flight& f, const std::string& where, const std::vector<std::uint32_t>& served, bool hosted = false) {
    const std::vector<Unit>& units = f.instance()->units;
    expect(f, where, units.size() == (hosted ? 1 : served.size() + 1), "has " + std::to_string(units.size()) + " units");
    std::vector<std::uint32_t> in_plan = served;
    std::sort(in_plan.begin(), in_plan.end());
    expect(f, where, units.back().products == (hosted ? in_plan : std::vector<std::uint32_t>{}),
           "does not name what its frame's unit publishes");
    expect(f, where, !f.takes(c_.form), "took the form across a product it published");
    expect(f, where, !f.count(Answer::Read), "read a product of an earlier frame");
    for (std::uint32_t q : shared_) {
      const Answered* a = f.of(q);
      const bool mine = std::find(served.begin(), served.end(), q) != served.end();
      if (!expect(f, where, a, "never asked for " + label(f, q))) continue;
      expect(f, where, a->answer == (mine ? Answer::Publish : Answer::Keep), "answered " + std::string(name(a->answer)) + " for " + label(f, q));
      expect(f, where, f.makes(q), "has no work for " + label(f, q));
      if (!mine) continue;
      expect(f, where, a->hosted == hosted, std::string(hosted ? "did not host " : "hosted ") + label(f, q));
      const auto b = std::find_if(f.reads().begin(), f.reads().end(), [&](const BoundRead& x) { return x.product == q; });
      if (hosted) {
        // The unit that writes it reads it, through the slot it wrote.
        expect(f, where, b == f.reads().end(), "bound " + label(f, q) + ", which it hosts, as another's");
        continue;
      }
      expect(f, where, b != f.reads().end(), "bound " + label(f, q) + " to no reader");
      if (b == f.reads().end()) continue;
      expect(f, where, one(b->held, a->held), "bound another product than it published for " + label(f, q));
      expect(f, where, b->at_record == gpu::ProductState::Producing,
             "found " + label(f, q) + " " + text(b->at_record) + " when its reader was recorded, not being produced");
    }
  }

  /// `f` read of `served` the very products `from` made, with no work of its own for them, in the state `want`.
  void readFrom(const Flight& f, const Flight& from, const std::string& where, const std::vector<std::uint32_t>& served,
                gpu::ProductState want) {
    expect(f, where, !f.takes(c_.form), "took the form across a product it read");
    std::size_t read = 0;
    for (std::uint32_t q : shared_) {
      const Answered* a = f.of(q);
      if (std::find(served.begin(), served.end(), q) == served.end()) {
        expect(f, where, !a || a->answer == Answer::Keep, "did not keep " + label(f, q));
        continue;
      }
      // Under a product read, another is not in the instance: not asked for, and not made.
      expect(f, where, !f.makes(q), "made " + label(f, q) + ", which the store held");
      if (!a) continue;
      if (!expect(f, where, a->answer == Answer::Read, "answered " + std::string(name(a->answer)) + " for " + label(f, q)))
        continue;
      ++read;
      const Answered* w = from.of(q);
      const auto b = std::find_if(f.reads().begin(), f.reads().end(), [&](const BoundRead& x) { return x.product == q; });
      if (!expect(f, where, b != f.reads().end(), "bound " + label(f, q) + " to no reader")) continue;
      expect(f, where, w && one(b->held, w->held), "was not bound to the product the earlier frame published for " + label(f, q));
      expect(f, where, b->at_record == want && b->at_submit == want,
             "found " + label(f, q) + " " + text(b->at_record) + " when recorded and " + text(b->at_submit) +
                 " when submitted, not " + text(want));
    }
    expect(f, where, read > 0, "read no product of the form's");
  }

  void together(const std::vector<std::uint32_t>& served, const Picks& picks, const std::string& name, bool hosted = false) {
    LocalResolver s = store(hosted);
    s.policy = serve(served);
    const std::string where = name + (hosted ? ", hosted" : "") + of(served);
    Flight f(b_, c_.frame, s, {}, picks);
    if (!go(f, where)) return;
    published(f, where, served, hosted);
    same(f, where);
  }

  /// The frame, which publishes, then the frame again, which reads: in flight, or complete.
  void earlier(const std::vector<std::uint32_t>& served, bool in_flight, bool hosted) {
    LocalResolver s = store(hosted);
    s.policy = serve(served);
    const std::string where = std::string(in_flight ? "read in flight" : "read complete") + (hosted ? ", hosted" : "") + of(served);
    Gate gate;  // before the flights: what they submitted completes, through it, as they go
    Flight cold(b_, c_.frame, s, {}, named_), reader(b_, c_.frame, s, {}, named_);
    struct Open {
      Gate& g;
      ~Open() { g.open(); }
    } open{gate};
    if (!in_flight) {
      if (!go(cold, where + ", the producer")) return;
      if (!go(reader, where)) return;
    } else {
      // Both have their room, and the reader is prepared, before the gate closes behind the producer's submission.
      const bool gated = !b_.submit_waits;
      bool ok = cold.instantiate() && cold.takeRoom() && cold.recordUnits() && reader.instantiate() && reader.takeRoom() &&
                cold.submit(gated ? &gate : nullptr) && reader.recordUnits(gated ? kBehindTheGate : kAdmissionWait) && reader.submit();
      gate.open();
      ok = ok && cold.land() && reader.land();
      tally(cold), tally(reader);
      if (gate.expired()) return failed(where, "the gate held its submission past its bound and opened by itself");
      if (!ok) return failed(where, cold.error().empty() ? reader.error() : "the producer: " + cold.error());
    }
    published(cold, where + ", the producer", served, hosted);
    same(cold, where + ", the producer");
    readFrom(reader, cold, where, served,
             in_flight && !b_.submit_waits ? gpu::ProductState::Producing : gpu::ProductState::Complete);
    same(reader, where);
  }

  /// `no_reuse` over a store that holds the products: none is read, and the form is taken.
  void fresh() {
    LocalResolver s = store();
    s.policy = serve(all());
    {
      Flight cold(b_, c_.frame, s, {}, named_);
      if (!go(cold, "no_reuse, the producer")) return;
    }
    Flight f(b_, c_.frame, s, {{"no_reuse", 1}}, named_);
    if (!go(f, "no_reuse")) return;
    expect(f, "no_reuse", f.takes(c_.form), "did not take the form");
    expect(f, "no_reuse", !f.count(Answer::Read) && !f.count(Answer::Publish), "used the store");
    same(f, "no_reuse");
  }

  /// One store over both frames, then emptied by force and refilled by the other's products before the frame comes back.
  void shared_store(const std::vector<std::uint8_t>& others) {
    LocalResolver s = store();
    s.policy = serve(all());
    std::vector<std::weak_ptr<gpu::Product>> gone;
    {
      Flight first(b_, c_.frame, s, {}, named_), second(b_, c_.other, s, {}, named_);
      if (!go(first, "one store, the frame") || !go(second, "one store, the other frame")) return;
      published(second, "one store, the other frame", all());
      equal(second, "one store, the other frame", others);
      for (std::uint32_t q : shared_)
        if (const Answered* a = first.of(q)) gone.push_back(a->held);
    }
    for (const ir::Hash& k : keys_)
      if (!s.find(k)) failed("one store", "it no longer holds the frame's product before it was emptied");
    s.forget();
    for (const auto& p : gone)
      if (!p.expired()) failed("emptied", "a product outlived the store");
    {
      Flight refill(b_, c_.other, s, {}, named_);
      if (!go(refill, "emptied, the other frame")) return;
      published(refill, "emptied, the other frame", all());
      equal(refill, "emptied, the other frame", others);
    }
    Flight f(b_, c_.frame, s, {}, named_);
    if (!go(f, "emptied")) return;
    published(f, "emptied", all());
    same(f, "emptied");
  }

  /// The stale product: the frame reads the other frame's in place of its own, and its picture must show it.
  void control(std::uint32_t q) {
    LocalResolver s = store();
    s.policy = serve({q});
    Flight other(b_, c_.other, s, {}, named_);
    if (!go(other, "the control's producer")) return;
    const std::size_t k = std::size_t(std::find(shared_.begin(), shared_.end(), q) - shared_.begin());
    const Answered* a = other.of(q);
    Substitute stale(s);
    if (a) stale.lies[keys_[k]] = {Answer::Read, a->held.lock(), a->stored_split};
    Flight f(b_, c_.frame, stale, {}, named_);
    if (!go(f, "the control")) return;
    readFrom(f, other, "the control", {q}, gpu::ProductState::Complete);
    if (b_.kernels && f.picture() == reference_)
      failed("the control", "reading the other frame's " + label(f, q) + " left the picture as it was: this comparison cannot see a stale product");
  }

  /// Every runnable member of each link's kind: the form is taken with the ones it names, and with no other.
  void members(const FusedForm& form) {
    const ResolvedPreset preset = *b_.preset({}, nullptr);
    for (const ChainLink& l : form.chain) {
      for (const auto& [kind, runnable] : preset.runnable) {
        if (kind != l.kind || runnable.size() < 2) continue;
        for (const std::string& m : runnable) {
          if (std::ranges::find(c_.unfit, m) != c_.unfit.end()) continue;
          Picks picks = named_;
          picks[l.kind] = m;
          const std::string where = l.kind + " by " + m;
          LocalResolver s = store();
          s.policy = [](const ProductRequest&) { return Answer::Keep; };
          Flight f(b_, c_.frame, s, {}, picks);
          if (!go(f, where + ", kept")) continue;
          const bool takes = l.member.empty() || l.member == m;
          expect(f, where + ", kept", f.takes(c_.form) == takes, takes ? "did not take the form" : "took a form that stands in for another member");
          same(f, where + ", kept");
          together(all(), picks, where + ", published in this submission");
        }
        break;
      }
    }
  }

  std::string of(const std::vector<std::uint32_t>& served) const {
    if (shared_.size() < 2) return {};
    if (served.size() == shared_.size()) return " (every shared product)";
    for (std::size_t i = 0; i < shared_.size(); ++i)
      if (shared_[i] == served[0]) return " (shared product " + std::to_string(i + 1) + " alone)";
    return {};
  }

  const Bench& b_;
  const Case& c_;
  Compared& out_;
  Picks named_;
  std::vector<std::uint32_t> shared_;  // the plan's shared products the form elides, in link order
  std::vector<ir::Hash> keys_, other_keys_;
  std::vector<std::uint8_t> reference_;
};

}  // namespace

Compared compare_forms(const Bench& bench, std::span<const Case> cases) {
  Compared out;
  const std::vector<std::string> across = forms_across_shared(*bench.registry, bench.device->deviceClass());
  for (const std::string& f : across)
    if (std::none_of(cases.begin(), cases.end(), [&](const Case& c) { return c.form == f; }))
      out.failures.push_back(f + ": it crosses a shared product and has no case");
  for (const Case& c : cases) {
    if (std::find(across.begin(), across.end(), c.form) == across.end()) {
      out.failures.push_back(c.form + ": no fused form of that name crosses a shared product on this device's class");
      continue;
    }
    Comparison(bench, c, out).run();
  }
  return out;
}

}  // namespace palladion::graph::check::reuse
