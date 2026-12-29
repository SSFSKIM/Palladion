// The tree of many marks' boxes, asked as shaders/view3d/mark_tree.slang asks it: it names every mark that covers a place, and few others.
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <random>
#include <vector>

#include "palladion/render/view3d/abi.h"
#include "palladion/render/view3d/mark_tree.h"

namespace palladion::render::view3d {
namespace {
using U = std::uint32_t;

struct Found {
  std::vector<U> marks;
  std::size_t nodes = 0;
};
void walk(const abi::MarkNode* root, U at, const float (&p)[3], float reach, Found& out) {
  const abi::MarkNode& n = root[at];
  ++out.nodes;
  U a[3], b[3];
  for (U c = 0; c < 3; ++c) {
    const float by = std::ldexp(1.F, int(n.steps >> 8 * c & 255) - 127), low = (p[c] - reach - n.lo[c]) / by, high = (p[c] + reach - n.lo[c]) / by;
    if (!(low < 256 && high >= 0)) return;
    a[c] = U(std::clamp(low, 0.F, 255.F)), b[c] = U(std::clamp(high, 0.F, 255.F));
  }
  for (U k = 0; k < 8; ++k) {
    bool in = n.child[k] != 0xffffffffu;
    for (U c = 0; c < 3; ++c) in = in && (n.boxes[2 * c + k / 4] >> 8 * (k % 4) & 255) <= b[c] && (n.boxes[6 + 2 * c + k / 4] >> 8 * (k % 4) & 255) >= a[c];
    if (!in) continue;
    if (n.child[k] >> 31) walk(root, n.child[k] & 0x7fffffffu, p, reach, out);
    else out.marks.push_back(n.child[k]);
  }
}
Found ask(const std::vector<std::byte>& tree, const float (&own)[3], float reach) {
  abi::MarkTree t;
  std::memcpy(&t, tree.data(), sizeof t);
  Found out;
  const auto* always = reinterpret_cast<const U*>(tree.data() + sizeof t);
  out.marks.assign(always, always + t.always);
  const auto* nodes = reinterpret_cast<const abi::MarkNode*>(tree.data() + sizeof t + (t.always + 11) / 12 * 48);
  if (t.own) walk(nodes, 0, own, reach * t.spread_own, out);
  if (t.scene) walk(nodes + t.own, 0, own, reach * t.spread_scene, out);
  return out;
}

// On a floor of 10 by 10, thin, some of them long and leaning; the places on it.
TEST(MarkTree, NamesWhateverCoversAPlaceAndFewOthers) {
  std::mt19937 rng(3);
  const auto any = [&](double a, double b) { return a + (b - a) * double(rng()) / 4294967296.; };
  constexpr double kRoom[6] = {-5, -5, 0, 5, 5, .01};
  for (const U count : {9u, 64u, 65u, 513u, 5000u, 20000u})
    for (const bool all_alike : {true, false}) {
      std::vector<scene::DrawMark> marks;
      const double large = 10 / std::sqrt(double(count));
      for (U k = 0; k < count; ++k) {
        scene::Mark m;
        m.size = {float(any(.3, 1) * large), float(any(.3, 1) * large)}, m.near = -HUGE_VALF, m.far = HUGE_VALF;
        if (!all_alike && k % 301 == 5) m.size = {0, 0};
        const double a = any(0, 6.28), lean = any(-.7, .7), c = std::cos(a), n = std::sin(a), p = std::cos(lean), q = std::sin(lean), x = any(-5, 5), y = any(-5, 5);
        const double rows[3][3] = {{c * p, n, -c * q}, {-n * p, c, n * q}, {q, 0, p}};
        scene::CutterPlace into{};
        for (std::size_t r = 0; r < 3; ++r) {
          for (std::size_t o = 0; o < 3; ++o) into[3 * o + r] = rows[r][o];
          into[9 + r] = -(rows[r][0] * x + rows[r][1] * y);
        }
        if (!all_alike && k % 97 == 3) into = {};  // flattened: nowhere, or anywhere
        marks.push_back({std::make_shared<const scene::Mark>(m), {into}, !all_alike && k % 5 == 0});
      }
      std::vector<const scene::DrawMark*> on;
      for (const auto& m : marks) on.push_back(&m);
      const std::size_t bytes = mark_tree_bytes(on);
      ASSERT_EQ(bytes % sizeof(abi::SurfaceImage), 0u);
      std::vector<std::byte> tree(bytes + 64, std::byte{0xcd});
      put_mark_tree(on, kRoom, {0, 0, 0}, 0, tree.data());
      EXPECT_TRUE(std::all_of(tree.end() - 64, tree.end(), [](std::byte b) { return b == std::byte{0xcd}; })) << "it wrote past its end";
      std::size_t nodes = 0, named = 0, there = 0;
      constexpr int kAsked = 400;
      for (int s = 0; s < kAsked; ++s) {
        const auto across = [&] { return s % 5 == 4 ? (s % 2 ? -5 : 5) * any(.999, 1) : any(-5, 5); };  // some at its edge
        const float at[3] = {float(across()), float(any(-5, 5)), float(any(0, .01))};
        const float reach = s % 2 ? 0 : float(any(0, .01));
        const Found f = ask(tree, at, reach);
        nodes += f.nodes, named += f.marks.size();
        for (U k = 0; k < count; ++k) {
          const auto& into = marks[k].into[0];
          const auto& size = marks[k].mark->size;
          bool in = true;
          for (std::size_t r = 0; r < 2; ++r) {
            const double q = into[r] * at[0] + into[3 + r] * at[1] + into[6 + r] * at[2] + into[9 + r];
            in = in && (size[r] == 0 || std::abs(q) <= size[r] / 2. + reach);
          }
          there += in;
          if (in) ASSERT_TRUE(std::ranges::find(f.marks, k) != f.marks.end()) << count << ": mark " << k << " covers " << at[0] << " " << at[1];
        }
      }
      std::printf("[marks] of %u, %s: %.1f there, %.1f named, %.1f nodes read, %zu bytes\n", count, all_alike ? "alike" : "of all sorts", double(there) / kAsked, double(named) / kAsked, double(nodes) / kAsked, bytes);
      if (!all_alike) continue;
      EXPECT_LT(double(nodes) / kAsked, 16);
      EXPECT_LT(double(named) / kAsked, 6);
    }
}

// A pixel at the edge of a thing reaches past it, to where a mark that leans goes on.
TEST(MarkTree, APixelReachesPastTheEdge) {
  constexpr double kRoom[6] = {0, 0, 0, 1, 1, 0};
  const double c = std::sqrt(1 - .05 * .05);
  scene::Mark m;
  m.size = {1, 1}, m.near = -1, m.far = 1;
  const std::vector<scene::DrawMark> marks(9, {std::make_shared<const scene::Mark>(m), {scene::CutterPlace{c, -.05, 0, .05, c, 0, 0, 0, 1, .49, 0, 0}}, false});
  std::vector<const scene::DrawMark*> on;
  for (const auto& x : marks) on.push_back(&x);
  std::vector<std::byte> tree(mark_tree_bytes(on));
  put_mark_tree(on, kRoom, {0, 0, 0}, 0, tree.data());
  EXPECT_EQ(ask(tree, {.001f, .24f, 0}, .01f).marks.size(), 9u);
  EXPECT_EQ(ask(tree, {.001f, .6f, 0}, .01f).marks.size(), 0u);
}
}  // namespace
}  // namespace palladion::render::view3d
