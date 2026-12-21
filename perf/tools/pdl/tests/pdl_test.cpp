#include <gtest/gtest.h>

#include <cmath>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

#include "palladion/perf/pdl.h"

using namespace palladion;

namespace {

// A minimal PDL v1 writer for these tests (tests/reference/PDL-FORMAT.md).
struct Writer {
  std::vector<uint8_t> verbs;
  std::vector<float> points;
  std::vector<std::array<uint32_t, 4>> paths;  // verb start, count, point start, count
  std::vector<std::vector<uint8_t>> paints, nodes;
  std::vector<std::vector<float>> groups;  // per frame: n_groups * 7 floats
  uint32_t frames = 1, n_groups = 1;
  uint8_t bg[4] = {0, 0, 0, 255};

  template <class T>
  static void put(std::vector<uint8_t>& b, T v) {
    uint8_t x[sizeof(T)];
    std::memcpy(x, &v, sizeof(T));
    b.insert(b.end(), x, x + sizeof(T));
  }
  uint32_t square(float x0, float y0, float s) {
    uint32_t vs = uint32_t(verbs.size()), ps = uint32_t(points.size() / 2);
    for (uint8_t v : {0, 1, 1, 1, 4}) verbs.push_back(v);
    for (float p : {x0, y0, x0 + s, y0, x0 + s, y0 + s, x0, y0 + s}) points.push_back(p);
    paths.push_back({vs, 5, ps, 4});
    return uint32_t(paths.size() - 1);
  }
  uint32_t paint(uint32_t kind, std::array<uint8_t, 4> rgba) {
    std::vector<uint8_t> b;
    put(b, kind);
    b.insert(b.end(), rgba.begin(), rgba.end());
    b.resize(72, 0);
    paints.push_back(b);
    return uint32_t(paints.size() - 1);
  }
  void draw(uint32_t path, uint32_t paint, float opacity = 1, uint32_t group = 0) {
    std::vector<uint8_t> b;
    put(b, 0u);
    put(b, path);
    put(b, paint);
    put(b, 0u);
    put(b, group);
    for (float v : {1.f, 0.f, 0.f, 1.f, 0.f, 0.f}) put(b, v);
    put(b, opacity);
    b.resize(64, 0);
    nodes.push_back(b);
  }
  void push_layer(float opacity, uint32_t filter = 0, uint32_t clip = 0xFFFFFFFFu) {
    std::vector<uint8_t> b;
    put(b, 1u);
    put(b, 0u);
    put(b, opacity);
    put(b, filter);
    for (int k = 0; k < 4; ++k) put(b, 0u);
    put(b, clip);
    b.resize(64, 0);
    nodes.push_back(b);
  }
  void pop_layer() {
    std::vector<uint8_t> b(64, 0);
    b[0] = 2;
    nodes.push_back(b);
  }
  std::vector<uint8_t> bytes() const {
    std::vector<uint8_t> b{'P', 'D', 'L', '1'};
    put(b, 1u);
    put(b, 100.f);
    put(b, 50.f);
    put(b, frames);
    put(b, 30.f);
    for (size_t n : {verbs.size(), points.size() / 2, paths.size(), size_t(0), paints.size(), nodes.size()}) put(b, uint32_t(n));
    put(b, n_groups);
    put(b, 0u);
    b.insert(b.end(), bg, bg + 4);
    put(b, 0u);
    b.insert(b.end(), verbs.begin(), verbs.end());
    while (b.size() % 4) b.push_back(0);
    for (float p : points) put(b, p);
    for (const auto& p : paths) {
      for (uint32_t v : p) put(b, v);
      for (int k = 0; k < 4; ++k) put(b, 0.f);
    }
    for (const auto& p : paints) b.insert(b.end(), p.begin(), p.end());
    for (const auto& n : nodes) b.insert(b.end(), n.begin(), n.end());
    for (uint32_t f = 0; f < frames; ++f)
      for (uint32_t g = 0; g < n_groups; ++g) {
        const std::vector<float>& gr = groups.size() > f ? groups[f] : std::vector<float>{};
        for (int k = 0; k < 7; ++k) put(b, gr.size() ? gr[size_t(g) * 7 + size_t(k)] : (k == 0 || k == 3 || k == 6 ? 1.f : 0.f));
      }
    return b;
  }
};

std::string refusal(const Writer& w) {
  try {
    perf::pdl::parse(w.bytes());
  } catch (const std::runtime_error& e) {
    return e.what();
  }
  return "";
}

}  // namespace

