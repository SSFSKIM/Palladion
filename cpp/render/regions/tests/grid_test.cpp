// Private CPU comparison. Full and compact use the same stock Tier 0
// pixel body. The packed products are not interchangeable graph outputs.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>

#include "cubic_lift.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/tier0/overlay.h"
#include "palladion/render/tier0/resolve.h"
#include "palladion/scene/bridge.h"

namespace palladion::render::regions {
namespace {
using namespace tier0;
using Record = std::array<std::uint16_t, 8>;
using RGB = std::array<float, 3>;
using Exposure = std::array<Record, 8>;
constexpr U missing = UINT32_MAX;
static_assert(sizeof(Record) == 16 && kTileRows == 4 && kTileWords == 4);

struct Image {
  std::vector<Record> raw;
  std::vector<U> ids;
};

Image raster(StripBuffer& s, ThreadPool& pool, bool opening) {
  Overlay pixels;
  resolve(s, pool, pixels);
  Image result;
  result.raw.resize(pixels.entity.size());
  for (size_t p = 0; p < result.raw.size(); ++p) {
    for (U c = 0; c < 4; ++c) {
      result.raw[p][c] = std::bit_cast<std::uint16_t>(_Float16(pixels.rgba[4*p+c]));
      result.raw[p][4+c] = std::bit_cast<std::uint16_t>(_Float16(pixels.alpha_at[4*p+c]));
    }
  }
  if (opening) result.ids = std::move(pixels.entity);
  return result;
}

// Same transfer branches and operation order as compose.slang and
// view3d/control.slang. CPU libm, not a native rounding claim.
float encode(float x) {
  return x <= .0031308f ? 12.92f*x : 1.055f*std::pow(x, 1.f/2.4f) - .055f;
}
float decode(float x) {
  return x <= .04045f ? x/12.92f : std::pow((x+.055f)/1.055f, 2.4f);
}
struct Output {
  std::array<U, 3> linear{};
  U rgba = 0xff000000, pick = 0;
  bool operator==(const Output&) const = default;
};
Output finish(const Exposure& records, U pick, const RGB& background, bool wrong_boundary = false) {
  RGB closed{};
  for (U i = 0; i < 8;) {
    const auto& raw = records[i];
    const auto half = [&](U k) { return float(std::bit_cast<_Float16>(raw[k])); };
    const float a = half(3);
    RGB sum = background;
    U end = i + 1;
    while (end < 8 && std::equal(raw.begin(), raw.begin() + (wrong_boundary ? 4 : 8), records[end].begin())) {
      for (U c = 0; c < 3; ++c) sum[c] += background[c];
      ++end;
    }
    const float n = float(end - i);
    for (U c = 0; c < 3; ++c) {
      float b = sum[c] / n;
      float light = a == 1 ? decode(half(c)) : a == 0 ? b : decode(half(c) + (1-a)*encode(b));
      closed[c] += (n/8) * light;
    }
    i = end;
  }
  Output out;
  out.pick = pick;
  for (U c = 0; c < 3; ++c) {
    out.linear[c] = std::bit_cast<U>(closed[c]);
    const float v = encode(std::clamp(closed[c], 0.f, 1.f));
    out.rgba |= U(std::floor(v*255.f + .5f)) << (8*c);
  }
  return out;
}

struct Grid {
  U width = 0, cols = 0;
  // Compact array: pixel base (multiple of 256) OR 8 column bits.
  // No directory means an existing dense product without strip proof.
  std::vector<U> address;
  Image image;

  U index(U x, U y) const {
    if (address.empty()) return y*width + x;
    U entry = address.at(y/4*cols + x/64);
    if (!(entry & (1u << ((x%64)/8)))) return missing;
    return (entry & ~255u) + (y%4)*64 + x%64;
  }
};

Grid produce(StripBuffer s, ThreadPool& pool, const FrameContext& plan, U k) {
  // Dense baseline until a producer supplies a compact, consumable grid.
  return {plan.width(), 0, {}, raster(s, pool, k == 0)};
}

struct Counts {
  std::uint64_t sites = 0, loads = 0, directory = 0, full = 0, blank = 0;
};

struct Pair {
  std::array<Image,8> oracle;
  std::array<Grid,8> grid;
  Counts counts;
  RGB bg{0x1p-10f, .125f, .25f};

