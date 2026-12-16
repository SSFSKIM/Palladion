// CPU-only experiment. Never linked by the renderer. No previous pixels
// or oracle data enter a decision, even if cached for validation.
#include "proof.h"
#include "palladion/render/tier0/resolve.h"
#include <cassert>
#include <cstdio>
#include <ctime>
#include <numeric>
#include <stdexcept>
#include <string_view>

#ifdef NDEBUG
#error The study requires assertions.
#endif

namespace {
using namespace palladion::render::tier0;
namespace pdl = palladion::perf::pdl;
using proof::File;

// Process CPU diagnostic only, under tools/measure. Both paths start
// with the same parsed PDL and end with the same dense RGBA float sink.
struct Cpu {
  bool on = false;
  std::clock_t decide = 0, prep = 0, patch = 0, sink = 0, oracle = 0, resolve = 0, output = 0;
  std::clock_t now() const { return on ? std::clock() : 0; }
  void print() const {
    auto ms = [](auto t) { return double(t) * 1000 / CLOCKS_PER_SEC; };
    std::printf("cpu_ms compare=%.3f prep_incl_compare=%.3f patch=%.3f sink=%.3f "
                "fresh_prep=%.3f fresh_resolve=%.3f fresh_sink=%.3f\n",
                ms(decide), ms(prep), ms(patch), ms(sink), ms(oracle), ms(resolve), ms(output));
  }
};

struct Work {
  size_t frames = 0, builds = 0, pictures = 0, tests = 0, draws = 0, bytes = 0;
  size_t fresh_segments = 0, segments = 0, fresh_tiles = 0, tiles = 0;
  size_t indexes = 0, headers = 0, commands = 0, index_bytes = 0, slots = 0, refs = 0;
  void print() const {
    std::printf("frames=%zu builds=%zu picture_hits=%zu tests=%zu draw_pairs=%zu path_bytes=%zu\n"
                "segments=%zu/%zu resolve_tiles=%zu/%zu indexes=%zu headers=%zu commands=%zu "
                "peak_index_bytes=%zu slots=%zu refs=%zu\n",
                frames, builds, pictures, tests, draws, bytes, segments, fresh_segments, tiles, fresh_tiles,
                indexes, headers, commands, index_bytes, slots, refs);
  }
};

// Lazy reverse edges: construct only when a paint changes under stable
// coverage. No inspection of masks, samples or the previous output.
struct Index {
  std::vector<unsigned> offsets, tiles;
  void build(const StripBuffer& s, Work& w) {
    ++w.indexes;
    w.headers += s.tiles.size() / kTileWords;
    w.commands += s.commands.size() / 2;
    offsets.assign(s.paints.size() + 1, 0);
    for (size_t j = 0; j < s.commands.size(); j += 2) ++offsets[(s.commands[j] >> 16) + 1];
    std::partial_sum(offsets.begin(), offsets.end(), offsets.begin());
    tiles.resize(offsets.back());
    w.index_bytes = std::max(w.index_bytes, sizeof(unsigned) * (offsets.capacity() + tiles.capacity()));
    auto next = offsets;
    for (unsigned i = 0; i < s.tiles.size() / kTileWords; ++i) {
      auto h = s.tiles.data() + kTileWords * i;
      for (unsigned j = h[0]; j < h[0] + h[1]; ++j)
        tiles[next[s.commands[2 * j] >> 16]++] = i;
    }
  }
  std::vector<unsigned> query(const std::vector<unsigned>& slots, Work& w) const {
    std::vector<unsigned> out;
    for (auto i : slots)
      out.insert(out.end(), tiles.begin() + offsets[i], tiles.begin() + offsets[i + 1]);
    w.slots += slots.size();
    w.refs += out.size();
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
  }
};

// Rebind every paint, including IDs, using the current display list, never
// the oracle's table. No claim that the new entity bytes equal previous ones.
void bind(StripBuffer& s, const DisplayList& list) {
  size_t i = 0;
  for (const auto& d : list.draws) {
    if (d.path->empty() || d.color[3] == 0) continue;
    Paint& p = s.paints.at(i++);
    p.entity = d.entity;
    p.flags = d.color[3] == 1 ? kPaintOpaque : 0;
    for (int k = 0; k < 4; ++k) {
      p.color[k] = d.color[k] == 0 ? 0 : d.color[k];
      p.fixed[k] = to_fixed(p.color[k]);
    }
  }
  assert(i == s.paints.size());
}

struct Study {
  Cpu cpu;
  ThreadPool pool{1};
  StripBuilder builder{pool};
  Config cfg;
  File previous;
  StripBuffer retained, oracle;
  Index index;
  Work w;
  std::vector<unsigned> dirty;

