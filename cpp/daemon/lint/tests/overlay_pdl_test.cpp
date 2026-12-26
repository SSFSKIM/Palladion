// The overlay converter on hand-built snapshots, against PDL computed by hand: a filled path,
// a stroke, transforms, opacity, a path resource, and the refusals. The bytes are read back by
// K4's PDL reader, and two cases are rendered by K4's exact-area reference to pin the mapping
// to pixels end to end.
//
// Every case uses a 16 x 9 frame at 160 x 90 pixels: 10 pixels per unit, the frame's origin at
// pixel (80, 45), +Y up. A frame point (x, y) is the pixel point (80 + 10 x, 45 - 10 y).
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "palladion/daemon/lint/overlay_pdl.h"
#include "palladion/reference/exact.h"
#include "palladion/reference/image.h"
#include "palladion/reference/pdl.h"

namespace S = palladion::schema;
namespace ir = palladion::ir;
namespace lint = palladion::daemon::lint;
namespace pdl = palladion::reference::pdl;
namespace ref = palladion::reference;

namespace {

struct Outline {
  std::vector<std::uint8_t> verbs;
  std::vector<float> xy;
  Outline& move(float x, float y) { return add(0, {x, y}); }
  Outline& line(float x, float y) { return add(1, {x, y}); }
  Outline& quad(float cx, float cy, float x, float y) { return add(2, {cx, cy, x, y}); }
  Outline& close() { return add(4, {}); }
  Outline& add(std::uint8_t v, std::initializer_list<float> p) {
    verbs.push_back(v);
    xy.insert(xy.end(), p);
    return *this;
  }
};

// A unit square centred on the origin: from (-1, -1) to (1, 1) in frame units.
Outline square() { return Outline().move(-1, -1).line(1, -1).line(1, 1).line(-1, 1).close(); }

std::unique_ptr<S::Affine2f> affine(std::array<float, 6> m) {
  return std::make_unique<S::Affine2f>(flatbuffers::span<const float, 6>(m.data(), 6));
}

struct Snapshot {
  S::FrameSnapshotT f;
  std::map<ir::Hash, std::vector<std::uint8_t>> resources;

  explicit Snapshot(std::array<float, 3> background = {0, 0, 0}) {
    f.view = std::make_unique<S::ViewSectionT>();
    f.view->background = std::make_unique<S::Vec3f>(background[0], background[1], background[2]);
    f.view->frame_size = std::make_unique<S::Vec2f>(16.f, 9.f);
    f.tier1 = std::make_unique<S::Tier1SectionT>();
    f.overlay = std::make_unique<S::OverlaySectionT>();
    f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
  }

  S::Draw2DT& draw(const Outline& o, std::array<float, 4> rgba, float opacity = 1,
                   std::array<float, 6> transform = {1, 0, 0, 1, 0, 0}) {
    auto d = std::make_unique<S::Draw2DT>();
    S::InlinePathT g;
    g.verbs = o.verbs;
    for (std::size_t i = 0; i + 1 < o.xy.size(); i += 2) g.points.emplace_back(o.xy[i], o.xy[i + 1]);
    d->geometry.Set(std::move(g));
    d->transform = affine(transform);
    S::SolidPaintT paint;
    paint.color = std::make_unique<S::Vec4f>(rgba[0], rgba[1], rgba[2], rgba[3]);
    d->paint.Set(std::move(paint));
    d->opacity = opacity;
    f.overlay->steps[0]->draws.push_back(std::move(d));
    return *f.overlay->steps[0]->draws.back();
  }

  // The draw `d` takes its outline from a PathData resource (float64 points) instead.
  void as_resource(S::Draw2DT& d, const Outline& o, std::uint8_t tag) {
    S::PathDataT data;
    data.verbs = o.verbs;
    data.points.assign(o.xy.begin(), o.xy.end());
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::PathData::Pack(b, &data));
    ir::Hash h;
    h.bytes[0] = tag;
    resources[h] = std::vector<std::uint8_t>(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    S::PathGeometryT g;
    g.path = std::make_unique<S::Hash256>(flatbuffers::span<const std::uint8_t, 32>(h.bytes.data(), 32));
    d.geometry.Set(std::move(g));
  }

