// Private CPU comparison. Full and compact use the same stock Tier 0
// pixel body. The packed products are not interchangeable graph outputs.
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <stdexcept>

#include "cubic_lift.h"
#include "no_view_fold.h"
#include "opening.h"
#ifdef PLD_LINKED_TRIAL
#include "n1_borrow.h"
#include "perf/pq_shot/group.h"
#endif
#include "w_math.h"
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

Image raster(const auto& s, ThreadPool& pool, bool opening) {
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
  // Low byte: eight column bits. Upper bits: first physical group,
  // either a 64x4 header or the first selected 8x4 page of that header.
  // No directory means an existing dense product without strip proof.
  std::vector<U> address;
  Image image;
  bool tight = false;
  std::shared_ptr<const pq::opening::Surface> surface{};

  const std::vector<U>& directory() const {
    return surface ? surface->address : address;
  }
  U index(U x, U y) const {
    if (directory().empty()) return y*width + x;
    U entry = directory().at(y/4*cols + x/64);
    const U bit = 1u << ((x%64)/8);
    if (!(entry & bit)) return missing;
    if (tight) {
      const U ordinal = (entry >> 8) + std::popcount(entry & (bit-1));
      return ordinal*32 + (y%4)*8 + x%8;
    }
    return (entry & ~255u) + (y%4)*64 + x%64;
  }
};

Grid produce(auto s, ThreadPool& pool, const FrameContext& plan, U k) {
  // Private pair only: a later held record has no reader, and no
  // other consumer sees this representation. Commands are tile-local;
  // map each output group back to its original header, offsets,
  // paint table, horizontal positions and 4x4 fragment classification.
  if (s.wide_w != 64 || s.width != int(plan.width()) || s.height != int(plan.height()) ||
      s.tiles.size() != size_t(s.tiles_x)*s.tiles_y*4 || s.tiles.size() / 4 > 16384)
    throw std::invalid_argument("compact trial requires matching small 64-wide strips");
  Grid result{plan.width(), U(s.tiles_x), {}, {}};
  result.address.resize(s.tiles.size()/4);
  const U cols = (plan.width()+7)/8;
  // With immutable program words, each 32-lane group needs just a
  // source number. The baseline still copies the four-word headers.
  constexpr bool tight = requires { s.pages; };
  result.tight = tight;
  std::vector<U> selected;
  for (U t = 0; t < result.address.size(); ++t) {
    const auto* h = s.tiles.data() + t*4;
    if (!h[1]) continue;
    U bits = 0;
    if constexpr (requires { s.columns; }) {
      bits = s.columns[t];  // immutable unpruned mask, independent of shutter role
    } else for (U j = 0; j < h[1] && bits != 255; ++j) {
      const auto command = s.commands.at(2*(h[0]+j));
      const U first = ((command >> 4) & 63) / 8, last = ((command >> 10) & 63) / 8;
      bits |= (255u << first) & (255u >> (7-last));
    }
    const U col = t % result.cols * 8;
    const U base = (t / result.cols / 2) * cols + col;
    for (U j = 0; j < 8; ++j)
      if (col+j >= cols || (k && plan.local() && !plan.tiles()[base+j])) bits &= ~(1u << j);
    if (!bits) continue;
    if constexpr (tight) {
      result.address[t] = (U(selected.size()) << 8) | bits;
      for (; bits; bits &= bits-1)
        selected.push_back(8*t + std::countr_zero(bits));
    } else {
      result.address[t] = (U(selected.size()/4) << 8) | bits;
      selected.insert(selected.end(), h, h+4);
    }
  }
  if (!selected.empty()) {
    if constexpr (tight) {
      s.pages = selected;  // span lives until raster returns
      s.wide_w = 8;
      s.tiles_y = int(selected.size());
    } else {
      s.tiles = std::move(selected);
      s.tiles_y = int(s.tiles.size()/4);
      s.simple.clear();
      s.complex.clear();
    }
    s.tiles_x = 1;
    s.width = s.wide_w;
    s.height = 4*s.tiles_y;
    result.image = raster(s, pool, !k);
  }
  return result;
}

struct Counts {
  U prepared = 0;
  size_t fetches = 0, materialized = 0, retained = 0;
  size_t anchor = 0, compared = 0, patches = 0, patch_capacity = 0, inherited = 0;
  std::uint64_t sites = 0, loads = 0, directory = 0, full = 0, blank = 0;
};

struct Pair {
  std::array<Image,8> oracle;
  std::array<Grid,8> grid;
  Counts counts;
  std::vector<U> full_rgba; // oracle only
  // One address byte per 64x4 tile, then 8x4 RGBA8 pages in set-bit
  // order. Background, dimensions and timeline are fixed by this trial.
  std::vector<std::uint8_t> mask;
  std::vector<U> pages;
  RGB bg{0x1p-10f, .125f, .25f};

  void account(const pq::retained::Cost& cost) {
    if (cost.result == pq::retained::Result::Hit) {
      ASSERT_EQ(cost.fetches, 0u);
    } else ++counts.prepared;
    counts.fetches += cost.fetches;
    counts.retained = std::max(counts.retained, cost.retained_bytes);
    counts.materialized += cost.output_bytes;
  }

  // One demanded compact production, with no full-list or oracle input.
  void compact(const FrameContext& plan, pq::retained::Producer& producer, ThreadPool& pool, U k) {
    const auto view = producer.build(*plan.description, k);
    ASSERT_NO_FATAL_FAILURE(account(producer.last()));
    grid[k] = produce(view, pool, plan, k);
    counts.sites += grid[k].image.raw.size();
    counts.directory += grid[k].address.size()*sizeof(U);
  }

