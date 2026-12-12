#include "g2.h"

#include "denorm.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include "g2_layout.h"
#include "model.h"
#include "palladion/render/tier0/fixed.h"
#include "palladion/render/tier0/pattern.h"
#include "palladion/render/tier0/strips.h"
#include "tier0n/judge.h"

tier0n::gpu::Module tier0n_mod_g2_geom();
tier0n::gpu::Module tier0n_mod_g2_fine();
tier0n::gpu::Module tier0n_mod_g2_fine_prof();
tier0n::gpu::Module tier0n_mod_g2_fine_lite();
tier0n::gpu::Module tier0n_mod_g2_geom_float();
tier0n::gpu::Module tier0n_mod_g2_fine_float();
tier0n::gpu::Module tier0n_mod_g2_geom_fastdiv();
tier0n::gpu::Module tier0n_mod_g2_fine_fastdiv();

namespace tier0n::g2 {

namespace curve = palladion::curve;

static_assert(G2_GRID_BITS == kGridBits, "the kernels' snap grid (g2_layout.h) is the model's (model.h)");
static_assert(G2_TILE == kTile && G2_TILE_GRID == kTileGrid && G2_AREA_UNIT == kAreaUnit, "derived grid constants");

namespace {

uint32_t fbits(float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  return u;
}

// splitmix64's finaliser (the host-only geometry key)
uint64_t mix64(uint64_t z) {
  z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
  z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
  return z ^ (z >> 31);
}

// g2_common.slang's mixer
uint32_t hash_lane(uint32_t lane, uint32_t x) { return (0x9E3779B9u * (lane + 1u)) ^ (x * 0x85EBCA6Bu); }
uint32_t hash_step(uint32_t h, uint32_t w) {
  uint32_t k = w * 0xCC9E2D51u;
  k = (k << 15) | (k >> 17);
  h ^= k * 0x1B873593u;
  h = (h << 13) | (h >> 19);
  return h * 5u + 0xE6546B64u;
}
uint32_t hash_final(uint32_t h) {
  h ^= h >> 16;
  h *= 0x85EBCA6Bu;
  h ^= h >> 13;
  h *= 0xC2B2AE35u;
  return h ^ (h >> 16);
}

double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

}  // namespace

struct Gpu::Impl {
  struct Slot {
    gpu::Buffer *consts = nullptr, *draws = nullptr, *ctr_rb = nullptr, *out_rb = nullptr, *kc_rb = nullptr;
    gpu::Buffer* up = nullptr;  // the mixed row's staging: bank header, records, index
    uint32_t up_bank = 3, up_ref = 3;  // map_records' bank (3: none mapped) and the reference then
    uint64_t up_words = 0;
    int W = 0, H = 0;
    uint32_t wbank = 0;  // the kept-coverage bank this frame writes
    uint32_t tiles = 0;
  };

  gpu::Device& dev;
  GpuOptions opt;
  const std::vector<curve::Path>* path_list = nullptr;
  gpu::Kernel *k_draws, *k_prep, *k_count, *k_rows, *k_scan, *k_place, *k_fine, *k_compose;
  gpu::Kernel* k_fine_e = nullptr;     // tile_list: the empty tiles' kernel
  gpu::Kernel* k_probe_bar = nullptr;  // knob 0x800000: the barrier microprobe after P6
  gpu::Kernel* k_compose_c = nullptr;  // compose 3 (split): the complex pixels' kernel, after k_compose's simple ones
  gpu::Buffer *paths = nullptr, *verbs = nullptr, *points = nullptr, *work = nullptr, *out = nullptr, *bs = nullptr,
              *ctr = nullptr;
  std::vector<Slot> slots;
  uint32_t next_slot = 0;
  // region capacities (records) and offsets (words); they only grow, and a growth zero-fills WORK in the next frame
  uint64_t cap[R_COUNT] = {}, off[R_COUNT] = {};
  bool dirty = true;  // WORK must be zero-filled before the next frame (new layout, or a frame that failed)
  // reuse: OUT and R_KEYS describe the last recorded frame's pixels, of this size and output form
  bool keys_valid = false;
  uint32_t ref_bank = 3;  // the pinned reference's bank (3: none)
  bool ref_uploaded = false;  // the pinned bank came from upload_records: the composite-only entry's alone
  int last_w = 0, last_h = 0;
  uint64_t out_pixels = 0;
  std::vector<uint32_t> rec;