  std::vector<std::uint8_t> pdl_bytes(lint::OverlayPdlStats* stats = nullptr) const {
    flatbuffers::FlatBufferBuilder b;
    b.Finish(S::FrameSnapshot::Pack(b, &f));
    std::vector<std::uint8_t> buf(b.GetBufferPointer(), b.GetBufferPointer() + b.GetSize());
    lint::OverlayPdlOptions opt;
    opt.width = 160;
    opt.height = 90;
    return lint::overlay_pdl(
        *flatbuffers::GetRoot<S::FrameSnapshot>(buf.data()),
        [&](const ir::Hash& h) -> std::optional<std::span<const std::uint8_t>> {
          auto it = resources.find(h);
          if (it == resources.end()) return std::nullopt;
          return std::span<const std::uint8_t>(it->second);
        },
        opt, stats);
  }

  pdl::DisplayList pdl() const {
    std::vector<std::uint8_t> b = pdl_bytes();
    return pdl::parse(b.data(), b.size());
  }
};

std::vector<float> points_of(const pdl::DisplayList& dl, std::uint32_t path) {
  const pdl::Path& p = dl.paths[path];
  return {dl.points.begin() + 2 * p.point_start, dl.points.begin() + 2 * (p.point_start + p.point_count)};
}

std::vector<std::uint8_t> verbs_of(const pdl::DisplayList& dl, std::uint32_t path) {
  const pdl::Path& p = dl.paths[path];
  return {dl.verbs.begin() + p.verb_start, dl.verbs.begin() + p.verb_start + p.verb_count};
}

void expect_identity(const pdl::Affine& m) {
  EXPECT_EQ(m.a, 1.f);
  EXPECT_EQ(m.b, 0.f);
  EXPECT_EQ(m.c, 0.f);
  EXPECT_EQ(m.d, 1.f);
  EXPECT_EQ(m.e, 0.f);
  EXPECT_EQ(m.f, 0.f);
}

// Signed area of a polygon path made of lines (the shoelace sum over each closed contour).
double area(const pdl::DisplayList& dl, std::uint32_t path) {
  std::vector<std::uint8_t> v = verbs_of(dl, path);
  std::vector<float> p = points_of(dl, path);
  double sum = 0;
  std::size_t k = 0, start = 0;
  auto close = [&](std::size_t end) {
    for (std::size_t i = start; i < end; ++i) {
      const std::size_t j = i + 1 < end ? i + 1 : start;
      sum += double(p[2 * i]) * p[2 * j + 1] - double(p[2 * j]) * p[2 * i + 1];
    }
  };
  for (std::uint8_t verb : v) {
    if (verb == pdl::MoveTo) {
      if (k > start) close(k);
      start = k;
      ++k;
    } else if (verb == pdl::LineTo) {
      ++k;
    } else if (verb != pdl::Close) {
      ADD_FAILURE() << "a stroke outline holds a curve";
    }
  }
  if (k > start) close(k);
  return sum / 2;
}

TEST(OverlayPdl, FilledPathInPixels) {
  Snapshot s({64 / 255.f, 0, 1});
  s.draw(square(), {1, 128 / 255.f, 0, 1}).fill_rule = S::FillRule::EvenOdd;
  pdl::DisplayList dl = s.pdl();

  EXPECT_EQ(dl.width, 160.f);
  EXPECT_EQ(dl.height, 90.f);
  EXPECT_EQ(dl.frame_count, 1u);
  ASSERT_EQ(dl.n_groups, 1u);
  expect_identity(dl.group(0, 0).m);
  EXPECT_EQ(dl.group(0, 0).opacity, 1.f);
  EXPECT_EQ(std::vector<std::uint8_t>(dl.background, dl.background + 4), (std::vector<std::uint8_t>{64, 0, 255, 255}));

  ASSERT_EQ(dl.nodes.size(), 1u);
  const pdl::Node& n = dl.nodes[0];
  EXPECT_EQ(n.type, pdl::Draw);
  EXPECT_EQ(n.group, 0u);
  EXPECT_EQ(n.fill_rule, 1u);
  EXPECT_EQ(n.opacity, 1.f);
  EXPECT_EQ(n.flags, 0u);
  expect_identity(n.local);
  EXPECT_EQ(verbs_of(dl, n.path), (std::vector<std::uint8_t>{0, 1, 1, 1, 4}));
  // (-1, -1) (1, -1) (1, 1) (-1, 1) in frame units.
  EXPECT_EQ(points_of(dl, n.path), (std::vector<float>{70, 55, 90, 55, 90, 35, 70, 35}));
  const pdl::Path& p = dl.paths[n.path];
  EXPECT_EQ(std::vector<float>(p.bbox, p.bbox + 4), (std::vector<float>{70, 35, 90, 55}));
  const pdl::Paint& paint = dl.paints[n.paint];
  EXPECT_EQ(paint.kind, pdl::Solid);
  EXPECT_EQ(std::vector<std::uint8_t>(paint.rgba, paint.rgba + 4), (std::vector<std::uint8_t>{255, 128, 0, 255}));
}

TEST(OverlayPdl, CurvesKeepTheirControlPoints) {
  Snapshot s;
  s.draw(Outline().move(0, 0).quad(1, 2, 2, 0).close(), {1, 1, 1, 1});
  pdl::DisplayList dl = s.pdl();
  EXPECT_EQ(verbs_of(dl, 0), (std::vector<std::uint8_t>{0, 2, 4}));
  EXPECT_EQ(points_of(dl, 0), (std::vector<float>{80, 45, 90, 25, 100, 45}));
}

TEST(OverlayPdl, TransformAppliesBeforeTheView) {
  Snapshot s;
  // Scale by (2, 3), then move by (1, -1): (1, 1) -> (3, 2) -> pixel (110, 25).
  s.draw(Outline().move(1, 1).line(0, 0).line(1, 0).close(), {1, 1, 1, 1}, 1, {2, 0, 0, 3, 1, -1});
  // A quarter turn: (1, 0) -> (0, 1) -> pixel (80, 35); (0, 1) -> (-1, 0) -> pixel (70, 45).
  s.draw(Outline().move(1, 0).line(0, 1).line(0, 0).close(), {1, 1, 1, 1}, 1, {0, 1, -1, 0, 0, 0});
  pdl::DisplayList dl = s.pdl();
  ASSERT_EQ(dl.nodes.size(), 2u);
  EXPECT_EQ(points_of(dl, dl.nodes[0].path), (std::vector<float>{110, 25, 90, 55, 110, 55}));
  EXPECT_EQ(points_of(dl, dl.nodes[1].path), (std::vector<float>{80, 35, 70, 45, 80, 45}));
}

TEST(OverlayPdl, OpacityIsPaintAlphaTimesDrawOpacity) {
  Snapshot s;
  s.draw(square(), {1, 1, 1, 0.5f}, 0.5f);
  s.draw(square(), {0, 1, 0, 1}, 0.3f);
  pdl::DisplayList dl = s.pdl();
  ASSERT_EQ(dl.nodes.size(), 2u);
  EXPECT_EQ(dl.nodes[0].opacity, 0.25f);
  EXPECT_EQ(dl.nodes[1].opacity, 0.3f);
  EXPECT_EQ(dl.paints[dl.nodes[0].paint].rgba[3], 255);
  EXPECT_EQ(dl.paints[dl.nodes[1].paint].rgba[1], 255);
  // Paint order is draw order.
  EXPECT_LT(dl.nodes[0].paint, dl.nodes[1].paint);
}

TEST(OverlayPdl, StrokeIsExpandedInPixels) {
  Snapshot s;
  // From (-1, 0) to (1, 0), 0.2 units wide, butt caps: the rectangle [70, 90] x [44, 46].
  S::Draw2DT& d = s.draw(Outline().move(-1, 0).line(1, 0), {1, 1, 1, 1});
  d.stroke = std::make_unique<S::StrokeT>();
  d.stroke->width = 0.2f;
  d.stroke->cap = S::LineCap::Butt;
  // Scaled by 2 along x before the stroke, so its width stays 2 pixels and its length doubles.
  S::Draw2DT& e = s.draw(Outline().move(-1, -2).line(1, -2), {1, 1, 1, 1}, 1, {2, 0, 0, 1, 0, 0});
  e.stroke = std::make_unique<S::StrokeT>();
  e.stroke->width = 0.2f;
  e.stroke->cap = S::LineCap::Round;
  e.stroke->join = S::LineJoin::Round;
  lint::OverlayPdlStats st;
  std::vector<std::uint8_t> bytes = s.pdl_bytes(&st);
  pdl::DisplayList dl = pdl::parse(bytes.data(), bytes.size());
  EXPECT_EQ(st.strokes, 2u);
  EXPECT_EQ(st.fills, 0u);
  ASSERT_EQ(dl.nodes.size(), 2u);
  const pdl::Node& n = dl.nodes[0];
  EXPECT_EQ(n.flags, 1u);
  EXPECT_EQ(n.stroke_width, 2.f);
  EXPECT_EQ(n.fill_rule, 0u);
  const pdl::Path& p = dl.paths[n.path];
  EXPECT_EQ(std::vector<float>(p.bbox, p.bbox + 4), (std::vector<float>{70, 44, 90, 46}));
  EXPECT_NEAR(std::abs(area(dl, n.path)), 40.0, 1e-4);
  // (-2, -2)..(2, -2) in frame units, pixels (60, 65)..(100, 65), 2 wide with round caps:
  // 40 x 2 plus a disc of radius 1, within the stroker's 0.01-pixel tolerance.
  const pdl::Path& q = dl.paths[dl.nodes[1].path];
  EXPECT_NEAR(q.bbox[0], 59, 0.01);
  EXPECT_NEAR(q.bbox[2], 101, 0.01);
  EXPECT_NEAR(q.bbox[1], 64, 0.01);
  EXPECT_NEAR(q.bbox[3], 66, 0.01);
  EXPECT_NEAR(std::abs(area(dl, dl.nodes[1].path)), 80 + M_PI, 0.05);
}

TEST(OverlayPdl, AStrokeWhoseEndsCoincideInFrameUnitsIsJoinedAsTheRendererJoinsIt) {
  // The renderer's decision (curve::stroke_draw, C1 K5.c): a subpath whose first and last points
  // are one by the pinned Manim's test in frame units, after the draw's transform, is stroked
  // closed. Each draw is a 2 x 2 square, 0.4 units wide with butt caps and miter joins.
  Snapshot s;
  auto stroked = [&](const Outline& o, std::array<float, 6> m = {1, 0, 0, 1, 0, 0}) -> S::Draw2DT& {
    S::Draw2DT& d = s.draw(o, {1, 1, 1, 1}, 1, m);
    d.stroke = std::make_unique<S::StrokeT>();
    d.stroke->width = 0.4f;
    d.stroke->cap = S::LineCap::Butt;
    return d;
  };
  auto open = [](float gap) { return Outline().move(-1, -1).line(1, -1).line(1, 1).line(-1, 1).line(-1, -1 + gap); };
  stroked(square());          // 0: closed
  stroked(open(5e-6f));       // 1: 5e-6 short, within 1e-6 + 1e-5 at |y| = 1: joined
  stroked(open(2e-5f));       // 2: 2e-5 short: capped
  S::Draw2DT& r = stroked(open(5e-6f));  // 3: as 1, from a float64 resource
  s.as_resource(r, open(5e-6f), 3);
  // 4: a square of side 2e-5 whose gap of 5e-11 is within the tolerance where it lies, scaled by
  // 1e5 into the frame, where the gap is 5e-6: joined. 5: its gap 2e-10 becomes 2e-5: capped.
  auto small = [](float gap) {
    return Outline().move(-1e-5f, -1e-5f).line(1e-5f, -1e-5f).line(1e-5f, 1e-5f).line(-1e-5f, 1e-5f).line(-1e-5f, -1e-5f + gap);
  };
  stroked(small(5e-11f), {1e5f, 0, 0, 1e5f, 0, 0});
  stroked(small(2e-10f), {1e5f, 0, 0, 1e5f, 0, 0});
  pdl::DisplayList dl = s.pdl();
  ASSERT_EQ(dl.nodes.size(), 6u);
  auto outline = [&](int i) { return std::pair{verbs_of(dl, dl.nodes[i].path), points_of(dl, dl.nodes[i].path)}; };
  // Joined, a closed square's outline is two contours (its outer and inner sides); capped, the
  // open one's is one (a side, the end cap, the other side back, the start cap).
  auto contours = [&](int i) {
    const std::vector<std::uint8_t> v = verbs_of(dl, dl.nodes[i].path);
    return std::count(v.begin(), v.end(), std::uint8_t(pdl::MoveTo));
  };
  EXPECT_EQ(contours(0), 2);
  EXPECT_NEAR(std::abs(area(dl, dl.nodes[0].path)), 24.0 * 24.0 - 16.0 * 16.0, 0.05);
  for (int i : {1, 3}) EXPECT_EQ(outline(i), outline(0)) << i;
  EXPECT_EQ(contours(2), 1);
  // Scaled, the points differ from the unscaled square's in their last bits; what is decided is
  // the same.
  EXPECT_EQ(contours(4), 2);
  EXPECT_EQ(contours(5), 1);
}

TEST(OverlayPdl, ResourcePathMatchesInline) {
  Snapshot s;
  s.draw(square(), {1, 1, 1, 1}, 1, {0.5f, 0, 0, 0.5f, 2, 1});
  S::Draw2DT& d = s.draw(Outline(), {1, 1, 1, 1}, 1, {0.5f, 0, 0, 0.5f, 2, 1});
  s.as_resource(d, square(), 7);
  lint::OverlayPdlStats st;
  std::vector<std::uint8_t> bytes = s.pdl_bytes(&st);
  pdl::DisplayList dl = pdl::parse(bytes.data(), bytes.size());
  EXPECT_EQ(st.inline_paths, 1u);
  EXPECT_EQ(st.resource_paths, 1u);
  // (+-0.5 + 2, +-0.5 + 1): pixels x 95..105, y 30..40.
  EXPECT_EQ(points_of(dl, dl.nodes[0].path), (std::vector<float>{95, 40, 105, 40, 105, 30, 95, 30}));
  EXPECT_EQ(points_of(dl, dl.nodes[1].path), points_of(dl, dl.nodes[0].path));
  EXPECT_EQ(verbs_of(dl, dl.nodes[1].path), verbs_of(dl, dl.nodes[0].path));
}

// A segment after a close continues from the closed subpath's start (the evaluator, cpp/curve
// and PDL's reader all take it): kept as it is, from a resource as from an inline path.
TEST(OverlayPdl, SegmentAfterCloseIsKept) {
  Snapshot s;
  const Outline o = Outline().move(0, 0).line(1, 0).line(1, 1).close().line(-1, 1).line(-1, 0).close();
  S::Draw2DT& d = s.draw(Outline(), {1, 1, 1, 1});
  s.as_resource(d, o, 3);
  s.draw(o, {1, 1, 1, 1});
  pdl::DisplayList dl = s.pdl();
  ASSERT_EQ(dl.nodes.size(), 2u);
  EXPECT_EQ(verbs_of(dl, dl.nodes[0].path), (std::vector<std::uint8_t>{0, 1, 1, 4, 1, 1, 4}));
  EXPECT_EQ(points_of(dl, dl.nodes[0].path), (std::vector<float>{80, 45, 90, 45, 90, 35, 70, 35, 70, 45}));
  EXPECT_EQ(points_of(dl, dl.nodes[1].path), points_of(dl, dl.nodes[0].path));
  // K4's reference renders it: the second contour, from the first's start, covers the lower left of x 70..80.
  ref::RgbaImage img = ref::render_exact(dl, 0, 1.0);
  EXPECT_EQ(ref::to_code(img.at(72, 42)[0]), 255);
  EXPECT_EQ(ref::to_code(img.at(88, 42)[0]), 255);
}

// End to end through K4's reference: half-opacity white over black is code 128 (FD15's
// half-opacity row), placed where the mapping says, with +Y up.
TEST(OverlayPdl, ExactReferenceRendersWhereTheFrameSays) {
  Snapshot s;
  // Frame (0, 1)..(1, 2): pixels x 80..90, y 25..35, at half opacity.
  s.draw(Outline().move(0, 1).line(1, 1).line(1, 2).line(0, 2).close(), {1, 1, 1, 1}, 0.5f);
  pdl::DisplayList dl = s.pdl();
  ref::RgbaImage img = ref::render_exact(dl, 0, 1.0);
  ASSERT_EQ(img.width, 160);
  ASSERT_EQ(img.height, 90);
  auto code_at = [&](int x, int y) { return ref::to_code(img.at(x, y)[0]); };
  EXPECT_EQ(code_at(80, 25), 128);
  EXPECT_EQ(code_at(89, 34), 128);
  EXPECT_EQ(code_at(79, 30), 0);
  EXPECT_EQ(code_at(85, 35), 0);
  EXPECT_EQ(code_at(85, 24), 0);
  EXPECT_EQ(ref::to_code(img.at(85, 30)[3]), 255);  // opaque over the background
}

TEST(OverlayPdl, OnlyOffGridPaintUsesTheFloatEncoding) {
  Snapshot s;
  const float code = 128.f / 255.f;
  s.draw(square(), {code, 1, 0, .33f});
  EXPECT_EQ(s.pdl_bytes().at(4), 1);
  const float near = std::nextafter(code, 1.f);
  Snapshot boundary;
  boundary.draw(square(), {near, 0, 0, 1});
  EXPECT_EQ(boundary.pdl_bytes().at(4), 2);
  EXPECT_EQ(boundary.pdl().paints.at(0).geom[0], near);
  s.draw(Outline().move(0, 1).line(1, 1).line(1, 2).line(0, 2).close(), {near, .3f, 1, .5f}, .5f);
  EXPECT_EQ(s.pdl_bytes().at(4), 2);
  auto dl = s.pdl();
  ASSERT_EQ(dl.paints.size(), 2u);
  EXPECT_EQ(dl.paints[0].kind, 0u);
  EXPECT_EQ(dl.paints[0].rgba[0], 128);
  EXPECT_EQ(dl.paints[1].kind, 3u);
  EXPECT_EQ(dl.paints[1].geom[0], near);
  EXPECT_EQ(dl.paints[1].geom[1], .3f);
  EXPECT_EQ(dl.paints[1].geom[3], 1.f);
  EXPECT_EQ(dl.nodes[1].opacity, .25f);
  dl.nodes[0].opacity = 0;
  const auto img = ref::render_exact(dl, 0, 1.0);
  EXPECT_EQ(img.at(85, 30)[1], .3f * .25f);
}

TEST(OverlayPdl, Refusals) {
  {
    // What a finish does, and what is fixed over it, would be missing.
    Snapshot s;
    s.draw(square(), {1, 1, 1, 1});
    s.f.finish = std::make_unique<S::FinishSectionT>();
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s;
    s.f.tier1->draws.push_back(std::make_unique<S::Tier1DrawT>());
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s;
    s.f.overlay->steps.push_back(std::make_unique<S::OverlayStepT>());
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s;
    s.draw(square(), {0.3f, -0.1f, 0, 1});
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s;
    s.draw(square(), {1, 1, 1, 1}).blend = S::BlendMode::Plus;
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s({0.5f, 0, 0});
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    // A fill 2^25 pixels out (10 px a unit): beyond the int range pld-exact's bounds can take.
    Snapshot s;
    s.draw(square(), {1, 1, 1, 1}, 1, {1, 0, 0, 1, float(1 << 22), 0});
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    // A fill a quarter pixel past 2^24 (10 * (1677712.625 + 1) + 80 = 2^24 + 0.25), which float
    // would narrow onto the limit: refused in double, before it narrows.
    Snapshot s;
    s.draw(square(), {1, 1, 1, 1}, 1, {1, 0, 0, 1, 1677712.625f, 0});
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
    Snapshot t;  // a quarter pixel inside it is kept
    t.draw(square(), {1, 1, 1, 1}, 1, {1, 0, 0, 1, 1677712.5f, 0});
    EXPECT_NO_THROW(t.pdl_bytes());
  }
  {
    // A stroke whose centre line is in range and whose outline is not: 2^22 units wide.
    Snapshot s;
    S::Draw2DT& d = s.draw(Outline().move(-1, 0).line(1, 0), {1, 1, 1, 1});
    d.stroke = std::make_unique<S::StrokeT>();
    d.stroke->width = float(1 << 22);
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s;
    S::Draw2DT& d = s.draw(Outline(), {1, 1, 1, 1});
    s.as_resource(d, square(), 9);
    s.resources.clear();
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
  {
    Snapshot s;
    s.draw(Outline().line(1, 1), {1, 1, 1, 1});  // no move first
    EXPECT_THROW(s.pdl_bytes(), std::invalid_argument);
  }
}

}  // namespace
