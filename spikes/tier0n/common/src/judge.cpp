// The judge (include/tier0n/judge.h).
#include "tier0n/judge.h"

#include <blake3.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <stdexcept>

#include "palladion/reference/compare.h"
#include "palladion/reference/exact.h"
#include "palladion/reference/image.h"
#include "palladion/reference/pdl.h"
#include "tier0n/fxp.h"

namespace tier0n::judge {

namespace pdl = palladion::perf::pdl;
namespace ref = palladion::reference;

size_t bs_bytes_per_pixel(BsFormat f) {
  switch (f) {
    case BsFormat::None: return 0;
    case BsFormat::F32: return 16;
    case BsFormat::F16: return 8;
    case BsFormat::U8: return 4;
  }
  return 0;
}

BsFormat parse_bs_format(const std::string& s) {
  if (s == "none") return BsFormat::None;
  if (s == "f32") return BsFormat::F32;
  if (s == "f16") return BsFormat::F16;
  if (s == "u8") return BsFormat::U8;
  throw std::invalid_argument("b_s format must be none, f32, f16 or u8, not " + s);
}

Oracle parse_oracle(const std::string& s) {
  if (s == "prod" || s == "production") return Oracle::Production;
  if (s == "fxp") return Oracle::Fxp;
  throw std::invalid_argument("oracle must be prod or fxp, not " + s);
}
const char* oracle_name(Oracle o) { return o == Oracle::Fxp ? "fxp" : "prod"; }

uint8_t q(float x) {
  const float c = std::min(1.f, std::max(0.f, x));  // NaN becomes 0
  return uint8_t(std::floor(c * 255.f + 0.5f));
}

void composite(const t0::Overlay& o, const std::array<float, 4>& bg, std::vector<uint8_t>& out) {
  const size_t n = size_t(o.width) * size_t(o.height);
  out.resize(4 * n);
  for (size_t p = 0; p < n; ++p) {
    const float* c = &o.rgba[4 * p];
    const float k = 1.f - c[3];
    for (int i = 0; i < 4; ++i) {
      const float v = c[i] + k * bg[size_t(i)];
      out[4 * p + size_t(i)] = q(v);
    }
  }
}

uint16_t to_half(float f) {
  uint32_t x;
  std::memcpy(&x, &f, 4);
  const uint32_t sign = (x >> 16) & 0x8000u, ax = x & 0x7FFFFFFFu;
  if (ax >= 0x7F800000u) return uint16_t(sign | 0x7C00u | (ax > 0x7F800000u ? 0x200u : 0u));  // inf, NaN
  if (ax >= 0x477FF000u) return uint16_t(sign | 0x7C00u);  // from 65520 up: infinity
  if (ax >= 0x38800000u) {  // a normal half
    uint32_t h = (((ax >> 23) - 112u) << 10) | ((ax >> 13) & 0x3FFu);
    const uint32_t rem = ax & 0x1FFFu;
    if (rem > 0x1000u || (rem == 0x1000u && (h & 1u))) ++h;
    return uint16_t(sign | h);
  }
  const uint32_t e = ax >> 23;  // a half subnormal or zero: units of 2^-24
  if (e < 101u) return uint16_t(sign);  // below 2^-26: rounds to zero
  const uint32_t m = (ax & 0x7FFFFFu) | 0x800000u;
  const uint32_t s = 126u - e;  // value / 2^-24 = m / 2^s, s in [14, 25]
  uint32_t h = m >> s;
  const uint32_t rem = m & ((1u << s) - 1u), half = 1u << (s - 1u);
  if (rem > half || (rem == half && (h & 1u))) ++h;
  return uint16_t(sign | h);
}

Reference reference(const pdl::File& file, uint32_t frame, float scale, Oracle oracle, t0::ThreadPool& pool,
                    t0::Mode mode, int fxp_bits) {
  const t0::DisplayList dl = pdl::frame(file, frame, scale);
  t0::StripBuffer sb;
  const t0::Config cfg{mode, 64, nullptr, t0::kFlattenTolerance};
  if (oracle == Oracle::Fxp) {
    tier0n::fxp::FxpBuilder b(pool);
    b.build(dl, cfg, sb, fxp_bits, true);
  } else {
    t0::StripBuilder b(pool);
    b.build(dl, cfg, sb);
  }
  Reference r;
  r.width = dl.width;
  r.height = dl.height;
  r.background = pdl::background(file);
  t0::resolve(sb, pool, r.overlay);
  composite(r.overlay, r.background, r.rgba8);
  return r;
}

namespace {

float half_value(uint16_t h) {
  const uint32_t sign = uint32_t(h & 0x8000u) << 16, e = (h >> 10) & 0x1Fu, m = h & 0x3FFu;
  if (e == 0) {
    const float v = float(m) * 5.9604644775390625e-8f;
    return sign ? -v : v;
  }
  uint32_t x = e == 31 ? (sign | 0x7F800000u | (m << 13)) : (sign | ((e + 112u) << 23) | (m << 13));
  float f;
  std::memcpy(&f, &x, 4);
  return f;
}

void need(const Frame& c, int w, int h) {
  if (!c.rgba8) throw std::invalid_argument("judge: the candidate frame has no RGBA8 output");
  if (c.width != w || c.height != h)
    throw std::invalid_argument("judge: the candidate frame is " + std::to_string(c.width) + "x" + std::to_string(c.height) +
                                ", the reference " + std::to_string(w) + "x" + std::to_string(h));
  if (c.bs_format != BsFormat::None && !c.bs) throw std::invalid_argument("judge: a b_s format without b_s data");
}

}  // namespace

Result compare(const Reference& r, const Frame& c) {
  need(c, r.width, r.height);
  Result out;
  const size_t n = size_t(r.width) * size_t(r.height);
  int worst = -1;
  for (size_t p = 0; p < n; ++p) {
    const uint8_t* a = &r.rgba8[4 * p];
    const uint8_t* b = &c.rgba8[4 * p];
    int d = 0;
    for (int k = 0; k < 4; ++k) d = std::max(d, std::abs(int(a[k]) - int(b[k])));
    ++out.colour.pixels;
    out.colour.identical += d == 0;
    ++out.colour.by_code[d];
    if (d > worst) {
      worst = d;
      out.worst_x = int(p % size_t(r.width));
      out.worst_y = int(p / size_t(r.width));
    }
    out.unwritten += b[3] != 255;
  }
  out.colour.max_code = std::max(0, worst);
  if (c.bs_format != BsFormat::None) {
    const uint8_t* raw = static_cast<const uint8_t*>(c.bs);
    for (size_t p = 0; p < n; ++p) {
      int d = 0;
      bool same = true;
      for (int k = 0; k < 4; ++k) {
        const float e = r.overlay.alpha_at[4 * p + size_t(k)];
        float v = 0;
        if (c.bs_format == BsFormat::F32) {
          std::memcpy(&v, raw + 16 * p + 4 * size_t(k), 4);
          same &= std::memcmp(&v, &e, 4) == 0;
        } else if (c.bs_format == BsFormat::F16) {
          uint16_t h;
          std::memcpy(&h, raw + 8 * p + 2 * size_t(k), 2);
          v = half_value(h);
          same &= h == to_half(e);
        } else {
          const uint8_t u = raw[4 * p + size_t(k)];
          v = float(u) / 255.f;
          same &= u == q(e);
        }
        d = std::max(d, std::abs(int(q(v)) - int(q(e))));
        out.bs.max_abs = std::max(out.bs.max_abs, std::fabs(double(v) - double(e)));
      }
      ++out.bs.pixels;
      out.bs.identical += same;
      ++out.bs.by_code[d];
      out.bs.max_code = std::max(out.bs.max_code, d);
    }
  }
  return out;
}

void accumulate(Result& into, const Result& r) {
  for (auto [a, b] : {std::pair{&into.colour, &r.colour}, std::pair{&into.bs, &r.bs}}) {
    if (b->max_code > a->max_code && a == &into.colour) {
      into.worst_x = r.worst_x;
      into.worst_y = r.worst_y;
    }
    a->pixels += b->pixels;
    a->identical += b->identical;
    for (int k = 0; k < 256; ++k) a->by_code[k] += b->by_code[k];
    a->max_code = std::max(a->max_code, b->max_code);
    a->max_abs = std::max(a->max_abs, b->max_abs);
  }
  into.unwritten += r.unwritten;
}

namespace {

std::string hist_json(const Histogram& h, bool with_abs) {
  std::ostringstream o;
  char buf[64];
  o << "{\"pixels\": " << h.pixels << ", \"identical\": " << h.identical << ", \"differing\": " << h.differing();
  std::snprintf(buf, sizeof buf, "%.3e", h.pixels ? double(h.differing()) / double(h.pixels) : 0.0);
  o << ", \"share_differing\": " << buf << ", \"max_code\": " << h.max_code;
  if (with_abs) {
    std::snprintf(buf, sizeof buf, "%.6g", h.max_abs);
    o << ", \"max_abs\": " << buf;
  }
  o << ", \"by_code\": {";
  bool first = true;
  for (int k = 1; k < 256; ++k)
    if (h.by_code[k]) {
      o << (first ? "" : ", ") << "\"" << k << "\": " << h.by_code[k];
      first = false;
    }
  o << "}}";
  return o.str();
}

}  // namespace

std::string to_json(const Result& r, bool where) {
  std::ostringstream o;
  o << "{\"colour\": " << hist_json(r.colour, false);
  if (r.bs.pixels) o << ", \"bs\": " << hist_json(r.bs, true);
  o << ", \"unwritten\": " << r.unwritten;
  if (where) o << ", \"worst_at\": [" << r.worst_x << ", " << r.worst_y << "]";
  o << "}";
  return o.str();
}

Bleed bleed(const std::string& pdl_path, uint32_t frame, double scale, const Frame& c, int threads) {
  const ref::pdl::DisplayList dl = ref::pdl::load(pdl_path);
  ref::ExactOptions opt;
  opt.threads = threads;
  const ref::RgbaImage img = ref::render_exact(dl, frame, scale, opt);
  const ref::CoverageResult cov = ref::exact_coverage(dl, frame, scale, opt);
  const int W = img.width, H = img.height;
  need(c, W, H);
  std::vector<uint8_t> full(size_t(W) * size_t(H)), m(full.size(), 0);
  for (size_t p = 0; p < full.size(); ++p) full[p] = cov.coverage[p] >= 1.0f - 1e-6f;
  for (int y = 0; y < H; ++y)  // eroded by one pixel, frame edges outside (pld-compare's rule)
    for (int x = 0; x < W; ++x) {
      bool all = true;
      for (int dy = -1; dy <= 1 && all; ++dy)
        for (int dx = -1; dx <= 1 && all; ++dx) {
          const int xx = x + dx, yy = y + dy;
          all = xx >= 0 && yy >= 0 && xx < W && yy < H && full[size_t(yy) * size_t(W) + size_t(xx)];
        }
      m[size_t(y) * size_t(W) + size_t(x)] = all;
    }
  Bleed b;
  for (size_t p = 0; p < m.size(); ++p) {
    if (!m[p]) continue;
    ++b.interior;
    int worst = 0;
    for (int k = 0; k < 3; ++k) {
      const int s = int(ref::to_code(img.px[4 * p + size_t(k)])) - int(c.rgba8[4 * p + size_t(k)]);
      b.max_code[size_t(k)] = std::max(b.max_code[size_t(k)], s);
      worst = std::max(worst, s);
    }
    b.short_px += worst > 0;
    b.short_px_beyond_1 += worst > 1;
  }
  // The harness's own measure on the same images must agree (a check on this copy of its rule).
  ref::ImageF32 rf{W, H, 4, img.px};
  ref::ImageU8 cu{W, H, 4, std::vector<uint8_t>(c.rgba8, c.rgba8 + 4 * size_t(W) * size_t(H))};
  ref::ImageF32 cv{W, H, 1, cov.coverage};
  const ref::Bleed h = ref::bleed(ref::to_codes(rf), cu, cv, 1);
  for (int k = 0; k < 3; ++k)
    if (h.bleed_code[size_t(k)] != b.max_code[size_t(k)] || h.interior_pixels != b.interior)
      throw std::logic_error("judge: bleed disagrees with the reference harness's measure");
  return b;
}

std::string to_json(const Bleed& b) {
  std::ostringstream o;
  o << "{\"interior\": " << b.interior << ", \"short_px\": " << b.short_px << ", \"short_px_beyond_1\": " << b.short_px_beyond_1
    << ", \"bleed_code\": [" << b.max_code[0] << ", " << b.max_code[1] << ", " << b.max_code[2]
    << "], \"zero_bleed\": " << (b.zero() ? "true" : "false") << "}";
  return o.str();
}

Anchor anchor_band(const std::string& dir, const std::string& form, const Frame& c) {
  double T[4];
  {
    std::ifstream t(dir + "/Z-truth.txt");
    if (!(t >> T[0] >> T[1] >> T[2] >> T[3])) throw std::runtime_error("judge: cannot read Z-truth.txt in the anchor directory");
  }
  const pdl::File f = pdl::read(dir + "/Z-" + form + ".pdl");
  const t0::DisplayList dl = pdl::frame(f, 0, 1.f);
  need(c, dl.width, dl.height);
  Anchor a;
  a.form = form;
  const std::array<float, 4> bg = pdl::background(f), col = dl.draws.at(0).color;
  for (int k = 0; k < 4; ++k) a.expected[size_t(k)] = q(col[size_t(k)] + (1.f - col[3]) * bg[size_t(k)]);
  const double dx = T[2] - T[0], dy = T[3] - T[1], L = std::hypot(dx, dy);
  for (int y = 0; y < dl.height; ++y)
    for (int x = 0; x < dl.width; ++x) {
      const double px = x + 0.5 - T[0], py = y + 0.5 - T[1];
      const double along = (px * dx + py * dy) / L, across = std::fabs(px * dy - py * dx) / L;
      if (along < 150 || along > L - 150 || across > 16) continue;
      const uint8_t* v = &c.rgba8[4 * (size_t(y) * size_t(dl.width) + size_t(x))];
      int d = 0;
      for (int k = 0; k < 4; ++k) d = std::max(d, std::abs(int(v[k]) - int(a.expected[size_t(k)])));
      ++a.band;
      a.off += d > 0;
      a.off_beyond_1 += d > 1;
      a.worst_code = std::max(a.worst_code, d);
    }
  return a;
}

std::string to_json(const Anchor& a) {
  std::ostringstream o;
  o << "{\"form\": \"" << a.form << "\", \"band\": " << a.band << ", \"off\": " << a.off << ", \"off_beyond_1\": " << a.off_beyond_1
    << ", \"worst_code\": " << a.worst_code << ", \"expected\": [" << int(a.expected[0]) << ", " << int(a.expected[1]) << ", "
    << int(a.expected[2]) << ", " << int(a.expected[3]) << "]}";
  return o.str();
}

std::string frame_hash(const Frame& f) {
  if (!f.rgba8) throw std::invalid_argument("judge: frame_hash needs the RGBA8 output");
  blake3_hasher h;
  blake3_hasher_init(&h);
  static const char kMagic[] = "tier0n.frame/1";
  blake3_hasher_update(&h, kMagic, sizeof kMagic - 1);
  const uint32_t head[3] = {uint32_t(f.width), uint32_t(f.height), uint32_t(f.bs_format)};
  blake3_hasher_update(&h, head, sizeof head);
  const size_t n = size_t(f.width) * size_t(f.height);
  blake3_hasher_update(&h, f.rgba8, 4 * n);
  if (f.bs_format != BsFormat::None) blake3_hasher_update(&h, f.bs, bs_bytes_per_pixel(f.bs_format) * n);
  uint8_t out[32];
  blake3_hasher_finalize(&h, out, 32);
  std::string s;
  char b[3];
  for (uint8_t v : out) {
    std::snprintf(b, sizeof b, "%02x", v);
    s += b;
  }
  return s;
}

std::string write_fd15_frame(const std::string& prefix, uint32_t frame, const std::string& scale_text, const Frame& c) {
  if (!c.rgba8) throw std::invalid_argument("judge: write_fd15_frame needs the RGBA8 output");
  const std::string path = prefix + "_f" + std::to_string(frame) + "_s" + scale_text + ".f32";
  const size_t n = 4 * size_t(c.width) * size_t(c.height);
  std::vector<float> px(n);
  for (size_t i = 0; i < n; ++i) px[i] = float(c.rgba8[i]) / 255.f;
  FILE* fh = std::fopen(path.c_str(), "wb");
  if (!fh) throw std::runtime_error("judge: cannot write the FD15 frame");
  bool ok = std::fwrite(px.data(), 4, n, fh) == n;
  ok &= std::fclose(fh) == 0;
  if (!ok) throw std::runtime_error("judge: cannot write the FD15 frame");
  return path;
}

std::string fd15_line(const std::string& candidate, uint32_t frame, const std::string& scale_text, const Frame& c,
                      uint64_t overflows, uint64_t complex_tiles) {
  std::ostringstream o;
  o << "{\"candidate\": \"" << candidate << "\", \"frame\": " << frame << ", \"scale\": " << scale_text << ", \"size\": ["
    << c.width << ", " << c.height << "], \"overflows\": " << overflows << ", \"complex_tiles\": " << complex_tiles
    << ", \"hash\": \"" << frame_hash(c) << "\"}";
  return o.str();
}

}  // namespace tier0n::judge
