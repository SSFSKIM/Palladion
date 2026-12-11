#include "g1.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>

#include "g1_layout.h"
#include "palladion/render/tier0/pattern.h"

#define G1_SPV(name)                     \
  extern const uint32_t tier0n_spv_##name[]; \
  extern const size_t tier0n_spv_##name##_words;
G1_SPV(g1_util)
G1_SPV(g1_flatten)
G1_SPV(g1_rows)
G1_SPV(g1_sweep)
G1_SPV(g1_assemble)

namespace tier0n::g1 {
namespace {

std::span<const uint32_t> spv(const uint32_t* w, size_t n) { return {w, n}; }

struct Push {
  uint32_t a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0, h = 0;
};
constexpr uint32_t kNone = 0xffffffffu;

}  // namespace

struct Builder::Impl {
  gpu::Device& dev;
  gpu::Kernel *k_set_args, *k_scan_reduce, *k_scan_top, *k_scan_down, *k_prep_flags, *k_prep_items, *k_flatten,
      *k_bucket, *k_pieces, *k_pair_sizes, *k_sweep, *k_rows, *k_rowdata, *k_data_copy, *k_assemble, *k_lists;
  gpu::Buffer *paths = nullptr, *verbs = nullptr, *points = nullptr;
  gpu::Buffer *consts = nullptr, *draws = nullptr;
  gpu::Buffer *work = nullptr, *paints = nullptr, *data = nullptr, *tiles = nullptr, *cmds = nullptr,
              *lists = nullptr, *ctr = nullptr, *ctr_rb = nullptr;
  uint64_t cap[R_COUNT] = {};   // words
  uint64_t off[R_COUNT] = {};   // words
  uint64_t ocap[3] = {};        // data words, command words, paint words
  uint64_t work_words = 0;
  uint32_t W = 0, H = 0, WA = 0, HA = 0, ww = 64, nrows = 0, ntw = 0, nt4 = 0, ndraws = 0;
  t0::Config cfg;
  const t0::SamplePattern* pat = nullptr;
  std::vector<uint32_t> cwords;
  const std::vector<palladion::curve::Path>* path_list = nullptr;
  uint32_t ctr_snapshot[CTR_WORDS] = {};

  Impl(gpu::Device& d) : dev(d) {
    auto u = spv(tier0n_spv_g1_util, tier0n_spv_g1_util_words);
    k_set_args = dev.kernel(u, "set_args");
    k_scan_reduce = dev.kernel(u, "scan_reduce");
    k_scan_top = dev.kernel(u, "scan_top");
    k_scan_down = dev.kernel(u, "scan_down");
    k_prep_flags = dev.kernel(u, "prep_flags");
    k_prep_items = dev.kernel(u, "prep_items");
    k_flatten = dev.kernel(spv(tier0n_spv_g1_flatten, tier0n_spv_g1_flatten_words), "flatten");
    auto r = spv(tier0n_spv_g1_rows, tier0n_spv_g1_rows_words);
    k_bucket = dev.kernel(r, "bucket");
    k_pieces = dev.kernel(r, "pieces");
    k_pair_sizes = dev.kernel(r, "pair_sizes");
    k_sweep = dev.kernel(spv(tier0n_spv_g1_sweep, tier0n_spv_g1_sweep_words), "sweep");
    auto a = spv(tier0n_spv_g1_assemble, tier0n_spv_g1_assemble_words);
    k_rows = dev.kernel(a, "rows");
    k_rowdata = dev.kernel(a, "rowdata");
    k_data_copy = dev.kernel(a, "data_copy");
    k_assemble = dev.kernel(a, "assemble");
    k_lists = dev.kernel(a, "lists");
    ctr = dev.create(CTR_WORDS * 4, gpu::Mem::Device);
    ctr_rb = dev.create(CTR_WORDS * 4, gpu::Mem::Readback);
    consts = dev.create(C_WORDS2 * 4, gpu::Mem::Upload);
  }

