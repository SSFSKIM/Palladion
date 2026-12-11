#include "g1.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <stdexcept>

#include "g1_layout.h"
#include "palladion/render/tier0/pattern.h"

#define G1_MOD(name) tier0n::gpu::Module tier0n_mod_##name();
G1_MOD(g1_util)
G1_MOD(g1_flatten)
G1_MOD(g1_rows)
G1_MOD(g1_sweep)
G1_MOD(g1_assemble)
G1_MOD(g1_v1_flatten)
G1_MOD(g1_v1_rows)
G1_MOD(g1_v1_sweep)
G1_MOD(g1_v1_assemble)
G1_MOD(g1_util_fxp)
G1_MOD(g1_flatten_fxp)
G1_MOD(g1_rows_fxp)
G1_MOD(g1_sweep_fxp)
G1_MOD(g1_assemble_fxp)
G1_MOD(g1_fxp_fxp)

namespace tier0n::g1 {

const char* name(Class c) { return c == Class::Geometry ? "geometry" : c == Class::Paint ? "paint" : "none"; }

namespace {


static_assert(K_OVER + R_COUNT + 3 <= K_ARGS, "the overflow needs overlap the indirect arguments");
struct Push {
  uint32_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0;
};
constexpr uint32_t kNone = 0xffffffffu;
constexpr int kKeyHead = 8;  // geometry key header words, then per draw kKeyDraw
constexpr int kKeyDraw = 11;  // path, a..f, rule, shows, anchor

uint32_t bits(float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  return u;
}

std::string error_string(uint32_t e) {
  std::string s;
  if (e & E_OVERFLOW) s += "buffer overflow; ";
  if (e & E_PAINTS) s += "more than 65536 visible draws; ";
  if (e & E_NONFINITE) s += "curve with non-finite control points; ";
  if (e & E_CURVE) s += "curve deeper than 160 halvings or longer than 2^22 segments; ";
  if (e & 16u) s += "more than 65536 pieces in one strip row of one draw; ";
  return s;
}

}  // namespace

struct Builder::Impl {
  struct Slot {
    gpu::Buffer *draws = nullptr, *consts = nullptr, *ctr_rb = nullptr, *capture = nullptr;
    gpu::Buffer *paths = nullptr, *verbs = nullptr, *points = nullptr;  // per-frame regime
    uint32_t W = 0, H = 0, WA = 0, HA = 0, ww = 64, nrows = 0, ntw = 0, nt4 = 0, ndraws = 0;
    uint64_t nverbs = 0;  // verbs of the visible draws' paths
    const t0::SamplePattern* pat = nullptr;
    Class cls = Class::Geometry;
    uint32_t ctr[CTR_WORDS] = {};
    uint64_t cap_at[5] = {}, cap_words[5] = {};  // capture: paints, data, commands, tiles, lists
  };

  gpu::Device& dev;
  Options opt;
  gpu::Kernel *k_set_args, *k_scan_reduce, *k_scan_top, *k_scan_down, *k_scan_one, *k_prep_flags, *k_prep_items, *k_prep_paints,
      *k_fl_items, *k_fl_points, *k_fl_count, *k_fl_kept, *k_fl_begins, *k_fl_records, *k_fl_emit, *k_fl_finish,
      *k_bk_items, *k_bk_pairinit, *k_bk_span, *k_bk_count, *k_bk_pairs, *k_bk_pieces, *k_pair_sizes, *k_sw_prep,
      *k_sw_big, *k_sw_tmap, *k_sw_tile, *k_sw_spans,
      *k_rowdata, *k_data_copy, *k_lists, *k_set_div, *k_rw_span, *k_rw_count, *k_rw_rows, *k_rw_write, *k_as_span,
      *k_as_count, *k_as_tiles, *k_as_write, *k_as_finish;
  gpu::Kernel *k_fx_count = nullptr, *k_fx_conts = nullptr, *k_fx_emit = nullptr, *k_fx_items = nullptr;  // FXP
  // round one's stages, for bisecting: G1_V1=flatten,bucket,sweep,rows,assemble (any of them)
  gpu::Kernel *k_flatten_v1, *k_bucket_v1, *k_pieces_v1, *k_sweep_v1, *k_rows_v1, *k_assemble_v1;
  bool v1_flatten = false, v1_bucket = false, v1_sweep = false, v1_rows = false, v1_assemble = false;
  gpu::Buffer *paths = nullptr, *verbs = nullptr, *points = nullptr;  // resident regime
  gpu::Buffer *work = nullptr, *paints = nullptr, *data = nullptr, *tiles = nullptr, *cmds = nullptr,
              *lists = nullptr, *ctr = nullptr;
  uint64_t cap[R_COUNT] = {};  // words
  uint64_t off[R_COUNT] = {};  // words
  uint64_t ocap[3] = {};       // data words, command words, paint words
  uint64_t work_words = 0, tiles_words = 0;
  uint64_t layout_gen = 0;  // changes whenever a region moves or an output buffer is replaced
  bool layout_dirty = true;
  std::vector<Slot> slots;
  uint32_t next = 0;
  const std::vector<palladion::curve::Path>* path_list = nullptr;

  // coverage state: the geometry key (and, per-frame regime, the geometry) of the last Geometry frame set,
  // whose coverage the buffers hold or will hold once it completes
  bool cov_has = false;
  uint64_t cov_gen = 0;
  std::vector<uint32_t> key, cov_key, rec, last_rec;
  std::vector<uint32_t> gpw, gvw, gpt, cov_pw, cov_vw, cov_pt;  // per-frame regime: packed geometry
  std::vector<uint32_t> pmap, pgen;
  uint32_t gen = 0;
  uint32_t prod_ctr[CTR_WORDS] = {};

