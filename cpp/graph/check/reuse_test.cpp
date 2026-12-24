// graph-check's part 2 arms on the trace device (a CPU test): every run takes the path it is named for (what it read,
// published, kept and elided, and the state each product was in), on each class, with no kernel and so no byte compared;
// and what the comparison refuses by name. The bytes are graph-check's.
#include <gtest/gtest.h>
#include <gtest/gtest-spi.h>

#include <algorithm>
#include <deque>
#include <string>

#include "graph_open.h"
#include "kinds.h"
#include "palladion/gpu/trace.h"
#include "reuse_arms.h"

namespace palladion::graph::check {
namespace {

class Trace : public ::testing::TestWithParam<gpu::DeviceClass> {
 protected:
  void SetUp() override {
    td_ = gpu::trace::TraceDevice::create(GetParam());
    std::string e;
    gpu::trace::TraceDevice* td = td_.get();
    auto x = make_exec(td->device(), false, [td] { td->completeAll(); }, &e);
    ASSERT_TRUE(x) << e;
    ex_ = std::move(*x);
  }
  void TearDown() override {
    EXPECT_EQ(td_->device().errorCount(), 0u);
    EXPECT_EQ(td_->badFrees(), 0u);
    EXPECT_EQ(td_->lifetimeViolations(), 0u) << td_->lastLifetimeViolation();
    ex_ = {};
  }
  std::unique_ptr<gpu::trace::TraceDevice> td_;
  Exec ex_;
};

TEST_P(Trace, ReuseEqualsRenderingAgain) {
  std::vector<std::vector<std::uint8_t>> captures;
  reuse_arm(ex_, false, &captures);
  // The last twenty are hosted_ids' five frames, the picture and three planes of ids each.
  ASSERT_GT(captures.size(), 100u);
  for (std::size_t k = 0; k < captures.size(); ++k) {
    const std::size_t from_end = captures.size() - k;
    EXPECT_EQ(captures[k].size(), from_end > 20 || from_end % 4 == 0 ? 64u * 64 * 16 : 64u * 64 * 4) << k;
  }
}

// Under the per-lifetime fill, as the whole job runs under the poison (graph_check.cpp).
TEST_P(Trace, ReuseEqualsRenderingAgainUnderTheFill) {
  ex_.lifetime_fill = 1;
  reuse_arm(ex_);
}

TEST_P(Trace, OtherFrames) {
  std::vector<std::vector<std::uint8_t>> captures;
  other_frames_arm(ex_, false, &captures);
  // Six frames alone, in order and shuffled, each twice, and in the two shards of each of five boundaries; and with each
  // neighbour in turn another picture, of which the six windows hold 2, 3, 4, 4, 3 and 2.
  EXPECT_EQ(captures.size(), 10u * 6 + 18);
}

// The comparison, given less than it needs, says so by name.
class Refuses : public Trace {
 protected:
  void SetUp() override {
    Trace::SetUp();
    std::string e;
    w_ = reuse_world(ex_, false, &e);
    ASSERT_TRUE(w_.bench.pipelines) << e;
    w_.bench.preset = [r = w_.registry, d = w_.bench.device](const reuse::Tuning& extra, std::string* e) {
      std::optional<schema::PresetT> p = builtin_preset("preview", *r);
      p->settings->output_width = p->settings->output_height = 64;
      p->settings->shutter_steps = 1;
      for (const auto& [name, value] : extra) {
        auto t = std::make_unique<schema::TuningEntryT>();
        t->name = name, t->value = value;
        p->tuning->entries.push_back(std::move(t));
      }
      return resolve_preset(*p, *r, d->deviceClass(), d->facts(), e);
    };
  }
  /// g.source > a link (g.mad.h16.shared at `load`, or `kind`) > g.over.f32 > g.encode.
  reuse::Subject frame(const std::string& kind, std::uint32_t seed, std::uint32_t load = 0) {
    GraphBuilder b(*w_.registry);
    const NodeRef src = b.add("g.source", {Value::u32(seed)});
    Params p{Value::f32s(link_params("g.mad.h16", 1))};
    if (kind == "g.mad.h16.shared") p.push_back(Value::u32(load));
    const NodeRef mad = b.add(kind, p, {{Input::of(src)}});
    const NodeRef over = b.add("g.over.f32", {Value::f32s(link_params("g.over.f32", 2))}, {{Input::of(mad)}});
    b.picture(over);
    b.root(RootKind::Output, b.add("g.encode", {}, {{Input::of(over)}}));
    held_.push_back(std::move(*b.build().graph));
    return {kind + " " + std::to_string(seed), &held_.back(), &data_, {}, nullptr};
  }
  /// The failures that name `form`.
  std::string said(const reuse::Compared& c, const std::string& form) {
    std::string o;
    for (const std::string& f : c.failures)
      if (f.rfind(form + ":", 0) == 0) o += f + "\n";
    return o;
  }
  ReuseWorld w_;
  std::deque<Graph> held_;
  CheckFrame data_{64, 64};
};

TEST_P(Refuses, AFormWithNoCase) {
  EXPECT_EQ(reuse::forms_across_shared(*w_.registry, GetParam()),
            (std::vector<std::string>{"g.fuse.F1.shared", "g.fuse.F2.shared", "g.fuse.F3.shared", "g.fuse.F4.shared"}));
  EXPECT_TRUE(reuse::forms_across_shared(*world(), GetParam()).empty()) << "the world gained one with no case";
  const reuse::Case one{"g.fuse.F1.shared", frame("g.mad.h16.shared", 1), frame("g.mad.h16.shared", 2)};
  const reuse::Compared c = reuse::compare_forms(w_.bench, {&one, 1});
  EXPECT_EQ(said(c, "g.fuse.F1.shared"), "");
  for (const char* f : {"g.fuse.F2.shared", "g.fuse.F3.shared", "g.fuse.F4.shared"})
    EXPECT_NE(said(c, f).find("has no case"), std::string::npos) << f;
  const reuse::Case unknown{"g.fuse.F1", one.frame, one.other};  // a form, across no shared product
  EXPECT_NE(said(reuse::compare_forms(w_.bench, {&unknown, 1}), "g.fuse.F1").find("no fused form of that name crosses"), std::string::npos);
}

TEST_P(Refuses, AFrameTheFormDoesNotFitOrMatch) {
  const reuse::Case past{"g.fuse.F1.shared", frame("g.mad.h16.shared", 1, kReuseLoadMost + 1),
                         frame("g.mad.h16.shared", 2, kReuseLoadMost + 1)};
  EXPECT_NE(said(reuse::compare_forms(w_.bench, {&past, 1}), past.form).find("did not take the form"), std::string::npos);
  const reuse::Case none{"g.fuse.F1.shared", frame("g.mad.h16", 1), frame("g.mad.h16", 2)};
  EXPECT_NE(said(reuse::compare_forms(w_.bench, {&none, 1}), none.form).find("holds no match"), std::string::npos);
}

TEST_P(Refuses, AnOtherFrameThatIsNoOther) {
  const reuse::Subject f = frame("g.mad.h16.shared", 1);
  const reuse::Case same{"g.fuse.F1.shared", f, f};
  EXPECT_NE(said(reuse::compare_forms(w_.bench, {&same, 1}), same.form).find("is the same product"), std::string::npos);
  const reuse::Case shape{"g.fuse.F1.shared", f, frame("g.mad.h16", 1)};
  EXPECT_NE(said(reuse::compare_forms(w_.bench, {&shape, 1}), shape.form).find("has another plan"), std::string::npos);
}

INSTANTIATE_TEST_SUITE_P(Classes, Trace, ::testing::Values(gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore),
                         [](const auto& i) { return std::string(gpu::className(i.param)); });
INSTANTIATE_TEST_SUITE_P(Classes, Refuses, ::testing::Values(gpu::DeviceClass::AppleTile, gpu::DeviceClass::VulkanCore),
                         [](const auto& i) { return std::string(gpu::className(i.param)); });

// On a device that delivers by itself (PALLADION_GPU_EXECUTOR=trace-<class>, the ctest's), derived and oracle: the state
// a reader finds its product in rests on the gate, not on this thread choosing when to complete.
void flow(gpu::SyncMode sync) {
  if (gpu::testkit::executor().rfind("trace-", 0) != 0) GTEST_SKIP() << "no delivering trace device in this process";
  gpu::DeviceOptions o = graphCheckOptions();
  o.sync = sync;
  PLD_GRAPH_OPEN(d, o);
  {
    std::string e;
    const std::optional<Exec> ex = make_exec(*d, false, {}, &e);
    ASSERT_TRUE(ex) << e;
    reuse_arm(*ex, sync == gpu::SyncMode::Oracle);
    other_frames_arm(*ex, sync == gpu::SyncMode::Oracle);
  }
  EXPECT_TRUE(gpu::testkit::noErrors(*d));
}
TEST(Flow, Derived) { flow(gpu::SyncMode::Derived); }
TEST(Flow, Oracle) { flow(gpu::SyncMode::Oracle); }

}  // namespace
}  // namespace palladion::graph::check