  Impl(gpu::Device& d, const std::vector<curve::Path>& ps, const GpuOptions& o) : dev(d), opt(o), path_list(&ps) {
    if (o.fp && o.fastdiv) throw std::invalid_argument("g2: --float and --fastdiv are two variants");
    gpu::Module geom = o.fp ? tier0n_mod_g2_geom_float() : o.fastdiv ? tier0n_mod_g2_geom_fastdiv() : tier0n_mod_g2_geom(),
                fine = o.fp        ? tier0n_mod_g2_fine_float()
                       : o.fastdiv ? tier0n_mod_g2_fine_fastdiv()
                       : o.profile ? tier0n_mod_g2_fine_prof()
                       : o.lite    ? tier0n_mod_g2_fine_lite()
                                   : tier0n_mod_g2_fine();
    k_draws = dev.kernel(geom, "g2_draws");
    k_prep = dev.kernel(geom, "g2_prep");
    k_count = dev.kernel(geom, "g2_count");
    k_rows = dev.kernel(geom, "g2_rows");
    k_scan = dev.kernel(geom, "g2_scan");
    k_place = dev.kernel(geom, "g2_place");
    k_fine = dev.kernel(fine, "g2_fine");
    if (o.tile_list) k_fine_e = dev.kernel(fine, "g2_fine_e");
    if (o.knob & 0x800000u) k_probe_bar = dev.kernel(fine, "g2_probe_bar");
    k_compose = dev.kernel(fine, o.compose == 1   ? "g2_compose_lanes"
                                 : o.compose == 2 ? "g2_compose_tg"
                                 : o.compose == 3 ? "g2_compose_s"
                                                  : "g2_compose");
    if (o.compose == 3) k_compose_c = dev.kernel(fine, "g2_compose_c32");
    upload_resident(ps);
    ctr = dev.create(CTR_WORDS * 4, gpu::Mem::Device);
    slots.resize(std::max<uint32_t>(opt.slots, 1));
    for (Slot& s : slots) {
      s.consts = dev.create(C_WORDS * 4, gpu::Mem::Upload);
      s.ctr_rb = dev.create(CTR_WORDS * 4, gpu::Mem::Readback);
    }
    cap[R_PT] = 1 << 16;
    cap[R_SEGT] = 1 << 18;
    cap[R_ENT] = 1 << 16;
    cap[R_KC] = opt.keep ? std::max<uint64_t>(uint64_t(opt.keep_mb) << 18, G2_KC_PARTS * 128) / (2 * G2_KC_PARTS) *
                               (2 * G2_KC_PARTS)
                         : 2 * G2_KC_PARTS * 16;
  }
  ~Impl() {
    try {
      dev.idle();
    } catch (...) {
    }
    for (auto* b : {paths, verbs, points, work, out, bs, ctr})
      if (b) dev.destroy(b);
    for (Slot& s : slots)
      for (auto* b : {s.consts, s.draws, s.ctr_rb, s.out_rb, s.kc_rb, s.up})
        if (b) dev.destroy(b);
  }

  gpu::Buffer* put(const std::vector<uint32_t>& v) {
    const uint64_t bytes = std::max<size_t>(v.size(), 4) * 4;
    gpu::Buffer* staging = dev.create(bytes, gpu::Mem::Upload);
    if (!v.empty()) std::memcpy(staging->map, v.data(), v.size() * 4);
    gpu::Buffer* b = dev.create(bytes, gpu::Mem::Device);
    gpu::Encoder* e = dev.begin();
    e->copy(staging, 0, b, 0, bytes);
    dev.wait(dev.submit(e));
    dev.destroy(staging);
    return b;
  }

  // Per path: its verb and point ranges and its local bounds; per verb: kind and flags, first point, contour start
  // (path-static, so the per-verb flatten needs no scan).
  void upload_resident(const std::vector<curve::Path>& ps) {
    std::vector<uint32_t> pw, vw, pt;
    for (const curve::Path& p : ps) {
      pw.push_back(uint32_t(vw.size() / G2_VERB_WORDS));
      pw.push_back(uint32_t(p.verbs().size()));
      pw.push_back(uint32_t(pt.size() / 2));
      pw.push_back(uint32_t(p.points().size()));
      // rule 1 (denorm.h): the points as every executor reads them
      const size_t at = pt.size();
      pt.resize(at + p.points().size() * 2);
      for (size_t i = 0; i < p.points().size(); ++i) {
        const curve::Point q = p.points()[i];
        pt[at + 2 * i] = fbits(opt.denorm_rules ? flush_denormal(q.x) : q.x);
        pt[at + 2 * i + 1] = fbits(opt.denorm_rules ? flush_denormal(q.y) : q.y);
      }
      float lx0 = 1e30f, ly0 = 1e30f, lx1 = -1e30f, ly1 = -1e30f;
      for (size_t i = at; i < pt.size(); i += 2) {
        const float x = std::bit_cast<float>(pt[i]), y = std::bit_cast<float>(pt[i + 1]);
        lx0 = std::min(lx0, x), lx1 = std::max(lx1, x), ly0 = std::min(ly0, y), ly1 = std::max(ly1, y);
      }
      pw.push_back(fbits(lx0));
      pw.push_back(fbits(ly0));
      pw.push_back(fbits(lx1));
      pw.push_back(fbits(ly1));
      uint32_t pl = 0, cs = 0;
      const auto& vs = p.verbs();
      for (size_t v = 0; v < vs.size(); ++v) {
        const uint32_t kind = uint32_t(vs[v]);
        const bool after = v > 0 && (vs[v - 1] == curve::Verb::Line || vs[v - 1] == curve::Verb::Quad ||
                                     vs[v - 1] == curve::Verb::Cubic);
        const bool last = v + 1 == vs.size();
        vw.push_back(kind | (after ? 8u : 0u) | (last ? 16u : 0u));
        vw.push_back(pl);
        vw.push_back(cs);  // the last move strictly before this verb
        const uint32_t np = vs[v] == curve::Verb::Move || vs[v] == curve::Verb::Line ? 1u
                            : vs[v] == curve::Verb::Quad                             ? 2u
                            : vs[v] == curve::Verb::Cubic                            ? 3u
                                                                                     : 0u;
        if (vs[v] == curve::Verb::Move) cs = pl;
        pl += np;
      }
    }
    paths = put(pw);
    verbs = put(vw);
    points = put(pt);
  }