  Impl(gpu::Device& d, const Options& o) : dev(d), opt(o) {
    const bool fxp = o.rule == Rule::Fxp;
    auto u = fxp ? tier0n_mod_g1_util_fxp() : tier0n_mod_g1_util();
    k_set_args = dev.kernel(u, "set_args");
    k_scan_reduce = dev.kernel(u, "scan_reduce");
    k_scan_top = dev.kernel(u, "scan_top");
    k_scan_down = dev.kernel(u, "scan_down");
    k_scan_one = dev.kernel(u, "scan_one");
    k_prep_flags = dev.kernel(u, "prep_flags");
    k_prep_items = dev.kernel(u, "prep_items");
    k_prep_paints = dev.kernel(u, "prep_paints");
    auto fl = fxp ? tier0n_mod_g1_flatten_fxp() : tier0n_mod_g1_flatten();
    k_fl_items = dev.kernel(fl, "fl_items");
    k_fl_points = dev.kernel(fl, "fl_points");
    k_fl_count = dev.kernel(fl, "fl_count");
    k_fl_kept = dev.kernel(fl, "fl_kept");
    k_fl_begins = dev.kernel(fl, "fl_begins");
    k_fl_records = dev.kernel(fl, "fl_records");
    k_fl_emit = dev.kernel(fl, "fl_emit");
    k_fl_finish = dev.kernel(fl, "fl_finish");
    auto r = fxp ? tier0n_mod_g1_rows_fxp() : tier0n_mod_g1_rows();
    k_bk_items = dev.kernel(r, "bk_items");
    k_bk_pairinit = dev.kernel(r, "bk_pairinit");
    k_bk_span = dev.kernel(r, "bk_span");
    k_bk_count = dev.kernel(r, "bk_count");
    k_bk_pairs = dev.kernel(r, "bk_pairs");
    k_bk_pieces = dev.kernel(r, "bk_pieces");
    k_pair_sizes = dev.kernel(r, "pair_sizes");
    auto sw = fxp ? tier0n_mod_g1_sweep_fxp() : tier0n_mod_g1_sweep();
    k_sw_prep = dev.kernel(sw, "sw_prep");
    k_sw_big = dev.kernel(sw, "sw_big");
    k_sw_tmap = dev.kernel(sw, "sw_tmap");
    k_sw_tile = dev.kernel(sw, "sw_tile");
    k_sw_spans = dev.kernel(sw, "sw_spans");
    auto a = fxp ? tier0n_mod_g1_assemble_fxp() : tier0n_mod_g1_assemble();
    if (fxp) {
      auto x = tier0n_mod_g1_fxp_fxp();
      k_fx_count = dev.kernel(x, "fx_count");
      k_fx_conts = dev.kernel(x, "fx_conts");
      k_fx_emit = dev.kernel(x, "fx_emit");
      k_fx_items = dev.kernel(x, "fx_items");
    }
    k_set_div = dev.kernel(u, "set_div");
    k_rw_span = dev.kernel(a, "rw_span");
    k_rw_count = dev.kernel(a, "rw_count");
    k_rw_rows = dev.kernel(a, "rw_rows");
    k_rw_write = dev.kernel(a, "rw_write");
    k_as_span = dev.kernel(a, "as_span");
    k_as_count = dev.kernel(a, "as_count");
    k_as_tiles = dev.kernel(a, "as_tiles");
    k_as_write = dev.kernel(a, "as_write");
    k_as_finish = dev.kernel(a, "as_finish");
    k_rowdata = dev.kernel(a, "rowdata");
    k_data_copy = dev.kernel(a, "data_copy");
    k_lists = dev.kernel(a, "lists");
    // round one's stages (production's rule only)
    if (!fxp) {
      k_flatten_v1 = dev.kernel(tier0n_mod_g1_v1_flatten(), "flatten_v1");
      auto r1 = tier0n_mod_g1_v1_rows();
      k_bucket_v1 = dev.kernel(r1, "bucket_v1");
      k_pieces_v1 = dev.kernel(r1, "pieces_v1");
      k_sweep_v1 = dev.kernel(tier0n_mod_g1_v1_sweep(), "sweep_v1");
      auto a1 = tier0n_mod_g1_v1_assemble();
      k_rows_v1 = dev.kernel(a1, "rows_v1");
      k_assemble_v1 = dev.kernel(a1, "assemble_v1");
    }
    if (const char* v = fxp ? nullptr : std::getenv("G1_V1")) {
      std::string w = std::string(",") + v + ",";
      v1_flatten = w.find(",flatten,") != std::string::npos;
      v1_bucket = w.find(",bucket,") != std::string::npos;
      v1_sweep = w.find(",sweep,") != std::string::npos;
      v1_rows = w.find(",rows,") != std::string::npos;
      v1_assemble = w.find(",assemble,") != std::string::npos;
    }
    ctr = dev.create(CTR_WORDS * 4, gpu::Mem::Device);
    slots.resize(std::max(o.slots, 1u));
    for (auto& s : slots) {
      s.ctr_rb = dev.create(CTR_WORDS * 4, gpu::Mem::Readback);
      s.consts = dev.create(C_WORDS2 * 4, gpu::Mem::Upload);
    }
  }
  ~Impl() {
    try {
      dev.idle();
    } catch (...) {  // a lost device: report the error that lost it, not a terminate
    }
    for (auto* b : {paths, verbs, points, work, paints, data, tiles, cmds, lists, ctr})
      if (b) dev.destroy(b);
    for (auto& s : slots)
      for (auto* b : {s.draws, s.consts, s.ctr_rb, s.capture, s.paths, s.verbs, s.points})
        if (b) dev.destroy(b);
  }

  void upload_resident(const std::vector<palladion::curve::Path>& ps) {
    path_list = &ps;
    pmap.assign(ps.size(), 0);
    pgen.assign(ps.size(), 0);
    if (opt.regime != Regime::Resident) return;
    std::vector<uint32_t> pw, vw, pt;
    for (const auto& p : ps) pack_path(p, pw, vw, pt);
    auto put = [&](const std::vector<uint32_t>& v) {
      gpu::Buffer* staging = dev.create(std::max<size_t>(v.size(), 4) * 4, gpu::Mem::Upload);
      std::memcpy(staging->map, v.data(), v.size() * 4);
      gpu::Buffer* b = dev.create(std::max<size_t>(v.size(), 4) * 4, gpu::Mem::Device);
      gpu::Encoder* e = dev.begin();
      e->copy(staging, 0, b, 0, std::max<size_t>(v.size(), 4) * 4);
      dev.wait(dev.submit(e));
      dev.destroy(staging);
      return b;
    };
    paths = put(pw);
    verbs = put(vw);
    points = put(pt);
  }

  static void pack_path(const palladion::curve::Path& p, std::vector<uint32_t>& pw, std::vector<uint32_t>& vw,
                        std::vector<uint32_t>& pt) {
    pw.push_back(uint32_t(vw.size()));
    pw.push_back(uint32_t(p.verbs().size()));
    pw.push_back(uint32_t(pt.size() / 2));
    pw.push_back(uint32_t(p.points().size()));
    for (auto v : p.verbs()) vw.push_back(uint32_t(v));
    size_t at = pt.size();
    pt.resize(at + p.points().size() * 2);
    static_assert(sizeof(p.points()[0]) == 8);
    if (!p.points().empty()) std::memcpy(pt.data() + at, p.points().data(), p.points().size() * 8);
  }

  // a host-visible buffer of at least `bytes` (a slot's: its previous frame completed)
  void ensure_host(gpu::Buffer*& b, uint64_t bytes, gpu::Mem mem) {
    if (!b || b->size < bytes) {
      if (b) dev.destroy(b);
      b = dev.create(std::max<uint64_t>(bytes, 256) * 3 / 2, mem);
    }
  }