  proof::Decision step(File current, unsigned renumber = 0) {
    auto t = cpu.now();
    auto list = pdl::frame(current, 0, 1);
    for (auto& d : list.draws) d.entity += renumber;
    proof::Decision d;
    if (w.frames) {
      auto c = cpu.now();
      d = proof::compare(previous, current);
      cpu.decide += cpu.now() - c;
      ++w.tests;
      w.draws += d.draws;
      w.bytes += d.path_bytes;
    }
    ++w.frames;
    w.pictures += d.picture;
    dirty.clear();
    if (!d.coverage) {
      index = {};
      builder.build(list, cfg, retained);
      ++w.builds;
      w.segments += retained.stats.segments;
      w.tiles += retained.tiles.size() / kTileWords;
    } else {
      if (!d.paint_slots.empty()) {
        if (index.offsets.empty()) index.build(retained, w);
        dirty = index.query(d.paint_slots, w);
        w.tiles += dirty.size();
      }
      bind(retained, list);
    }

    cpu.prep += cpu.now() - t;
    // Oracle afterwards: exact strip bytes imply identical inputs to
    // resolve. Also independently enumerate dependencies in forward order.
    t = cpu.now();
    auto fresh_list = pdl::frame(current, 0, 1);
    for (auto& draw : fresh_list.draws) draw.entity += renumber;
    builder.build(fresh_list, cfg, oracle);
    cpu.oracle += cpu.now() - t;
    if (!oracle.same_content(retained)) throw std::runtime_error("stale strip state");
    w.fresh_segments += oracle.stats.segments;
    w.fresh_tiles += oracle.tiles.size() / kTileWords;
    if (d.coverage) {
      for (unsigned i = 0; i < oracle.tiles.size() / kTileWords; ++i) {
        const unsigned* h = oracle.tiles.data() + i * kTileWords;
        bool needed = false;
        for (unsigned j = h[0]; j < h[0] + h[1]; ++j) {
          auto paint = oracle.commands[2 * j] >> 16;
          needed |= std::binary_search(d.paint_slots.begin(), d.paint_slots.end(), paint);
        }
        if (needed != std::binary_search(dirty.begin(), dirty.end(), i))
          throw std::runtime_error("wrong dependency");
      }
    }
    // One complete pinned source. Always compare to that source, never
    // to a prior patch (which could mean missing a change back to base).
    if (!d.coverage) previous = std::move(current);
    return d;
  }
};

// Similar to the finished_tiles CPU experiment (ed68bad50), except the
// commands are resident and shared. Resolve complete original wide tiles
// in a single column. No resampling; padding outside ragged edges ignored.
void pack(StripBuffer& s, const std::vector<unsigned>& ids, ThreadPool& pool, Overlay& out) {
  StripBuffer batch;
  batch.width = batch.wide_w = s.wide_w;
  batch.height = kTileRows * int(ids.size());
  batch.tiles_x = 1;
  batch.tiles_y = int(ids.size());
  batch.sample_bits = s.sample_bits;
  batch.tiles.reserve(ids.size() * kTileWords);
  for (auto i : ids) {
    auto h = s.tiles.data() + kTileWords * i;
    batch.tiles.insert(batch.tiles.end(), h, h + kTileWords);
  }
  batch.commands.swap(s.commands);
  batch.data.swap(s.data);
  batch.paints.swap(s.paints);
  resolve(batch, pool, out);
  batch.commands.swap(s.commands);
  batch.data.swap(s.data);
  batch.paints.swap(s.paints);
}

std::vector<unsigned> occupied(const StripBuffer& s) {
  std::vector<unsigned> ids;
  for (unsigned i = 0; i < s.tiles.size() / kTileWords; ++i)
    if (s.tiles[i * kTileWords + 1]) ids.push_back(i);
  return ids;
}

struct Patches {
  // No chains: one base and the current patch, sorted by original tile.
  // Empty tiles have zero RGBA/point alpha and no owner. PDL's "entities"
  // are ordinals; the live entity table is intentionally not an input.
  std::vector<unsigned> ids;
  Overlay base, patch, fresh;
  std::vector<std::array<float,4>> answer, reference;
  size_t full = 0, sparse = 0, peak_base = 0, peak_patch = 0, peak_strip = 0;

  // Charge one full output fill followed by one overwrite per occupied
  // tile, reading RGBA from the patch or the base but not both.
  void deliver(const StripBuffer& s, const std::array<float,4>& bg, const Overlay& pinned,
               const std::vector<unsigned>& dirty, std::vector<std::array<float,4>>& out) const {
    out.assign(size_t(s.width) * s.height, bg);
    size_t k = 0;
    for (size_t i = 0; i < ids.size(); ++i) {
      bool update = k < dirty.size() && dirty[k] == ids[i];
      const auto& src = update ? patch : pinned;
      size_t start = (update ? k++ : i) * s.wide_w * kTileRows;
      int x = int(ids[i] % s.tiles_x) * s.wide_w, y = int(ids[i] / s.tiles_x) * kTileRows;
      for (int j = 0; j < kTileRows && y + j < s.height; ++j) {
        auto dst = out.data() + size_t(y + j) * s.width + x;
        auto p = src.rgba.data() + 4 * (start + j * s.wide_w);
        for (int z = 0; z < s.wide_w && x + z < s.width; ++z, p += 4) {
          float a = 1 - p[3];
          for (int c = 0; c < 4; ++c) dst[z][c] = p[c] + a * bg[c];
        }
      }
    }
  }