  static constexpr uint64_t stride(int r) {
    return r == R_DRAWX ? G2_DX_WORDS : r == R_PT ? G2_PT_WORDS : r == R_SEGT ? G2_SEG_WORDS : r == R_ENT ? G2_ENT_WORDS
           : r == R_KEYS ? 4 : r == R_KCI ? 5 : 1;
  }

  // capacities for the frame; a growth re-lays WORK out (zero-filled before the next frame)
  void fit(uint32_t nd, uint32_t tiles) {
    bool grow = false;
    auto need = [&](int r, uint64_t n) {
      if (n > cap[r]) {
        cap[r] = std::max<uint64_t>(n, cap[r] + cap[r] / 2);
        grow = true;
      }
    };
    need(R_DRAWX, std::max<uint32_t>(nd, 1));
    need(R_TCNT, tiles);
    need(R_TOFF, uint64_t(tiles) + 1);
    need(R_KEYS, tiles);
    need(R_KCI, 2 * uint64_t(tiles));
    if (opt.tile_list) need(R_TLIST, tiles);
    if (!work || grow) relayout();
  }
  void relayout() {
    uint64_t o = 0;
    for (int r = 0; r < R_COUNT; ++r) {
      off[r] = o;
      o += cap[r] * stride(r);
      o = (o + 63) / 64 * 64;
    }
    const uint64_t bytes = std::max<uint64_t>(o, 64) * 4;
    if (!work || work->size < bytes) {
      if (work) {
        dev.idle();
        dev.destroy(work);
      }
      work = dev.create(bytes * 5 / 4, gpu::Mem::Device);
    }
    dirty = true;
  }