  void layout() {
    uint64_t o = 0;
    for (int r = 0; r < R_COUNT; ++r) {
      uint64_t was = off[r];
      off[r] = o;
      if (was != o) ++layout_gen;
      o += (cap[r] + 63) & ~uint64_t(63);
    }
    if (o > work_words || !work) {
      dev.idle();  // frames in flight read the old buffer
      if (work) dev.destroy(work);
      work_words = o + o / 4;
      work = dev.create(work_words * 4, gpu::Mem::Device);
      ++layout_gen;
    }
  }

  void ensure_out(gpu::Buffer*& b, uint64_t words) {
    if (!b || b->size < words * 4) {
      dev.idle();
      if (b) dev.destroy(b);
      b = dev.create(std::max<uint64_t>(words, 64) * 4, gpu::Mem::Device);
      ++layout_gen;
    }
  }

  void bind_all(const Slot& s) {
    bool res = opt.regime == Regime::Resident;
    dev.bind(G1_B_CONST, s.consts);
    dev.bind(G1_B_DRAWS, s.draws);
    dev.bind(G1_B_PATHS, res ? paths : s.paths);
    dev.bind(G1_B_VERBS, res ? verbs : s.verbs);
    dev.bind(G1_B_POINTS, res ? points : s.points);
    dev.bind(G1_B_WORK, work);
    dev.bind(G1_B_PAINTS, paints);
    dev.bind(G1_B_DATA, data);
    dev.bind(G1_B_TILES, tiles);
    dev.bind(G1_B_CMDS, cmds);
    dev.bind(G1_B_LISTS, lists);
    dev.bind(G1_B_CTR, ctr);
  }

  void write_consts(const Slot& s, float tolerance) {
    uint32_t* cw = static_cast<uint32_t*>(s.consts->map);
    std::memset(cw, 0, C_WORDS2 * 4);
    auto f = [&](uint32_t i, float v) { std::memcpy(&cw[i], &v, 4); };
    cw[C_W] = s.W;
    cw[C_H] = s.H;
    cw[C_WA] = s.WA;
    cw[C_HA] = s.HA;
    cw[C_WW] = s.ww;
    cw[C_NROWS] = s.nrows;
    cw[C_NTW] = s.ntw;
    cw[C_NT4] = s.nt4;
    cw[C_NDRAWS] = s.ndraws;
    cw[C_MODE] = 0;
    f(C_TOL, tolerance);
    cw[C_MAXPAINTS] = t0::kMaxPaints;
    const t0::SamplePattern* pat = s.pat;
    const bool fxp = opt.rule == Rule::Fxp;
    // FXP (strips_fxp.cpp's set_pattern): the pattern floored to the grid of 2^-8 px, the floats read back from it
    auto q = [&](float v) { return int32_t(std::floor(double(v) * 256.0)); };
    for (int k = 0; k < 64; ++k) {
      float sx = pat->x[size_t(k)], sy = pat->y[size_t(k)];
      if (fxp) {
        cw[C_SXQ + k] = uint32_t(q(sx));
        cw[C_SYQ + k] = uint32_t(q(sy));
        sx = float(double(q(sx)) / 256.0);
        sy = float(double(q(sy)) / 256.0);
      }
      f(C_SX + k, sx);
      f(C_SY + k, sy);
    }
    // production's set_pattern: the 3D positions sorted by their mask bit
    int idx[4] = {0, 1, 2, 3};
    std::sort(idx, idx + 4, [&](int a, int b) { return pat->bits[size_t(a)] < pat->bits[size_t(b)]; });
    for (int j = 0; j < 4; ++j) {
      size_t k = size_t(pat->bits[size_t(idx[j])]);
      cw[C_ORDER4 + j] = uint32_t(idx[j]);
      f(C_P4X + j, fxp ? float(double(q(pat->x[k])) / 256.0) : pat->x[k]);
      f(C_P4Y + j, fxp ? float(double(q(pat->y[k])) / 256.0) : pat->y[k]);
      cw[C_SXQ4 + j] = uint32_t(q(pat->x[k]));
      cw[C_SYQ4 + j] = uint32_t(q(pat->y[k]));
    }
    if (fxp) {  // the bands (strips_fxp.cpp's build): snapped coordinates stay exact floats, products small
      const float lim = float((int64_t(1) << (24 - 8)) - 1);
      const float b = std::min(1024.f, lim - float(std::max(s.WA, s.HA)));
      if (!(b >= 4.f)) throw std::invalid_argument("g1: frame too large for FXP's grid");
      f(C_BANDO, -b);
      f(C_BANDO + 1, -b);
      f(C_BANDO + 2, float(s.WA) + b);
      f(C_BANDO + 3, float(s.HA) + b);
      f(C_BANDI, -1.f);
      f(C_BANDI + 1, -1.f);
      f(C_BANDI + 2, float(s.WA + 1));
      f(C_BANDI + 3, float(s.HA + 1));
    }
    for (int r = 0; r < R_COUNT; ++r) {
      cw[C_REG + 2 * r] = uint32_t(off[r]);
      cw[C_REG + 2 * r + 1] = uint32_t(cap[r]);
    }
    for (int i = 0; i < 3; ++i) cw[C_OCAP + i] = uint32_t(ocap[i]);
  }

