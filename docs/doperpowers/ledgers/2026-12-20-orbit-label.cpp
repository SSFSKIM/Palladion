// Additional CPU-only test TU for pld_view3d_prepare_test at 60a36a37b.
// No raster, readback or codec. Only for this pinned workload and edit.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <span>
#include <utility>
#include <vector>

#include "palladion/perf/w3d.h"
#include "palladion/render/view3d/prepare.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::view3d::orbit_label {
using U = std::uint32_t;
using Form = std::array<double, 4>;

// Pixel times W, inward positive. Pull a clip-space form back to local xyz.
Form local(const DrawRecord& r, double x, double y, double w) {
  Form p{};
  for (U j = 0; j < 4; ++j) {
    const float* c = r.mvp + 4*j;
    p[j] = x*c[0] + y*c[1] + w*c[3];
  }
  return p;
}
double ball(const Form& p, double radius) {
  return p[3] + radius * std::hypot(p[0], p[1], p[2]);
}
double box(const Form& p, std::array<double, 3> lo, std::array<double, 3> hi) {
  double m = p[3];
  for (U j = 0; j < 3; ++j) m += p[j] * (p[j] < 0 ? lo[j] : hi[j]);
  return m;
}

void check(const PreparedView& v, bool lowered) {
  ASSERT_EQ(v.steps3d, 8u);
  ASSERT_EQ(v.draw_count, 22u);
  ASSERT_EQ(v.cards.size(), 9u);
  ASSERT_EQ(v.cards.back().draw, 21u);
  ASSERT_GT(v.cards.back().glyphs, 0u);
  ASSERT_EQ(v.record_count, 31u + v.glyphs.size());
  ASSERT_EQ(v.records.size(), 8u * v.record_count);
  double xmin = 1920, xmax = 0, ymin = 1080, ymax = 0, weakest = -1e30;
  for (U k = 0; k < 8; ++k) {
    SCOPED_TRACE(k);
    const auto* d = v.records.data() + k*v.record_count;
    for (U i = 0; i < 22; ++i)
      for (float x : d[i].mvp) ASSERT_LT(std::abs(x), 64);
    // Sphere alone inside [1296,1472) x [704,928), inset by three.
    const auto& s = d[4];
    for (auto p : {local(s,-960,0,339), local(s,960,0,-509),
                   local(s,0,540,167), local(s,0,-540,-385)})
      EXPECT_LT(ball(p, .301), -1);

    // Same four corners as tier1_card.slang:cardVertex, not the anchor
    // or an unpadded font metric. Check both preparations independently.
    const auto& c = d[21];
    ASSERT_TRUE(c.meta[0] & kFlagDisplay);
    U seen = 0;
    for (const auto& g : v.glyphs) {
      if (g.meta[0] != 21) continue;
      ++seen;
      SCOPED_TRACE(g.meta[1]);
      for (double u : {g.box[0], g.box[2]}) for (double t : {g.box[1], g.box[3]}) {
        for (U i = 0; i < 2; ++i)
          ASSERT_LT(std::abs(g.xf[i]*u) + std::abs(g.xf[i+2]*t) + std::abs(g.xfe[i]), 2);
        const double x = g.xf[0]*u + g.xf[2]*t + g.xfe[0];
        const double y = g.xf[1]*u + g.xf[3]*t + g.xfe[1];
        auto at = [&](U i) { return c.mvp[i]*x + c.mvp[4+i]*y + c.mvp[12+i]; };
        const double w = at(3);
        ASSERT_GT(w, 5);
        const double X = 960 + 960*at(0)/w, Y = 540 - 540*at(1)/w;
        ASSERT_TRUE(std::isfinite(X) && std::isfinite(Y));
        xmin = std::min(xmin, X); xmax = std::max(xmax, X);
        ymin = std::min(ymin, Y); ymax = std::max(ymax, Y);
      }
    }
    ASSERT_EQ(seen, v.cards.back().glyphs);

    // Expand the joint rectangle by four. L = 960X-332W,
    // R = -960X+516W, T = -540Y-88W in homogeneous coordinates.
    auto reject = [&](double m) {
      EXPECT_LT(m, -1);
      weakest = std::max(weakest, m);
    };
    for (U i : {1u, 2u, 3u, 11u, 12u})
      reject(box(local(d[i],960,0,-332), {-.021,-.021,0}, {3,3,3}));
    reject(ball(local(d[9],960,0,-332), 1.351));
    const auto torus = local(d[6],960,-540*.30,-332-88*.30);
    EXPECT_GT(ball(torus, 1.851), 0);  // a loose ball fails this witness
    reject(ball(torus, .451) + 1.4*std::hypot(torus[0], torus[1]));
    const auto saddle = local(d[7],960*.626,-540,-332*.626-88);
    ASSERT_LT(saddle[2], 0);
    reject(saddle[3] + .599*saddle[2] +
           1.601*(std::abs(saddle[0] - .6*saddle[2]) + std::abs(saddle[1])));
    reject(box(local(d[5],-960*.112,-540,516*.112-88), {-3,-3,.84}, {3,-.75,1.56}));
    reject(box(local(d[5],960,-540*.575,-332-88*.575), {-1.5,-3,.84}, {3,3,1.56}));
  }
  std::cout << "lowered=" << lowered << " padded_quad=" << xmin << "," << ymin << ".."
            << xmax << "," << ymax << " max_omitted=" << weakest << '\n';
  EXPECT_GT(xmin, 1299); EXPECT_LT(xmax, 1469);
  EXPECT_GT(ymin, 635); EXPECT_LT(ymax, 925);
  if (!lowered) EXPECT_LT(ymin, 704);  // the old mesh rectangle is not a quad certificate
}