  GpuFrame set_frame(const t0::DisplayList& dl, const std::array<float, 4>& bg) {
    const double t0ms = now_ms();
    GpuFrame f;
    f.slot = next_slot;
    next_slot = (next_slot + 1) % uint32_t(slots.size());
    Slot& s = slots[f.slot];
    const int W = dl.width, H = dl.height;
    if (W <= 0 || H <= 0) throw std::invalid_argument("g2: empty frame");
    const int WA = (W + 63) / 64 * 64, HA = (H + 3) / 4 * 4;
    const float b = std::min(1024.f, float(kGridLimit - 1) - float(std::max(WA, HA)));  // model.cpp's band
    if (!(b >= 4.f)) throw std::invalid_argument("g2: frame too large for the grid");
    const int TX = (W + 15) / 16, TY = (H + 15) / 16;
    f.width = W;
    f.height = H;
    s.W = W;
    s.H = H;
    s.tiles = uint32_t(TX) * uint32_t(TY);
    // the visible draws in paint order
    const curve::Path* base = path_list->data();
    rec.clear();
    uint32_t nd = 0;
    std::vector<uint32_t> vis_dl, dl_vis(dl.draws.size(), 0xFFFFFFFFu);
    // the geometry key (the composite-only entry's guard; computed only with keep, since nothing else reads it): the
    // grid, the draw count, and per draw at its position its shows bit, path, transform and rule (paint is not in
    // it). Two 64-bit sums of per-draw mixes tagged with the position: independent across draws, so the host pays
    // a few ns a draw (a serial chain of 4 x 9 murmur steps a draw cost 1.7 ms at 60,000 draws)
    uint64_t ga = 0, gb = 0;
    for (size_t di = 0; di < dl.draws.size(); ++di) {
      const t0::Draw& d = dl.draws[di];
      const auto& c = d.color;
      const bool shows = !(c[3] == 0.f || d.path->empty());
      if (opt.keep) {
        const uint64_t w0 = uint64_t(uint32_t(d.path - base)) | (shows ? 1ull << 32 : 0) |
                            (d.rule == t0::FillRule::EvenOdd ? 1ull << 33 : 0);
        const uint64_t w1 = uint64_t(fbits(d.transform.a)) | uint64_t(fbits(d.transform.b)) << 32;
        const uint64_t w2 = uint64_t(fbits(d.transform.c)) | uint64_t(fbits(d.transform.d)) << 32;
        const uint64_t w3 = uint64_t(fbits(d.transform.e)) | uint64_t(fbits(d.transform.f)) << 32;
        const uint64_t p = uint64_t(di) + 1;
        uint64_t x = mix64(w0 ^ (p * 0x9E3779B97F4A7C15ull));
        x = mix64(mix64(mix64(x ^ w1) ^ w2) ^ w3);
        uint64_t y = mix64(w0 ^ (p * 0xD6E8FEB86659FD93ull) ^ 0xA0761D6478BD642Full);
        y = mix64(mix64(mix64(y ^ w3) ^ w1) ^ w2);
        ga += x;
        gb += y;
      }
      if (!shows) continue;
      vis_dl.push_back(uint32_t(di));
      dl_vis[di] = nd;
      const ptrdiff_t pid = d.path - base;
      if (pid < 0 || size_t(pid) >= path_list->size()) throw std::invalid_argument("g2: a draw's path is not resident");
      rec.resize(rec.size() + G2_DRAW_WORDS);
      uint32_t* r = rec.data() + size_t(nd) * G2_DRAW_WORDS;
      r[0] = uint32_t(pid);
      const float m[6] = {d.transform.a, d.transform.b, d.transform.c, d.transform.d, d.transform.e, d.transform.f};
      for (int k = 0; k < 6; ++k) r[1 + k] = fbits(opt.denorm_rules ? flush_denormal(m[k]) : m[k]);  // rule 1
      float col[4];
      for (int k = 0; k < 4; ++k) col[k] = c[size_t(k)] == 0.f ? 0.f : c[size_t(k)];
      for (int k = 0; k < 4; ++k) r[7 + k] = fbits(col[k]);
      r[11] = (d.rule == t0::FillRule::EvenOdd ? 1u : 0u) | (col[3] == 1.f ? 2u : 0u);
      for (int k = 0; k < 4; ++k) r[12 + k] = t0::to_fixed(col[k]);
      ++nd;
    }
    f.draws = nd;
    rec.insert(rec.end(), vis_dl.begin(), vis_dl.end());  // DRAWS' tail: visible -> display list, and back
    rec.insert(rec.end(), dl_vis.begin(), dl_vis.end());
    fit(nd, s.tiles);
    if (!s.draws || s.draws->size < std::max<size_t>(rec.size(), 16) * 4) {
      if (s.draws) dev.destroy(s.draws);
      s.draws = dev.create(std::max<size_t>(rec.size(), 16) * 4 * 3 / 2, gpu::Mem::Upload);
    }
    if (!rec.empty()) std::memcpy(s.draws->map, rec.data(), rec.size() * 4);
    // constants
    uint32_t cw[C_WORDS] = {};
    cw[C_W] = uint32_t(W);
    cw[C_H] = uint32_t(H);
    cw[C_WA] = uint32_t(WA);
    cw[C_HA] = uint32_t(HA);
    cw[C_TX] = uint32_t(TX);
    cw[C_TY] = uint32_t(TY);
    cw[C_ND] = nd;
    cw[C_NDL] = uint32_t(dl.draws.size());
    if (opt.keep) {
      const uint64_t seed = (uint64_t(G2_GRID_BITS) << 48) ^ uint64_t(dl.draws.size());
      const uint64_t ka = mix64(ga ^ mix64(seed ^ 0x8BB84B93962EACC9ull)), kb = mix64(gb ^ mix64(seed));
      cw[C_GKEY] = uint32_t(ka);
      cw[C_GKEY + 1] = uint32_t(ka >> 32);
      cw[C_GKEY + 2] = uint32_t(kb);
      cw[C_GKEY + 3] = uint32_t(kb >> 32);
    }
    cw[C_TOL] = fbits(t0::kFlattenTolerance);
    cw[C_FLAGS] = (opt.bs ? F_BS : 0u) | (opt.reuse ? F_KEYS : 0u) | (opt.keep ? F_KEEP : 0u) |
                  (opt.denorm_rules ? 0u : F_NODENORM) | (opt.tile_list ? F_TLIST : 0u);
    s.wbank = ref_bank < 2 ? 1u - ref_bank : 0u;
    cw[C_KBANK] = s.wbank | ((ref_uploaded ? 3u : ref_bank) << 1) | (opt.oracle ? 8u : 0u);
    cw[C_FZERO] = fbits(0.f);
    cw[C_KNOB] = opt.knob;
    cw[C_DEBUG] = opt.debug_x >= 0 && opt.debug_x < W && opt.debug_y >= 0 && opt.debug_y < H
                      ? uint32_t(opt.debug_y) * uint32_t(W) + uint32_t(opt.debug_x) + 1u
                      : 0u;
    const float bo[4] = {-b, -b, float(WA) + b, float(HA) + b};
    const float bi[4] = {-1.f, -1.f, float(WA + 1), float(HA + 1)};
    for (int k = 0; k < 4; ++k) {
      cw[C_BANDO + k] = fbits(bo[k]);
      cw[C_BANDI + k] = fbits(bi[k]);
      cw[C_BG + k] = fbits(bg[size_t(k)]);
    }
    cw[C_BGPIX] = uint32_t(judge::q(bg[0])) | uint32_t(judge::q(bg[1])) << 8 | uint32_t(judge::q(bg[2])) << 16 |
                  uint32_t(judge::q(bg[3])) << 24;
    {  // the frame header's hash: size, background, output form, tolerance (the pattern is fixed)
      const uint32_t in[8] = {uint32_t(W), uint32_t(H), cw[C_BG], cw[C_BG + 1], cw[C_BG + 2], cw[C_BG + 3], cw[C_FLAGS], cw[C_TOL]};
      for (uint32_t l = 0; l < 4; ++l) {
        uint32_t h = hash_lane(l, 0xFFFFFFFFu);
        for (uint32_t w : in) h = hash_step(h, w);
        cw[C_HDR + l] = hash_final(h);
      }
    }
    const t0::SamplePattern& pat = t0::standard_pattern();
    for (int j = 0; j < 4; ++j) cw[C_POS + j] = uint32_t(pat.bits[size_t(j)]);
    for (int k = 0; k < 64; ++k) {
      cw[C_SXQ + k] = uint32_t(int32_t(std::floor(double(pat.x[size_t(k)]) * double(G2_GRID))));
      cw[C_SYQ + k] = uint32_t(int32_t(std::floor(double(pat.y[size_t(k)]) * double(G2_GRID))));
    }
    for (uint32_t l = 0; l < 4; ++l) {  // the coverage key's header: grid, size, tolerance, pattern (no background, no
                                        // form); the grid by name, so two grids' keys differ by construction
      uint32_t h = hash_lane(l, 0xFFFFFFFEu);
      for (uint32_t w : {uint32_t(G2_GRID_BITS), uint32_t(W), uint32_t(H), cw[C_TOL]}) h = hash_step(h, w);
      for (int k = 0; k < 64; ++k) h = hash_step(h, cw[C_SXQ + k]);
      for (int k = 0; k < 64; ++k) h = hash_step(h, cw[C_SYQ + k]);
      for (int j = 0; j < 4; ++j) h = hash_step(h, cw[C_POS + j]);
      cw[C_CHDR + l] = hash_final(h);
    }
    for (int r = 0; r < R_COUNT; ++r) {
      cw[C_REG + 2 * r] = uint32_t(off[r]);
      cw[C_REG + 2 * r + 1] = uint32_t(cap[r]);
    }
    std::memcpy(s.consts->map, cw, sizeof cw);
    // outputs
    const uint64_t px = uint64_t(W) * uint64_t(H);
    if (px > out_pixels) {
      if (out) {
        dev.idle();
        dev.destroy(out);
        if (bs) dev.destroy(bs);
      }
      out_pixels = px;
      keys_valid = false;
      out = dev.create(px * 4, gpu::Mem::Device);
      bs = dev.create(opt.bs ? px * 8 : 16, gpu::Mem::Device);
    }
    if (opt.capture) {
      const uint64_t need = px * 4 + (opt.bs ? px * 8 : 0);
      if (!s.out_rb || s.out_rb->size < need) {
        if (s.out_rb) dev.destroy(s.out_rb);
        s.out_rb = dev.create(need, gpu::Mem::Readback);
      }
      const uint64_t kneed = opt.keep ? (cap[R_KC] + uint64_t(s.tiles) * 5) * 4 : 0;
      if (opt.keep && (!s.kc_rb || s.kc_rb->size < kneed)) {
        if (s.kc_rb) dev.destroy(s.kc_rb);
        s.kc_rb = dev.create(kneed, gpu::Mem::Readback);
      }
    }
    f.upload_bytes = rec.size() * 4 + sizeof cw;
    f.pack_ms = now_ms() - t0ms;
    return f;
  }