TEST(Pdl, FloatSolidUsesStraightChannelsAndGroupOpacity) {
  Writer w;
  auto sq = w.square(10, 10, 20);
  w.n_groups = 2;
  w.draw(sq, w.paint(3, {}), .5f, 1);
  w.groups = {{1, 0, 0, 1, 0, 0, 1, 1, 0, 0, 1, 0, 0, .75f}};
  auto with_red = [&](float red) {
    const float values[] = {red, .7f, .1f, .5f};
    std::memcpy(w.paints[0].data() + 8, values, sizeof(values));
    auto bytes = w.bytes();
    bytes[4] = 2;
    return bytes;
  };
  auto bytes = with_red(.3f);
  EXPECT_THROW(perf::pdl::parse(w.bytes()), std::runtime_error);
  auto file = perf::pdl::parse(bytes);
  auto dl = perf::pdl::frame(file, 0, 1.f);
  ASSERT_EQ(dl.draws.size(), 1u);
  float a = .5f * .5f * .75f;
  EXPECT_EQ(dl.draws[0].color[0], .3f * a);
  EXPECT_EQ(dl.draws[0].color[1], .7f * a);
  EXPECT_EQ(dl.draws[0].color[3], a);
  for (float invalid : {-.1f, 1.1f, std::nanf("")})
    EXPECT_THROW(perf::pdl::parse(with_red(invalid)), std::runtime_error);
}

TEST(Pdl, FrameBecomesTier0DisplayList) {
  Writer w;
  w.frames = 2;
  uint32_t sq = w.square(10, 10, 20), red = w.paint(0, {255, 0, 0, 128});
  w.draw(sq, red, 0.5f);
  w.groups = {{1, 0, 0, 1, 0, 0, 1}, {1, 0, 0, 1, 5, 0, 0.5f}};
  perf::pdl::File f = perf::pdl::parse(w.bytes());
  auto dl = perf::pdl::frame(f, 1, 2.f);
  EXPECT_EQ(dl.width, 200);
  EXPECT_EQ(dl.height, 100);
  ASSERT_EQ(dl.draws.size(), 1u);
  const auto& d = dl.draws[0];
  EXPECT_EQ(d.transform.apply({10, 10}), (curve::Point{30, 20}));  // S(2) * translate(5, 0)
  float a = 128 / 255.f * (0.5f * 0.5f);
  EXPECT_FLOAT_EQ(d.color[3], a);
  EXPECT_FLOAT_EQ(d.color[0], a);
  EXPECT_EQ(d.color[1], 0.f);
  EXPECT_EQ(d.entity, 1u);
  EXPECT_EQ(perf::pdl::background(f), (std::array<float, 4>{0, 0, 0, 1}));
}

TEST(Pdl, RefusesWhatTier0DoesNotRenderInC1) {
  {
    Writer w;
    uint32_t sq = w.square(0, 0, 5);
    w.draw(sq, w.paint(1, {0, 0, 0, 255}));
    EXPECT_NE(refusal(w).find("gradient"), std::string::npos) << refusal(w);
  }
  {
    Writer w;
    w.push_layer(1, 1);
    w.pop_layer();
    EXPECT_NE(refusal(w).find("filter"), std::string::npos) << refusal(w);
  }
  {
    Writer w;
    w.square(0, 0, 5);
    w.push_layer(1, 0, 0);
    w.pop_layer();
    EXPECT_NE(refusal(w).find("clip"), std::string::npos) << refusal(w);
  }
  {
    Writer w;
    w.push_layer(0.5f);
    w.pop_layer();
    EXPECT_NE(refusal(w).find("isolation group"), std::string::npos) << refusal(w);
  }
  {
    Writer w;  // an identity layer is accepted, and an unused gradient paint is harmless
    uint32_t sq = w.square(0, 0, 5);
    w.paint(2, {0, 0, 0, 255});
    w.push_layer(1);
    w.draw(sq, w.paint(0, {1, 2, 3, 255}));
    w.pop_layer();
    EXPECT_EQ(refusal(w), "");
    EXPECT_EQ(perf::pdl::parse(w.bytes()).layers, 1u);
  }
}

