// An executable that says whether it fits a frame (C12 N3, item `C`; exec.h, Executable::fits): which members reach the
// chooser and which matches are taken, when the check is asked, what is refused where nothing fits, a wrong promise as
// a Defect, the registry's rule for fused forms, and what a retry holds to; and the
// forms that stand in for one member of a group (ChainLink::member), which follow the pick.
#include <gtest/gtest.h>

#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <type_traits>
#include <vector>

#include "support.h"

namespace palladion::graph {
namespace {

using namespace test;
using gpu::DeviceClass;
constexpr gpu::Access R = gpu::Access::Read, W = gpu::Access::Write;
constexpr std::uint32_t kC = gpu::kStageCompute;
constexpr std::uint64_t us(std::uint64_t n) { return n * 1'000'000; }  // picoseconds

std::vector<Count> items(std::uint64_t n) { return {{"items", n, std::nullopt}}; }

using Check = std::function<bool(const FitContext&)>;
bool yes(const FitContext&) { return true; }
bool no(const FitContext& c) { return c.within("figure", 2, 1); }
/// The check of the kinds below: the work promised, in items, held to the hard ceiling.
bool promised(const FitContext& c) {
  return c.within(items(c.nodes[0]->params[1].u));
}

/// Every check, size, choice and question of a world's instances, in the order made: "fits <id>", "sizes <id>",
/// "choose <member> ...", "ask <form>@<node>".
using Log = std::vector<std::string>;

class LoggedChooser final : public Chooser {
 public:
  LoggedChooser(Log& log, std::uint32_t pick) : pick(pick), log_(&log) {}
  std::uint32_t choose(std::string_view, std::string_view, std::span<const std::string> m) override {
    std::string l = "choose";
    for (const std::string& x : m) l += " " + x;
    log_->push_back(l);
    return pick;
  }
  std::uint32_t pick;

 private:
  Log* log_;
};

/// Beside register_exec's kinds, t.job and t.job_shared (Reuse::Shared): `in`, `items`, `promised`, `items` items of
/// work at 1 us each and 1 us a dispatch. Their group "job" has two members of the same bytes: "job.whole", one
/// dispatch of them all, and "job.cut", cut along them (finest 8). And the fused forms t.fuse.job_offset (t.job ->
/// t.offset), t.fuse.jobshared_offset (across the shared product) and t.fuse.fill_job_offset. `checks` names the
/// executables, of any kind, that declare a check.
struct Fit : World {
  std::shared_ptr<Log> log = std::make_shared<Log>();

  Fit(DeviceClass c, const std::map<std::string, Check>& checks, ExecOptions o = {}) : Fit(c, std::make_shared<Log>(), checks, std::move(o)) {}

  /// What the log holds under `what`, without the word.
  std::vector<std::string> of(const std::string& what) const {
    std::vector<std::string> out;
    for (const std::string& l : *log)
      if (l.rfind(what + " ", 0) == 0) out.push_back(l.substr(what.size() + 1));
    return out;
  }

 private:
  static ExecOptions logged(std::shared_ptr<Log> log, std::map<std::string, Check> checks, ExecOptions o) {
    o.wrap = [log, checks, then = o.wrap](const std::string& id, Executable& x) {
      if (then) then(id, x);
      x.sizes = [log, id, sizes = x.sizes](const SizeContext& c) {
        log->push_back("sizes " + id);
        return sizes ? sizes(c) : Sizes{};
      };
      if (const auto it = checks.find(id); it != checks.end())
        x.fits = [log, id, check = it->second](const FitContext& c) {
          log->push_back("fits " + id);
          return check(c);
        };
    };
    return o;
  }