  void check(Study& s, bool reuse, const std::array<float,4>& bg) {
    auto& r = s.retained;
    auto& cpu = s.cpu;
    auto t = cpu.now();
    if (!reuse) {
      ids = occupied(r);
      pack(r, ids, s.pool, base);
      sparse += ids.size();
    } else if (!s.dirty.empty()) {
      pack(r, s.dirty, s.pool, patch);
      sparse += s.dirty.size();
    }
    cpu.patch += cpu.now() - t;
    if (cpu.on) {
      t = cpu.now();
      deliver(r, bg, base, s.dirty, answer);
      cpu.sink += cpu.now() - t;
    }
    size_t pixels = r.wide_w * kTileRows;
    peak_base = std::max(peak_base, ids.size() * (pixels * 36 + sizeof(unsigned)));
    peak_patch = std::max(peak_patch, s.dirty.size() * (pixels * 36 + sizeof(unsigned)));
    peak_strip = std::max(peak_strip, r.paints.size() * sizeof(Paint) +
        (r.tiles.size() + r.commands.size() + r.data.size() + r.simple.size() + r.complex.size()) * 4);

    // Verification only. Rebuild+resolve every nonempty tile, even where
    // the candidate skipped work. Compare all planes, including padding.
    t = cpu.now();
    auto all = occupied(s.oracle);
    assert(all == ids);
    pack(s.oracle, all, s.pool, fresh);
    cpu.resolve += cpu.now() - t;
    if (cpu.on) {
      t = cpu.now();
      deliver(s.oracle, bg, fresh, {}, reference);
      cpu.output += cpu.now() - t;
      assert((proof::equal<std::array<float,4>>(answer, reference)));
    }
    full += all.size();
    size_t k = 0;
    for (size_t i = 0; i < ids.size(); ++i) {
      bool use_patch = k < s.dirty.size() && s.dirty[k] == ids[i];
      const auto& from = use_patch ? patch : base;
      size_t j = (use_patch ? k++ : i) * pixels;
      assert(!std::memcmp(&fresh.rgba[i * pixels * 4], &from.rgba[j * 4], pixels * 16));
      assert(!std::memcmp(&fresh.alpha_at[i * pixels * 4], &from.alpha_at[j * 4], pixels * 16));
      assert(!std::memcmp(&fresh.entity[i * pixels], &from.entity[j], pixels * 4));
    }
    assert(k == s.dirty.size());
  }
  void print() const {
    std::printf("nonempty_tiles=%zu/%zu peak_base_bytes=%zu peak_patch_bytes=%zu peak_strip_bytes=%zu\n",
                sparse, full, peak_base, peak_patch, peak_strip);
  }
};

File example(float y) {
  File f;
  f.frame_count = f.n_groups = 1;
  f.width = 139; f.height = 21;
  f.groups.emplace_back();
  f.solid = {{210, 10, 220, 255}, {70, 140, 200, 255}};
  for (unsigned i = 0; i < 2; ++i) {
    f.draws.push_back({i, i, i, 0, FillRule::NonZero, {}, 1});
    f.paths.emplace_back();
  }
  f.paths[0].move_to({1, 1}).line_to({55, 1}).line_to({30, 16}).close()
      .move_to({12, y - 5}).line_to({120, y}).line_to({7, y}).close();
  f.paths[1].move_to({2, 3}).line_to({70, 14}).line_to({2, 18}).close();
  return f;
}

void controls() {
  Study s;
  auto render = [&] {
    Overlay o;
    resolve(s.oracle, s.pool, o);
    return o;
  };
  auto a = example(-5);
  s.step(a);
  auto A = render();
  auto b = example(-1);
  assert(s.step(b, 100).picture);
  auto B = render();
  assert(proof::equal<float>(A.rgba, B.rgba) && proof::equal<float>(A.alpha_at, B.alpha_at));
  assert(A.entity != B.entity);
  for (size_t i = 0; i < A.entity.size(); ++i)
    assert(B.entity[i] == (A.entity[i] ? A.entity[i] + 100 : 0));
  assert(s.step(a).picture);
  for (float y : {0.f, 0.125f, 0.375f, 4.f, 21.01f}) {
    assert(!s.step(example(y)).coverage);
    if (y > 0) assert(render().rgba != A.rgba);
    assert(!s.step(a).coverage);
    assert(render().rgba == A.rgba);
  }
  // Re-entry through an implicit close. All vertices are outside.
  b = a;
  b.paths[0].move_to({-10,-20}).line_to({180,-20}).line_to({80,40});
  assert(!s.step(b).coverage && render().rgba != A.rgba);
  s.step(a);
  b = a;
  b.paths[1].move_to({-1, 25}).line_to({14, 29}).line_to({130, 28});
  assert(s.step(b).picture);
  b.paths[1].close().line_to({8, 2});
  assert(!s.step(b).coverage);
  s.step(a);
  b = a;
  b.paths[1].move_to({1,-30}).quad_to({60,10},{30,-20});
  assert(!s.step(b).coverage);
  b = a;
  b.draws[0].local.e = 0.125f;
  assert(!proof::compare(a, b).coverage);
  b = a;
  std::swap(b.draws[0], b.draws[1]);
  assert(!proof::compare(a, b).picture);
  b = a;
  b.background[0] = 1;
  assert(!proof::compare(a, b).picture && proof::compare(a, b).coverage);
  s.step(a);
  b = a;
  b.draws[0].opacity = 0.5f;
  auto d = s.step(b);
  auto P = render();
  assert(!d.picture && d.coverage && d.ordinal && !s.dirty.empty());
  assert(A.rgba != P.rgba && A.alpha_at != P.alpha_at && A.entity == P.entity);
  // Compare both the packed layout and the float sink to the unsliced
  // mirror on ragged edges. IDs are still draw positions in this test.
  Study small;
  Patches patches;
  for (auto& input : {a, b, a}) {
    auto decision = small.step(input);
    auto bg = pdl::background(input);
    patches.check(small, decision.coverage, bg);
    patches.deliver(small.retained, bg, patches.base, small.dirty, patches.answer);
    Overlay dense;
    resolve(small.oracle, small.pool, dense);
    for (size_t i = 0; i < patches.answer.size(); ++i) {
      float scale = 1 - dense.rgba[4 * i + 3];
      for (int c = 0; c < 4; ++c)
        assert(patches.answer[i][c] == dense.rgba[4 * i + c] + scale * bg[c]);
    }
  }
  for (unsigned i = 0; i < A.entity.size(); ++i) {
    unsigned tile = (i / A.width / 4) * s.oracle.tiles_x + (i % A.width) / s.oracle.wide_w;
    if (!std::binary_search(s.dirty.begin(), s.dirty.end(), tile)) {
      assert(!std::memcmp(&A.rgba[i * 4], &P.rgba[i * 4], 16));
      assert(!std::memcmp(&A.alpha_at[i * 4], &P.alpha_at[i * 4], 16));
    }
  }
  d = s.step(a);
  assert(d.coverage && d.picture && s.dirty.empty() && render().rgba == A.rgba);
  b.draws[0].opacity = 0;
  assert(!s.step(b).coverage && render().entity != A.entity);
  // Same outlines throughout. A foreground opacity of zero removes its
  // edges from Hybrid's joint coverage decision. Even if RGBA is identical
  // and point coverage remains full, the winning entity may change.
  b = a;
  for (auto& p : b.paths) {
    p = {};
    p.move_to({-5,-5}).line_to({155,-5}).line_to({155,31}).line_to({-5,31}).close();
  }
  b.solid[1] = b.solid[0];
  s.step(b);
  auto front = render();
  b.draws[1].opacity = 0;
  assert(!s.step(b).coverage);
  auto back = render();
  assert(proof::equal<float>(front.rgba, back.rgba) && proof::equal<float>(front.alpha_at, back.alpha_at));
  assert(front.entity[0] == 2 && back.entity[0] == 1);
  // Broad motion, first draw already invalid. Do not build an index.
  Study pan;
  for (int i = 0; i < 16; ++i) {
    b = a;
    for (auto& draw : b.draws) draw.local.e = i / 8.f;
    assert(!pan.step(b).coverage);
  }
  assert(pan.w.draws == 15 && !pan.w.bytes && !pan.w.indexes);
  std::puts("controls passed");
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc == 1) {
    controls();
    return 0;
  }
  Study s;
  Patches p;
  s.cpu.on = std::string_view(argv[1]) == "--cpu";
  bool patch = s.cpu.on || std::string_view(argv[1]) == "--patch";
  for (int i = patch ? 2 : 1; i < argc; ++i) {
    auto file = pdl::read(argv[i]);
    auto bg = pdl::background(file);
    auto d = s.step(std::move(file));
    if (patch) p.check(s, d.coverage, bg);
  }
  s.w.print();
  if (patch) p.print();
  if (s.cpu.on) s.cpu.print();
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