  void size_frame(const Slot& s) {
    uint32_t n = s.ndraws;
    auto at_least = [&](int r, uint64_t words) {
      if (words > cap[r]) {
        cap[r] = words;
        layout_dirty = true;
      }
    };
    const uint64_t nv = s.nverbs + 1;
    at_least(R_FLAGS, n + 1);
    at_least(R_ITEMS, uint64_t(n + 1) * G1_ITEM_WORDS);
    at_least(R_PCNT, n + 1);
    at_least(R_ICNT, uint64_t(n + 1) * 2);
    at_least(R_BUCKET, 3u << 17);
    at_least(R_IVB, n + 1);
    at_least(R_IB, n + 1);
    at_least(R_VP, 2 * nv);
    at_least(R_VTB, 2 * nv);
    at_least(R_VK, nv);
    at_least(R_VR, nv);
    at_least(R_CSTART, nv);
    at_least(R_BKEPT, nv);
    at_least(R_BSPAN, 2u << 14);
    at_least(R_BSZ, 1u << 14);
    at_least(R_BROW, 2u << 16);
    at_least(R_TCNT, 2u << 16);
    at_least(R_TRES, 1u << 16);
    at_least(R_RBSPAN, 2 * (uint64_t(n) / 32 + 2));
    at_least(R_RBSZ, uint64_t(n) / 32 + 2);
    at_least(R_RBROW, 1u << 16);
    at_least(R_ABSPAN, 2u << 12);
    at_least(R_ABSZ, 1u << 12);
    at_least(R_ABROW, 1u << 16);
    at_least(R_TCMD, uint64_t(s.nrows) * s.ntw + 1);
    at_least(R_TPAIR, 1u << 16);
    at_least(R_BITEM, 1u << 14);
    at_least(R_BIGLIST, 1u << 10);
    if (opt.rule == Rule::Fxp) {
      at_least(R_RAWSEG, 4u << 16);
      at_least(R_RAWCONT, 1u << 14);
      at_least(R_FXN, 1u << 16);
      at_least(R_FXCF, 1u << 14);
      at_least(R_FXCN, 1u << 14);
    }
    at_least(R_SEGS, 4u << 16);
    at_least(R_CONT, 1u << 14);
    at_least(R_PAIRS, G1_PAIR_WORDS << 16);
    at_least(R_BCNT, 2u << 16);
    at_least(R_PIECES, G1_PIECE_WORDS << 18);
    at_least(R_OWNER, uint64_t(s.nrows) * s.nt4);
    at_least(R_SCRATCH, 1u << 20);
    at_least(R_SPANS, 4u << 18);
    at_least(R_ROWCNT, s.nrows + 1);
    at_least(R_ROWPAIRS, 1u << 16);
    at_least(R_ROWCMD, s.nrows + 1);
    at_least(R_WTFLAG, uint64_t(s.nrows) * s.ntw + 1);
    at_least(R_ROWDATA, 1u << 16);
    at_least(R_DATAUB, 1u << 20);
    at_least(R_PSIZE, 3u << 16);
    uint64_t biggest = std::max<uint64_t>({cap[R_PAIRS] / G1_PAIR_WORDS * 3, cap[R_WTFLAG], uint64_t(n) * 2 + 2, 2 * nv,
                                           cap[R_BSZ]});
    at_least(R_SCANTMP, 4 * (biggest / 1024 + 4));
    ocap[0] = std::max<uint64_t>(ocap[0], 1u << 20);
    ocap[1] = std::max<uint64_t>(ocap[1], 2u << 18);
    ocap[2] = std::max<uint64_t>(ocap[2], uint64_t(n + 1) * G1_PAINT_WORDS);
    tiles_words = std::max<uint64_t>(tiles_words, uint64_t(s.nrows) * s.ntw);
  }

  void allocate() {
    if (layout_dirty) layout();
    layout_dirty = false;
    ensure_out(data, ocap[0]);
    ensure_out(cmds, ocap[1]);
    ensure_out(paints, ocap[2]);
    ensure_out(tiles, tiles_words * 4);
    ensure_out(lists, tiles_words);
  }

  void set_args(gpu::Encoder* e, uint32_t count_slot, uint32_t per, uint32_t set, uint32_t mul = 1) {
    Push p;
    p.a = count_slot;
    p.b = per;
    p.c = set;
    p.d = mul;
    e->dispatch(k_set_args, 1, 1, 1, &p, sizeof p);
  }
  void div(gpu::Encoder* e, uint32_t src, uint32_t d, uint32_t dst) {
    Push p;
    p.a = src;
    p.b = d;
    p.c = dst;
    e->dispatch(k_set_div, 1, 1, 1, &p, sizeof p);
  }
  void dispatch_args(gpu::Encoder* e, gpu::Kernel* k, uint32_t set, const Push& p) {
    e->dispatch_indirect(k, ctr, (K_ARGS + 4 * set) * 4, &p, sizeof p);
  }
  // `est`: the expected count (any value is correct; at most kScanOne takes one dispatch instead of four).
  // `per` != 0: the scan also sets argument set `set` to ceil(its first total / per) groups (set_args folded in).
  static constexpr uint64_t kScanOne = 16384;
  void scan(gpu::Encoder* e, uint32_t region, uint32_t k, uint32_t count_slot, uint32_t n, uint32_t total,
            uint64_t est = ~uint64_t(0), uint32_t per = 0, uint32_t set = 0) {
    Push p;
    p.a = region;
    p.b = k;
    p.c = count_slot;
    p.d = n;
    p.e = total;
    p.f = per;
    p.g = set;
    if ((count_slot == kNone ? n : est) <= kScanOne) {
      e->dispatch(k_scan_one, 1, 1, 1, &p, sizeof p);
    } else if (count_slot != kNone) {
      set_args(e, count_slot, 1024, 15);
      e->barrier();
      dispatch_args(e, k_scan_reduce, 15, p);
      e->barrier();
      e->dispatch(k_scan_top, 1, 1, 1, &p, sizeof p);
      e->barrier();
      dispatch_args(e, k_scan_down, 15, p);
    } else {
      uint32_t g = (n + 1023) / 1024;
      e->dispatch(k_scan_reduce, g, 1, 1, &p, sizeof p);
      e->barrier();
      e->dispatch(k_scan_top, 1, 1, 1, &p, sizeof p);
      e->barrier();
      e->dispatch(k_scan_down, g, 1, 1, &p, sizeof p);
    }
    e->barrier();
  }