  Fit(DeviceClass c, std::shared_ptr<Log> l, const std::map<std::string, Check>& checks, ExecOptions options)
      : World(false, c, logged(l, checks, options)), log(l) {
    const ExecOptions o = logged(l, checks, std::move(options));
    for (const bool shared : {false, true}) {
      NodeKind k;
      k.id = shared ? "t.job_shared" : "t.job";
      k.stage = Stage::Frame;
      k.inputs = {port("in", display())};
      k.params = {u32("items"), u32("promised")};
      k.output = as_port(0);
      if (shared) k.reuse = Reuse::Shared;
      r.add_kind(k);
      for (const bool cut : {false, true}) {
        Implementation i = impl(k.id, cut ? "job.cut" : "job.whole", "job", {"t.rgba16", "", {}},
                                [cut](std::span<const NodeShape>, const PlanContext&) {
          Fragment f;
          f.passes = {pass("main", gpu::PassKind::Compute, {use(SlotRef::input(0), R, kC), use(SlotRef::output(), W, kC)})};
          f.passes[0].cost = Cost{};
          f.passes[0].cost->fixed = Cost::Fs::fs(1'000'000'000);
          if (cut) {
            f.passes[0].cost->unit = Cost::Fs::fs(1'000'000'000);
            f.passes[0].cut = CutAxis{"items", 8, std::nullopt};
          } else {
            f.passes[0].cost->counts = {{"items", Cost::Fs::fs(1'000'000'000)}};
          }
          return f;
        });
        i.exec.sizes = [](const SizeContext& c) {
          Sizes z;
          z.counts = items(c.nodes[0]->params[0].u);
          return z;
        };
        o.wrap(i.id, i.exec);
        add(r, std::move(i));
      }
      line(r, k.id, {"job"});
    }
    fused(r, "t.fuse.job_offset", {{"t.job", "job", 0}, {"t.offset", "t.offset", 0}}, true, nullptr, false, false, o.wrap);
    fused(r, "t.fuse.jobshared_offset", {{"t.job_shared", "job", 0}, {"t.offset", "t.offset", 0}}, true, nullptr, false, false, o.wrap);
    fused(r, "t.fuse.fill_job_offset", {{"t.fill", "t.fill", 0}, {"t.job", "job", 0}, {"t.offset", "t.offset", 0}}, true, nullptr,
          false, false, o.wrap);
    log->clear();
  }
};

/// The checks of every executable that must declare one where the job's members do: the forms over them.
std::map<std::string, Check> job_checks(Check whole, Check cut, Check form = yes) {
  return {{"job.whole", std::move(whole)}, {"job.cut", std::move(cut)}, {"t.fuse.job_offset", form},
          {"t.fuse.jobshared_offset", form}, {"t.fuse.fill_job_offset", form}};
}

Params job(std::uint32_t items, std::uint32_t promise) { return {Value::u32(items), Value::u32(promise)}; }

/// A graph, its plan and what instantiates it, kept together (the context points into them).
struct Frame {
  Fit& w;
  Graph g;
  ResolvedPreset pr;
  Planned p;
  FixedResolver res;
  LoggedChooser chooser;
  InstanceContext ctx;

  Frame(Fit& world, Graph graph, Answer a = Answer::Keep, const std::vector<std::pair<std::string, std::uint64_t>>& tuning = {},
        std::uint32_t pick = 0)
      : w(world), g(std::move(graph)), pr(w.preset(tuning)), p(plan_of(g, pr, w.r)), res(w.td->device(), a), chooser(*w.log, pick) {
    if (!p.plan) throw std::runtime_error("the plan: " + p.error);
    answer([a](const ProductRequest&) { return a; });
    ctx = w.context(g, p.canonical, *p.plan, pr, res, &chooser);
  }
  void answer(std::function<Answer(const ProductRequest&)> by) {
    res.by = [log = w.log, by = std::move(by)](const ProductRequest& q) {
      log->push_back("ask " + q.label);
      return by(q);
    };
  }
  Instantiated make() {
    w.log->clear();
    return instantiate(ctx);
  }
  std::uint32_t node(const std::string& kind) const { return node_of(p, kind); }
  std::string picked(const Instance& i, const std::string& kind) const {
    return p.plan->nodes[node(kind)].members[i.picks[node(kind)]];
  }
  std::vector<std::string> taken(const Instance& i) const {
    std::vector<std::string> out;
    for (std::uint32_t c : i.chains) out.push_back(p.plan->chains[c].id);
    return out;
  }
};

using Ids = std::vector<std::string>;

/// A frame refused for want of a member that fits, or for a wrong promise.
void refused(const Instantiated& in, Refusal::Kind kind, std::uint32_t node, const std::vector<std::string>& says) {
  EXPECT_FALSE(in.instance);
  ASSERT_TRUE(in.refusal) << in.error;
  EXPECT_EQ(in.refusal->kind, kind) << in.error;
  EXPECT_EQ(in.refusal->node, node) << in.error;
  for (const std::string& x : says) EXPECT_NE(in.error.find(x), std::string::npos) << x << "\nin: " << in.error;
}

/// Outcomes of `in` where every segment completed but segment `seg` of unit `ui`, judged to need `demand` of capacity 0.
std::vector<UnitOutcome> overflowed(const Instance& in, std::uint32_t ui = 0, std::uint32_t seg = 0, std::uint64_t demand = 1'000) {
  std::vector<UnitOutcome> out;
  for (const Unit& u : in.units) out.push_back(UnitOutcome(u.graph.segments.size()));
  Verdict& v = out[ui].at(seg).verdict;
  v.retry = true;
  if (!in.capacities.empty()) {
    v.count = 1;
    v.demands[0] = {0, demand};
  }
  return out;
}

// ---- Which members and matches run ---------------------------------------------------------------------------------

// 30,000 items in one dispatch are 30 ms, above apple_tile's hard ceiling: the whole member is dropped before the
// chooser, so before anything is sized, and with one member left there is no choice to ask for.
TEST(Fit, AMemberThatDoesNotFitIsDroppedBeforeTheChooserAndNeverSized) {
  Fit w(DeviceClass::AppleTile, job_checks(promised, promised));
  for (const auto& [n, pick, chosen, asked] : std::vector<std::tuple<std::uint32_t, std::uint32_t, std::string, Ids>>{
           {24'000, 0, "job.whole", {"job.whole job.cut"}},
           {24'000, 1, "job.cut", {"job.whole job.cut"}},
           {24'999, 0, "job.whole", {"job.whole job.cut"}},  // 25 ms: at the ceiling, not above it
           {25'000, 0, "job.cut", {}},
           {30'000, 0, "job.cut", {}}}) {
    Frame f(w, chain(*w.snapshot(), {{"t.job", job(n, n)}}), Answer::Keep, {}, pick);
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << n << ": " << in.error;
    EXPECT_EQ(f.picked(*in.instance, "t.job"), chosen) << n;
    EXPECT_EQ(w.of("choose"), asked) << n;
    EXPECT_EQ(w.of("fits"), (Ids{"job.whole", "job.cut"})) << n;
    const Ids sized = w.of("sizes");
    EXPECT_EQ(std::count(sized.begin(), sized.end(), "job.whole"), chosen == "job.whole") << n;
    EXPECT_EQ(std::count(sized.begin(), sized.end(), "job.cut"), chosen == "job.cut") << n;
  }
}

// The chooser's answer counts among the members left, not the plan's.
TEST(Fit, TheChooserPicksAmongTheMembersLeft) {
  ExecOptions o;
  o.grade_two_need = Need{"any device", [](const gpu::DeviceFacts&) { return true; }};
  for (const auto& [unfit, left, pick, chosen] : std::vector<std::tuple<std::string, std::string, std::uint32_t, std::string>>{
           {"grade.one", "grade.two grade.need", 1, "grade.need"},
           {"grade.one", "grade.two grade.need", 0, "grade.two"},
           {"grade.two", "grade.one grade.need", 1, "grade.need"}}) {
    Fit w(DeviceClass::VulkanCore, {{unfit, no}}, o);
    GraphBuilder b(*w.snapshot());
    const NodeRef src = b.add("t.fill", den1());
    const NodeRef field = b.add("t.field", seed(1));
    const NodeRef grade = b.add("t.grade", {Value::f32(1)}, {{Input::of(src)}, {Input::of(field)}});
    b.picture(grade);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(grade)}}));
    Frame f(w, built(b.build()), Answer::Keep, {}, pick);
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(w.of("choose"), (Ids{left}));
    EXPECT_EQ(f.picked(*in.instance, "t.grade"), chosen);
  }
}

// Asked when the walk first needs the node: before its product is asked for, a hit included, once whatever the readers,
// and not at all of what lies under a hit.
TEST(Fit, IsAskedBeforeTheResolverOnAHitTooAndNotUnderOne) {
  Fit w(DeviceClass::AppleTile, job_checks(promised, promised));
  const auto g = [&] { return chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.job_shared", job(2, 2)}, {"t.tint", tint(0.2f)}}); };
  for (const Answer a : {Answer::Read, Answer::Publish, Answer::Keep}) {
    Frame f(w, g(), a);
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    const std::string at = "@" + std::to_string(f.node("t.job_shared"));
    Ids head(w.log->begin(), w.log->begin() + 4);
    EXPECT_EQ(head, (Ids{"fits job.whole", "fits job.cut", "choose job.whole job.cut", "ask t.rgba16" + at})) << name(a);
    EXPECT_EQ(w.of("fits").size(), a == Answer::Read ? 2u : 4u) << name(a) << ": the job under it";
  }
}

// What a check sees: the node's values, the fragment of the member asked, the raster, the frame's data, the bound the
// cut holds and the device's hard ceiling; and its price is the cut's own.
TEST(Fit, SeesTheFrameTheRasterAndTheLimitsAndPricesAsTheCutDoes) {
  for (const auto& [cls, bound, ceiling] : {std::tuple{DeviceClass::AppleTile, us(9'000), us(25'000)},
                                            std::tuple{DeviceClass::VulkanCore, us(9'000), std::uint64_t(0)}}) {
    const int data = 0;
    std::vector<FinestDispatch> priced;
    const auto check = [&, bound = bound, ceiling = ceiling](const FitContext& c) {
      EXPECT_EQ(c.nodes.size(), 1u);
      EXPECT_EQ(c.nodes[0]->kind->id, "t.job");
      EXPECT_EQ(c.width, 64u);
      EXPECT_EQ(c.height, 48u);
      EXPECT_EQ(c.frame, &data);
      EXPECT_EQ(c.dispatch_bound_ps, bound);
      EXPECT_EQ(c.hard_ceiling_ps, ceiling);
      EXPECT_FALSE(c.by_rows);
      const FinestDispatches x = c.finest(items(c.nodes[0]->params[1].u));
      EXPECT_EQ(x.error, "");
      priced.insert(priced.end(), x.passes.begin(), x.passes.end());
      return true;
    };
    Fit w(cls, job_checks(check, check));
    w.height = 48;
    Frame f(w, chain(*w.snapshot(), {{"t.job", job(100, 100)}}), Answer::Keep, {{"dispatch_ns", 9'000'000}});
    f.ctx.frame = &data;
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(in.instance->dispatch_bound_ps, bound);
    EXPECT_EQ(priced, (std::vector<FinestDispatch>{{1, us(101), true, true}, {8, us(9), true, true}}));
  }
}

// The ceiling holds compute passes: a render pass at any price fits, as the lowering lets it run.
TEST(Fit, ARenderPassIsNotHeldToTheCeiling) {
  for (const gpu::PassKind kind : {gpu::PassKind::Compute, gpu::PassKind::Render}) {
    Fragment f;
    f.passes = {pass("main", kind, {})};
    f.passes[0].cost = Cost{};
    f.passes[0].cost->counts = {{"items", Cost::Fs::fs(1'000'000'000)}};
    const FitContext c{.nodes = {}, .fragment = f, .width = 64, .height = 64, .hard_ceiling_ps = us(25'000)};
    EXPECT_TRUE(c.within(items(25'000)));
    EXPECT_EQ(c.within(items(25'001)), kind == gpu::PassKind::Render);
    EXPECT_EQ(c.misfit.pass, kind == gpu::PassKind::Render ? ~0u : 0u);
  }
}

// ---- No member fits ------------------------------------------------------------------------------------------------

// A stored product serves the node as it would were nothing checked; where the frame has to produce it, it is refused
// by name before anything is sized, with what was promised and what it is above.
TEST(Fit, WhereNoMemberFitsAStoredProductServesAndProducingItIsRefusedByName) {
  Fit w(DeviceClass::AppleTile, job_checks(promised, no)), open(DeviceClass::AppleTile, {});
  const auto g = [](const Fit& x) { return chain(*x.snapshot(), {{"t.job_shared", job(30'000, 40'000)}, {"t.tint", tint(0.2f)}}); };
  Frame hit(w, g(w), Answer::Read), usual(open, g(open), Answer::Read);
  const Instantiated in = hit.make(), as_usual = usual.make();
  ASSERT_TRUE(in.instance && as_usual.instance) << in.error << as_usual.error;
  EXPECT_EQ(in.instance->print(), as_usual.instance->print());
  EXPECT_EQ(w.of("ask"), open.of("ask"));
  EXPECT_EQ(w.of("choose"), Ids{}) << "nothing to choose from";

  for (const Answer a : {Answer::Keep, Answer::Publish}) {
    Frame f(w, g(w), a);
    const Instantiated out = f.make();
    refused(out, Refusal::Kind::DispatchBound, f.node("t.job_shared"),
            {"(t.job_shared) has to be produced", "group 'job'", "implementation 'job.whole': pass 0 'main' is promised at 40001000 ns",
             "for items 40000", "hard ceiling of 25000000 ns", "implementation 'job.cut': figure is promised at 2, above its own limit of 1"});
    EXPECT_EQ(out.refusal->pass, 0u);
    EXPECT_EQ(out.refusal->estimate_ps, us(40'001));
    EXPECT_EQ(out.refusal->bound_ps, us(25'000));
    EXPECT_EQ(w.of("sizes"), Ids{}) << "refused before anything is sized";
    EXPECT_EQ(w.of("ask").size(), 1u) << "the store was asked first";
  }
}

// A class with no ceiling prices nothing out: an executable that must stay bounded there brings a limit of its own,
// named with its figures.
TEST(Fit, WithNoCeilingOnlyALimitOfTheExecutablesOwnRefuses) {
  const auto own = [](const FitContext& c) { return promised(c) && c.within("list entries", c.nodes[0]->params[1].u, 5'000); };
  Fit w(DeviceClass::VulkanCore, job_checks(own, own));
  Frame within(w, chain(*w.snapshot(), {{"t.job", job(5'000, 5'000)}}));
  EXPECT_TRUE(within.make().instance);
  Frame above(w, chain(*w.snapshot(), {{"t.job", job(1, 5'001)}}));
  const Instantiated out = above.make();
  refused(out, Refusal::Kind::DispatchBound, above.node("t.job"),
          {"implementation 'job.whole': list entries is promised at 5001, above its own limit of 5000"});
  EXPECT_EQ(out.refusal->pass, Refusal::kUnknown);
  Fit priced(DeviceClass::VulkanCore, job_checks(promised, promised));
  Frame heavy(priced, chain(*priced.snapshot(), {{"t.job", job(1, 4'000'000'000u)}}));
  EXPECT_TRUE(heavy.make().instance) << "4,000 s in a dispatch, and the class holds no ceiling";
}

// A limit of 0 is a member not made for a kind of content: it is dropped for a frame that has any and another member of
// the group is picked, and with no other the refusal names the figure and both values.
TEST(Fit, ALimitOfZeroKeepsAMemberToTheFramesItIsMadeFor) {
  const auto opaque = [](const FitContext& c) { return c.within("translucent draws", c.nodes[0]->params[1].u, 0); };
  for (const bool other : {true, false})
    for (const std::uint32_t draws : {0u, 3u}) {
      Fit w(DeviceClass::VulkanCore, job_checks(opaque, other ? Check(yes) : Check(opaque)));
      Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, draws)}}));
      const Instantiated in = f.make();
      if (draws && !other) {
        refused(in, Refusal::Kind::DispatchBound, f.node("t.job"),
                {"implementation 'job.whole': translucent draws is promised at 3, above its own limit of 0", "implementation 'job.cut'"});
        continue;
      }
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(f.picked(*in.instance, "t.job"), draws ? "job.cut" : "job.whole");
      EXPECT_EQ(w.of("choose").size(), draws ? 0u : 1u);
    }
}

// A promise that leaves out a count its passes are priced by is the check's own error, whatever it answers.
TEST(Fit, APromiseThatCannotBePricedIsADefect) {
  const auto nothing = [](const FitContext& c) {
    EXPECT_FALSE(c.within({}));
    EXPECT_FALSE(c.within("figure", 2, 1)) << "a later limit does not hide it";
    return true;
  };
  Fit w(DeviceClass::VulkanCore, job_checks(yes, nothing));
  Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}}));
  refused(f.make(), Refusal::Kind::Defect, f.node("t.job"), {"implementation 'job.cut'", "pass 0 'main'", "'items'"});
  EXPECT_EQ(w.of("choose"), Ids{});
  // A fused form's, named by its last link.
  const auto form = [](const FitContext& c) { return c.within(std::vector<Count>{{std::string(kTexels), 1, std::nullopt}}); };
  Fit x(DeviceClass::VulkanCore, job_checks(yes, yes, form));
  Frame g(x, chain(*x.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}}));
  refused(g.make(), Refusal::Kind::Defect, g.node("t.offset"), {"fused form 't.fuse.", "'texels'"});
}

// So is a no with no figure: a refusal would have nothing to say.
TEST(Fit, ANoThatNamesNoFigureIsADefect) {
  const auto bare = [](const FitContext&) { return false; };
  const auto g = [](const Fit& x) { return chain(*x.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}}); };
  Fit w(DeviceClass::VulkanCore, job_checks(yes, bare)), x(DeviceClass::VulkanCore, job_checks(yes, yes, bare));
  Frame member(w, g(w)), form(x, g(x));
  refused(member.make(), Refusal::Kind::Defect, member.node("t.job"), {"implementation 'job.cut'", "names no figure and limit"});
  refused(form.make(), Refusal::Kind::Defect, form.node("t.offset"), {"fused form 't.fuse.", "names no figure and limit"});
}

// ---- Fused forms ---------------------------------------------------------------------------------------------------

// A form that does not fit is not taken, and the next match is considered as it would be with that form unregistered.
TEST(Fit, AFormThatDoesNotFitIsNotTakenAndAShorterMatchIs) {
  for (const auto& [longest, shorter, taken] : std::vector<std::tuple<bool, bool, Ids>>{
           {true, true, {"t.fuse.fill_job_offset"}}, {false, true, {"t.fuse.job_offset"}}, {false, false, {}}}) {
    auto checks = job_checks(yes, yes);
    if (!longest) checks["t.fuse.fill_job_offset"] = no;
    if (!shorter) checks["t.fuse.job_offset"] = no;
    Fit w(DeviceClass::VulkanCore, checks);
    Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}));
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(f.taken(*in.instance), taken);
    const Ids sized = w.of("sizes");
    EXPECT_EQ(std::count(sized.begin(), sized.end(), "job.whole"), taken.empty());
    for (const std::string id : {"t.fuse.fill_job_offset", "t.fuse.job_offset"}) {
      const Ids asked = w.of("fits");
      EXPECT_EQ(std::count(asked.begin(), asked.end(), id), 1) << id << ": once";
      EXPECT_EQ(std::count(sized.begin(), sized.end(), id), !taken.empty() && taken[0] == id) << id;
    }
  }
}

// A form is asked before any product it would elide is asked for.
TEST(Fit, AFormIsAskedBeforeTheProductsItElidesAreAskedFor) {
  Fit w(DeviceClass::VulkanCore, job_checks(yes, yes));
  Frame f(w, chain(*w.snapshot(), {{"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}));
  const Instantiated in = f.make();
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(f.taken(*in.instance), (Ids{"t.fuse.jobshared_offset"}));
  const auto at = [&](const std::string& l) { return std::find(w.log->begin(), w.log->end(), l) - w.log->begin(); };
  const std::string ask = "ask t.rgba16@" + std::to_string(f.node("t.job_shared"));
  EXPECT_LT(at("fits t.fuse.jobshared_offset"), at(ask));
  EXPECT_LT(at("fits job.cut"), at(ask));
  EXPECT_LT(at(ask), std::ptrdiff_t(w.log->size()));
}

// A form that fits serves a node none of whose members does; one that does not leaves the node to be produced.
TEST(Fit, AFormThatFitsServesANodeNoMemberDoes) {
  for (const bool fits : {true, false}) {
    Fit w(DeviceClass::VulkanCore, job_checks(no, no, fits ? yes : no));
    for (const std::string kind : {"t.job", "t.job_shared"}) {
      Frame f(w, chain(*w.snapshot(), {{kind, job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}));
      const Instantiated in = f.make();
      if (fits) {
        ASSERT_TRUE(in.instance) << in.error;
        EXPECT_EQ(f.taken(*in.instance).size(), 1u) << kind;
      } else {
        refused(in, Refusal::Kind::DispatchBound, f.node(kind), {"implementation 'job.whole'", "implementation 'job.cut'"});
        EXPECT_EQ(w.of("sizes"), Ids{});
      }
    }
  }
}

// Where a node's ids are demanded, a frame may record its fragment without them (its main product, published from a
// unit of its own) and the one with them (a shadow production): both have to fit. And ids are made in the frame, so a
// stored main product does not serve a node whose ids are demanded.
TEST(Fit, WhereIdsAreDemandedBothFragmentsHaveToFit) {
  const auto graph = [](const Fit& w, bool ids) {
    GraphBuilder b(*w.snapshot());
    const NodeRef src = b.add("t.fill", den1());
    const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(src)}});
    const NodeRef z = b.add("t.blur", amount(1), {{Input::of(a)}});
    b.picture(z);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(z)}}));
    if (ids) b.root(RootKind::Ids, a);
    return built(b.build());
  };
  std::vector<std::size_t> uses;  // of each fragment asked about: 2 without ids, 4 with (the input's and its own)
  const auto without = [&](const FitContext& c) {
    uses.push_back(c.fragment.passes[0].uses.size());
    return c.within("uses", uses.back(), 2);
  };
  Fit w(DeviceClass::VulkanCore, {{"t.ids_shared", without}, {"t.fuse.ids_shared_offset", yes}});
  Frame plain(w, graph(w, false), Answer::Read), ids(w, graph(w, true), Answer::Read);
  EXPECT_TRUE(plain.make().instance);
  EXPECT_EQ(uses, (std::vector<std::size_t>{2}));
  uses.clear();
  refused(ids.make(), Refusal::Kind::DispatchBound, ids.node("t.ids_shared"), {"implementation 't.ids_shared'"});
  EXPECT_EQ(uses, (std::vector<std::size_t>{2, 4})) << "asked once of each";
  EXPECT_EQ(w.of("sizes"), Ids{});

  // The form over it writes ids: asked over both of its fragments, and not taken where the one with ids does not fit.
  ExecOptions o;
  o.fused_ids = true;
  for (const bool fits : {true, false}) {
    std::size_t asked = 0;
    Fit x(DeviceClass::VulkanCore, {{"t.fuse.ids_shared_offset", [&](const FitContext& c) {
                                       ++asked;
                                       return fits || c.within("uses", c.fragment.passes[0].uses.size(), 2);
                                     }}}, o);
    GraphBuilder b(*x.snapshot());
    const NodeRef src = b.add("t.fill", den1());
    const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(src)}});
    const NodeRef c = b.add("t.ids_offset", amount(0.3f), {{Input::of(a)}});
    b.picture(c);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(c)}}));
    b.root(RootKind::Ids, c);
    Frame f(x, built(b.build()));
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(asked, 2u);
    EXPECT_EQ(f.taken(*in.instance), fits ? Ids{"t.fuse.ids_shared_offset"} : Ids{});
  }
}

// ---- The registry's rule -------------------------------------------------------------------------------------------

// A form that replaces a group with a member that has a check has one too, in either order of registration.
TEST(Fit, AFormOverAMemberWithACheckDeclaresOneInEitherOrder) {
  const auto member = [](const std::string& id, bool check) {
    Implementation i = impl("t.tint", id, "t.tint", {"t.rgba16", "", {}}, generic);
    if (check) i.exec.fits = yes;
    return i;
  };
  const std::vector<ChainLink> links{{"t.blur", "t.blur", 0}, {"t.tint", "t.tint", 0}};
  const auto check = [](const std::string&, Executable& x) { x.fits = yes; };
  ExecOptions o;
  o.fusions = false;
  for (const bool form_checks : {false, true}) {
    std::string e;
    World member_first(false, DeviceClass::VulkanCore, o);
    add(member_first.r, member("tint.checked", true));
    const std::uint64_t before = member_first.r.fused_forms().size();
    EXPECT_EQ(fused(member_first.r, "t.fuse.x", links, true, &e, false, false, form_checks ? check : decltype(ExecOptions::wrap){}),
              form_checks) << e;
    if (!form_checks) {
      for (const char* want : {"fused form 't.fuse.x'", "'tint.checked'", "'t.tint'", "Executable::fits"})
        EXPECT_NE(e.find(want), std::string::npos) << want << ": " << e;
      EXPECT_EQ(member_first.r.fused_forms().size(), before);
    }
    World form_first(false, DeviceClass::VulkanCore, o);
    e.clear();
    ASSERT_TRUE(fused(form_first.r, "t.fuse.x", links, true, &e, false, false, form_checks ? check : decltype(ExecOptions::wrap){})) << e;
    EXPECT_TRUE(form_first.r.add_implementation(member("tint.plain", false), &e)) << e;
    EXPECT_EQ(form_first.r.add_implementation(member("tint.checked", true), &e), form_checks) << e;
    if (!form_checks) {
      for (const char* want : {"fused form 't.fuse.x'", "'tint.checked'", "'t.tint'", "Executable::fits"})
        EXPECT_NE(e.find(want), std::string::npos) << want << ": " << e;
      EXPECT_FALSE(form_first.r.implementation("t.tint", "tint.checked"));
    }
  }
}

// ---- A wrong promise -----------------------------------------------------------------------------------------------

// An executable that said it fits and is above the hard ceiling once sized is a Defect that names it, not a frame too
// heavy; one with no check is the DispatchBound it always was. The figures are the same.
TEST(Fit, OneThatSaidItFitsAndIsRefusedAtTheLimitsIsADefect) {
  for (const bool checked : {true, false}) {
    Fit w(DeviceClass::AppleTile, checked ? job_checks(promised, promised) : std::map<std::string, Check>{});
    Frame f(w, chain(*w.snapshot(), {{"t.job", job(30'000, 10)}}));
    const Instantiated out = f.make();
    refused(out, checked ? Refusal::Kind::Defect : Refusal::Kind::DispatchBound, f.node("t.job"),
            {"implementation 'job.whole'", "estimated at 30001000 ns", "hard ceiling of 25000000 ns"});
    EXPECT_EQ(out.error.find("said it fits (Executable::fits)") != std::string::npos, checked) << out.error;
    EXPECT_EQ(out.refusal->pass, 0u);
    EXPECT_EQ(out.refusal->estimate_ps, us(30'001));
    EXPECT_EQ(out.refusal->bound_ps, us(25'000));
  }
}

// So is a regional one refused on apple_tile because its product is in parts and the time rule would cut its rows.
TEST(Fit, OneThatSaidItFitsAndIsInPartsWhereTheTimeRuleCutsIsADefect) {
  for (const bool checked : {true, false}) {
    ExecOptions o;
    o.regional = o.ids_bytes = true;
    o.fusions = false;
    std::map<std::string, Check> checks;
    if (checked) checks["t.ids_offset"] = [](const FitContext& c) { return c.by_rows && c.within({}); };
    Fit w(DeviceClass::AppleTile, checks, o);
    GraphBuilder b(*w.snapshot());
    const NodeRef a = b.add("t.ids_offset", amount(0.3f), {{Input::of(b.add("t.fill", den1()))}});
    b.picture(a);
    b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(a)}}));
    b.root(RootKind::Ids, a);
    // 64 records of ids in parts of 32; the placeholder's 12 us above a bound of 10.1 us, so its rows are cut.
    Frame f(w, built(b.build()), Answer::Keep, {{"dispatch_ns", 10'100}, {"slot_bytes_limit", 128}, {"target_memory", 1}, {"band_bytes", 0}});
    const Instantiated out = f.make();
    refused(out, checked ? Refusal::Kind::Defect : Refusal::Kind::DispatchBound, f.node("t.ids_offset"),
            {"implementation 't.ids_offset'", "a product it writes is in parts"});
    EXPECT_EQ(out.error.find("said it fits (Executable::fits)") != std::string::npos, checked) << out.error;
  }
}

// The GPU's word against the promise. The judge's first report of a segment is kept, beside any overflow and before it.
TEST(BrokenFit, AJudgementKeepsTheFirstFigureBesideItsOverflows) {
  Judgement j;
  EXPECT_TRUE(j.fits());
  j.exceeded("list entries", 100, 140);
  j.exceeded("pages", 1, 2);
  EXPECT_FALSE(j.fits());
  EXPECT_EQ(j.count, 0u) << "it is no overflow";
  ASSERT_TRUE(j.broken);
  EXPECT_STREQ(j.broken->what.text(), "list entries");
  EXPECT_EQ(j.broken->promised, 100u);
  EXPECT_EQ(j.broken->reported, 140u);
  j.overflowed(0, 7);
  EXPECT_EQ(j.count, 1u);
  static_assert(!std::is_constructible_v<FigureName, std::string>);
  static_assert(std::is_nothrow_copy_constructible_v<Verdict> && std::is_trivially_destructible_v<Verdict>,
                "a verdict is built in a noexcept hook and holds no allocation");
}

// What held is told apart from what overflowed, by capacity and at its largest, and says nothing about the fit.
TEST(BrokenFit, AJudgementSaysWhatWasNeededOfWhatHeld) {
  Judgement j;
  j.needed(1, 40);
  j.needed(1, 30);
  j.needed(0, 0);
  EXPECT_TRUE(j.fits());
  ASSERT_EQ(j.needed_count, 2u);
  EXPECT_EQ(j.needs[0].capacity, 1u);
  EXPECT_EQ(j.needs[0].demand, 40u);
  EXPECT_EQ(j.count, 0u);
}

// On the trace device: two judged works in two segments, the first overflowing its pool past any size, the second's
// kernel reporting more than was promised, or the other way round. Either way the frame ends as the wrong promise's
// Defect, by name, and the segment with it gives no demand.
TEST(BrokenFit, EndsTheFrameByNameOverEveryDemandInEitherSegment) {
  // t.pool's readback, read as {used, promised, found}: a promise of 0 is none.
  struct Words {
    std::uint64_t demand, promised, found;
  };
  ExecOptions o;
  o.wrap = [](const std::string& id, Executable& x) {
    if (id != "t.pool" && id != "t.pool_shared") return;
    x.sizes = [](const SizeContext&) {
      Sizes z;
      z.slots = {sizeof(gpu::BumpCounterWords), 1024, sizeof(Words)};
      return z;
    };
    x.judge = [](std::uint32_t, std::span<const std::span<const std::byte>> words) {
      Judgement j;
      Words w{};
      if (words[0].size() >= sizeof w) std::memcpy(&w, words[0].data(), sizeof w);
      if (w.demand) j.overflowed(0, w.demand);
      if (w.found > w.promised) j.exceeded("pool words", w.promised, w.found);
      return j;
    };
  };
  Fit w(DeviceClass::VulkanCore, {}, o);
  for (const Answer a : {Answer::Keep, Answer::Publish})
    for (const std::uint32_t broken : {0u, 1u}) {
      if (a == Answer::Publish && broken) continue;  // the producer's overflow is rejected, and the host never judged
      SCOPED_TRACE(std::string(name(a)) + ", the wrong promise in report " + std::to_string(broken));
      Frame f(w, chain(*w.snapshot(), {{"t.pool_shared", seed(1)}, {"t.tint", tint(0.2f)}, {"t.pool", seed(2)}}), a);
      const Instantiated in = f.make();
      ASSERT_TRUE(in.instance) << in.error;
      Runner run(*w.td);
      run.pipelined = true;  // every segment is judged, whatever the first says
      std::uint32_t report = 0;
      run.before = [&](std::uint32_t ui, std::uint32_t seg, gpu::Recording& rec) {
        for (const JudgedSegment& j : in.instance->units[ui].judged) {
          if (j.segment != seg) continue;
          const Words x = report++ == broken ? Words{9'000, 100, 140} : Words{kUnmeetableDemand, 0, 0};
          const std::span<std::byte> to = w.td->bytes(rec, j.readbacks[0]);
          ASSERT_GE(to.size(), sizeof x);
          std::memcpy(to.data(), &x, sizeof x);
        }
      };
      std::string e;
      const std::vector<UnitOutcome> out = run.run(*in.instance, f.ctx, &e);
      ASSERT_EQ(out.size(), in.instance->units.size()) << e;
      ASSERT_EQ(report, 2u);
      std::size_t found = 0;
      for (std::uint32_t ui = 0; ui < out.size(); ++ui)
        for (const SegmentOutcome& s : out[ui]) {
          if (!s.verdict.broken_fit) continue;
          ++found;
          EXPECT_TRUE(s.verdict.retry);
          EXPECT_EQ(s.verdict.reject, a == Answer::Publish && ui == 0) << "as an overflow there would";
          EXPECT_EQ(s.verdict.count, 0u) << "its own demand is not kept";
          EXPECT_EQ(in.instance->works[s.verdict.broken_fit->work].implementation, broken ? "t.pool" : "t.pool_shared");
          EXPECT_STREQ(s.verdict.broken_fit->what, "pool words");
          EXPECT_EQ(s.verdict.broken_fit->promised, 100u);
          EXPECT_EQ(s.verdict.broken_fit->reported, 140u);
        }
      EXPECT_EQ(found, 1u);
      const std::string kind = broken ? "t.pool" : "t.pool_shared";
      refused(retry(*in.instance, out, f.ctx), Refusal::Kind::Defect, f.node(kind),
              {"implementation '" + kind + "'", "promised at most 100 of 'pool words'", "found at least 140", "the promise is wrong"});
      run.release();
    }
}

// It comes before a report outside the fragment's capacities too, and a work index out of range is named unknown.
TEST(BrokenFit, ComesBeforeAStrayReport) {
  Fit w(DeviceClass::VulkanCore, {});
  Frame f(w, chain(*w.snapshot(), {{"t.pool", seed(1)}, {"t.pool", seed(2)}}));
  const Instantiated in = f.make();
  ASSERT_TRUE(in.instance) << in.error;
  std::vector<UnitOutcome> out = overflowed(*in.instance);
  out[0][0].verdict.stray = true;
  out[0][1].verdict.retry = true;
  out[0][1].verdict.broken_fit = Verdict::BrokenFit{~0u, "figure", 1, 2};
  refused(retry(*in.instance, out, f.ctx), Refusal::Kind::Defect, Refusal::kUnknown, {"node ?", "'figure'"});
}

// ---- Nothing moves -------------------------------------------------------------------------------------------------

// Checks that always say yes leave the plan, the instance, the questions and their order as with none.
TEST(Fit, AChecksYesMovesNothing) {
  const auto checks = [] {
    auto c = job_checks(yes, yes);
    for (const char* id : {"grade.one", "grade.two", "t.fill", "t.tint", "t.offset", "t.encode", "t.ids_shared", "t.ids_offset",
                           "t.tint_shared", "t.fuse.tint_offset", "t.fuse.fill_tint_offset", "t.fuse.rawtint_offset",
                           "t.fuse.tintshared_offset", "t.fuse.offset_encode", "t.fuse.ids_shared_offset"})
      c[id] = yes;
    return c;
  }();
  for (const DeviceClass cls : {DeviceClass::VulkanCore, DeviceClass::AppleTile}) {
    Fit with(cls, checks), none(cls, {});
    EXPECT_EQ(with.snapshot()->content_hash(), none.snapshot()->content_hash());
    for (const std::uint32_t n : {8u, 21u, 34u})
      for (const Answer a : {Answer::Keep, Answer::Publish, Answer::Read}) {
        Frame x(with, built(test_graph(*with.snapshot(), n)), a, {}, 1), y(none, built(test_graph(*none.snapshot(), n)), a, {}, 1);
        const Instantiated i = x.make(), j = y.make();
        ASSERT_TRUE(i.instance && j.instance) << i.error << j.error;
        EXPECT_EQ(x.p.plan->hash(), y.p.plan->hash());
        EXPECT_EQ(i.instance->print(), j.instance->print());
        EXPECT_EQ(i.instance->picks, j.instance->picks);
        EXPECT_FALSE(with.of("fits").empty());
        std::erase_if(*with.log, [](const std::string& l) { return l.rfind("fits ", 0) == 0; });
        EXPECT_EQ(*with.log, *none.log);
      }
  }
}

// ---- What a retry holds to -----------------------------------------------------------------------------------------

// A retry of a frame where nothing was refused is the first attempt again: the same plan, picks, matches and works, its
// demands those reported. It asks neither the chooser nor a check, and nothing of the product its match elides; every
// other product it asks for again.
TEST(FitRetry, TakesTheSamePicksAndMatchesAndDoesNotAskForWhatTheyElide) {
  for (const bool checked : {false, true}) {
    Fit w(DeviceClass::VulkanCore, checked ? job_checks(yes, yes) : std::map<std::string, Check>{});
    // Two shared products kept: one inside the taken match, one outside.
    Frame f(w, chain(*w.snapshot(), {{"t.tint_shared", tint(0.1f)}, {"t.job", job(1, 1)}, {"t.pool", seed(1)}, {"t.job_shared", job(1, 1)},
                                     {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}),
            Answer::Keep, {}, 1);
    const Instantiated first = f.make();
    ASSERT_TRUE(first.instance) << first.error;
    const Instance& I = *first.instance;
    EXPECT_EQ(f.taken(I), (Ids{"t.fuse.jobshared_offset"}));
    EXPECT_EQ(f.picked(I, "t.job"), "job.cut");
    const std::string tinted = "t.rgba16@" + std::to_string(f.node("t.tint_shared")), jobbed = "t.rgba16@" + std::to_string(f.node("t.job_shared"));
    EXPECT_EQ(w.of("ask"), (Ids{jobbed, tinted}));

    f.chooser.pick = 0;  // it would now choose another member
    f.w.log->clear();
    const Instantiated again = retry(I, overflowed(I), f.ctx);
    ASSERT_TRUE(again.instance) << again.error;
    const Instance& J = *again.instance;
    EXPECT_EQ(J.picks, I.picks);
    EXPECT_EQ(J.chains, I.chains);
    EXPECT_EQ(J.settled, I.settled);
    EXPECT_EQ(w.of("choose"), Ids{});
    EXPECT_EQ(w.of("fits"), Ids{});
    EXPECT_EQ(w.of("ask"), (Ids{tinted}));
    EXPECT_EQ(J.demands, (std::map<CapacityId, std::uint64_t>{{I.capacities[0], 1'000}}));
    ASSERT_EQ(J.units.size(), I.units.size());
    std::vector<std::string> a, b;
    for (std::uint32_t x : I.units[0].works) a.push_back(I.works[x].implementation);
    for (std::uint32_t x : J.units[0].works) b.push_back(J.works[x].implementation);
    EXPECT_EQ(a, b);
    const std::uint32_t q = *f.p.plan->nodes[f.node("t.job_shared")].main;
    EXPECT_TRUE(J.answers[q].elided);
    EXPECT_TRUE(J.answers[q].held);
    EXPECT_FALSE(J.answers[q].asked);
    EXPECT_NE(J.print().find("product " + std::to_string(q) + " keep elided"), std::string::npos) << J.print();
    EXPECT_EQ(J.answers[q].answer, Answer::Keep);

    // And the retry's own retry holds to the same.
    f.w.log->clear();
    const Instantiated third = retry(J, overflowed(J, 0, 0, 2'000), f.ctx);
    ASSERT_TRUE(third.instance) << third.error;
    EXPECT_EQ(third.instance->picks, I.picks);
    EXPECT_EQ(third.instance->chains, I.chains);
    EXPECT_EQ(w.of("ask"), (Ids{tinted}));
  }
}

// Nodes an attempt lowered as their own works stay so: the shared product between them, published by the first attempt,
// is kept by the second, and the match over it, open to a fresh instance, is not taken.
TEST(FitRetry, TakesNoMatchOverNodesAnAttemptLoweredOnTheirOwn) {
  Fit w(DeviceClass::VulkanCore, {});
  Frame f(w, chain(*w.snapshot(), {{"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.pool", seed(1)}}), Answer::Publish);
  const Instantiated first = f.make();
  ASSERT_TRUE(first.instance) << first.error;
  ASSERT_EQ(first.instance->units.size(), 2u);
  EXPECT_EQ(f.taken(*first.instance), Ids{});
  f.answer([](const ProductRequest&) { return Answer::Keep; });
  EXPECT_EQ(f.taken(*f.make().instance), (Ids{"t.fuse.jobshared_offset"})) << "a fresh instance's";
  std::vector<UnitOutcome> out = overflowed(*first.instance, 1);
  out[0][0].outcome = gpu::Outcome::Failed;
  const Instantiated again = retry(*first.instance, out, f.ctx);
  ASSERT_TRUE(again.instance) << again.error;
  EXPECT_EQ(f.taken(*again.instance), Ids{});
}

// What no attempt lowered (it lay under a product no longer stored) is picked, checked and matched as in a fresh
// instance, beside what is held to.
TEST(FitRetry, WhatNoAttemptLoweredIsPickedAndCheckedAfresh) {
  Fit w(DeviceClass::VulkanCore, job_checks(no, yes));
  const auto label = [](const Frame& f, const std::string& kind) { return "t.rgba16@" + std::to_string(f.node(kind)); };
  Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint_shared", tint(0.1f)}, {"t.pool", seed(1)}}));
  const std::string stored = label(f, "t.tint_shared");
  f.answer([&](const ProductRequest& q) { return q.label == stored ? Answer::Read : Answer::Keep; });
  const Instantiated first = f.make();
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_EQ(w.of("fits"), Ids{}) << "the job lies under the hit";
  EXPECT_FALSE(first.instance->settled[f.node("t.job")].picked);
  EXPECT_TRUE(first.instance->settled[f.node("t.tint_shared")].picked);
  EXPECT_FALSE(first.instance->settled[f.node("t.tint_shared")].ran) << "read, not lowered";
  EXPECT_TRUE(first.instance->settled[f.node("t.pool")].ran);

  f.answer([](const ProductRequest&) { return Answer::Keep; });
  f.w.log->clear();
  const Instantiated again = retry(*first.instance, overflowed(*first.instance), f.ctx);
  ASSERT_TRUE(again.instance) << again.error;
  EXPECT_EQ(f.taken(*again.instance), (Ids{"t.fuse.fill_job_offset"}));
  EXPECT_EQ(f.picked(*again.instance, "t.job"), "job.cut");
  const Ids asked = w.of("fits");
  EXPECT_EQ(std::set<std::string>(asked.begin(), asked.end()),
            (std::set<std::string>{"job.whole", "job.cut", "t.fuse.fill_job_offset", "t.fuse.job_offset"}));
}

// A pick outlives an attempt that has no use for its node: made by the first attempt, under a hit in the second, made
// again by the third.
TEST(FitRetry, APickIsHeldAcrossAnAttemptThatDoesNotReachItsNode) {
  Fit w(DeviceClass::VulkanCore, job_checks(no, yes));
  Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.tint_shared", tint(0.1f)}, {"t.pool", seed(1)}}));
  const Instantiated first = f.make();
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_EQ(f.picked(*first.instance, "t.job"), "job.cut");
  f.answer([](const ProductRequest&) { return Answer::Read; });
  const Instantiated second = retry(*first.instance, overflowed(*first.instance), f.ctx);
  ASSERT_TRUE(second.instance) << second.error;
  for (const Work& x : second.instance->works) EXPECT_NE(x.node, f.node("t.job")) << "under the hit";
  EXPECT_EQ(second.instance->picks, first.instance->picks);
  f.answer([](const ProductRequest&) { return Answer::Keep; });
  const Instantiated third = retry(*second.instance, overflowed(*second.instance, 0, 0, 2'000), f.ctx);
  ASSERT_TRUE(third.instance) << third.error;
  EXPECT_EQ(f.picked(*third.instance, "t.job"), "job.cut");
  std::size_t made = 0;
  for (const Work& x : third.instance->works)
    if (x.node == f.node("t.job")) {
      ++made;
      EXPECT_EQ(x.implementation, "job.cut");
    }
  EXPECT_EQ(made, 1u);
}

// A node none of whose members fits is served by the store in one attempt; evicted before the next, it has to be
// produced, and the retry refuses the frame by name.
TEST(FitRetry, ANodeNoMemberFitsIsRefusedOnceTheStoreNoLongerServesIt) {
  Fit w(DeviceClass::AppleTile, job_checks(promised, no));
  Frame f(w, chain(*w.snapshot(), {{"t.job_shared", job(1, 40'000)}, {"t.pool", seed(1)}}), Answer::Read);
  const Instantiated first = f.make();
  ASSERT_TRUE(first.instance) << first.error;
  f.answer([](const ProductRequest&) { return Answer::Keep; });
  const Instantiated again = retry(*first.instance, overflowed(*first.instance), f.ctx);
  refused(again, Refusal::Kind::DispatchBound, f.node("t.job_shared"), {"promised at 40001000 ns"});
}

// Ids a form wrote stay the frame's in a retry that reads the product above them from the store: they are carried through,
// not made again, which no member of their node could do.
TEST(FitRetry, CarriedIdsUnderAProductNowStoredAreNotMadeAgain) {
  ExecOptions o;
  o.fused_ids = true;
  Fit w(DeviceClass::VulkanCore, {{"t.ids_offset", no}, {"t.fuse.ids_shared_offset", yes}}, o);
  GraphBuilder b(*w.snapshot());
  const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(b.add("t.fill", den1()))}});
  const NodeRef c = b.add("t.ids_offset", amount(0.3f), {{Input::of(a)}});
  const NodeRef first_pool = b.add("t.pool", seed(1), {{Input::of(c)}});  // ends the segment of the ids
  const NodeRef stored = b.add("t.tint_shared", tint(0.1f), {{Input::of(first_pool)}});
  const NodeRef pic = b.add("t.pool", seed(2), {{Input::of(stored)}});
  b.picture(pic);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(pic)}}));
  b.root(RootKind::Ids, c);
  Frame f(w, built(b.build()));
  const Instantiated first = f.make();
  ASSERT_TRUE(first.instance) << first.error;
  ASSERT_EQ(f.taken(*first.instance), (Ids{"t.fuse.ids_shared_offset"}));
  ASSERT_GE(first.instance->units[0].graph.segments.size(), 2u);
  f.answer([](const ProductRequest&) { return Answer::Read; });
  const std::uint32_t ids = *f.p.plan->nodes[f.node("t.ids_offset")].ids;
  std::vector<Instantiated> made;
  made.push_back(retry(*first.instance, overflowed(*first.instance, 0, 1), f.ctx));
  for (std::uint32_t again = 0;; ++again) {
    ASSERT_TRUE(made.back().instance) << made.back().error;
    const Instance& in = *made.back().instance;
    std::vector<std::string> ran;
    for (std::uint32_t x : in.units[0].works) ran.push_back(in.works[x].implementation);
    EXPECT_EQ(ran, (Ids{"t.pool", "t.encode"})) << in.print();
    bool held = false;  // the ids root is the unit's still, for whoever reads the frame's ids
    for (std::uint32_t s = 0; s < in.units[0].slots.size(); ++s) {
      const SlotSite& x = in.units[0].slots[s];
      held |= x.role == SlotSite::Role::Product && !x.shadow && x.index == ids && in.units[0].graph.slots[s].carried;
    }
    EXPECT_TRUE(held) << in.print();
    if (again) break;
    made.push_back(retry(in, overflowed(in, 0, 0, 2'000), f.ctx));
  }
}

// The picture elided by a match whose own product a retry carries, or reads from the store: nothing in the frame reads
// it, so it is neither made nor, where no member of it fits, refused.
void check_elided_picture(bool read) {
  for (const bool fits : {true, false}) {
    SCOPED_TRACE(fits ? "a member of it fits" : "no member of it fits");
    // Ids that report, so that their shadow productions end segments after the picture's.
    ExecOptions o;
    o.wrap = [](const std::string& id, Executable& x) {
      if (id != "t.ids_offset") return;
      x.plan = [](std::span<const NodeShape> s, const PlanContext& c) {
        Fragment f = generic(s, c);
        f.slots = {bytes("counter"), bytes("readback", gpu::Memory::Readback)};
        f.passes[0].uses.push_back(use(SlotRef::own(0), W, kC));
        f.passes.push_back(pass("report", gpu::PassKind::Copy,
                                {use(SlotRef::own(0), R, gpu::kStageCopy), use(SlotRef::own(1), W, gpu::kStageCopy)}));
        f.judged = {{"pool", {1}}};
        f.capacities = {"pool"};
        return f;
      };
    };
    Fit w(DeviceClass::VulkanCore, job_checks(fits ? yes : no, no), o);
    NodeKind store;  // an output in device memory, which a retry can carry
    store.id = "t.store";
    store.stage = Stage::Output;
    store.conversion = Conversion::OutputEncode;
    store.inputs = {port("picture", display())};
    store.output = fixed({Domain::SrgbEncoded, Structure::PerPixel, Coverage::None, frame_raster()});
    if (read) store.reuse = Reuse::Shared;
    ASSERT_TRUE(w.r.add_kind(store));
    add(w.r, impl("t.store", "t.store", "", {"t.rgba16", "", {}}, generic));
    line(w.r, "t.store", {"t.store"});
    fused(w.r, "t.fuse.job_store", {{"t.job", "job", 0}, {"t.store", "t.store", 0}}, true, nullptr, false, false,
          [](const std::string&, Executable& x) { x.fits = yes; });
    GraphBuilder b(*w.snapshot());
    const NodeRef src = b.add("t.fill", den1());
    const NodeRef pic = b.add("t.job", job(1, 1), {{Input::of(src)}});
    b.picture(pic);
    b.root(RootKind::Output, b.add("t.store", {}, {{Input::of(pic)}}));
    const NodeRef ids = b.add("t.ids_offset", amount(0.1f), {{Input::of(src)}});
    b.root(RootKind::Ids, b.add("t.ids_offset", amount(0.2f), {{Input::of(ids)}}));
    Frame f(w, built(b.build()));
    const Instantiated first = f.make();
    ASSERT_TRUE(first.instance) << first.error;
    const Instance& I = *first.instance;
    ASSERT_EQ(f.taken(I), (Ids{"t.fuse.job_store"}));
    ASSERT_EQ(I.units[0].graph.segments.size(), 2u) << I.print();
    if (read) f.answer([](const ProductRequest&) { return Answer::Read; });
    // The segment that made the output completed and is carried; where it is read, that one overflowed.
    const Instantiated again = retry(I, overflowed(I, 0, read ? 0 : 1), f.ctx);
    ASSERT_TRUE(again.instance) << again.error;
    const Unit& u = again.instance->units[0];
    bool kept = false;
    for (const std::string& l : carried(u)) kept |= l.rfind("t.store#", 0) == 0;
    EXPECT_EQ(kept, !read) << again.instance->print();
    EXPECT_EQ(again.instance->answers[*f.p.plan->nodes[f.node("t.store")].main].answer, read ? Answer::Read : Answer::Keep);
    for (std::uint32_t x : u.works) EXPECT_NE(again.instance->works[x].node, f.node("t.job")) << again.instance->print();
    EXPECT_EQ(f.taken(*again.instance), Ids{});
  }
}

TEST(FitRetry, APictureElidedBehindACarriedProductIsNotMadeAgain) { check_elided_picture(false); }
TEST(FitRetry, APictureElidedBehindAProductNowStoredIsNotMadeAgain) { check_elided_picture(true); }

// ---- What the loop is told of a product a match could elide (ProductRequest::elidable, elidable_keys) ----------------

/// Per question of an instance, in order, the kind of its node and whether its product is elidable.
using Elidable = std::vector<std::pair<std::string, bool>>;
Elidable elidable(const Frame& f) {
  Elidable out;
  for (const ProductRequest& q : f.res.asked)
    out.push_back({f.p.plan->nodes[std::stoul(q.label.substr(q.label.find('@') + 1))].shape.kind, q.elidable});
  return out;
}
const std::function<void(const std::string&, Executable&)> kAlwaysFits = [](const std::string&, Executable& x) { x.fits = yes; };

// Told where the match that would elide it fits and is still open: not of a product no match covers, and not once an
// answer before it ruled the match out.
TEST(ElidableProducts, AreThoseAMatchThatFitsAndIsStillOpenWouldElide) {
  for (const bool fits : {true, false}) {
    auto checks = job_checks(yes, yes, fits ? yes : no);
    checks["t.fuse.tintshared_offset"] = yes;
    Fit w(DeviceClass::VulkanCore, checks);
    Frame f(w, chain(*w.snapshot(), {{"t.tint_shared", tint(0.1f)}, {"t.pool", seed(1)}, {"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)},
                                     {"t.blur", amount(1)}}));
    ASSERT_TRUE(f.make().instance);
    EXPECT_EQ(elidable(f), (Elidable{{"t.job_shared", fits}, {"t.tint_shared", false}}));
  }
  // One match over two shared products, the later asked first.
  for (const Answer a : {Answer::Keep, Answer::Publish, Answer::Read}) {
    Fit w(DeviceClass::VulkanCore, {});
    fused(w.r, "t.fuse.two", {{"t.job_shared", "job", 0}, {"t.tint_shared", "t.tint_shared", 0}, {"t.blur", "t.blur", 0}});
    Frame f(w, chain(*w.snapshot(), {{"t.job_shared", job(1, 1)}, {"t.tint_shared", tint(0.1f)}, {"t.blur", amount(1)}}));
    const std::uint32_t tinted = f.node("t.tint_shared");
    f.answer([&](const ProductRequest& q) { return q.label == "t.rgba16@" + std::to_string(tinted) ? a : Answer::Keep; });
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    Elidable want{{"t.tint_shared", true}};
    if (a != Answer::Read) want.push_back({"t.job_shared", a == Answer::Keep});
    EXPECT_EQ(elidable(f), want) << name(a);
    EXPECT_EQ(f.taken(*in.instance), a == Answer::Keep ? Ids{"t.fuse.two"} : Ids{});
  }
}

// The answer is what the instance then does if it is kept: a match considered first, over nodes no unit has needed yet,
// may take a node of the match that would elide the product, and its check decides that too.
TEST(ElidableProducts, CountTheMatchesConsideredFirst) {
  for (const bool longest : {true, false}) {
    auto checks = job_checks(yes, yes);
    Fit w(DeviceClass::VulkanCore, checks);
    std::string e;
    // fill -> tint -> job (first), job -> job_shared, job_shared -> offset: with the first taken, the last is.
    ASSERT_TRUE(fused(w.r, "t.fuse.first", {{"t.fill", "t.fill", 0}, {"t.tint", "t.tint", 0}, {"t.job", "job", 0}}, true, &e, false, false,
                      [&](const std::string&, Executable& x) { x.fits = longest ? yes : no; })) << e;
    ASSERT_TRUE(fused(w.r, "t.fuse.job_job", {{"t.job", "job", 0}, {"t.job_shared", "job", 0}}, true, &e, false, false, kAlwaysFits)) << e;
    Frame f(w, chain(*w.snapshot(), {{"t.tint", tint(0.1f)}, {"t.job", job(1, 1)}, {"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)},
                                     {"t.blur", amount(1)}}));
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(f.taken(*in.instance), longest ? (Ids{"t.fuse.first", "t.fuse.jobshared_offset"}) : (Ids{"t.fuse.job_job"}));
    EXPECT_EQ(elidable(f), (Elidable{{"t.job_shared", longest}}));
    EXPECT_EQ(in.instance->answers[*f.p.plan->nodes[f.node("t.job_shared")].main].elided, longest);
  }
}

// No other match is considered: of two apart, the one below is not asked its check where its nodes lie under a hit.
TEST(ElidableProducts, AskNoCheckOfAMatchApart) {
  Fit w(DeviceClass::VulkanCore, job_checks(yes, yes));
  Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.1f)}, {"t.tint_shared", tint(0.1f)}, {"t.pool", seed(1)},
                                   {"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}}));
  ASSERT_EQ(f.p.plan->chains.size(), 3u) << "fill-job-offset, job-offset, jobshared-offset";
  const std::string stored = "t.rgba16@" + std::to_string(f.node("t.tint_shared"));
  f.answer([&](const ProductRequest& q) { return q.label == stored ? Answer::Read : Answer::Keep; });
  const Instantiated in = f.make();
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(elidable(f), (Elidable{{"t.job_shared", true}, {"t.tint_shared", false}}));
  EXPECT_EQ(w.of("fits"), (Ids{"t.fuse.jobshared_offset", "job.whole", "job.cut"}));
}

// A match whose last node is made for its ids alone is never taken: that is a shadow production, which takes none.
TEST(ElidableProducts, AreNoneWhereTheMatchIsMadeForIdsAlone) {
  for (const bool main : {false, true}) {
    ExecOptions o;
    o.fused_ids = true;
    Fit w(DeviceClass::VulkanCore, {{"t.fuse.ids_shared_offset", yes}}, o);
    GraphBuilder b(*w.snapshot());
    const NodeRef a = b.add("t.ids_shared", tint(0.3f), {{Input::of(b.add("t.fill", den1()))}});
    const NodeRef c = b.add("t.ids_offset", amount(0.3f), {{Input::of(a)}});
    b.picture(main ? c : a);
    if (main) b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(c)}}));  // or no output: only the match reads `a`
    b.root(RootKind::Ids, c);
    Frame f(w, built(b.build()));
    ASSERT_EQ(f.p.plan->chains.size(), 1u);
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(elidable(f), (Elidable{{"t.ids_shared", main}}));
    EXPECT_EQ(f.taken(*in.instance).size(), main);
  }
}

// The keys of the plan's: every shared product a match elides, by the key it is asked for by, whatever fits or was
// answered. One elided and not shared (t.job's here) is never asked for.
TEST(ElidableProducts, KeysAreTheOnesAskedForAndDoNotFollowWhatFits) {
  std::vector<ir::Hash> first;
  for (const Check& form : {Check(yes), Check(no)})
    for (const Answer a : {Answer::Keep, Answer::Read}) {
      Fit w(DeviceClass::VulkanCore, job_checks(yes, yes, form));
      Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.3f)},
                                       {"t.job_shared", job(1, 1)}, {"t.offset", amount(0.1f)}, {"t.tint_shared", tint(0.1f)}, {"t.pool", seed(1)},
                                       {"t.tint_shared", tint(0.2f)}, {"t.offset", amount(0.5f)}, {"t.blur", amount(1)}}), a);
      f.ctx.render_epoch = f.g.nodes()[0].hash;
      const Instantiated in = f.make();
      ASSERT_TRUE(in.instance) << in.error;
      const std::vector<ir::Hash> keys = elidable_keys(f.g, f.p.canonical, *f.p.plan, f.pr, f.ctx.render_epoch);
      ASSERT_EQ(keys.size(), 2u);
      if (first.empty()) first = keys;
      EXPECT_EQ(keys, first);
      EXPECT_NE(keys, elidable_keys(f.g, f.p.canonical, *f.p.plan, f.pr, ir::Hash{}));
      std::vector<ir::Hash> asked;  // of the products a match elides, in the plan's order
      for (std::uint32_t q = 0; q < f.p.plan->products.size(); ++q)
        if (in.instance->answers[q].asked && f.p.plan->products[q].storage == Storage::Shared)
          for (const PlanChain& c : f.p.plan->chains)
            if (std::find(c.elides.begin(), c.elides.end(), q) != c.elides.end()) {
              asked.push_back(in.instance->answers[q].key);
              break;
            }
      if (a == Answer::Keep) EXPECT_EQ(asked, keys);
      else EXPECT_EQ(asked, (std::vector<ir::Hash>{keys[1]})) << "the other lies under a hit";
      for (const ProductRequest& q : f.res.asked)
        if (q.elidable) EXPECT_NE(std::find(keys.begin(), keys.end(), q.key), keys.end()) << q.label;
    }
}

// A retry is told of none a match it may not take would elide.
TEST(ElidableProducts, AreNoneAfterAnAttemptLoweredTheirNodes) {
  Fit w(DeviceClass::VulkanCore, {});
  Frame f(w, chain(*w.snapshot(), {{"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.pool", seed(1)}}), Answer::Publish);
  const Instantiated first = f.make();
  ASSERT_TRUE(first.instance) << first.error;
  EXPECT_EQ(elidable(f), (Elidable{{"t.job_shared", true}})) << "published, though it would be elided if kept";
  f.res.asked.clear();
  std::vector<UnitOutcome> out = overflowed(*first.instance, 1);
  out[0][0].outcome = gpu::Outcome::Failed;
  ASSERT_TRUE(retry(*first.instance, out, f.ctx).instance);
  EXPECT_EQ(elidable(f), (Elidable{{"t.job_shared", false}}));
}

// ---- A form that stands in for one member of a group (ChainLink::member) ---------------------------------------------

/// The link of `kind` in group "job", by the member it names ("": any).
ChainLink job_link(const std::string& kind, const std::string& member) { return {kind, "job", 0, 0, {}, member}; }

/// A world whose forms over the job that name no member never fit, and beside them, for each member of `named`, one that
/// always fits over t.job -> t.offset ("t.fuse.named.<member>") and one over t.job_shared -> t.offset (".shared").
struct Named : Fit {
  explicit Named(const std::vector<std::string>& named, Check whole = yes, Check cut = yes)
      : Fit(DeviceClass::VulkanCore, job_checks(std::move(whole), std::move(cut), no)) {
    for (const std::string& m : named)
      for (const bool shared : {false, true})
        fused(r, "t.fuse.named." + m + (shared ? ".shared" : ""),
              {job_link(shared ? "t.job_shared" : "t.job", m), {"t.offset", "t.offset", 0}}, true, nullptr, false, false, kAlwaysFits);
  }
};

// One graph and one plan under each pick: the form that names the member picked, or none. The chooser is asked once a
// node, and is the only one asked.
TEST(NamedMember, TheFormThatNamesThePickIsTakenOrNone) {
  for (const auto& [named, pick] : std::vector<std::tuple<Ids, std::uint32_t>>{
           {{"job.whole"}, 0}, {{"job.whole"}, 1}, {{"job.cut"}, 0}, {{"job.cut"}, 1}, {{"job.whole", "job.cut"}, 0}, {{"job.whole", "job.cut"}, 1}}) {
    Named w(named);
    Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}));
    // The same context is instantiated again with the other pick, and takes the other form or none.
    for (const std::uint32_t now : {pick, 1 - pick}) {
      f.chooser.pick = now;
      const Instantiated in = f.make();
      ASSERT_TRUE(in.instance) << in.error;
      const std::string picked = now ? "job.cut" : "job.whole";
      EXPECT_EQ(f.picked(*in.instance, "t.job"), picked);
      const bool has = std::find(named.begin(), named.end(), picked) != named.end();
      EXPECT_EQ(f.taken(*in.instance), has ? Ids{"t.fuse.named." + picked} : Ids{}) << now;
      EXPECT_EQ(w.of("choose"), (Ids{"job.whole job.cut"}));
    }
  }
}

// A form over the whole group that names no member is taken whatever is picked, beside one that names a member too.
TEST(NamedMember, AFormThatNamesNoneIsTakenUnderAnyPick) {
  for (const bool beside : {false, true})
    for (const std::uint32_t pick : {0u, 1u}) {
      Fit w(DeviceClass::VulkanCore, job_checks(yes, yes));
      if (beside)  // considered after it, by its id
        fused(w.r, "t.fuse.z", {job_link("t.job", "job.cut"), {"t.offset", "t.offset", 0}}, true, nullptr, false, false, kAlwaysFits);
      Frame f(w, chain(*w.snapshot(), {{"t.tint", tint(0.2f)}, {"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}),
              Answer::Keep, {}, pick);
      const Instantiated in = f.make();
      ASSERT_TRUE(in.instance) << in.error;
      EXPECT_EQ(f.taken(*in.instance), (Ids{"t.fuse.job_offset"})) << pick << beside;
    }
}

// A retry keeps the pick and so the form, though the chooser would now pick the other member; also after an attempt that
// had no use for either.
TEST(NamedMember, ARetryKeepsTheForm) {
  for (const std::uint32_t pick : {0u, 1u}) {
    Named w({"job.whole", "job.cut"});
    Frame f(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint_shared", tint(0.1f)}, {"t.pool", seed(1)}}),
            Answer::Keep, {}, pick);
    const Ids form{std::string(pick ? "t.fuse.named.job.cut" : "t.fuse.named.job.whole")};
    const Instantiated first = f.make();
    ASSERT_TRUE(first.instance) << first.error;
    ASSERT_EQ(f.taken(*first.instance), form);
    f.chooser.pick = 1 - pick;
    const Instantiated again = retry(*first.instance, overflowed(*first.instance), f.ctx);
    ASSERT_TRUE(again.instance) << again.error;
    EXPECT_EQ(f.taken(*again.instance), form);
    EXPECT_EQ(again.instance->picks, first.instance->picks);
    f.answer([](const ProductRequest&) { return Answer::Read; });
    const Instantiated hit = retry(*first.instance, overflowed(*first.instance), f.ctx);
    ASSERT_TRUE(hit.instance) << hit.error;
    EXPECT_EQ(f.taken(*hit.instance), Ids{});
    f.answer([](const ProductRequest&) { return Answer::Keep; });
    const Instantiated third = retry(*hit.instance, overflowed(*hit.instance, 0, 0, 2'000), f.ctx);
    ASSERT_TRUE(third.instance) << third.error;
    EXPECT_EQ(f.taken(*third.instance), form);
  }
}

// What the loop is told of a product follows the pick, and is what the instance does when it is kept: at the product's
// own node, and at a link below it, which the walk has not come to when it asks.
TEST(NamedMember, ElidableAgreesWithWhatIsTaken) {
  for (const std::uint32_t pick : {0u, 1u}) {
    Named w({"job.cut"});
    Frame f(w, chain(*w.snapshot(), {{"t.job_shared", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}), Answer::Keep, {}, pick);
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(elidable(f), (Elidable{{"t.job_shared", pick == 1}}));
    EXPECT_EQ(f.taken(*in.instance).size(), pick);

    fused(w.r, "t.fuse.below", {job_link("t.job", "job.cut"), {"t.tint_shared", "t.tint_shared", 0}, {"t.blur", "t.blur", 0}}, true, nullptr,
          false, false, kAlwaysFits);
    Frame below(w, chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.tint_shared", tint(0.1f)}, {"t.blur", amount(1)}}), Answer::Keep, {}, pick);
    for (const Answer a : {Answer::Keep, Answer::Read}) {
      below.res.asked.clear();
      below.answer([a](const ProductRequest&) { return a; });
      const Instantiated deep = below.make();
      ASSERT_TRUE(deep.instance) << deep.error;
      EXPECT_EQ(elidable(below), (Elidable{{"t.tint_shared", pick == 1}})) << name(a);
      EXPECT_EQ(below.taken(*deep.instance), a == Answer::Keep && pick ? Ids{"t.fuse.below"} : Ids{}) << name(a);
      EXPECT_EQ(w.of("choose"), (Ids{"job.whole job.cut"})) << name(a) << ": once, for the answer, and not again to run it";
    }
  }
}

// A member that does not fit is not the pick, so the form that names it is not taken, however it fits itself. Where no
// member fits none is picked: a form that names one is not taken, and the node is refused as with no form.
TEST(NamedMember, AMemberThatDoesNotFitIsNotStoodInFor) {
  const auto g = [](const Fit& w) { return chain(*w.snapshot(), {{"t.job", job(1, 1)}, {"t.offset", amount(0.5f)}, {"t.tint", tint(0.1f)}}); };
  Named w({"job.whole", "job.cut"}, no, yes);
  Frame f(w, g(w));
  const Instantiated in = f.make();
  ASSERT_TRUE(in.instance) << in.error;
  EXPECT_EQ(f.taken(*in.instance), (Ids{"t.fuse.named.job.cut"}));
  Named none({"job.whole", "job.cut"}, no, no);
  Frame h(none, g(none));
  refused(h.make(), Refusal::Kind::DispatchBound, h.node("t.job"), {"implementation 'job.whole'", "implementation 'job.cut'"});
  // Below a shared product, where the question about that product comes first: each check is still asked once.
  fused(none.r, "t.fuse.below", {job_link("t.job", "job.cut"), {"t.tint_shared", "t.tint_shared", 0}, {"t.blur", "t.blur", 0}}, true, nullptr,
        false, false, kAlwaysFits);
  Frame below(none, chain(*none.snapshot(), {{"t.job", job(1, 1)}, {"t.tint_shared", tint(0.1f)}, {"t.blur", amount(1)}}));
  refused(below.make(), Refusal::Kind::DispatchBound, below.node("t.job"), {"implementation 'job.whole'", "implementation 'job.cut'"});
  EXPECT_EQ(elidable(below), (Elidable{{"t.tint_shared", false}}));
  EXPECT_EQ(none.of("fits"), (Ids{"job.whole", "job.cut"}));
}

// Every producer of a reduction is its first link: the member it names is each one's pick, or the reduction is not taken.
TEST(NamedMember, AReductionFollowsThePickOfEveryProducer) {
  struct Each final : Chooser {
    std::vector<std::uint32_t> picks;
    std::size_t at = 0;
    std::uint32_t choose(std::string_view, std::string_view, std::span<const std::string>) override { return picks.at(at++); }
  };
  Fit w(DeviceClass::VulkanCore, job_checks(yes, yes, no));
  FusedForm fold;
  fold.id = "t.fuse.fold";
  fold.chain = {job_link("t.job", "job.cut"), {"t.stack", "t.stack", 0}};
  fold.reduction_steps = 2;
  fold.classes = {DeviceClass::VulkanCore};
  fold.exec.plan = [](std::span<const NodeShape>, const PlanContext&) {
    Fragment f;
    f.passes = {pass("fold", gpu::PassKind::Compute,
                     {use(SlotRef::input(0, 0, SlotRef::kAll, Port::Main, 0), R, kC), use(SlotRef::input(0, 0, SlotRef::kAll, Port::Main, 1), R, kC),
                      use(SlotRef::output(Port::Main, SlotRef::kAll, 2), W, kC)})};
    return f;
  };
  fold.exec.fits = yes;
  runs(fold.exec, module("t.module.fold"));
  std::string e;
  ASSERT_TRUE(w.r.add_fused(std::move(fold), &e)) << e;
  GraphBuilder b(*w.snapshot());
  const NodeRef src = b.add("t.fill", den1());
  const NodeRef one = b.add("t.job", job(1, 1), {{Input::of(src)}}), two = b.add("t.job", job(2, 2), {{Input::of(src)}});
  const NodeRef sum = b.add("t.stack", {}, {{Input::of(one), Input::of(two)}});
  b.picture(sum);
  b.root(RootKind::Output, b.add("t.encode", {}, {{Input::of(sum)}}));
  Frame f(w, built(b.build()));
  ASSERT_EQ(f.p.plan->chains.size(), 1u);
  for (const std::vector<std::uint32_t>& picks : std::vector<std::vector<std::uint32_t>>{{1, 1}, {0, 1}, {1, 0}, {0, 0}}) {
    Each c;
    c.picks = picks;
    f.ctx.chooser = &c;
    const Instantiated in = f.make();
    ASSERT_TRUE(in.instance) << in.error;
    EXPECT_EQ(f.taken(*in.instance), picks[0] && picks[1] ? Ids{"t.fuse.fold"} : Ids{}) << picks[0] << picks[1];
  }
}

// The member is the group's by the time the registry is frozen, in either order of registration; a name no group has,
// or another group's, is refused there by name. The name is part of what the form is.
TEST(NamedMember, TheRegistryHoldsTheMemberInEitherOrderAndRefusesANameItHasNot) {
  const auto member = [](const std::string& id, const std::string& group, bool check = false) {
    Implementation i = impl("t.tint", id, group, {"t.rgba16", "", {}}, generic);
    if (check) i.exec.fits = yes;
    return i;
  };
  const auto links = [](const std::string& m) { return std::vector<ChainLink>{{"t.blur", "t.blur", 0}, {"t.tint", "t.tint", 0, 0, {}, m}}; };
  ExecOptions o;
  o.fusions = false;
  std::set<ir::Hash> hashes;
  for (const std::string named : {"", "t.tint", "tint.late"}) {
    World w(false, DeviceClass::VulkanCore, o);
    std::string e;
    ASSERT_TRUE(fused(w.r, "t.fuse.x", links(named), true, &e)) << e;
    hashes.insert(w.r.content_hash());
    const auto early = w.r.freeze(&e);
    EXPECT_EQ(early != nullptr, named != "tint.late");
    if (!early)
      for (const char* want : {"fused form 't.fuse.x'", "link 1", "'tint.late'", "group 't.tint'", "kind 't.tint'"})
        EXPECT_NE(e.find(want), std::string::npos) << want << ": " << e;
    ASSERT_TRUE(w.r.add_implementation(member("tint.late", "t.tint"), &e)) << e;
    EXPECT_TRUE(w.r.freeze(&e)) << e;
  }
  EXPECT_EQ(hashes.size(), 3u);

  World other(false, DeviceClass::VulkanCore, o);
  std::string e;
  add(other.r, member("tint.elsewhere", "elsewhere"));
  ASSERT_TRUE(fused(other.r, "t.fuse.x", links("tint.elsewhere"), true, &e)) << e;
  EXPECT_FALSE(other.r.freeze(&e));
  EXPECT_NE(e.find("'tint.elsewhere'"), std::string::npos) << e;

  // The member may be its group's first; a form that names none has to find one.
  World alone(false, DeviceClass::VulkanCore, o);
  std::vector<ChainLink> only = links("tint.only");
  only[1].group = "alone";
  ASSERT_TRUE(fused(alone.r, "t.fuse.x", only, true, &e)) << e;
  EXPECT_FALSE(alone.r.freeze(&e));
  EXPECT_NE(e.find("'tint.only', which group 'alone'"), std::string::npos) << e;
  add(alone.r, member("tint.only", "alone"));
  EXPECT_TRUE(alone.r.freeze(&e)) << e;
  only[1].group = "nobody";
  only[1].member.clear();
  EXPECT_FALSE(fused(alone.r, "t.fuse.y", only, true, &e));
  EXPECT_NE(e.find("names group 'nobody' of kind 't.tint', which has no member"), std::string::npos) << e;

  // The form owes a fit check only where the member it names has one, in either order.
  for (const bool named_checks : {false, true}) {
    const std::string names = named_checks ? "tint.checked" : "tint.plain";
    World first(false, DeviceClass::VulkanCore, o), late(false, DeviceClass::VulkanCore, o);
    add(first.r, member("tint.checked", "t.tint", true));
    add(first.r, member("tint.plain", "t.tint"));
    EXPECT_EQ(fused(first.r, "t.fuse.x", links(names), true, &e), !named_checks) << e;
    ASSERT_TRUE(fused(late.r, "t.fuse.x", links(names), true, &e)) << e;
    EXPECT_TRUE(late.r.add_implementation(member("tint.plain", "t.tint"), &e)) << e;
    EXPECT_EQ(late.r.add_implementation(member("tint.checked", "t.tint", true), &e), !named_checks) << e;
  }
}

}  // namespace
}  // namespace palladion::graph