  void upload_resident(const std::vector<palladion::curve::Path>& ps) {
    path_list = &ps;
    std::vector<uint32_t> pw, vw, pt;
    for (const auto& p : ps) {
      pw.push_back(uint32_t(vw.size()));
      pw.push_back(uint32_t(p.verbs().size()));
      pw.push_back(uint32_t(pt.size() / 2));
      pw.push_back(uint32_t(p.points().size()));
      for (auto v : p.verbs()) vw.push_back(uint32_t(v));
      for (auto q : p.points()) {
        uint32_t x, y;
        std::memcpy(&x, &q.x, 4);
        std::memcpy(&y, &q.y, 4);
        pt.push_back(x);
        pt.push_back(y);
      }
    }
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

  void layout() {
    uint64_t o = 0;
    for (int r = 0; r < R_COUNT; ++r) {
      off[r] = o;
      o += (cap[r] + 63) & ~uint64_t(63);
    }
    if (o > work_words || !work) {
      if (work) dev.destroy(work);
      work_words = o + o / 4;
      work = dev.create(work_words * 4, gpu::Mem::Device);
    }
  }

  void ensure_out(gpu::Buffer*& b, uint64_t words) {
    if (!b || b->size < words * 4) {
      if (b) dev.destroy(b);
      b = dev.create(std::max<uint64_t>(words, 64) * 4, gpu::Mem::Device);
    }
  }

  void bind_all() {
    dev.bind(G1_B_CONST, consts);
    dev.bind(G1_B_DRAWS, draws);
    dev.bind(G1_B_PATHS, paths);
    dev.bind(G1_B_VERBS, verbs);
    dev.bind(G1_B_POINTS, points);
    dev.bind(G1_B_WORK, work);
    dev.bind(G1_B_PAINTS, paints);
    dev.bind(G1_B_DATA, data);
    dev.bind(G1_B_TILES, tiles);
    dev.bind(G1_B_CMDS, cmds);
    dev.bind(G1_B_LISTS, lists);
    dev.bind(G1_B_CTR, ctr);
  }

  void write_consts() {
    cwords.assign(C_WORDS2, 0);
    auto f = [&](uint32_t i, float v) { std::memcpy(&cwords[i], &v, 4); };
    cwords[C_W] = W;
    cwords[C_H] = H;
    cwords[C_WA] = WA;
    cwords[C_HA] = HA;
    cwords[C_WW] = ww;
    cwords[C_NROWS] = nrows;
    cwords[C_NTW] = ntw;
    cwords[C_NT4] = nt4;
    cwords[C_NDRAWS] = ndraws;
    cwords[C_MODE] = 0;
    f(C_TOL, cfg.tolerance);
    cwords[C_MAXPAINTS] = t0::kMaxPaints;
    for (int k = 0; k < 64; ++k) {
      f(C_SX + k, pat->x[size_t(k)]);
      f(C_SY + k, pat->y[size_t(k)]);
    }
    // production's set_pattern: the 3D positions sorted by their mask bit
    int idx[4] = {0, 1, 2, 3};
    std::sort(idx, idx + 4, [&](int a, int b) { return pat->bits[size_t(a)] < pat->bits[size_t(b)]; });
    for (int j = 0; j < 4; ++j) {
      cwords[C_ORDER4 + j] = uint32_t(idx[j]);
      f(C_P4X + j, pat->x[size_t(pat->bits[size_t(idx[j])])]);
      f(C_P4Y + j, pat->y[size_t(pat->bits[size_t(idx[j])])]);
    }
    for (int r = 0; r < R_COUNT; ++r) {
      cwords[C_REG + 2 * r] = uint32_t(off[r]);
      cwords[C_REG + 2 * r + 1] = uint32_t(cap[r]);
    }
    for (int i = 0; i < 3; ++i) cwords[C_OCAP + i] = uint32_t(ocap[i]);
    std::memcpy(consts->map, cwords.data(), cwords.size() * 4);
  }

  void size_frame(uint32_t n) {
    auto at_least = [&](int r, uint64_t words) { cap[r] = std::max(cap[r], words); };
    at_least(R_FLAGS, n + 1);
    at_least(R_ITEMS, uint64_t(n + 1) * G1_ITEM_WORDS);
    at_least(R_ICNT, uint64_t(n + 1) * 2);
    at_least(R_PCNT, n + 1);
    at_least(R_SEGS, 4u << 16);
    at_least(R_CONT, 1u << 14);
    at_least(R_PAIRS, G1_PAIR_WORDS << 16);
    at_least(R_BCNT, 2u << 16);
    at_least(R_BUCKET, 3u << 17);
    at_least(R_PIECES, G1_PIECE_WORDS << 18);
    cap[R_OWNER] = uint64_t(nrows) * nt4;
    at_least(R_SCRATCH, 1u << 20);
    at_least(R_SPANS, 4u << 18);
    cap[R_ROWCNT] = nrows + 1;
    at_least(R_ROWPAIRS, 1u << 16);
    cap[R_ROWCMD] = nrows + 1;
    cap[R_WTFLAG] = uint64_t(nrows) * ntw + 1;
    at_least(R_ROWDATA, 1u << 16);
    at_least(R_DATAUB, 1u << 20);
    at_least(R_PSIZE, 3u << 16);
    uint64_t biggest = std::max<uint64_t>({cap[R_PAIRS] / G1_PAIR_WORDS * 3, cap[R_WTFLAG], uint64_t(n) * 2 + 2});
    at_least(R_SCANTMP, 4 * (biggest / 1024 + 4));
    ocap[0] = std::max<uint64_t>(ocap[0], 1u << 20);
    ocap[1] = std::max<uint64_t>(ocap[1], 2u << 18);
    ocap[2] = std::max<uint64_t>(ocap[2], uint64_t(n + 1) * G1_PAINT_WORDS);
  }

  void allocate() {
    layout();
    ensure_out(data, ocap[0]);
    ensure_out(cmds, ocap[1]);
    ensure_out(paints, ocap[2]);
    ensure_out(tiles, uint64_t(nrows) * ntw * 4);
    ensure_out(lists, uint64_t(nrows) * ntw);
    bind_all();
    write_consts();
  }

  void set_args(gpu::Encoder* e, uint32_t count_slot, uint32_t per, uint32_t set, uint32_t mul = 1) {
    Push p;
    p.a = count_slot;
    p.b = per;
    p.c = set;
    p.d = mul;
    e->dispatch(k_set_args, 1, 1, 1, &p, sizeof p);
  }
  void dispatch_args(gpu::Encoder* e, gpu::Kernel* k, uint32_t set, const Push& p) {
    e->dispatch_indirect(k, ctr, (K_ARGS + 4 * set) * 4, &p, sizeof p);
  }
  void scan(gpu::Encoder* e, uint32_t region, uint32_t k, uint32_t count_slot, uint32_t n, uint32_t total) {
    Push p;
    p.a = region;
    p.b = k;
    p.c = count_slot;
    p.d = n;
    p.e = total;
    if (count_slot != kNone) {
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

  void record(gpu::Encoder* e, std::vector<std::pair<std::string, uint32_t>>* st) {
    auto stamp = [&](const char* name) {
      if (st) st->push_back({name, e->timestamp()});
    };
    auto P = [](uint32_t a) {
      Push p;
      p.a = a;
      return p;
    };
    stamp("start");
    e->fill(ctr, 0, CTR_WORDS * 4, 0);
    e->fill(work, off[R_OWNER] * 4, std::max<uint64_t>(cap[R_OWNER], 1) * 4, 0);
    e->barrier();
    Push none;
    e->dispatch(k_prep_flags, (ndraws + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    scan(e, R_FLAGS, 1, kNone, ndraws, K_NITEMS);
    e->dispatch(k_prep_items, (ndraws + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    set_args(e, K_NITEMS, 64, 0);
    e->barrier();
    stamp("prepare");
    dispatch_args(e, k_flatten, 0, P(0));
    e->barrier();
    scan(e, R_ICNT, 2, K_NITEMS, 0, K_NSEGBOUND);
    dispatch_args(e, k_flatten, 0, P(1));
    e->barrier();
    stamp("flatten");
    scan(e, R_PCNT, 1, K_NITEMS, 0, K_NPAIRS);
    dispatch_args(e, k_bucket, 0, P(0));
    e->barrier();
    scan(e, R_BCNT, 2, K_NPAIRS, 0, K_NBUCKET);
    dispatch_args(e, k_bucket, 0, P(1));
    e->barrier();
    set_args(e, K_NBUCKET, 64, 1);
    set_args(e, K_NPAIRS, 64, 2);
    set_args(e, K_NPAIRS, 1, 3);
    e->barrier();
    stamp("bucket");
    dispatch_args(e, k_pieces, 1, none);
    e->barrier();
    dispatch_args(e, k_pair_sizes, 2, none);
    e->barrier();
    scan(e, R_PSIZE, 3, K_NPAIRS, 0, K_NDATA_UB);
    stamp("pieces");
    dispatch_args(e, k_sweep, 3, none);
    e->dispatch(k_rows, nrows, 1, 1, &none, sizeof none);
    e->barrier();
    stamp("sweep");
    scan(e, R_ROWCNT, 1, kNone, nrows, K_NROWPAIRS);
    {
      Push p = P(1);
      e->dispatch(k_rows, nrows, 1, 1, &p, sizeof p);
    }
    e->barrier();
    dispatch_args(e, k_rowdata, 2, none);
    e->barrier();
    scan(e, R_ROWDATA, 1, K_NPAIRS, 0, K_NDATA);
    dispatch_args(e, k_data_copy, 3, none);
    e->dispatch(k_assemble, nrows, 1, 1, &none, sizeof none);
    e->barrier();
    scan(e, R_ROWCMD, 1, kNone, nrows, K_NCMDS);
    {
      Push p = P(1);
      e->dispatch(k_assemble, nrows, 1, 1, &p, sizeof p);
    }
    e->barrier();
    scan(e, R_WTFLAG, 1, kNone, nrows * ntw, K_NCOMPLEX);
    e->dispatch(k_lists, (nrows * ntw + 63) / 64, 1, 1, &none, sizeof none);
    e->barrier();
    stamp("assemble");
    e->copy(ctr, 0, ctr_rb, 0, CTR_WORDS * 4);
    e->barrier();
  }
};

Builder::Builder(gpu::Device& dev, const std::vector<palladion::curve::Path>& paths) : impl_(new Impl(dev)) {
  impl_->upload_resident(paths);
}
Builder::~Builder() = default;

void Builder::set_frame(const t0::DisplayList& dl, const t0::Config& cfg) {
  Impl& I = *impl_;
  if (cfg.mode != t0::Mode::Hybrid64) throw std::invalid_argument("g1 builds hybrid64 only");
  I.cfg = cfg;
  I.pat = cfg.pattern ? cfg.pattern : &t0::standard_pattern();
  I.W = uint32_t(dl.width);
  I.H = uint32_t(dl.height);
  I.ww = uint32_t(cfg.wide_w);
  I.WA = (I.W + I.ww - 1) / I.ww * I.ww;
  I.HA = (I.H + 3) / 4 * 4;
  I.nrows = I.HA / 4;
  I.ntw = I.WA / I.ww;
  I.nt4 = I.WA / 4;
  I.ndraws = uint32_t(dl.draws.size());
  if (!I.draws || I.draws->size < uint64_t(std::max(I.ndraws, 1u)) * G1_DRAW_WORDS * 4) {
    if (I.draws) I.dev.destroy(I.draws);
    I.draws = I.dev.create(uint64_t(std::max(I.ndraws, 1u)) * G1_DRAW_WORDS * 4 * 2, gpu::Mem::Upload);
  }
  auto* w = static_cast<uint32_t*>(I.draws->map);
  const palladion::curve::Path* base = I.path_list->data();
  for (uint32_t i = 0; i < I.ndraws; ++i) {
    const t0::Draw& d = dl.draws[i];
    uint32_t* r = w + size_t(i) * G1_DRAW_WORDS;
    r[0] = uint32_t(d.path - base);
    const float m[6] = {d.transform.a, d.transform.b, d.transform.c, d.transform.d, d.transform.e, d.transform.f};
    std::memcpy(r + 1, m, 24);
    std::memcpy(r + 7, d.color.data(), 16);
    r[11] = d.rule == t0::FillRule::EvenOdd ? 1u : 0u;
    r[12] = d.entity;
    r[13] = r[14] = r[15] = 0;
  }
  upload_bytes_ = uint64_t(I.ndraws) * G1_DRAW_WORDS * 4 + C_WORDS2 * 4;
  I.size_frame(I.ndraws);
  I.allocate();
}

void Builder::record(gpu::Encoder* e, std::vector<std::pair<std::string, uint32_t>>* stamps) { impl_->record(e, stamps); }

bool Builder::finish(Counts& c) {
  Impl& I = *impl_;
  std::memcpy(I.ctr_snapshot, I.ctr_rb->map, sizeof I.ctr_snapshot);
  const uint32_t* k = I.ctr_snapshot;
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
  if (!(c.error & E_OVERFLOW)) {
    if (c.error) throw std::runtime_error("g1: " + error_text(c.error));
    return false;
  }
  for (int r = 0; r < R_COUNT; ++r)
    if (k[K_OVER + r]) I.cap[r] = std::max<uint64_t>(I.cap[r], uint64_t(k[K_OVER + r]) * 5 / 4 + 1024);
  for (int i = 0; i < 3; ++i)
    if (k[K_OVER + R_COUNT + i]) I.ocap[i] = std::max<uint64_t>(I.ocap[i], uint64_t(k[K_OVER + R_COUNT + i]) * 5 / 4 + 1024);
  // counts the frame did reach size the regions derived from them exactly
  auto at_least = [&](int r, uint64_t words) { I.cap[r] = std::max(I.cap[r], words + 1024); };
  at_least(R_SEGS, uint64_t(c.seg_bound) * 4);
  at_least(R_CONT, k[K_NCONTBOUND]);
  at_least(R_PAIRS, uint64_t(c.pairs) * G1_PAIR_WORDS);
  at_least(R_BCNT, uint64_t(c.pairs) * 2);
  at_least(R_PSIZE, uint64_t(c.pairs) * 3);
  at_least(R_ROWPAIRS, c.pairs);
  at_least(R_ROWDATA, c.pairs);
  at_least(R_BUCKET, uint64_t(c.bucket) * 3);
  at_least(R_PIECES, uint64_t(c.pieces) * G1_PIECE_WORDS);
  at_least(R_SCRATCH, c.scratch);
  at_least(R_DATAUB, c.data_ub);
  at_least(R_SPANS, uint64_t(c.span_ub) * 4);
  uint64_t biggest = std::max<uint64_t>({uint64_t(c.pairs) * 3, uint64_t(I.nrows) * I.ntw, uint64_t(I.ndraws) * 2});
  at_least(R_SCANTMP, 4 * (biggest / 1024 + 4));
  I.ocap[0] = std::max<uint64_t>(I.ocap[0], uint64_t(c.data) + 1024);
  I.ocap[1] = std::max<uint64_t>(I.ocap[1], uint64_t(c.cmds) * 2 + 1024);
  I.allocate();
  return true;
}

void Builder::read(t0::StripBuffer& o) {
  Impl& I = *impl_;
  const uint32_t* k = I.ctr_snapshot;
  uint64_t ntiles = uint64_t(I.nrows) * I.ntw;
  uint64_t n_paint = uint64_t(k[K_NITEMS]) * G1_PAINT_WORDS, n_data = k[K_NDATA], n_cmd = uint64_t(k[K_NCMDS]) * 2;
  uint64_t total = (n_paint + n_data + n_cmd + ntiles * 5 + 16) * 4;
  gpu::Buffer* rb = I.dev.create(total, gpu::Mem::Readback);
  gpu::Encoder* e = I.dev.begin();
  uint64_t at = 0;
  auto cp = [&](gpu::Buffer* b, uint64_t words) {
    uint64_t here = at;
    if (words) e->copy(b, 0, rb, at * 4, words * 4);
    at += words;
    return here;
  };
  uint64_t a_paint = cp(I.paints, n_paint), a_data = cp(I.data, n_data), a_cmd = cp(I.cmds, n_cmd),
           a_tiles = cp(I.tiles, ntiles * 4), a_lists = cp(I.lists, ntiles);
  e->barrier();
  I.dev.wait(I.dev.submit(e));
  const uint32_t* m = static_cast<const uint32_t*>(rb->map);
  o.width = int(I.W);
  o.height = int(I.H);
  o.wide_w = int(I.ww);
  o.tiles_x = int(I.ntw);
  o.tiles_y = int(I.nrows);
  o.mode = t0::Mode::Hybrid64;
  o.sample_bits = 0;
  for (int i = 0; i < 4; ++i) o.sample_bits |= uint32_t(I.pat->bits[size_t(i)]) << (8 * i);
  o.positions = I.pat->positions;
  o.tiles.assign(m + a_tiles, m + a_tiles + ntiles * 4);
  o.commands.assign(m + a_cmd, m + a_cmd + n_cmd);
  o.data.assign(m + a_data, m + a_data + n_data);
  o.paints.resize(k[K_NITEMS]);
  for (size_t i = 0; i < o.paints.size(); ++i) std::memcpy(&o.paints[i], m + a_paint + i * G1_PAINT_WORDS, 48);
  uint64_t nc = k[K_NCOMPLEX];
  o.simple.assign(m + a_lists, m + a_lists + (ntiles - nc));
  o.complex.assign(m + a_lists + (ntiles - nc), m + a_lists + ntiles);
  o.stats = t0::StripStats{};
  I.dev.destroy(rb);
}

std::string Builder::error_text(uint32_t e) const {
  std::string s;
  if (e & E_OVERFLOW) s += "buffer overflow; ";
  if (e & E_PAINTS) s += "more than 65536 visible draws; ";
  if (e & E_NONFINITE) s += "curve with non-finite control points; ";
  if (e & E_CURVE) s += "curve deeper than 160 halvings or longer than 2^22 segments; ";
  if (e & 16u) s += "more than 65536 pieces in one strip row of one draw; ";
  return s;
}

}  // namespace tier0n::g1