  void record_build(gpu::Encoder* e, const Slot& s, const std::function<void(const char*)>& stamp) {
    auto P = [](uint32_t a) {
      Push p;
      p.a = a;
      return p;
    };
    const uint32_t ndraws = s.ndraws, nrows = s.nrows, ntw = s.ntw;
    // the last built frame's counts as estimates (none yet: unknown, so the four-dispatch scan)
    auto est = [&](uint32_t slot) -> uint64_t { return prod_ctr[K_NITEMS] ? prod_ctr[slot] : ~uint64_t(0); };
    e->fill(ctr, 0, CTR_WORDS * 4, 0);
    e->fill(work, off[R_OWNER] * 4, std::max<uint64_t>(uint64_t(nrows) * s.nt4, 1) * 4, 0);
    if (opt.rule == Rule::Fxp) e->fill(work, off[R_FXCF] * 4, std::max<uint64_t>(cap[R_FXCF], 1) * 4, 0xffffffffu);
    e->barrier();
    Push none;
    e->dispatch(k_prep_flags, (ndraws + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    scan(e, R_FLAGS, 1, kNone, ndraws, K_NITEMS);
    e->dispatch(k_prep_items, (ndraws + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    set_args(e, K_NITEMS, 64, 0);
    set_args(e, K_NITEMS, 1, 6);
    e->barrier();
    stamp("prepare");
    if (v1_flatten) {
      dispatch_args(e, k_flatten_v1, 0, P(0));
      e->barrier();
      scan(e, R_ICNT, 2, K_NITEMS, 0, K_NSEGBOUND, ndraws);
      dispatch_args(e, k_flatten_v1, 0, P(1));
      e->barrier();
    } else {
    // flatten, per verb (g1_flatten.slang)
    dispatch_args(e, k_fl_items, 0, none);
    e->barrier();
    scan(e, R_IVB, 1, K_NITEMS, 0, K_NVERBS, ndraws);
    set_args(e, K_NVERBS, 64, 4);
    e->barrier();
    dispatch_args(e, k_fl_points, 4, none);
    e->barrier();
    scan(e, R_VP, 2, K_NVERBS, 0, K_NPTS, s.nverbs);
    dispatch_args(e, k_fl_count, 4, none);
    e->barrier();
    scan(e, R_VTB, 2, K_NVERBS, 0, K_NSEGBOUND, s.nverbs);
    dispatch_args(e, k_fl_kept, 4, none);
    e->barrier();
    scan(e, R_VK, 1, K_NVERBS, 0, K_NKEPT, s.nverbs);
    dispatch_args(e, k_fl_begins, 4, none);
    e->barrier();
    dispatch_args(e, k_fl_records, 4, none);
    e->barrier();
    scan(e, R_VR, 1, K_NVERBS, 0, K_NREC, s.nverbs);
    dispatch_args(e, k_fl_emit, 4, none);
    dispatch_args(e, k_fl_finish, 6, none);
    e->barrier();
    }
    if (opt.rule == Rule::Fxp) {
      // FXP's grid on flatten's output (g1_fxp.slang): counts, places, the snapped segments, the items again
      set_args(e, K_NSEGBOUND, 64, 14);
      set_args(e, K_NCONTBOUND, 64, 16);
      e->barrier();
      dispatch_args(e, k_fx_count, 14, none);
      e->barrier();
      scan(e, R_FXN, 1, K_NSEGBOUND, 0, K_NSNAP, est(K_NSEGBOUND));
      dispatch_args(e, k_fx_conts, 16, none);
      e->barrier();
      scan(e, R_FXCN, 1, K_NCONTBOUND, 0, K_NFXCONT, est(K_NCONTBOUND));
      dispatch_args(e, k_fx_emit, 14, none);
      e->barrier();
      dispatch_args(e, k_fx_items, 6, none);
      e->barrier();
    }
    stamp("flatten");
    if (v1_bucket) {
      scan(e, R_PCNT, 1, K_NITEMS, 0, K_NPAIRS, ndraws);
      dispatch_args(e, k_bucket_v1, 0, P(0));
      e->barrier();
      scan(e, R_BCNT, 2, K_NPAIRS, 0, K_NBUCKET, est(K_NPAIRS));
      dispatch_args(e, k_bucket_v1, 0, P(1));
      e->barrier();
      set_args(e, K_NBUCKET, 64, 1);
      set_args(e, K_NPAIRS, 64, 2);
      set_args(e, K_NPAIRS, 1, 3);
      e->barrier();
      stamp("bucket");
      dispatch_args(e, k_pieces_v1, 1, none);
      e->barrier();
      dispatch_args(e, k_pair_sizes, 2, P(0));
      e->barrier();
    } else {
    // buckets and pieces, per block of 32 segments and per (block, row) record (g1_rows.slang)
    scan(e, R_PCNT, 1, K_NITEMS, 0, K_NPAIRS, ndraws, 64, 2);
    dispatch_args(e, k_bk_items, 0, none);
    e->barrier();
    scan(e, R_IB, 1, K_NITEMS, 0, K_NBLOCKS, ndraws, 2, 5);
    set_args(e, K_NPAIRS, 1, 3);
    dispatch_args(e, k_bk_span, 5, none);
    dispatch_args(e, k_bk_pairinit, 2, none);
    e->barrier();
    scan(e, R_BSZ, 1, K_NBLOCKS, 0, K_NBSPAN, est(K_NBLOCKS), 2, 10);
    dispatch_args(e, k_bk_count, 10, none);
    e->barrier();
    dispatch_args(e, k_bk_pairs, 2, none);
    e->barrier();
    scan(e, R_BCNT, 2, K_NPAIRS, 0, K_NBUCKET, est(K_NPAIRS));
    stamp("bucket");
    dispatch_args(e, k_bk_pieces, 10, none);
    e->barrier();
    dispatch_args(e, k_pair_sizes, 2, P(1));
    e->barrier();
    }
    scan(e, R_PSIZE, 3, K_NPAIRS, 0, K_NDATA_UB, est(K_NPAIRS));
    stamp("pieces");
    // the sweep: per pair, per tile, per pair (g1_sweep.slang)
    if (v1_sweep) {
      dispatch_args(e, k_sweep_v1, 3, none);
    } else {
      dispatch_args(e, k_sw_prep, 3, none);
      e->barrier();
      dispatch_args(e, k_sw_big, A_BIG, none);
      e->barrier();
      scan(e, R_TCNT, 2, K_NPAIRS, 0, K_NCHUNKS, est(K_NPAIRS), 2, 7);
      stamp("sw_prep");
      dispatch_args(e, k_sw_tmap, 3, none);
      e->barrier();
      dispatch_args(e, k_sw_tile, 7, none);
      e->barrier();
      stamp("sw_tile");
      dispatch_args(e, k_sw_spans, 3, none);
    }
    div(e, K_NITEMS, 32, K_NIBLK);
    e->barrier();
    stamp("sweep");
    // each row's pairs in item order, by blocks of 32 items (g1_assemble.slang)
    if (v1_rows) {
      e->dispatch(k_rows_v1, nrows, 1, 1, &none, sizeof none);
      e->barrier();
      scan(e, R_ROWCNT, 1, kNone, nrows, K_NROWPAIRS);
      {
        Push p1 = P(1);
        e->dispatch(k_rows_v1, nrows, 1, 1, &p1, sizeof p1);
      }
      e->barrier();
    } else {
    set_args(e, K_NIBLK, 2, 8);
    e->barrier();
    dispatch_args(e, k_rw_span, 8, none);
    e->barrier();
    scan(e, R_RBSZ, 1, K_NIBLK, 0, K_NRBROW, ndraws / 32 + 1, 2, 11);
    dispatch_args(e, k_rw_count, 11, none);
    e->barrier();
    e->dispatch(k_rw_rows, (nrows * 32 + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    scan(e, R_ROWCNT, 1, kNone, nrows, K_NROWPAIRS);
    dispatch_args(e, k_rw_write, 11, none);
    e->barrier();
    }
    stamp("rows");
    dispatch_args(e, k_rowdata, 2, none);
    e->barrier();
    scan(e, R_ROWDATA, 1, K_NPAIRS, 0, K_NDATA, est(K_NPAIRS));
    // round two's sweep and round one's leave each pair's data contiguous; round three's leaves it in tile slots
    dispatch_args(e, k_data_copy, 3, P(v1_sweep ? 0 : 1));
    div(e, K_NPAIRS, 32, K_NABLK);
    e->barrier();
    stamp("data");
    // commands per wide tile, by blocks of 32 row-major pairs
    if (v1_assemble) {
      e->dispatch(k_assemble_v1, nrows, 1, 1, &none, sizeof none);
      e->barrier();
      scan(e, R_ROWCMD, 1, kNone, nrows, K_NCMDS);
      {
        Push p1 = P(1);
        e->dispatch(k_assemble_v1, nrows, 1, 1, &p1, sizeof p1);
      }
      e->barrier();
    } else {
    set_args(e, K_NABLK, 2, 9);
    e->barrier();
    dispatch_args(e, k_as_span, 9, none);
    e->barrier();
    scan(e, R_ABSZ, 1, K_NABLK, 0, K_NABROW, est(K_NPAIRS) / 32 + 1, 2, 12);
    dispatch_args(e, k_as_count, 12, none);
    e->barrier();
    e->dispatch(k_as_tiles, (nrows * ntw * 32 + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    scan(e, R_TCMD, 1, kNone, nrows * ntw, K_NCMDS);
    dispatch_args(e, k_as_write, 12, none);
    e->dispatch(k_as_finish, (nrows * ntw + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    }
    scan(e, R_WTFLAG, 1, kNone, nrows * ntw, K_NCOMPLEX);
    e->dispatch(k_lists, (nrows * ntw + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    stamp("assemble");
  }

  void record(gpu::Encoder* e, const Frame& f, std::vector<std::pair<std::string, uint32_t>>* st) {
    Slot& s = slots[f.slot];
    auto stamp = [&](const char* name) {
      if (st) st->push_back({name, e->timestamp()});
    };
    bind_all(s);
    e->rebind();
    e->barrier();  // after every earlier frame
    stamp("start");
    if (f.cls == Class::Geometry) {
      record_build(e, s, stamp);
      e->copy(ctr, 0, s.ctr_rb, 0, CTR_WORDS * 4);
      e->barrier();
    } else if (f.cls == Class::Paint) {
      Push none;
      e->dispatch(k_prep_paints, (s.ndraws + 63) / 64, 1, 1, &none, sizeof none);
      e->barrier();
      stamp("paints");
    }
    if (opt.capture) {
      gpu::Buffer* outs[5] = {paints, data, cmds, tiles, lists};
      uint64_t words[5] = {ocap[2], ocap[0], ocap[1], uint64_t(s.nrows) * s.ntw * 4, uint64_t(s.nrows) * s.ntw};
      uint64_t total = 0;
      for (int i = 0; i < 5; ++i) total += words[i];
      ensure_host(s.capture, total * 4, gpu::Mem::Readback);
      uint64_t at = 0;
      for (int i = 0; i < 5; ++i) {
        s.cap_at[i] = at;
        s.cap_words[i] = words[i];
        if (words[i]) e->copy(outs[i], 0, s.capture, at * 4, words[i] * 4);
        at += words[i];
      }
      e->barrier();
    }
  }

  Frame set_frame(const t0::DisplayList& dl, const t0::Config& cfg, const float* anchors) {
    if (cfg.mode != t0::Mode::Hybrid64) throw std::invalid_argument("g1 builds hybrid64 only");
    if (dl.width <= 0 || dl.height <= 0 || dl.width > (1 << 16) || dl.height > (1 << 16))
      throw std::invalid_argument("display list size out of range");
    if (cfg.wide_w != 8 && cfg.wide_w != 16 && cfg.wide_w != 32 && cfg.wide_w != 64)
      throw std::invalid_argument("wide_w must be 8, 16, 32 or 64");
    auto t0 = std::chrono::steady_clock::now();
    auto lap = [&]() {
      auto t = std::chrono::steady_clock::now();
      double ms = std::chrono::duration<double, std::milli>(t - t0).count();
      t0 = t;
      return ms;
    };
    Frame f;
    f.slot = next;
    next = (next + 1) % uint32_t(slots.size());
    Slot& s = slots[f.slot];
    s.pat = cfg.pattern ? cfg.pattern : &t0::standard_pattern();
    s.W = uint32_t(dl.width);
    s.H = uint32_t(dl.height);
    s.ww = uint32_t(cfg.wide_w);
    s.WA = (s.W + s.ww - 1) / s.ww * s.ww;
    s.HA = (s.H + 3) / 4 * 4;
    s.nrows = s.HA / 4;
    s.ntw = s.WA / s.ww;
    s.nt4 = s.WA / 4;
    s.ndraws = uint32_t(dl.draws.size());
    s.nverbs = 0;

    // draw records and the geometry key, validated as production's prepare() validates them
    const bool res = opt.regime == Regime::Resident;
    const palladion::curve::Path* base = path_list->data();
    rec.resize(size_t(s.ndraws) * G1_DRAW_WORDS);
    key.resize(kKeyHead + size_t(s.ndraws) * kKeyDraw);
    key[0] = s.W;
    key[1] = s.H;
    key[2] = s.ww;
    key[3] = uint32_t(cfg.mode);
    key[4] = bits(cfg.tolerance);
    key[5] = uint32_t(reinterpret_cast<uintptr_t>(s.pat));
    key[6] = uint32_t(reinterpret_cast<uintptr_t>(s.pat) >> 32);
    key[7] = s.ndraws;
    if (!res) {
      ++gen;
      gpw.clear();
      gvw.clear();
      gpt.clear();
    }
    uint32_t nlocal = 0;
    for (uint32_t i = 0; i < s.ndraws; ++i) {
      const t0::Draw& d = dl.draws[i];
      const auto& c = d.color;
      if (!d.path) throw std::invalid_argument("draw " + std::to_string(i) + " has no path");
      const palladion::curve::Affine& m = d.transform;
      for (float v : {m.a, m.b, m.c, m.d, m.e, m.f})
        if (!std::isfinite(v)) throw std::invalid_argument("draw " + std::to_string(i) + " has a non-finite transform");
      if (!(c[3] >= 0 && c[3] <= 1) || !(c[0] >= 0 && c[0] <= c[3]) || !(c[1] >= 0 && c[1] <= c[3]) ||
          !(c[2] >= 0 && c[2] <= c[3]))
        throw std::invalid_argument("draw " + std::to_string(i) + " has a colour that is not premultiplied in [0, 1]");
      if (d.rule != t0::FillRule::NonZero && d.rule != t0::FillRule::EvenOdd)
        throw std::invalid_argument("draw " + std::to_string(i) + " has an unknown fill rule");
      uint32_t pid = uint32_t(d.path - base);
      if (pid >= path_list->size()) throw std::invalid_argument("draw " + std::to_string(i) + " names a path not in the file");
      if (!res) {
        if (pgen[pid] != gen) {
          pgen[pid] = gen;
          pmap[pid] = nlocal++;
          pack_path(*d.path, gpw, gvw, gpt);
        }
        pid = pmap[pid];
      }
      const bool shows = !(c[3] == 0 || d.path->empty());  // production's prepare(): the draw is left out
      if (shows) s.nverbs += d.path->verbs().size();
      uint32_t* r = rec.data() + size_t(i) * G1_DRAW_WORDS;
      r[0] = pid;
      const float mm[6] = {m.a, m.b, m.c, m.d, m.e, m.f};
      std::memcpy(r + 1, mm, 24);
      std::memcpy(r + 7, c.data(), 16);
      r[11] = d.rule == t0::FillRule::EvenOdd ? 1u : 0u;
      r[12] = d.entity;
      r[13] = shows ? 1u : 0u;
      r[14] = r[15] = 0;
      if (anchors) {
        const float* an = anchors + size_t(i) * 4;
        for (float v : {an[0], an[1], an[2], an[3]})
          if (!std::isfinite(v)) throw std::invalid_argument("draw " + std::to_string(i) + " has a non-finite anchor");
        std::memcpy(r + 14, an, 8);     // a
        std::memcpy(r + 5, an + 2, 8);  // b replaces (e, f)
      }
      uint32_t* k = key.data() + kKeyHead + size_t(i) * kKeyDraw;
      std::memcpy(k, r, 7 * 4);
      k[7] = r[11];
      k[8] = r[13];
      k[9] = r[14];
      k[10] = r[15];
    }

    f.pack_ms = lap();
    // class
    bool same_geometry = opt.reuse && cov_has && cov_gen == layout_gen && key == cov_key &&
                         (res || (gpw == cov_pw && gvw == cov_vw && gpt == cov_pt));
    f.cls = !same_geometry ? Class::Geometry : rec == last_rec ? Class::None : Class::Paint;
    s.cls = f.cls;
    f.key_ms = lap();
    if (f.cls == Class::Geometry) {
      size_frame(s);
      allocate();
      cov_key.swap(key);
      cov_has = true;
      cov_gen = layout_gen;
      if (!res) {
        cov_pw = gpw;
        cov_vw = gvw;
        cov_pt = gpt;
      }
    }
    last_rec = rec;

    // uploads: a None frame runs no kernel, so uploads nothing; a Paint frame uploads the draw records (a
    // paint-only record of colour and entity would be 5 of their 16 words) and the constants
    if (f.cls == Class::None) {
      f.upload_ms = lap();
      return f;
    }
    ensure_host(s.draws, std::max<uint64_t>(rec.size(), 16) * 4, gpu::Mem::Upload);
    std::memcpy(s.draws->map, rec.data(), rec.size() * 4);
    write_consts(s, cfg.tolerance);
    f.upload_bytes = rec.size() * 4 + C_WORDS2 * 4;
    if (!res && f.cls == Class::Geometry) {
      auto put = [&](gpu::Buffer*& b, const std::vector<uint32_t>& v) {
        ensure_host(b, std::max<uint64_t>(v.size(), 4) * 4, gpu::Mem::DeviceMapped);
        std::memcpy(b->map, v.data(), v.size() * 4);
        f.upload_bytes += v.size() * 4;
      };
      put(s.paths, gpw);
      put(s.verbs, gvw);
      put(s.points, gpt);
    }
    f.upload_ms = lap();
    return f;
  }

  void invalidate() {
    cov_has = false;
    last_rec.clear();
  }

  bool finish(const Frame& f, Counts& c) {
    Slot& s = slots[f.slot];
    if (f.cls != Class::Geometry) {
      std::memcpy(s.ctr, prod_ctr, sizeof s.ctr);
    } else {
      std::memcpy(s.ctr, s.ctr_rb->map, sizeof s.ctr);
    }
    const uint32_t* k = s.ctr;
    c.items = k[K_NITEMS];
    c.seg_bound = k[K_NSEGBOUND];
    c.pairs = k[K_NPAIRS];
    c.bucket = k[K_NBUCKET];
    c.pieces = k[K_NPIECES];
    c.data = k[K_NDATA];
    c.cmds = k[K_NCMDS];
    c.complex = k[K_NCOMPLEX];
    c.error = k[K_ERROR];
    c.scratch = k[K_NDATA_UB];
    c.data_ub = k[K_NDATA_UB + 1];
    c.span_ub = k[K_NDATA_UB + 2];
    c.verbs = k[K_NVERBS];
    c.segs = k[K_NKEPT];
    c.tiles = k[K_NTILES];
    c.blocks = k[K_NBLOCKS];
    c.big = k[K_ARGS + 4 * A_BIG];
    c.snapped = k[K_NSNAP];
    if (f.cls != Class::Geometry) return false;
    if (!(c.error & E_OVERFLOW)) {
      if (c.error) {
        invalidate();
        throw std::runtime_error("g1: " + error_string(c.error));
      }
      std::memcpy(prod_ctr, s.ctr, sizeof prod_ctr);
      return false;
    }
    // overflow: the coverage is invalid (every frame that read it reruns), the buffers grow to what it needed
    invalidate();
    auto grow = [&](int r, uint64_t words) {
      if (words > cap[r]) {
        cap[r] = words;
        layout_dirty = true;
      }
    };
    for (int r = 0; r < R_COUNT; ++r)
      if (k[K_OVER + r]) grow(r, uint64_t(k[K_OVER + r]) * 5 / 4 + 1024);
    for (int i = 0; i < 3; ++i)
      if (k[K_OVER + R_COUNT + i]) ocap[i] = std::max<uint64_t>(ocap[i], uint64_t(k[K_OVER + R_COUNT + i]) * 5 / 4 + 1024);
    // counts the frame did reach size the regions derived from them exactly
    auto at_least = [&](int r, uint64_t words) { grow(r, words + 1024); };
    at_least(R_SEGS, uint64_t(c.seg_bound) * 4);
    at_least(R_BUCKET, uint64_t(c.bucket) * 3);
    at_least(R_VP, uint64_t(k[K_NVERBS]) * 2 + 2);
    at_least(R_VTB, uint64_t(k[K_NVERBS]) * 2 + 2);
    at_least(R_CONT, k[K_NCONTBOUND]);
    at_least(R_PAIRS, uint64_t(c.pairs) * G1_PAIR_WORDS);
    at_least(R_BCNT, uint64_t(c.pairs) * 2);
    at_least(R_PSIZE, uint64_t(c.pairs) * 3);
    at_least(R_ROWPAIRS, c.pairs);
    at_least(R_ROWDATA, c.pairs);
    at_least(R_BSPAN, uint64_t(k[K_NBLOCKS]) * 2);
    at_least(R_BSZ, k[K_NBLOCKS]);
    at_least(R_BROW, uint64_t(k[K_NBSPAN]) * 2);
    at_least(R_TCNT, uint64_t(c.pairs) * 2);
    at_least(R_TRES, k[K_NTILES]);
    at_least(R_TPAIR, k[K_NCHUNKS]);
    if (opt.rule == Rule::Fxp) {
      at_least(R_RAWSEG, uint64_t(c.seg_bound) * 4);
      at_least(R_RAWCONT, k[K_NCONTBOUND]);
      at_least(R_FXN, c.seg_bound);
      at_least(R_FXCF, k[K_NCONTBOUND]);
      at_least(R_FXCN, k[K_NCONTBOUND]);
      at_least(R_SEGS, uint64_t(k[K_NSNAP]) * 4);
    }
    at_least(R_BITEM, k[K_NBLOCKS]);
    at_least(R_RBROW, k[K_NRBROW]);
    at_least(R_ABSPAN, 2 * (uint64_t(c.pairs) / 32 + 2));
    at_least(R_ABSZ, uint64_t(c.pairs) / 32 + 2);
    at_least(R_ABROW, k[K_NABROW]);
    at_least(R_PIECES, uint64_t(c.pieces) * G1_PIECE_WORDS);
    at_least(R_SCRATCH, c.scratch);
    at_least(R_DATAUB, c.data_ub);
    at_least(R_SPANS, uint64_t(c.span_ub) * 4);
    uint64_t biggest = std::max<uint64_t>({uint64_t(c.pairs) * 3, uint64_t(s.nrows) * s.ntw, uint64_t(s.ndraws) * 2,
                                         uint64_t(k[K_NVERBS]) * 2, uint64_t(k[K_NBLOCKS])});
    at_least(R_SCANTMP, 4 * (biggest / 1024 + 4));
    ocap[0] = std::max<uint64_t>(ocap[0], uint64_t(c.data) + 1024);
    ocap[1] = std::max<uint64_t>(ocap[1], uint64_t(c.cmds) * 2 + 1024);
    allocate();
    return true;
  }

  void read(const Frame& f, t0::StripBuffer& o) {
    Slot& s = slots[f.slot];
    const uint32_t* k = s.ctr;
    uint64_t ntiles = uint64_t(s.nrows) * s.ntw;
    uint64_t n_paint = uint64_t(k[K_NITEMS]) * G1_PAINT_WORDS, n_data = k[K_NDATA], n_cmd = uint64_t(k[K_NCMDS]) * 2;
    const uint32_t* m;
    uint64_t a_paint, a_data, a_cmd, a_tiles, a_lists;
    gpu::Buffer* rb = nullptr;
    if (opt.capture) {
      m = static_cast<const uint32_t*>(s.capture->map);
      a_paint = s.cap_at[0];
      a_data = s.cap_at[1];
      a_cmd = s.cap_at[2];
      a_tiles = s.cap_at[3];
      a_lists = s.cap_at[4];
    } else {
      uint64_t total = (n_paint + n_data + n_cmd + ntiles * 5 + 16) * 4;
      rb = dev.create(total, gpu::Mem::Readback);
      gpu::Encoder* e = dev.begin();
      uint64_t at = 0;
      auto cp = [&](gpu::Buffer* b, uint64_t words) {
        uint64_t here = at;
        if (words) e->copy(b, 0, rb, at * 4, words * 4);
        at += words;
        return here;
      };
      a_paint = cp(paints, n_paint);
      a_data = cp(data, n_data);
      a_cmd = cp(cmds, n_cmd);
      a_tiles = cp(tiles, ntiles * 4);
      a_lists = cp(lists, ntiles);
      e->barrier();
      dev.wait(dev.submit(e));
      m = static_cast<const uint32_t*>(rb->map);
    }
    o.width = int(s.W);
    o.height = int(s.H);
    o.wide_w = int(s.ww);
    o.tiles_x = int(s.ntw);
    o.tiles_y = int(s.nrows);
    o.mode = t0::Mode::Hybrid64;
    o.sample_bits = 0;
    for (int i = 0; i < 4; ++i) o.sample_bits |= uint32_t(s.pat->bits[size_t(i)]) << (8 * i);
    o.positions = s.pat->positions;
    o.tiles.assign(m + a_tiles, m + a_tiles + ntiles * 4);
    o.commands.assign(m + a_cmd, m + a_cmd + n_cmd);
    o.data.assign(m + a_data, m + a_data + n_data);
    o.paints.resize(k[K_NITEMS]);
    for (size_t i = 0; i < o.paints.size(); ++i) std::memcpy(&o.paints[i], m + a_paint + i * G1_PAINT_WORDS, 48);
    uint64_t nc = k[K_NCOMPLEX];
    o.simple.assign(m + a_lists, m + a_lists + (ntiles - nc));
    o.complex.assign(m + a_lists + (ntiles - nc), m + a_lists + ntiles);
    o.stats = t0::StripStats{};
    if (rb) dev.destroy(rb);
  }
};

Builder::Builder(gpu::Device& dev, const std::vector<palladion::curve::Path>& paths, const Options& o)
    : impl_(new Impl(dev, o)) {
  impl_->upload_resident(paths);
}
Builder::~Builder() = default;

Frame Builder::set_frame(const t0::DisplayList& dl, const t0::Config& cfg, const float* anchors) {
  return impl_->set_frame(dl, cfg, anchors);
}
void Builder::record(gpu::Encoder* e, const Frame& f, std::vector<std::pair<std::string, uint32_t>>* stamps) {
  impl_->record(e, f, stamps);
}
bool Builder::finish(const Frame& f, Counts& c) { return impl_->finish(f, c); }
void Builder::read(const Frame& f, t0::StripBuffer& o) { impl_->read(f, o); }
void Builder::invalidate() { impl_->invalidate(); }
uint32_t Builder::slots() const { return uint32_t(impl_->slots.size()); }
uint64_t Builder::work_bytes() const { return impl_->work ? impl_->work->size : 0; }
uint64_t Builder::out_bytes() const {
  uint64_t n = 0;
  for (auto* b : {impl_->paints, impl_->data, impl_->tiles, impl_->cmds, impl_->lists})
    if (b) n += b->size;
  return n;
}

std::string Builder::error_text(uint32_t e) const { return error_string(e); }

}  // namespace tier0n::g1