  void record(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps) {
    Slot& s = slots[f.slot];
    dev.bind(G2_B_CONST, s.consts);
    dev.bind(G2_B_DRAWS, s.draws);
    dev.bind(G2_B_PATHS, paths);
    dev.bind(G2_B_VERBS, verbs);
    dev.bind(G2_B_POINTS, points);
    dev.bind(G2_B_WORK, work);
    dev.bind(G2_B_OUT, out);
    dev.bind(G2_B_BS, bs);
    dev.bind(G2_B_CTR, ctr);
    e->rebind();
    auto stamp = [&](const char* name) {
      if (stamps) stamps->push_back({name, e->timestamp()});
    };
    // reuse needs the previous recorded frame's OUT and keys: same size and form, nothing since that moved them
    const bool reuse = opt.reuse && keys_valid && !dirty && s.W == last_w && s.H == last_h;
    static_cast<uint32_t*>(s.consts->map)[C_REUSE] = reuse ? 1u : 0u;
    keys_valid = true;
    last_w = s.W;
    last_h = s.H;
    if (dirty) {  // a new layout, or a failed frame: the regions that must start at zero
      e->fill(work, 0, work->size, 0);
      e->barrier();
      dirty = false;
    }
    stamp("begin");
    if (f.draws > 0) {
      e->dispatch(k_draws, (f.draws + 63) / 64);
      e->barrier();
    }
    stamp("draws");
    e->dispatch(k_prep, 1);
    e->barrier();
    stamp("prep");
    e->dispatch_indirect(k_count, ctr, (K_ARGS + 4 * A_P2) * 4);
    e->barrier();
    stamp("count");
    e->dispatch_indirect(k_rows, ctr, (K_ARGS + 4 * A_P3) * 4);
    e->barrier();
    stamp("rows");
    e->dispatch(k_scan, 1);
    e->barrier();
    stamp("scan");
    e->dispatch_indirect(k_place, ctr, (K_ARGS + 4 * A_P5) * 4);
    e->barrier();
    stamp("place");
    if (k_fine_e) {  // the empty tiles, and the listed ones (disjoint tiles: no barrier between)
      e->dispatch(k_fine_e, s.tiles);
      e->dispatch_indirect(k_fine, ctr, (K_ARGS + 4 * A_P6) * 4);
    } else {
      e->dispatch(k_fine, s.tiles);
    }
    e->barrier();
    stamp("fine");
    if (k_probe_bar) {
      e->dispatch(k_probe_bar, s.tiles);
      e->barrier();
      stamp("probe_bar");
    }
    e->copy(ctr, 0, s.ctr_rb, 0, CTR_WORDS * 4);
    if (opt.capture) {
      const uint64_t px = uint64_t(s.W) * uint64_t(s.H);
      e->copy(out, 0, s.out_rb, 0, px * 4);
      if (opt.bs) e->copy(bs, 0, s.out_rb, px * 4, px * 8);
      if (opt.keep) {
        e->copy(work, off[R_KC] * 4, s.kc_rb, 0, cap[R_KC] * 4);
        e->copy(work, (off[R_KCI] + uint64_t(s.wbank) * (cap[R_KCI] / 2) * 5) * 4, s.kc_rb, cap[R_KC] * 4,
                uint64_t(s.tiles) * 20);
      }
    }
    e->barrier();  // a frame recorded after this one rewrites the counters and the outputs these copies read
  }