  void compact(const FrameContext& plan, pq::opening::Probe& probe, ThreadPool& pool, U k) {
    const bool served = probe.build(*plan.description, k);
    ASSERT_NO_FATAL_FAILURE(account(probe.program_cost()));
    const auto& work = probe.last();
    counts.anchor = std::max(counts.anchor, work.bytes);
    if (!served) {
      // Already prepared. Missing columns here mean blank, NOT opening.
      grid[k] = produce(probe.fallback(), pool, plan, k);
      counts.sites += grid[k].image.raw.size();
    } else {
      auto& g = grid[k];
      g.cols = (plan.width()+63)/64;
      g.width = plan.width();
      g.tight = true;
      g.surface = probe.pin();
      counts.sites += work.resolved;
      counts.compared += work.compared*sizeof(Record);
      if (k) {
        ASSERT_TRUE(grid[0].surface);
        using Block = pq::opening::Surface::Block;
        counts.patches += g.surface->blocks.size()*sizeof(Block) + g.surface->changes.size()*sizeof(Record);
        counts.patch_capacity += g.surface->blocks.capacity()*sizeof(Block) +
                                 g.surface->changes.capacity()*sizeof(Record);
      }
    }
    counts.directory += grid[k].directory().size()*sizeof(U);
  }

  template<class Producer = pq::retained::Producer>
  void build(const FrameContext& plan, const OverlayLists& lists, U unprepared = missing,
             const perf::pdl::File* file = nullptr, U first = 0, Producer* producer = nullptr) {
    ThreadPool pool(1);
    StripBuilder builder(pool);
    for (U k = 0; k < 8; ++k) {
      StripBuffer ref, candidate;
      if (file) builder.build(perf::pdl::frame(*file, first+k, 1.f), {}, ref);
      else builder.build(lists.steps.at(k), {}, ref);
      oracle[k] = raster(ref, pool, !k);
      // A hit supplies the actual product, not an empty or newly built
      // section. Don't call the strip builder on that side in this case.
      if (k == unprepared) {
        if constexpr (requires { producer->skip_opening(); })
          if (!k && producer) producer->skip_opening();
        grid[k] = {plan.width(), (plan.width()+63)/64, {}, oracle[k]};
      } else if (producer) {
        ASSERT_NO_FATAL_FAILURE(compact(plan, *producer, pool, k));
      } else {
        builder.build(lists.steps.at(k), {}, candidate);
        ++counts.prepared;
        grid[k] = produce(std::move(candidate), pool, plan, k);
        counts.sites += grid[k].image.raw.size();
      }
      if (!producer) counts.directory += grid[k].address.size()*sizeof(U);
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
      const auto& surface = grid[k].surface;
      if (index == missing) {
        if (k && surface) {
          records[k] = records[0];
          ++counts.inherited;
        }
        continue;
      }
      if (surface && k) {
        if (const auto* r = surface->override_at(index)) records[k] = *r;
        else {
          records[k] = records[0];
          ++counts.inherited;
          continue;
        }
      } else if (surface) {
        records[k] = surface->raw.at(index/32)[index%32];
        pick = surface->pick(index);
      } else {
        records[k] = grid[k].image.raw.at(index);
        if (!k) pick = grid[k].image.ids.at(index);
      }
      ++counts.loads;
    }
    if (held) records.fill(records[0]);
    return records;
  }

  // Only a fully paired exposure can populate or reuse this directory.
  // Each patch addresses the same opening, but uses its own compact order.
  void add_later(U k, std::vector<U>& later) const {
    const auto& opening=*grid[0].surface;
    const auto& patch=*grid[k].surface;
    size_t j=0;
    for (U t=0; t<patch.address.size(); ++t) {
      const U at=opening.address.at(t);
      for (U m=patch.address[t]&255; m; m&=m-1) {
        const U bit=m&-m;
        ASSERT_NE(at&bit,0u);
        const U page=(at>>8)+std::popcount(at&(bit-1));
        later.at(page)|=patch.blocks.at(j++).lanes;
      }
    }
    ASSERT_EQ(j,patch.blocks.size());
  }

  void emit_lanes(const FrameContext& plan, std::span<const U> edits, std::vector<U>& lanes) {
    const auto& addr=grid[0].surface->address;
    mask.assign(addr.size(),0);
    size_t n=0;
    for (U m:edits) n+=std::popcount(m);
    pages.reserve(n);
    size_t page=0;
    for (U t=0;t<addr.size();++t) {
      ASSERT_EQ(addr[t]>>8,page);
      for (U bits=addr[t]&255;bits;bits&=bits-1) {
        ASSERT_LT(page,edits.size());
        U m=edits[page++];
        if (!m) continue;
        mask[t]|=std::uint8_t(bits&-bits);
        lanes.push_back(m);
        const U x0=t%grid[0].cols*64+8*std::countr_zero(bits);
        const U y0=t/grid[0].cols*4;
        for (;m;m&=m-1) {
          const U i=std::countr_zero(m);
          U id;
          const auto records=gather(plan,x0+i%8,y0+i/8,id);
          pages.push_back(finish(records,id,bg).rgba);
        }
      }
    }
    ASSERT_EQ(page,edits.size());
    ASSERT_EQ(pages.size(),n);
  }

  void compare(const FrameContext& plan, U blank = 0xff896303u) {
    emit<true>(plan, blank);
  }