  void build(const FrameContext& plan, const OverlayLists& lists, U unprepared = missing,
             const perf::pdl::File* file = nullptr, U first = 0) {
    ThreadPool pool(1);
    StripBuilder builder(pool);
    for (U k = 0; k < 8; ++k) {
      StripBuffer ref, candidate;
      if (file) builder.build(perf::pdl::frame(*file, first+k, 1.f), {}, ref);
      else builder.build(lists.steps.at(k), {}, ref);
      oracle[k] = raster(ref, pool, !k);
      // A hit supplies the actual product, not an empty or newly built
      // section. Don't call the strip builder on that side in this case.
      if (k == unprepared) grid[k] = {plan.width(), 0, {}, oracle[k]};
      else {
        builder.build(lists.steps.at(k), {}, candidate);
        grid[k] = produce(std::move(candidate), pool, plan, k);
      }
      counts.sites += grid[k].image.raw.size();
      counts.directory += grid[k].address.size()*sizeof(U);
      counts.full += oracle[k].raw.size();
    }
  }

  Exposure fresh(U p) const {
    Exposure records;
    for (U k = 0; k < 8; ++k) records[k] = oracle[k].raw[p];
    return records;
  }

  Exposure gather(const FrameContext& plan, U x, U y, U& pick) {
    const U tile = y/8*((plan.width()+7)/8) + x/8;
    const bool held = plan.local() && !plan.tiles()[tile];
    Exposure records{};
    pick = 0;
    for (U k = 0; k < (held ? 1u : 8u); ++k) {
      const U index = grid[k].index(x,y);
      if (index == missing) continue;
      records[k] = grid[k].image.raw.at(index);
      if (!k) pick = grid[k].image.ids.at(index);
      ++counts.loads;
    }
    if (held) records.fill(records[0]);
    return records;
  }