TEST(OrbitLabel, FullWorkloadOldAndNewSupports) {
  const perf::w3d::Workload w;
  const auto preset = w.preset(1920, 1080);
  schema::PresetSettingsT settings;
  flatbuffers::GetRoot<schema::Preset>(preset.data())->settings()->UnPackTo(&settings);
  const ResourceFn resources = [&](const ir::Hash& h) -> std::span<const std::uint8_t> {
    return w.resources().at(h);
  };
  ir::Diagnostics diag;
  const auto seed = scene::describe_snapshot(w.snapshot(51), diag);
  ASSERT_TRUE(seed && seed->view && seed->scene3);
  ASSERT_FALSE(scene::validate_description(*seed, 8).has_errors());
  const auto& scene3 = *seed->scene3;
  ASSERT_EQ(scene3.draws.size(), 13u);
  ASSERT_EQ(scene3.cards.size(), 9u);
  ASSERT_EQ(seed->overlay.size(), 8u);
  scene::DescriptionBuilder b;
  b.view(*seed->view);
  b.environment(scene3.environment);
  for (const auto& light : scene3.lights) b.light(light);
  for (U i = 0; i < 13; ++i) {
    auto d = scene3.draws[i];
    if (i == 4) {
      ASSERT_EQ(d.model.size(), 8u);
      for (auto& m : d.model) m[14] -= .125f;
    }
    b.draw3(std::move(d));
  }
  for (U i = 0; i < 9; ++i) {
    const auto& c = scene3.cards[i];
    auto plane = c.plane;
    if (i == 8) {
      ASSERT_EQ(plane.size(), 8u);
      for (auto& m : plane) m[14] -= .125f;
    }
    b.card(std::move(plane), c.domain, c.content->draws, c.entity);
  }
  for (const auto& step : seed->overlay) {
    std::vector<scene::Draw2> draws;
    for (auto* d : step->draws) draws.push_back(*d);
    b.overlay_step(std::move(draws), step->header);
  }
  const auto edit = b.finish();
  ASSERT_FALSE(scene::validate_description(*edit, 8).has_errors());
  ASSERT_EQ(seed->view->hash, edit->view->hash);
  ASSERT_NE(seed->scene3->hash, edit->scene3->hash);
  ASSERT_EQ(seed->overlay.size(), edit->overlay.size());
  for (U i = 0; i < 8; ++i) EXPECT_EQ(seed->overlay[i]->hash, edit->overlay[i]->hash);
  for (const auto& source : {seed, edit}) {
    SCOPED_TRACE(source == seed ? "seed" : "edit");
    check(prepare_view(*source, settings, resources), source == edit);
  }
}
}  // namespace palladion::render::view3d::orbit_label