  template<bool Check>
  void emit(const FrameContext& plan, U blank) {
    const U width = plan.width(), height = plan.height();
    const U cols = (width+63)/64, rows = (height+3)/4;
    const Output empty = finish({}, 0, bg);
    ASSERT_EQ(empty.rgba, blank);
    if constexpr (Check) full_rgba.resize(width*height);
    mask.assign(rows*cols,0);
    // No classification from the reference, no "unchanged means blank".
    // A dense-only hit has no support information. Demand it everywhere
    // the fold reads that step, not on held sites after opening.
    size_t pixels = 0;
    for (U t = 0; t < mask.size(); ++t) {
      for (U k = 0; k < 8; ++k) {
        if (!grid[k].directory().empty()) {
          mask[t] |= std::uint8_t(grid[k].directory()[t] & 255);
          continue;
        }
        for (U bit = 0; bit < 8; ++bit) {
          const U bx = (t%cols)*8 + bit;
          if (bx*8 < width && (!k || !plan.local() || plan.tiles()[t/cols/2*((width+7)/8)+bx]))
            mask[t] |= std::uint8_t(1u << bit);
        }
      }
      pixels += std::popcount(mask[t])*32;
    }
    pages.reserve(pixels);
    for (U t = 0; t < mask.size(); ++t) {
      for (U bit = 0; bit < 8; ++bit) {
        const bool present = (mask[t] & (1u << bit)) != 0;
        if constexpr (!Check) {
          if (!present) continue;
        }
        const U x0 = t%cols*64 + bit*8, y0 = t/cols*4;
        if (x0 >= width) {
          ASSERT_FALSE(present);
          continue;
        }
        // Candidate visits only marked pages. The independent oracle
        // below still checks every missing site, including opening IDs.
        std::array<Output,32> out;
        std::array<Exposure,32> values;
        if (present) {
          for (U i = 0; i < 32; ++i) {
            const U x = x0 + i%8, y = y0 + i/8;
            if (x >= width || y >= height) {
              pages.push_back(empty.rgba);
              continue;
            }
            U pick;
            values[i] = gather(plan, x, y, pick);
            out[i] = finish(values[i], pick, bg);
            pages.push_back(out[i].rgba);
          }
        }
        if constexpr (Check) for (U i = 0; i < 32; ++i) {
          const U x = x0 + i%8, y = y0 + i/8;
          if (x >= width || y >= height) continue;
          const U p = y*width+x;
          const auto all = fresh(p);
          const auto expected = finish(all, oracle[0].ids[p], bg);
          full_rgba[p] = expected.rgba;
          counts.blank += !present;
          if (all != (present ? values[i] : Exposure{})) FAIL() << "packed record at " << x << "," << y;
          if (expected != (present ? out[i] : empty)) FAIL() << "linear/RGBA/pick at " << x << "," << y;
        }
      }
    }
    ASSERT_EQ(pages.size(), pixels);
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
  ASSERT_NO_FATAL_FAILURE(pair.build(plan, lists, unprepared, file, first));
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
  const auto read = [&](U k, U p) -> const Record& { return pair.oracle[k].raw.at(p); };
  const auto fold = no_view_fold::compare(plan, pair.bg, read,
      [&](U p, const no_view_fold::Sample& got) {
        const auto ref = finish(pair.fresh(p), pair.oracle[0].ids.at(p), pair.bg);
        EXPECT_EQ(got.linear, ref.linear);
        EXPECT_EQ(got.rgba, ref.rgba);
        if (p == 5*w + 8) {
          EXPECT_EQ(got.splits, 0x84u); // new runs at 2 and 7
          EXPECT_EQ(got.linear[0], 0x3ab3070au);
          EXPECT_EQ(got.rgba & 255u, 4u);
        }
      });
  EXPECT_GT(fold.point_only, 0u);
  EXPECT_GT(fold.repeats, 0u);
  EXPECT_GT(fold.serial.padding, 0u);
  EXPECT_EQ(fold.products, 4u); // left, right, right+flash, opaque
  EXPECT_EQ(fold.live, 2u);     // right reappears after the flash
  const U held_pixel = 5*w + 74;
  ASSERT_EQ(plan.tiles()[74/8], 0u);
  auto broken = [&](U k, U p) {
    Record record = read(k, p);
    if (k == 3 && p == held_pixel) record[4] ^= 1u;
    return record;
  };
  EXPECT_THROW((void)no_view_fold::compare(plan, pair.bg, broken), std::runtime_error);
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
  EXPECT_EQ(hit.counts.sites + pair.grid[3].image.raw.size(), pair.counts.sites);
  EXPECT_TRUE(hit.mask.back() & 1u); // the hot corner exists only on the hit
  EXPECT_TRUE(pair.mask[1] & (1u << 1)); // held ink must be transmitted
  EXPECT_TRUE(pair.mask[2] & (1u << 2)); // tiny pick survives rounded colour
  EXPECT_EQ(hit.gather(plan, 192, 24, pick), flash);
  hit.grid[3].address.assign(pair.grid[3].address.size(), 0);  // wrongly infer blank from no preparation
  EXPECT_NE(hit.gather(plan, 192, 24, pick), flash);
  ASSERT_FALSE(pair.grid[3].address.empty());
  pair.grid[3].address.back() = 0;
  const auto wrong = finish(pair.gather(plan, 192, 24, pick), 0, pair.bg);
  EXPECT_NE(wrong.rgba, lit.rgba);
  EXPECT_NE(wrong.linear, lit.linear);
  ASSERT_NE(pair.grid[0].index(74,5), missing);
  EXPECT_EQ(pair.grid[1].index(74,5), missing);
  pair.grid[0].address[5/4*pair.grid[0].cols + 74/64] = 0;
  EXPECT_NE(pair.gather(plan, 74, 5, pick), held);
  EXPECT_EQ(pick, 0u);
  EXPECT_GT(pair.counts.blank, 0u);
  EXPECT_LT(pair.counts.sites, pair.counts.full);
}

// Private display-only Y10 control: red O at four sample positions,
// W=S=0. The overlay is actual Tier 0 output. A constant conditional
// backdrop over the eight poses lets finish() check the expected close.
using EdgeRed = std::array<_Float16,4>;
struct RedFold { U code, fetches; };
RedFold edge_red(const Exposure& records, const std::array<const EdgeRed*,8>& edges) {
  float closed=0;
  U reads=0;
  const EdgeRed* held=nullptr;
  EdgeRed samples{};
  for (U i=0;i<8;) {
    U end=i;
    float sum=0;
    std::array<float,4> q;
    float total=0;
    for (U j=0;j<4;++j) {
      q[j]=1-float(std::bit_cast<_Float16>(records[i][4+j]));
      total+=q[j];
    }
    for (auto& v:q) v=total>0 ? v/total : .25f;
    do {
      // Immutable payloads stay live for the complete fold. Reuse the
      // samples, not the weighted colour, across an overlay change.
      if (held!=edges[end]) {
        held=edges[end];
        samples=*held;
        ++reads;
      }
      float contribution=0;
      for (U j=0;j<4;++j) contribution+=q[j]*float(samples[j]);
      sum+=contribution;
    } while (++end<8 && records[end]==records[i]);
    const float n=float(end-i);
    const float a=float(std::bit_cast<_Float16>(records[i][3]));
    const float o=float(std::bit_cast<_Float16>(records[i][0]));
    const float b=sum/n;
    closed+=(n/8)*(a==1 ? decode(o) : a==0 ? b : decode(o+(1-a)*encode(b)));
    i=end;
  }
  return {U(std::floor(255*encode(closed)+.5f)),reads};
}

TEST(CompactGrid, MovingHalfPanelOverMovingDisplayEdge) {
  scene::DescriptionBuilder builder;
  scene::View view;
  view.frame_size={float(w),float(h)};
  view.steps.push_back({{1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1}});
  builder.view(view);
  const EdgeRed right{0,1,0,1}, left{1,0,1,0};
  std::array<const EdgeRed*,8> exposed{}, shaded{}, held{};
  for (U k=0;k<8;++k) {
    auto panel=box(k<4 ? 0 : 8.5f,0,k<4 ? 8.5f : 21,12,0,51);
    panel.opacity=.5f;
    builder.overlay_step({panel});
    exposed[k]=k<4 ? &right : &left;
    shaded[k]=k<4 ? &left : &right;
    held[k]=&right;
  }
  FrameContext plan(builder.finish(),settings(w,h),{}, {}, {},true,source);
  Pair pair;
  ASSERT_NO_FATAL_FAILURE(setup(pair,plan));
  U id;
  const auto r=pair.gather(plan,8,5,id);
  ASSERT_EQ(id,51u);
  for (U k=0;k<8;++k) for (U j=0;j<4;++j) {
    const float point=float(std::bit_cast<_Float16>(r[k][4+j]));
    ASSERT_EQ(point,((j%2==0)==(k<4)) ? .5f : 0.f);
  }
  // Uncovered transmission sums to 3. White samples contribute 2
  // or 1, despite the same 1/2 summary for both orientations.
  const auto bright=edge_red(r,exposed), dim=edge_red(r,shaded);
  EXPECT_EQ(bright.code,finish(r,id,{2.f/3,0,0}).rgba&255u);
  EXPECT_EQ(dim.code,finish(r,id,{1.f/3,0,0}).rgba&255u);
  const auto mid=edge_red(r,held);
  EXPECT_LT(dim.code,mid.code);
  EXPECT_LT(mid.code,bright.code);
  EXPECT_EQ(bright.fetches,2u);
  EXPECT_EQ(mid.fetches,1u);
  std::cout<<"edge_red dim="<<dim.code<<" held="<<mid.code<<" bright="<<bright.code<<'\n';
}

TEST(CompactGrid, UniformTransmissionStillNeedsUnroundedSamples) {
  // Half transmission, linear branch. The exact mean after compositing
  // is 1432.25 * 2^-20, just above code 4.5. A half summary rounds down.
  const EdgeRed a{1432*0x1p-19f,1432*0x1p-19f,1432*0x1p-19f,1433*0x1p-19f};
  std::array<const EdgeRed*,8> views;
  views.fill(&a);
  Exposure r;
  r.fill({0,0,0,0x3800,0x3800,0x3800,0x3800,0x3800});
  const auto result=edge_red(r,views);
  EXPECT_EQ(result.code,5u);
  EXPECT_EQ(result.fetches,1u);
}

// The consumer infers the length of each payload from that frame's
// directory. No population table or previous frame crosses this boundary.
struct Export {
  Counts total;
  size_t sent = 0;
  std::ofstream fresh_out, grid_out;
  const bool deliver = std::getenv("PLD_GRID_EXPORT") != nullptr;