TEST(Pdl, RefusesMalformedFiles) {
  Writer w;
  uint32_t sq = w.square(0, 0, 5);
  w.draw(sq, w.paint(0, {1, 2, 3, 255}));
  std::vector<uint8_t> good = w.bytes();
  EXPECT_NO_THROW(perf::pdl::parse(good));
  auto bad = good;
  bad.pop_back();
  EXPECT_THROW(perf::pdl::parse(bad), std::runtime_error);  // size disagrees with the header
  bad = good;
  bad[0] = 'X';
  EXPECT_THROW(perf::pdl::parse(bad), std::runtime_error);
  Writer v = w;
  v.verbs[0] = 1;  // a path that does not begin with a move
  EXPECT_THROW(perf::pdl::parse(v.bytes()), std::runtime_error);
  Writer p = w;
  p.paths[0][3] = 9;  // more points than exist
  EXPECT_THROW(perf::pdl::parse(p.bytes()), std::runtime_error);
  Writer o = w;
  o.draw(sq, 7);  // a paint that does not exist
  EXPECT_THROW(perf::pdl::parse(o.bytes()), std::runtime_error);
  Writer q = w;
  q.draw(sq, 0, 1.5f);  // opacity above 1
  EXPECT_THROW(perf::pdl::parse(q.bytes()), std::runtime_error);
  Writer b = w;
  b.bg[3] = 7;
  EXPECT_THROW(perf::pdl::parse(b.bytes()), std::runtime_error);
}

TEST(Pdl, RefusesSectionCountsWhoseSizesWouldWrap) {
  Writer w;
  w.draw(w.square(0, 0, 5), w.paint(0, {1, 2, 3, 255}));
  std::vector<uint8_t> good = w.bytes();
  auto set = [](std::vector<uint8_t>& b, size_t off, uint32_t v) { std::memcpy(b.data() + off, &v, 4); };
  // frame_count (offset 16) x n_groups (offset 48) = 2^62 + 1 = (2^31 + 2^16 + 1)(2^31 - 2^16 + 1),
  // so 28 x frames x groups wraps 64 bits to exactly 28: the one group record the file holds. A
  // size check summing the sections in 64 bits would accept it; the reader refuses the group
  // section before reading anything past the header.
  auto bad = good;
  set(bad, 16, 2147549185u);
  set(bad, 48, 2147418113u);
  static_assert(uint64_t(28) * 2147549185u * 2147418113u == 28);
  std::string why;
  try {
    perf::pdl::parse(bad);
  } catch (const std::runtime_error& e) {
    why = e.what();
  }
  EXPECT_NE(why.find("group section runs past the end"), std::string::npos) << why;
  for (size_t off : {24, 28, 32, 36, 40, 44}) {  // verbs, points, paths, stops, paints, nodes
    bad = good;
    set(bad, off, 0xFFFFFFFFu);
    EXPECT_THROW(perf::pdl::parse(bad), std::runtime_error) << "count at offset " << off;
  }
}

TEST(Pdl, RefusesRenderScalesOutsideTheFrameLimits) {
  Writer w;
  w.draw(w.square(0, 0, 5), w.paint(0, {1, 2, 3, 255}));
  perf::pdl::File f = perf::pdl::parse(w.bytes());  // a 100 x 50 canvas
  EXPECT_EQ(perf::pdl::frame_width(f, 1.5f), 150);
  for (float s : {0.f, -1.f, 1e-9f, NAN, INFINITY, 1e30f, 1000.f})
    EXPECT_THROW(perf::pdl::frame(f, 0, s), std::runtime_error) << "scale " << s;
  EXPECT_EQ(perf::pdl::frame(f, 0, 655.36f).width, perf::pdl::kMaxFramePixels);
}