  void compare(const FrameContext& plan) {
    const Output empty = finish({}, 0, bg);
    ASSERT_NE(empty.rgba, 0xff000000u);
    for (U y = 0; y < plan.height(); ++y) {
      for (U x = 0; x < plan.width(); ++x) {
        const U p = y*plan.width()+x;
        U pick;
        const auto before = counts.loads;
        const auto got = gather(plan, x, y, pick);
        const bool skip = counts.loads == before;
        counts.blank += skip;
        const auto result = skip ? empty : finish(got, pick, bg);
        const auto all = fresh(p);
        if (got != all) FAIL() << "packed record at " << x << "," << y;
        const auto expected = finish(all, oracle[0].ids[p], bg);
        if (expected != result) FAIL() << "linear/RGBA/pick at " << x << "," << y;
      }
    }
  }
};

schema::PresetSettingsT settings(U w, U h) {
  schema::PresetSettingsT s;
  s.output_width = w;
  s.output_height = h;
  s.shutter_steps = 8;
  s.samples_3d = 4;
  s.tier0_mode = schema::Tier0Mode::Hybrid64;
  return s;
}

void setup(Pair& pair, const FrameContext& plan, U unprepared = missing,
           const perf::pdl::File* file = nullptr, U first = 0) {
  const auto& d = *plan.description;
  const auto diag = scene::validate_description(d, 8);
  for (auto& item : diag.items()) ADD_FAILURE() << item.message;
  ASSERT_FALSE(diag.has_errors());
  auto bytes = scene::to_snapshot(d);
  OverlayLists lists;
  overlay_lists(*flatbuffers::GetRoot<schema::FrameSnapshot>(bytes.data()), int(plan.width()), int(plan.height()),
                {}, kFlattenTolerance, lists);
  ASSERT_EQ(lists.steps.size(), 8u);
  pair.build(plan, lists, unprepared, file, first);
  ASSERT_NO_FATAL_FAILURE(pair.compare(plan));
}

constexpr auto source = OverlaySource::Tier0Standard64;
constexpr U w = 193, h = 25;
scene::Draw2 box(float x0, float y0, float x1, float y1, float red, U id) {
  scene::Draw2 d;
  d.transform = {1,0,0,-1,-.5f*w,.5f*h};
  d.color = {red,0,0,1};
  d.opacity = 1;
  d.entity = id;
  d.geometry = scene::GeometryRef::generated(scene::make_path32(
      {0,1,1,1,4}, {{x0,y0},{x1,y0},{x1,y1},{x0,y1}}));
  return d;
}
FrameContext fixture() {
  scene::DescriptionBuilder builder;
  scene::View view;
  view.frame_size = {float(w),float(h)};
  view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  builder.view(view);
  for (U k = 0; k < 8; ++k) {
    std::vector<scene::Draw2> ds;
    ds.push_back(box(70,1,85,9,1,42));  // held ink
    auto tiny = box(140,1,149,10,1,43);
    tiny.opacity = 0x1p-26f;
    ds.push_back(tiny);  // packed zero, positive sample-zero alpha
    // The point-only split from a01804a2a: same RGBA, different 4x samples.
    if (k < 7) ds.push_back(box(k<2 ? 0 : 8.5f,0,k<2 ? 8.5f : 21,12,.02763211727142334f,44));
    else ds.push_back(box(0,0,21,12,1630.f/16777216,44));
    if (k == 3) ds.push_back(box(192,24,193,25,1,45)); // transient, padded corner
    builder.overlay_step(std::move(ds));
  }
  return FrameContext(builder.finish(), settings(w,h), {}, {}, {}, true, source);
}

TEST(CompactGrid, ZeroHeldTransientPointAlphaAndMissingProof) {
  const auto plan = fixture();
  ASSERT_TRUE(plan.local());
  Pair pair;
  ASSERT_NO_FATAL_FAILURE(setup(pair, plan));
  U pick;
  auto held = pair.gather(plan, 74, 5, pick);
  EXPECT_EQ(pick, 42u);
  EXPECT_NE(finish(held, pick, pair.bg).rgba, finish({}, 0, pair.bg).rgba);
  const auto invisible = pair.gather(plan, 145, 5, pick);
  EXPECT_EQ(invisible, Exposure{});
  EXPECT_EQ(pick, 43u);
  auto split = pair.gather(plan, 8, 5, pick);
  EXPECT_EQ(pick, 44u);
  EXPECT_EQ(finish(split, pick, pair.bg).linear[0], 0x3ab3070au);
  EXPECT_EQ(finish(split, pick, pair.bg).rgba & 255, 4u);
  EXPECT_EQ(finish(split, pick, pair.bg, true).rgba & 255, 5u);
  const auto flash = pair.gather(plan, 192, 24, pick);
  EXPECT_EQ(pick, 0u);
  const auto lit = finish(flash, pick, pair.bg);
  EXPECT_NE(lit.rgba, finish({}, 0, pair.bg).rgba);
  Pair hit;
  ASSERT_NO_FATAL_FAILURE(setup(hit, plan, 3));
  EXPECT_TRUE(hit.grid[3].address.empty());
  EXPECT_EQ(hit.gather(plan, 192, 24, pick), flash);
  ASSERT_FALSE(pair.grid[3].address.empty());
  pair.grid[3].address.back() = 0;
  const auto wrong = finish(pair.gather(plan, 192, 24, pick), 0, pair.bg);
  EXPECT_NE(wrong.rgba, lit.rgba);
  EXPECT_NE(wrong.linear, lit.linear);
  EXPECT_GT(pair.counts.blank, 0u);
  EXPECT_LT(pair.counts.sites, pair.counts.full);
}

TEST(CompactGrid, ArchivedResolveThroughOrderedOutput) {
  const auto* input = std::getenv("PLD_CUBIC_PDL");
  if (!input) GTEST_SKIP() << "set PLD_CUBIC_PDL for archived playback";
  auto file = perf::pdl::read(input);
  Counts total;
  for (U first = 0; first < 120; first += 8) {
    SCOPED_TRACE(first);
    const FrameContext plan(pq::math_group(file, first), settings(1920,1080), {}, {}, {}, true, source);
    Pair pair;
    ASSERT_NO_FATAL_FAILURE(setup(pair, plan, missing, &file, first));
    const auto& c = pair.counts;
    std::cout << "first=" << first << " resolved=" << c.sites << " loads=" << c.loads
              << " directory=" << c.directory << " blank=" << c.blank << '\n';
    ASSERT_LT(c.sites, c.full);
    EXPECT_LT(c.loads, c.sites);
    EXPECT_GT(c.blank, 0u);
    total.sites += c.sites;
    total.loads += c.loads;
    total.full += c.full;
    total.directory += c.directory;
    total.blank += c.blank;
  }
  std::cout << "archive: full=" << total.full << " resolved=" << total.sites << " loads=" << total.loads
            << " directory=" << total.directory << " blank=" << total.blank << '\n';
}
}  // namespace
}  // namespace palladion::render::regions