  void open(bool package = false) {
    if (!deliver) return;
    static_assert(std::endian::native == std::endian::little);
    auto root = std::filesystem::temp_directory_path();
    ASSERT_TRUE(root.filename().string().starts_with("c12-advisor-stream."));
    if (package) {
      root /= "w_math";
      ASSERT_TRUE(std::filesystem::create_directory(root));
    }
    for (auto name : {"fresh.rgba", "grid.pages"}) ASSERT_FALSE(std::filesystem::exists(root / name));
    fresh_out.open(root / "fresh.rgba", std::ios::binary | std::ios::noreplace);
    grid_out.open(root / "grid.pages", std::ios::binary | std::ios::noreplace);
    ASSERT_TRUE(fresh_out && grid_out);
  }

  void append(U first, const Pair& pair) {
    const auto& c = pair.counts;
    std::cout << "first=" << first << " resolved=" << c.sites << " loads=" << c.loads
              << " directory=" << c.directory << " blank=" << c.blank << '\n';
    ASSERT_LT(c.sites, c.full);
    EXPECT_GT(c.blank, 0u);
    ASSERT_EQ(pair.mask.size(), 8100u);
    ASSERT_EQ(pair.pages.size() + c.blank, 1920u*1080);
    sent += pair.mask.size() + pair.pages.size()*sizeof(U);
    if (deliver) {
      const auto bytes = std::streamsize(1920*1080*4);
      ASSERT_EQ(pair.full_rgba.size(), 1920u*1080);
      fresh_out.write(reinterpret_cast<const char*>(pair.full_rgba.data()), bytes);
      grid_out.write(reinterpret_cast<const char*>(pair.mask.data()), std::streamsize(pair.mask.size()));
      grid_out.write(reinterpret_cast<const char*>(pair.pages.data()), std::streamsize(pair.pages.size()*sizeof(U)));
      ASSERT_TRUE(fresh_out && grid_out);
    }
    total.prepared += c.prepared;
    total.fetches += c.fetches;
    total.retained = std::max(total.retained, c.retained);
    total.materialized += c.materialized;
    total.sites += c.sites;
    total.loads += c.loads;
    total.full += c.full;
    total.directory += c.directory;
    total.blank += c.blank;
  }