  // the composite-only entry: this frame's pixels from the kept coverage R_KC holds (no front passes)
  void record_compose(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps) {
    if (!opt.keep) throw std::logic_error("g2: the composite-only entry needs GpuOptions::keep");
    if (dirty) throw std::runtime_error("g2: no kept coverage (the work buffer was re-laid out or a frame failed)");
    Slot& s = slots[f.slot];
    dev.bind(G2_B_CONST, s.consts);
    dev.bind(G2_B_DRAWS, s.draws);
    dev.bind(G2_B_PATHS, paths);
    dev.bind(G2_B_VERBS, verbs);
    dev.bind(G2_B_POINTS, points);
    dev.bind(G2_B_WORK, work);
    dev.bind(G2_B_OUT, out);
    dev.bind(G2_B_BS, bs);
    dev.bind(G2_B_CTR, ctr);
    e->rebind();
    keys_valid = false;  // OUT no longer holds what R_KEYS describes
    static_cast<uint32_t*>(s.consts->map)[C_KBANK] = (ref_bank < 2 ? ref_bank : 0u) << 1;  // read R, or bank 0
    e->fill(ctr, 0, CTR_WORDS * 4, 0);
    e->barrier();
    if (stamps) stamps->push_back({"begin", e->timestamp()});
    if (!(k_compose_c && (opt.knob & 0x20000u))) e->dispatch(k_compose, s.tiles);  // probe 0x20000: no simple kernel
    if (k_compose_c && (opt.knob & 0x80000u)) e->barrier();  // probe 0x80000: the two kernels apart
    if (k_compose_c && !(opt.knob & 0x10000u)) e->dispatch(k_compose_c, s.tiles);  // disjoint pixels: no barrier between
    e->barrier();
    if (stamps) stamps->push_back({"compose", e->timestamp()});
    e->copy(ctr, 0, s.ctr_rb, 0, CTR_WORDS * 4);
    if (opt.capture) {
      const uint64_t px = uint64_t(s.W) * uint64_t(s.H);
      e->copy(out, 0, s.out_rb, 0, px * 4);
      if (opt.bs) e->copy(bs, 0, s.out_rb, px * 4, px * 8);
    }
    e->barrier();
  }