  void finish(const char* label) {
    if (deliver) {
      fresh_out.close();
      grid_out.close();
      ASSERT_TRUE(fresh_out && grid_out);
    }
    std::cout << label << ": full=" << total.full << " resolved=" << total.sites << " loads=" << total.loads
              << " directory=" << total.directory << " blank=" << total.blank << " handoff=" << sent << '\n';
  }
};

TEST(CompactGrid, ArchivedResolveThroughOrderedOutput) {
  const auto* input = std::getenv("PLD_CUBIC_PDL");
  if (!input) GTEST_SKIP() << "set PLD_CUBIC_PDL for archived playback";
  auto file = perf::pdl::read(input);
  Export output;
  ASSERT_NO_FATAL_FAILURE(output.open());
  for (U first = 0; first < 120; first += 8) {
    SCOPED_TRACE(first);
    const FrameContext plan(pq::math_group(file, first), settings(1920,1080), {}, {}, {}, true, source);
    Pair pair;
    ASSERT_NO_FATAL_FAILURE(setup(pair, plan, missing, &file, first));
    EXPECT_LT(pair.counts.loads, pair.counts.sites);
    ASSERT_NO_FATAL_FAILURE(output.append(first, pair));
  }
  ASSERT_NO_FATAL_FAILURE(output.finish("archive"));
  EXPECT_EQ(output.sent, 3898908u);
}

using pq::MathPackage;

// Include a mid-exposure replacement, a repeated hot opening, a shorter
// opening and a backwards seek. Compare all eight packed records, linear
// words, RGBA and live labels to a separately opened dense evaluator.
TEST_F(MathPackage, OpeningReplay) {
  ThreadPool cpu(1);
  pq::opening::Probe producer(cpu, paths(opened));
  const auto s = settings(width, height);
  U previous = missing;
  for (U frame : {0u, 1u, 1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u, 10u, 11u, 12u, 13u, 14u, 60u, 599u, 1u}) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    const FrameContext plan(description, s, {}, {}, {}, true, OverlaySource::Tier0WidthNeutral, bounds.get());
    OverlayLists fresh;
    ASSERT_NO_FATAL_FAILURE(oracle(frame, fresh));
    Pair pair;
    pair.bg = {};
    ASSERT_NO_FATAL_FAILURE(pair.build(plan, fresh, missing, nullptr, 0, &producer));
    ASSERT_NO_FATAL_FAILURE(pair.compare(plan, 0xff000000u));
    if (frame == 0) {
      ASSERT_TRUE(pair.grid[0].surface);
      ASSERT_FALSE(pair.grid[1].surface);
    }
    if (frame == 60) ASSERT_FALSE(pair.grid[0].surface);
    if (previous == frame) {
      EXPECT_GT(pair.counts.inherited, 0u);
      ASSERT_LT(pair.counts.sites, 1220192u) << "replayed the entire tight atlas on an identical exposure";
      ASSERT_LT(pair.counts.loads, 1220192u) << "gather reread every later record";
    }
    previous = frame;
  }
}

TEST_F(MathPackage, ExternalOpeningRevokesPairing) {
  ThreadPool cpu(1);
  pq::opening::Probe producer(cpu, paths(opened));
  ASSERT_NO_FATAL_FAILURE(describe(1));
  ASSERT_TRUE(producer.build(*description, 0));
  ASSERT_NO_FATAL_FAILURE(describe(2));
  const FrameContext plan(description, settings(width, height), {}, {}, {}, true,
                          OverlaySource::Tier0WidthNeutral, bounds.get());
  OverlayLists fresh;
  ASSERT_NO_FATAL_FAILURE(oracle(2, fresh));
  Pair pair;
  pair.bg = {};
  ASSERT_NO_FATAL_FAILURE(pair.build(plan, fresh, 0, nullptr, 0, &producer));
  ASSERT_NO_FATAL_FAILURE(pair.compare(plan, 0xff000000u));
}

#ifdef PLD_LINKED_TRIAL
// Output positions stay consecutive; authored times deliberately do not.
// The short opening at every multiple of 60 forces a full scatter even
// if the canvas still has exactly the previous support.
constexpr std::array<U,15> edit_reel{1,2,2,59,60,61,62,599,540,539,0,1,120,121,14};

TEST_F(MathPackage, EditReelReference) {
  if (!std::getenv("PLD_EDIT_REEL")) GTEST_SKIP() << "requires private output directory";
  const auto root = std::filesystem::temp_directory_path();
  ASSERT_TRUE(root.filename().string().starts_with("c12-advisor-stream."));
  std::ofstream file(root/"edit.rgba", std::ios::binary | std::ios::noreplace);
  ASSERT_TRUE(file);
  ThreadPool cpu(1);
  StripBuilder builder(cpu);
  for (const U frame : edit_reel) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    OverlayLists lists;
    ASSERT_NO_FATAL_FAILURE(oracle(frame, lists));
    Pair pair;
    for (U k = 0; k < steps; ++k) {
      StripBuffer strips;
      builder.build(lists.steps.at(k), {}, strips);
      pair.oracle[k] = raster(strips, cpu, false);
    }
    std::vector<U> pixels(width*height);
    for (U p = 0; p < pixels.size(); ++p) pixels[p] = finish(pair.fresh(p), 0, {}).rgba;
    file.write(reinterpret_cast<const char*>(pixels.data()), std::streamsize(pixels.size()*sizeof(U)));
    ASSERT_TRUE(file);
  }
  file.close();
  ASSERT_TRUE(file);
}

// Isolate the candidate process from the verifier. The verifier runs
// afterwards, consuming only the closed file and a separately pinned
// fresh decode commitment, never a producer-controlled expected value.
TEST_F(MathPackage, UnprunedWindow) {
  if (!std::getenv("PLD_WINDOW")) GTEST_SKIP() << "requires private output directory";
  const auto root = std::filesystem::temp_directory_path();
  ASSERT_TRUE(root.filename().string().starts_with("c12-advisor-stream."));
  std::unique_ptr<N1Writer, decltype(&n1_abandon)> writer(
      n1_open_window((root/"unpruned.mkv").c_str()), n1_abandon);
  // Differential arm, not the dense oracle. Share geometry and pixel
  // arithmetic, but demand every supported column in every pose. No
  // opening reuse, locality, blockers, changed lanes or partial scatter.
  ThreadPool cpu(1);
  pq::retained::Producer producer(cpu, paths(opened));
  const auto s = settings(width, height);
  std::uint64_t sites = 0;
  for (U frame = 0; frame < 600; ++frame) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    const FrameContext plan(description, s);
    ASSERT_FALSE(plan.local());
    Pair image;
    image.bg = {};
    for (U k = 0; k < steps; ++k) {
      ASSERT_NO_FATAL_FAILURE(image.compact(plan, producer, cpu, k));
    }
    ASSERT_NO_FATAL_FAILURE(image.emit<false>(plan, 0xff000000u));
    ASSERT_EQ(image.counts.loads, image.counts.sites);
    sites += image.counts.sites;
    n1_push(writer.get(), frame, image.mask.data(), image.mask.size(),
            image.pages.data(), image.pages.size()*sizeof(U));
  }
  n1_close(writer.release());
  std::cout << "unpruned sites=" << sites << '\n';
}

// Serial colour sink. Only read initialized samples in the send mask;
// no later half records or prior RGBA canvas survive at the sender.
struct LaneSink {
  Pair& image;
  std::vector<U>& lanes;
  bool partial;
  void step(size_t,U,U,const std::array<pq::group::Run,32>&) {}
  void page(size_t,U id,U,U send,const pq::group::Picture& picture) {
    if (!send) return;
    image.mask.at(id/8)|=std::uint8_t(1u<<(id%8));
    if (partial) lanes.push_back(send);
    for (U m=send;m;m&=m-1)
      image.pages.push_back(picture[std::countr_zero(m)].rgba);
  }
};