  // the mixed row: f's slot's staging laid out as [bank header, 8 words][records: `words`, kc[0] the pad][index: 5
  // words a tile]; the records go to the bank not pinned, at its word G2_KC_HDR - 1 on (the pad on the header's last
  // word, which is free), so an offset i of the writer's array is the bank word base + i
  Gpu::MappedRecords map_records(const GpuFrame& f, size_t words) {
    if (!opt.keep) throw std::logic_error("g2: map_records needs GpuOptions::keep");
    Slot& s = slots[f.slot];
    const uint64_t bank = cap[R_KC] / 2;
    if (words < 1 || words + G2_KC_HDR > bank)
      throw std::length_error("g2: the records exceed a kept-coverage bank (GpuOptions::keep_mb)");
    const uint32_t u = ref_bank < 2 ? 1u - ref_bank : 0u;  // the bank not pinned
    const uint64_t need = (8 + uint64_t(words) + uint64_t(s.tiles) * 5) * 4;
    if (!s.up || s.up->size < need) {
      if (s.up) dev.destroy(s.up);
      s.up = dev.create(need, gpu::Mem::Upload);
    }
    s.up_bank = u;
    s.up_words = words;
    s.up_ref = ref_bank;
    return {static_cast<uint32_t*>(s.up->map) + 8, uint32_t(uint64_t(u) * bank + G2_KC_HDR - 1), G2_GRID_BITS};
  }
  void upload_mapped(gpu::Encoder* e, const GpuFrame& f, size_t words, const std::vector<uint32_t>& kc_off,
                     int grid_bits) {
    Slot& s = slots[f.slot];
    if (grid_bits != G2_GRID_BITS) {
      s.up_bank = 3;
      throw std::invalid_argument("g2: upload: the records are of another snap grid than the kernels'");
    }
    if (s.up_bank > 1 || s.up_words != words || s.up_ref != ref_bank)
      throw std::logic_error("g2: upload_mapped without its map_records (or the reference changed between them)");
    if (kc_off.size() != s.tiles) throw std::invalid_argument("g2: upload: kc_off is not the frame's tile count");
    const uint64_t bank = cap[R_KC] / 2;
    const uint32_t u = s.up_bank, base = uint32_t(uint64_t(u) * bank + G2_KC_HDR - 1);
    s.up_bank = 3;
    uint32_t* hdr = static_cast<uint32_t*>(s.up->map);
    const uint32_t* cw = static_cast<const uint32_t*>(s.consts->map);  // f's constants (set_frame)
    for (uint32_t k = 0; k < 4; ++k) hdr[k] = cw[C_GKEY + k];
    hdr[4] = cw[C_NDL];
    hdr[5] = G2_KC_MAGIC;
    hdr[6] = 0;
    hdr[7] = 0;
    uint32_t* idx = hdr + 8 + words;
    for (uint32_t t = 0; t < s.tiles; ++t) {
      const uint32_t r = kc_off[t];
      if (r != 0 && (r <= base || uint64_t(r) >= uint64_t(base) + words))
        throw std::invalid_argument("g2: upload: a tile's offset is outside the mapped records");
      uint32_t* w = idx + uint64_t(t) * 5;
      w[0] = r;
      w[1] = w[2] = w[3] = w[4] = 0;  // no coverage keys: the bank serves the composite-only entry alone
    }
    // the header and records into bank u, the offsets into its index; then the composite-only entry reads bank u
    if (dirty) {  // a new layout: the regions that must start at zero (record() would do it first)
      e->fill(work, 0, work->size, 0);
      e->barrier();
      dirty = false;
    }
    const uint64_t b0 = (off[R_KC] + uint64_t(u) * bank) * 4, rec_bytes = uint64_t(words) * 4;
    e->barrier();  // earlier frames' reads of bank u (and of its index) are done
    e->copy(s.up, 0, work, b0, 8 * 4);
    if (words > 1) e->copy(s.up, 8 * 4 + 4, work, b0 + uint64_t(G2_KC_HDR) * 4, rec_bytes - 4);
    e->copy(s.up, 8 * 4 + rec_bytes, work, (off[R_KCI] + uint64_t(u) * (cap[R_KCI] / 2) * 5) * 4,
            uint64_t(s.tiles) * 20);
    e->barrier();
    ref_bank = u;
    ref_uploaded = true;
  }
  // the model's form (offsets into kc): parsed, copied and relocated into the mapped staging
  void upload_records(gpu::Encoder* e, const GpuFrame& f, const std::vector<uint32_t>& kc,
                      const std::vector<uint32_t>& kc_off) {
    Slot& s = slots[f.slot];
    if (kc_off.size() != s.tiles) throw std::invalid_argument("g2: upload_records: kc_off is not the frame's tile count");
    const Gpu::MappedRecords mr = map_records(f, std::max<size_t>(kc.size(), 1));
    uint32_t* rec = mr.words;
    const uint32_t base = mr.base;
    if (!kc.empty()) std::memcpy(rec, kc.data(), kc.size() * 4);
    const uint64_t n_kc = kc.size();
    auto bad = [&](const char* what) {
      s.up_bank = 3;
      throw std::invalid_argument(std::string("g2: upload_records: ") + what);
    };
    std::vector<uint32_t> off(s.tiles, 0);
    for (uint32_t t = 0; t < s.tiles; ++t) {
      const uint32_t r = kc_off[t];
      if (r == 0) continue;
      if (r >= n_kc) bad("a tile's offset is beyond the records");
      const uint32_t h = kc[r], n = h & 0xFFFFu;
      const uint64_t e0 = uint64_t(r) + 1 + (((h >> 16) & 1u) ? 8u : 0u);
      if (n == 0 || e0 + n > n_kc) bad("a record's header");
      uint32_t ne = 0;
      for (uint32_t j = 0; j < n; ++j) ne += kc[e0 + j] >> 31;
      if (e0 + n + 8ull * ne > n_kc) bad("a record's chunk table");
      for (uint64_t c = e0 + n; c < e0 + n + 8ull * ne; ++c) {  // chunk offsets: into the bank's words
        if (kc[c] == 0) continue;
        if (uint64_t(kc[c]) + 2 > n_kc) bad("a chunk offset is beyond the records");
        rec[c] = kc[c] + base;
      }
      off[t] = r + base;
    }
    upload_mapped(e, f, std::max<size_t>(kc.size(), 1), off, kGridBits);
  }

  bool finish(const GpuFrame& f, GpuCounts& c) {
    const uint32_t* k = static_cast<const uint32_t*>(slots[f.slot].ctr_rb->map);
    c.error = k[K_ERROR];
    c.verbs = k[K_NVERBS];
    c.path_tiles = k[K_NPT];
    c.rows = k[K_NROWS];
    c.seg_slots = k[K_NSEG];
    c.entries = k[K_NENT];
    c.culled = k[K_STAT + S_CULLED];
    c.complex = k[K_STAT + S_COMPLEX];
    c.max_entries = k[K_STAT + S_MAXENT];
    c.frag_overflows = k[K_STAT + S_OVERFLOWS];
    c.kept_tiles = k[K_STAT + S_KEPT];
    c.kc_fail = k[K_STAT + S_KCFAIL];
    c.kref = k[K_STAT + S_KREF];
    c.oracle_bad = k[K_STAT + S_ORACLE];
    c.kc_words = 0;
    for (uint32_t q = 0; q < G2_KC_PARTS; ++q) c.kc_words += k[K_KC + q];
    std::memcpy(c.debug, k + K_DBG, sizeof c.debug);
    c.stale = (c.error & E_STALE) != 0;
    if ((c.error & ~E_STALE) != 0) {
      dirty = true;
      keys_valid = false;  // a frame that failed may have left OUT and the keys apart
    }
    if ((c.error & E_OVERFLOW) == 0) return false;
    for (int r : {R_PT, R_SEGT, R_ENT})
      if (k[K_NEED + r] > cap[r]) cap[r] = uint64_t(k[K_NEED + r]) * 5 / 4 + 1024;
    relayout();
    return true;
  }