TEST_F(MathPackage, StreamOnly) {
  if (!std::getenv("PLD_STREAM_ONLY")) GTEST_SKIP() << "requires private output directory";
  static_assert(std::endian::native == std::endian::little);
  const auto root = std::filesystem::temp_directory_path();
  ASSERT_TRUE(root.filename().string().starts_with("c12-advisor-stream."));
  ASSERT_EQ(opened->package_hash().hex(), "170712cbeea9e918edbe23770e59c3816608947a789958f52c4c3fa18feac5ac");
  const auto path = root / "stream.mkv";
  const bool edited = std::getenv("PLD_EDIT_REEL") != nullptr;
  const bool window = std::getenv("PLD_WINDOW") != nullptr;
  ASSERT_FALSE(edited && window);
  const U length = window ? 600u : U(edit_reel.size());
  auto open_writer = window ? n1_open_window : n1_open;
  std::unique_ptr<N1Writer, decltype(&n1_abandon)> writer(open_writer(path.c_str()), n1_abandon);
  ThreadPool cpu(1);
  pq::opening::Gather producer(cpu, paths(opened));
  pq::retained::Producer temporary(cpu,paths(opened),0);
  pq::group::History history;
  const auto s = settings(width, height);
  Counts total;
  size_t fallback_records=0, fallback_capacity=0;
  size_t simultaneous=0, transitions=0;
  size_t stage_peak=0, mixed=0, prefix_sites=0, prefix_output_peak=0, prefix_capacity=0;
  size_t handoff=0, grouped=0, staged=0, replay_peak=0, setup_peak=0, calls=0;
  U partial=0;
  std::optional<ir::Hash> submitted;
  size_t history_peak=0;
  for (U position = 0; position < length; ++position) {
    const U frame = edited ? edit_reel[position] : position;
    SCOPED_TRACE(position);
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    const FrameContext plan(description, s, {}, {}, {}, true, OverlaySource::Tier0WidthNeutral, bounds.get());
    ASSERT_TRUE(plan.local());
    Pair image;
    image.bg = {};
    std::vector<U> lanes;
    const auto digest=scene::sections_digest(*description);
    const bool repeat=history.valid && submitted && *submitted==digest;
    bool patch=repeat;
    if (repeat) {
      image.mask.assign(pq::group::headers,0);
    } else if (producer.build(*description) || producer.build_tail(*description)) {
      // A different opening has a separately owned, zero-retention
      // program. It stays live beside the tail through the full scatter.
      std::optional<pq::retained::View> first;
      if (producer.tail_only()) {
        first.emplace(temporary.build(*description,0));
        ASSERT_TRUE(first->temporary);
        ASSERT_NO_FATAL_FAILURE(image.account(temporary.last()));
        prefix_output_peak=std::max(prefix_output_peak,temporary.last().output_bytes);
        prefix_capacity=std::max(prefix_capacity,temporary.last().temporary_bytes);
        ++mixed;
      }
      image.mask.assign(pq::group::headers,0);
      patch=history.valid && !producer.seed();
      LaneSink sink{image,lanes,patch};
      const auto r=pq::group::replay<pq::group::Ordinal>(producer,cpu,history,sink,first ? &*first : nullptr);
      prefix_sites+=r.prefix_sites;
      ASSERT_EQ(patch,r.partial);
      ASSERT_EQ(image.pages.size(),r.pixels);
      ASSERT_EQ(lanes.size(),patch ? r.sent : 0u);
      const auto& w=producer.cost();
      auto& c=image.counts;
      c.sites=r.prefix_sites+w.opening_sites+r.nominations;
      c.loads=r.loads;
      c.prepared+=U(w.builds);
      c.fetches+=w.fetches;
      c.anchor=w.anchor_bytes;
      c.retained=w.program_bytes;
      // One record width per comparison against the reference, not
      // memory traffic. Include mixed k0→k1 over the support union
      // independently of comparisons when refreshing an old anchor.
      transitions+=r.prefix_compares;
      c.compared=(r.prefix_compares+r.nominations+
                  (producer.edits().empty() ? 0 : w.opening_sites))*sizeof(Record);
      if (first) {
        // Every emitted pixel compares k0 with the tail donor, even
        // when only one of the two supports contains that pixel.
        EXPECT_GE(c.compared,(w.nominations+image.pages.size())*sizeof(Record));
      }
      ++grouped;
      calls+=r.calls;
      staged+=w.staged_bytes;
      stage_peak=std::max(stage_peak,w.stage_peak_bytes);
      setup_peak=std::max(setup_peak,w.setup_bytes);
      const auto replay=w.temporary_bytes+r.scratch_bytes;
      replay_peak=std::max(replay_peak,replay);
      simultaneous=std::max(simultaneous,replay+(first ? temporary.last().temporary_bytes : 0));
    } else {
      history.valid=false;
      for (U k=0;k<steps;++k) {
        ASSERT_NO_FATAL_FAILURE(image.compact(plan,producer.fallback(),cpu,k));
      }
      // These ordinary images coexist through emit. Report their raw
      // storage separately from grouped replay and the retained opening.
      size_t capacity=0;
      for (const auto& grid:image.grid) {
        fallback_records+=grid.image.raw.size()*sizeof(Record);
        capacity+=grid.image.raw.capacity()*sizeof(Record);
      }
      fallback_capacity=std::max(fallback_capacity,capacity);
      ASSERT_NO_FATAL_FAILURE(image.emit<false>(plan,0xff000000u));
    }
    // Check the routes, never use the frame number to select them.
    if (edited) {
      const bool consecutive_full_program = position && frame%60 && edit_reel[position-1]%60;
      ASSERT_EQ(patch, consecutive_full_program);
    }
    if (patch) ++partial;
    if (edited && position && frame==edit_reel[position-1]) {
      EXPECT_TRUE(image.pages.empty()) << "a duplicate must send no replacement pixels";
      EXPECT_EQ(image.counts.loads,0u) << "duplicate refolded";
    }
    ASSERT_TRUE(image.full_rgba.empty());
    ASSERT_EQ(image.counts.full, 0u);
    const auto& c = image.counts;
    total.loads += c.loads;
    total.inherited += c.inherited;
    total.anchor = std::max(total.anchor, c.anchor);
    total.retained = std::max(total.retained, c.retained);
    total.compared += c.compared;
    total.patches += c.patches;
    total.patch_capacity = std::max(total.patch_capacity, c.patch_capacity);
    std::cout << "opening frame=" << frame << " sites=" << c.sites << " loads=" << c.loads
              << " inherited=" << c.inherited << " compared_B=" << c.compared
              << " patch_B=" << c.patches << " reserved_B=" << c.patch_capacity << '\n';
    ASSERT_FALSE(independent);
    handoff += image.mask.size() + (lanes.size()+image.pages.size())*sizeof(U);
    std::cout << "delivery frame=" << frame << " patch=" << patch
              << " folds=" << image.pages.size() << " groups=" << lanes.size() << '\n';
    if (patch)
      n1_lanes(writer.get(), position, image.mask.data(), image.mask.size(),
               lanes.data(), lanes.size(), image.pages.data(), image.pages.size()*sizeof(U));
    else
      n1_push(writer.get(), position, image.mask.data(), image.mask.size(),
              image.pages.data(), image.pages.size()*sizeof(U));
    submitted=digest;
    history_peak=std::max(history_peak,history.later.capacity()*sizeof(U));
    total.sites += image.counts.sites;
    total.fetches += image.counts.fetches;
    total.prepared += image.counts.prepared;
  }
  n1_close(writer.release());
  EXPECT_EQ(total.prepared, window ? 11u : edited ? 5u : 2u);
  EXPECT_EQ(total.fetches, window ? 25207u : edited ? 2337u+4*2287u : 4624u);
  EXPECT_EQ(partial, window ? 580u : edited ? 6u : 13u);
  const size_t page_wire=window ? 121869280u : edited ? 8411036u : 4097692u;
  EXPECT_LT(handoff,page_wire) << "still sending every lane of a changed page";
  // Reordering traversal must retire the grouped override patches,
  // not trade them for extra raster work or a coarser update stream.
  std::cout << "prefix_compares=" << transitions << " replay_with_prefix_peak_B=" << simultaneous << '\n';
  std::cout << "mixed=" << mixed << " prefix_sites=" << prefix_sites
            << " prefix_output_peak_B=" << prefix_output_peak << " prefix_capacity_B=" << prefix_capacity << '\n';
  EXPECT_EQ(grouped-mixed,window ? 590u : edited ? 10u : 14u);
  EXPECT_EQ(mixed,window ? 10u : edited ? 4u : 1u);
  std::cout << "fallback_raw_B=" << fallback_records << " fallback_raw_peak_B=" << fallback_capacity << '\n';
  std::cout << "grouped=" << grouped << " page_steps=" << calls << " staged_B=" << staged
            << " stage_peak_B=" << stage_peak << " setup_peak_B=" << setup_peak << " replay_peak_B=" << replay_peak << '\n';
  EXPECT_EQ(total.patches,0u) << "still materializing packed override patches";
  EXPECT_EQ(total.patch_capacity,0u);
  // A lone different opening cannot force seven ordinary pose grids.
  EXPECT_EQ(fallback_records,0u);
  EXPECT_EQ(fallback_capacity,0u);
  EXPECT_LT(total.sites,window ? 64020993u : edited ? 6570958u : 2794953u);
  EXPECT_EQ(handoff,window ? 46479264u : edited ? 7544972u : 2381468u);
  if (!edited && !window) {
    EXPECT_LT(total.compared, 87066624u) << "compared all 32 opening records per candidate";
    EXPECT_LT(total.sites, 6857664u) << "replayed every lane of every candidate page";
    EXPECT_LT(total.patches, 66898432u) << "stored whole later pages";
    EXPECT_LT(total.loads, 3026977u) << "still folding full pages";
  }
  EXPECT_LE(total.anchor, pq::opening::Probe::default_limit);
  std::cout << "prior_lane_capacity_B=" << history_peak << '\n';
  std::cout << "delivery_count=" << length << " partial=" << partial << " handoff=" << handoff << '\n';
  std::cout << "anchor_B=" << total.anchor << " program_B=" << total.retained
            << " compared_B=" << total.compared << " patches_B=" << total.patches
            << " peak_patch_capacity_B=" << total.patch_capacity << '\n';
  std::cout << "stream sites=" << total.sites << " loads=" << total.loads
            << " inherited=" << total.inherited << " builds=" << total.prepared
            << " fetches=" << total.fetches << " closed=" << std::filesystem::file_size(path) << '\n';
}
#endif