  void read(const GpuFrame& f, std::vector<uint8_t>& rgba8, std::vector<uint16_t>* bsv) {
    const Slot& s = slots[f.slot];
    if (!s.out_rb) throw std::logic_error("g2: read() needs GpuOptions::capture");
    const uint64_t px = uint64_t(s.W) * uint64_t(s.H);
    rgba8.resize(px * 4);
    std::memcpy(rgba8.data(), s.out_rb->map, px * 4);
    if (bsv) {
      bsv->resize(opt.bs ? px * 4 : 0);
      if (opt.bs) std::memcpy(bsv->data(), static_cast<const uint8_t*>(s.out_rb->map) + px * 4, px * 8);
    }
  }
  void read_kept(const GpuFrame& f, std::vector<uint32_t>& kc, std::vector<uint32_t>& kci) {
    const Slot& s = slots[f.slot];
    if (!s.kc_rb) throw std::logic_error("g2: read_kept() needs GpuOptions::keep and capture");
    const uint32_t* m = static_cast<const uint32_t*>(s.kc_rb->map);
    kc.assign(m, m + cap[R_KC]);
    kci.assign(m + cap[R_KC], m + cap[R_KC] + uint64_t(s.tiles) * 5);
  }
};

Gpu::Gpu(gpu::Device& dev, const std::vector<curve::Path>& paths, const GpuOptions& o)
    : impl_(std::make_unique<Impl>(dev, paths, o)) {}
Gpu::~Gpu() = default;
GpuFrame Gpu::set_frame(const t0::DisplayList& dl, const std::array<float, 4>& bg) { return impl_->set_frame(dl, bg); }
void Gpu::record(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps) {
  impl_->record(e, f, stamps);
}
bool Gpu::finish(const GpuFrame& f, GpuCounts& c) { return impl_->finish(f, c); }
void Gpu::read(const GpuFrame& f, std::vector<uint8_t>& rgba8, std::vector<uint16_t>* bs) { impl_->read(f, rgba8, bs); }
void Gpu::pin_reference(const GpuFrame& f) {
  impl_->ref_bank = impl_->slots[f.slot].wbank;
  impl_->ref_uploaded = false;
}
void Gpu::clear_reference() {
  impl_->ref_bank = 3;
  impl_->ref_uploaded = false;
}
void Gpu::upload_records(gpu::Encoder* e, const GpuFrame& f, const std::vector<uint32_t>& kc,
                         const std::vector<uint32_t>& kc_off) {
  impl_->upload_records(e, f, kc, kc_off);
}
Gpu::MappedRecords Gpu::map_records(const GpuFrame& f, size_t words) { return impl_->map_records(f, words); }
void Gpu::upload_mapped(gpu::Encoder* e, const GpuFrame& f, size_t words, const std::vector<uint32_t>& kc_off,
                        int grid_bits) {
  impl_->upload_mapped(e, f, words, kc_off, grid_bits);
}
void Gpu::record_compose(gpu::Encoder* e, const GpuFrame& f, std::vector<std::pair<std::string, uint32_t>>* stamps) {
  impl_->record_compose(e, f, stamps);
}
void Gpu::read_kept(const GpuFrame& f, std::vector<uint32_t>& kc, std::vector<uint32_t>& kci) {
  impl_->read_kept(f, kc, kci);
}
uint32_t Gpu::slots() const { return uint32_t(impl_->slots.size()); }
uint64_t Gpu::device_bytes() const {
  uint64_t n = 0;
  for (auto* b : {impl_->paths, impl_->verbs, impl_->points, impl_->work, impl_->out, impl_->bs, impl_->ctr})
    if (b) n += b->size;
  return n;
}
std::string Gpu::error_text(uint32_t e) {
  std::string s;
  if (e & E_OVERFLOW) s += "region overflow; ";
  if (e & E_NONFINITE) s += "curve with non-finite control points; ";
  if (e & E_CURVE) s += "curve too deep or too long; ";
  if (e & E_CLIP) s += "clip did not finish; ";
  if (e & E_ENTRIES) s += "a tile with more entries than the fine pass holds; ";
  if (e & E_LANES) s += "subgroup lanes are not consecutive threads; ";
  if (e & E_BOUNDS) s += "a count or index beyond its region (a lost barrier?); ";
  if (e & E_STALE) s += "the composite-only entry refused (kept coverage not of this frame's geometry); ";
  return s;
}

}  // namespace tier0n::g2