// 15 actual frames (a subset of N1's sequential 0:600). Each is made
// from eight authored instants; no count or colour comes from the PDL.
TEST_F(MathPackage, FirstFifteenPages) {
  Export output;
  ASSERT_NO_FATAL_FAILURE(output.open(true));
  // When borrowing, the file export is only an input for the CLI control.
  const bool borrow = std::getenv("PLD_BORROW") != nullptr;
#ifdef PLD_LINKED_TRIAL
  ASSERT_TRUE(!borrow || output.deliver);
  const auto path = std::filesystem::temp_directory_path() / "w_math" / "unchecked.mkv";
  std::unique_ptr<N1Writer, decltype(&n1_abandon)> writer(
      borrow ? n1_open(path.c_str()) : nullptr, n1_abandon);
#else
  ASSERT_FALSE(borrow) << "missing Linux FFV1 trial";
#endif
  ThreadPool cpu(1);
  pq::retained::Producer producer(cpu, paths(opened));
  const auto s = settings(width, height);
  for (U frame = 0; frame < 15; ++frame) {
    SCOPED_TRACE(frame);
    ASSERT_NO_FATAL_FAILURE(describe(frame));
    const FrameContext plan(description, s, {}, {}, {}, true, OverlaySource::Tier0WidthNeutral, bounds.get());
    ASSERT_TRUE(plan.local());
    OverlayLists fresh;
    ASSERT_NO_FATAL_FAILURE(oracle(frame, fresh));
    Pair pair;
    pair.bg = {};  // describe() checked the actual view is black and has no 3D inputs
    ASSERT_NO_FATAL_FAILURE(pair.build(plan, fresh, missing, nullptr, 0, &producer));
    ASSERT_EQ(pair.counts.prepared, frame ? 0u : 2u)
        << "re-prepared a complete strip program for a paint-only change";
    if (!borrow) {
      // The dense recurrence and both competitors see the same unpruned
      // Y5 values. Verify the recurrence against the independent run scan
      // as well as comparing the three arms at every boundary and output.
      const auto fold = no_view_fold::compare(plan, pair.bg,
          [&](U k, U p) -> const Record& { return pair.oracle[k].raw.at(p); },
          [&](U p, const no_view_fold::Sample& got) {
            const auto ref = finish(pair.fresh(p), pair.oracle[0].ids.at(p), pair.bg);
            if (got.linear != ref.linear || got.rgba != ref.rgba)
              throw std::runtime_error("dense recurrence vs scanner at pixel " + std::to_string(p));
          });
      std::cout << "fold frame=" << frame << ' ' << fold << '\n';
    }
    ASSERT_NO_FATAL_FAILURE(pair.compare(plan, 0xff000000u));
    std::cout << "frame=" << frame << " page_id_bytes=" << pair.counts.sites/32*sizeof(U) << '\n';
    ASSERT_EQ(pair.counts.sites, pair.counts.loads) << "resolved columns without any consumer";
#ifdef PLD_LINKED_TRIAL
    if (writer) n1_push(writer.get(), frame, pair.mask.data(), pair.mask.size(),
                        pair.pages.data(), pair.pages.size() * sizeof(U));
#endif
    ASSERT_NO_FATAL_FAILURE(output.append(frame, pair));
  }
#ifdef PLD_LINKED_TRIAL
  if (writer) n1_close(writer.release());
#endif
  ASSERT_NO_FATAL_FAILURE(output.finish("w_math 0:15 s8"));
  EXPECT_LT(output.sent, 15u * width * height * sizeof(U));
  EXPECT_EQ(output.total.fetches, 2287u + 2337u);
  EXPECT_LE(output.total.retained, pq::retained::Producer::default_limit);
  std::cout << "programs=" << output.total.prepared << " fetches=" << output.total.fetches
            << " retained_peak=" << output.total.retained << " materialized=" << output.total.materialized << '\n';
}
}  // namespace
}  // namespace palladion::render::regions
