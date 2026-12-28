#include "palladion/reference/compare.h"

#include <algorithm>
#include <cerrno>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <stdexcept>
#include <thread>

namespace palladion::reference {
namespace {

std::string fmt(const char* f, double v) {
  char b[64];
  std::snprintf(b, sizeof b, f, v);
  return b;
}

// An image without alpha is read as opaque RGBA, so whether a side carries its redundant alpha
// never changes a measure (S1 calibrated PSNR over RGBA).
struct WithAlpha {  // the image itself, or an opaque RGBA copy of an RGB one
  ImageU8 copy;
  const ImageU8* img;
  explicit WithAlpha(const ImageU8& m) : img(&m) {
    if (m.channels != 3) return;
    copy = ImageU8{m.width, m.height, 4, std::vector<uint8_t>(m.pixels() * 4)};
    for (size_t p = 0; p < m.pixels(); ++p) {
      std::copy_n(&m.v[p * 3], 3, &copy.v[p * 4]);
      copy.v[p * 4 + 3] = 255;
    }
    img = &copy;
  }
};

void same_shape(const ImageU8& a, const ImageU8& b) {
  if (a.width != b.width || a.height != b.height)
    throw std::runtime_error("image sizes differ: " + std::to_string(a.width) + "x" + std::to_string(a.height) + " and " +
                             std::to_string(b.width) + "x" + std::to_string(b.height));
  if (a.channels != b.channels)
    throw std::runtime_error("channel counts differ: " + std::to_string(a.channels) + " and " + std::to_string(b.channels));
}

double quantile(std::vector<double> v, double q) {  // linear interpolation between order statistics
  if (v.empty()) return 0.0;
  std::sort(v.begin(), v.end());
  double idx = q * double(v.size() - 1);
  size_t lo = size_t(std::floor(idx));
  size_t hi = std::min(lo + 1, v.size() - 1);
  return v[lo] + (v[hi] - v[lo]) * (idx - double(lo));
}

std::optional<double> psnr(double mse) {
  if (mse == 0) return std::nullopt;
  return 10.0 * std::log10(255.0 * 255.0 / mse);
}

double srgb_decode(double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); }
double lab_f(double t) {
  const double d = 6.0 / 29.0;
  return t > d * d * d ? std::cbrt(t) : t / (3 * d * d) + 4.0 / 29.0;
}
constexpr double kPi = 3.14159265358979323846;
double deg(double r) { return r * 180.0 / kPi; }
double rad(double d) { return d * kPi / 180.0; }

int resolve_threads(int t) {
  if (t > 0) return t;
  return int(std::clamp(std::thread::hardware_concurrency(), 1u, 8u));
}

double plane_mse(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b, int sample_bytes) {
  uint64_t s = 0;
  if (sample_bytes == 2) {
    const auto code = [](const std::vector<uint8_t>& p, size_t i) { return (int(p[i]) | int(p[i + 1]) << 8) >> 6; };
    for (size_t i = 0; i < a.size(); i += 2) {
      int d = code(a, i) - code(b, i);
      s += uint64_t(d * d);
    }
    return a.empty() ? 0.0 : double(s) / double(a.size() / 2) / 16.0;  // four codes of 10 bits are one of 8
  }
  for (size_t i = 0; i < a.size(); ++i) {
    int d = int(a[i]) - int(b[i]);
    s += uint64_t(d * d);
  }
  return a.empty() ? 0.0 : double(s) / double(a.size());
}
}  // namespace

size_t CodeDiff::over(int t) const {
  for (auto& [k, n] : pixels_over)
    if (k == t) return n;
  throw std::logic_error("CodeDiff::over: threshold " + std::to_string(t) + " was not measured");
}

CodeDiff diff_codes(const ImageU8& ref_in, const ImageU8& cand_in, const std::vector<int>& thresholds) {
  WithAlpha ra(ref_in), ca(cand_in);
  const ImageU8 &ref = *ra.img, &cand = *ca.img;
  same_shape(ref, cand);
  int c = ref.channels;
  CodeDiff d;
  d.width = ref.width;
  d.height = ref.height;
  d.channels = c;
  std::vector<size_t> over(thresholds.size(), 0);
  uint64_t sum = 0;
  for (int y = 0; y < ref.height; ++y)
    for (int x = 0; x < ref.width; ++x) {
      const uint8_t *a = ref.at(x, y), *b = cand.at(x, y);
      int m = 0;
      for (int k = 0; k < c; ++k) {
        int e = std::abs(int(a[k]) - int(b[k]));
        sum += uint64_t(e * e);
        m = std::max(m, e);
      }
      if (m > d.max_abs_code) {
        d.max_abs_code = m;
        d.worst_x = x;
        d.worst_y = y;
      }
      for (size_t t = 0; t < thresholds.size(); ++t) over[t] += m > thresholds[t];
    }
  size_t n = ref.pixels() * size_t(c);
  d.mse = n ? double(sum) / double(n) : 0.0;
  d.psnr_db = psnr(d.mse);
  for (size_t t = 0; t < thresholds.size(); ++t) d.pixels_over.push_back({thresholds[t], over[t]});
  return d;
}

std::vector<IsolatedPixel> pixels_beyond(const ImageU8& ref_in, const ImageU8& cand_in) {
  constexpr int beyond = 8;  // xbackend-3d's clause, word for word
  WithAlpha ra(ref_in), ca(cand_in);
  const ImageU8 &ref = *ra.img, &cand = *ca.img;
  same_shape(ref, cand);
  const int c = ref.channels;
  if (c > 4) throw std::runtime_error("pixels_beyond: at most four channels");
  auto diff = [&](int x, int y) {
    const uint8_t *a = ref.at(x, y), *b = cand.at(x, y);
    int m = 0;
    for (int k = 0; k < c; ++k) m = std::max(m, std::abs(int(a[k]) - int(b[k])));
    return m;
  };
  std::vector<IsolatedPixel> out;
  for (int y = 0; y < ref.height; ++y)
    for (int x = 0; x < ref.width; ++x) {
      const int code = diff(x, y);
      if (code <= beyond) continue;
      IsolatedPixel p;
      p.x = x;
      p.y = y;
      p.code = code;
      p.isolated = true;
      for (int dy = -1; dy <= 1; ++dy)
        for (int dx = -1; dx <= 1; ++dx) {
          const int nx = x + dx, ny = y + dy;
          if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 || nx >= ref.width || ny >= ref.height) continue;
          if (diff(nx, ny) > beyond) p.isolated = false;
        }
      for (int k = 0; k < c; ++k) {
        p.ref[size_t(k)] = ref.at(x, y)[k];
        p.cand[size_t(k)] = cand.at(x, y)[k];
      }
      out.push_back(p);
    }
  return out;
}

ImageU8 diff_heatmap(const ImageU8& ref_in, const ImageU8& cand_in) {
  WithAlpha ra(ref_in), ca(cand_in);
  const ImageU8 &ref = *ra.img, &cand = *ca.img;
  same_shape(ref, cand);
  int c = ref.channels;
  ImageU8 h{ref.width, ref.height, 3, std::vector<uint8_t>(ref.pixels() * 3)};
  for (size_t p = 0; p < ref.pixels(); ++p) {
    int m = 0;
    for (int k = 0; k < c; ++k)
      m = std::max(m, std::abs(int(ref.v[p * size_t(ref.channels) + size_t(k)]) - int(cand.v[p * size_t(cand.channels) + size_t(k)])));
    double t = std::min(1.0, m / 8.0);
    uint8_t rgb[3] = {uint8_t(std::lround(255 * std::clamp(2 * t, 0.0, 1.0))),
                      uint8_t(std::lround(255 * std::clamp(2 * t - 1, 0.0, 1.0))),
                      uint8_t(m > 0 ? std::lround(255 * (1 - t)) : 0)};
    if (m >= 1 && rgb[0] + rgb[1] + rgb[2] < 60) rgb[0] = 96, rgb[1] = 0, rgb[2] = 160;
    std::copy_n(rgb, 3, &h.v[p * 3]);
  }
  return h;
}

Bleed bleed(const ImageU8& ref_in, const ImageU8& cand_in, const ImageF32& cov, int erode) {
  WithAlpha ra(ref_in), ca(cand_in);
  const ImageU8 &ref = *ra.img, &cand = *ca.img;
  same_shape(ref, cand);
  if (cov.width != ref.width || cov.height != ref.height || cov.channels != 1)
    throw std::runtime_error("bleed: the union coverage must be one channel of the image's size");
  if (ref.channels < 3 || cand.channels < 3) throw std::runtime_error("bleed: colour images needed");
  int W = ref.width, H = ref.height;
  std::vector<uint8_t> full(size_t(W) * size_t(H)), m;
  for (size_t p = 0; p < full.size(); ++p) {
    if (!std::isfinite(cov.v[p]))
      throw std::runtime_error("bleed: non-finite coverage at pixel (" + std::to_string(p % size_t(W)) + ", " +
                               std::to_string(p / size_t(W)) + ")");
    full[p] = cov.v[p] >= 1.0f - 1e-6f;
  }
  m = full;
  for (int it = 0; it < erode; ++it) {
    std::vector<uint8_t> r(m.size(), 0);
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        bool all = true;
        for (int dy = -1; dy <= 1 && all; ++dy)
          for (int dx = -1; dx <= 1 && all; ++dx) {
            int xx = x + dx, yy = y + dy;
            all = xx >= 0 && yy >= 0 && xx < W && yy < H && m[size_t(yy) * size_t(W) + size_t(xx)];
          }
        r[size_t(y) * size_t(W) + size_t(x)] = all;
      }
    m.swap(r);
  }
  Bleed b;
  b.erode = erode;
  for (int pass = 0; pass < 2; ++pass) {
    const std::vector<uint8_t>& mask = pass == 0 ? m : full;
    std::array<int, 3>& bl = pass == 0 ? b.bleed_code : b.bleed_code_uneroded;
    size_t& count = pass == 0 ? b.interior_pixels : b.interior_pixels_uneroded;
    for (size_t p = 0; p < mask.size(); ++p) {
      if (!mask[p]) continue;
      ++count;
      const uint8_t *a = &ref.v[p * size_t(ref.channels)], *c = &cand.v[p * size_t(cand.channels)];
      for (int k = 0; k < 3; ++k) {
        bl[size_t(k)] = std::max(bl[size_t(k)], int(a[k]) - int(c[k]));
        if (pass == 0) b.interior_max_abs_code = std::max(b.interior_max_abs_code, std::abs(int(a[k]) - int(c[k])));
      }
    }
  }
  return b;
}

CoverageError coverage_error(const ImageF32& ref, const ImageF32& cand, int channel) {
  if (ref.channels != 1 || cand.width != ref.width || cand.height != ref.height || channel < 0 || channel >= cand.channels)
    throw std::runtime_error("coverage_error: sizes or channel do not match");
  CoverageError c;
  std::vector<double> edge;
  for (int y = 0; y < ref.height; ++y)
    for (int x = 0; x < ref.width; ++x) {
      double r = ref.at(x, y)[0], a = cand.at(x, y)[channel], e = std::fabs(a - r);
      if (!std::isfinite(r) || !std::isfinite(a))
        throw std::runtime_error("coverage_error: non-finite value at pixel (" + std::to_string(x) + ", " + std::to_string(y) + ")");
      if (e > c.max) {
        c.max = e;
        c.worst_x = x;
        c.worst_y = y;
      }
      if (r > 0 && r < 1) edge.push_back(e);
    }
  c.edge_pixels = edge.size();
  double s = 0;
  for (double e : edge) s += e * e;
  c.rms_edge = edge.empty() ? 0.0 : std::sqrt(s / double(edge.size()));
  c.p999_edge = quantile(std::move(edge), 0.999);
  return c;
}

Lab srgb8_to_lab(uint8_t r8, uint8_t g8, uint8_t b8) {
  double r = srgb_decode(r8 / 255.0), g = srgb_decode(g8 / 255.0), b = srgb_decode(b8 / 255.0);
  double X = 0.4124564 * r + 0.3575761 * g + 0.1804375 * b;
  double Y = 0.2126729 * r + 0.7151522 * g + 0.0721750 * b;
  double Z = 0.0193339 * r + 0.1191920 * g + 0.9503041 * b;
  double fx = lab_f(X / 0.95047), fy = lab_f(Y / 1.0), fz = lab_f(Z / 1.08883);
  return {116 * fy - 16, 500 * (fx - fy), 200 * (fy - fz)};
}

double ciede2000(const Lab& p, const Lab& q) {
  const double p25_7 = 6103515625.0;  // 25^7
  double C1 = std::hypot(p.a, p.b), C2 = std::hypot(q.a, q.b), Cb = 0.5 * (C1 + C2);
  double Cb7 = std::pow(Cb, 7), G = 0.5 * (1 - std::sqrt(Cb7 / (Cb7 + p25_7)));
  double a1 = (1 + G) * p.a, a2 = (1 + G) * q.a;
  double C1p = std::hypot(a1, p.b), C2p = std::hypot(a2, q.b);
  auto hue = [](double b, double a) {
    if (a == 0 && b == 0) return 0.0;
    double h = deg(std::atan2(b, a));
    return h < 0 ? h + 360 : h;
  };
  double h1 = hue(p.b, a1), h2 = hue(q.b, a2);
  double dL = q.L - p.L, dC = C2p - C1p, dh = 0;
  if (C1p * C2p != 0) {
    dh = h2 - h1;
    if (dh > 180)
      dh -= 360;
    else if (dh < -180)
      dh += 360;
  }
  double dH = 2 * std::sqrt(C1p * C2p) * std::sin(rad(dh / 2));
  double Lb = 0.5 * (p.L + q.L), Cbp = 0.5 * (C1p + C2p), hb;
  if (C1p * C2p == 0)
    hb = h1 + h2;
  else if (std::fabs(h1 - h2) <= 180)
    hb = 0.5 * (h1 + h2);
  else if (h1 + h2 < 360)
    hb = 0.5 * (h1 + h2 + 360);
  else
    hb = 0.5 * (h1 + h2 - 360);
  double T = 1 - 0.17 * std::cos(rad(hb - 30)) + 0.24 * std::cos(rad(2 * hb)) + 0.32 * std::cos(rad(3 * hb + 6)) -
             0.20 * std::cos(rad(4 * hb - 63));
  double dTheta = 30 * std::exp(-((hb - 275) / 25) * ((hb - 275) / 25));
  double Cbp7 = std::pow(Cbp, 7), RC = 2 * std::sqrt(Cbp7 / (Cbp7 + p25_7));
  double SL = 1 + 0.015 * (Lb - 50) * (Lb - 50) / std::sqrt(20 + (Lb - 50) * (Lb - 50));
  double SC = 1 + 0.045 * Cbp, SH = 1 + 0.015 * Cbp * T, RT = -std::sin(rad(2 * dTheta)) * RC;
  double l = dL / SL, c = dC / SC, h = dH / SH;
  return std::sqrt(l * l + c * c + h * h + RT * c * h);
}

DeltaE delta_e2000(const ImageU8& ref_in, const ImageU8& cand_in, double threshold) {
  WithAlpha ra(ref_in), ca(cand_in);
  const ImageU8 &ref = *ra.img, &cand = *ca.img;
  same_shape(ref, cand);
  if (ref.channels < 3 || cand.channels < 3) throw std::runtime_error("delta_e2000: colour images needed");
  DeltaE d;
  d.threshold = threshold;
  std::vector<double> all(ref.pixels());
  double sum = 0;
  for (size_t p = 0; p < ref.pixels(); ++p) {
    const uint8_t *a = &ref.v[p * size_t(ref.channels)], *b = &cand.v[p * size_t(cand.channels)];
    double e = (a[0] == b[0] && a[1] == b[1] && a[2] == b[2]) ? 0.0
                                                              : ciede2000(srgb8_to_lab(a[0], a[1], a[2]), srgb8_to_lab(b[0], b[1], b[2]));
    all[p] = e;
    sum += e;
    d.max = std::max(d.max, e);
    d.over += e > threshold;
  }
  d.mean = all.empty() ? 0.0 : sum / double(all.size());
  d.p99 = quantile(std::move(all), 0.99);
  return d;
}

EntityDiff entity_diff(const ImageU32& ref, const ImageU32& cand) {
  if (ref.width != cand.width || ref.height != cand.height || ref.channels != 1 || cand.channels != 1)
    throw std::runtime_error("entity_diff: one-channel buffers of equal size needed");
  EntityDiff e;
  e.pixels = ref.pixels();
  for (size_t p = 0; p < e.pixels; ++p) e.differing += ref.v[p] != cand.v[p];
  return e;
}

std::vector<YuvFrame> read_yuv_frames(const std::string& path, int w, int h, YuvLayout layout) {
  if (w <= 0 || h <= 0 || w % 2 || h % 2) throw std::runtime_error("yuv: width and height must be positive and even");
  std::vector<uint8_t> b = read_file(path);
  const size_t bytes = layout == YuvLayout::P010 ? 2 : 1;
  size_t ys = size_t(w) * size_t(h) * bytes, cs = ys / 4, fs = ys + 2 * cs;
  if (b.size() % fs) throw std::runtime_error(path + ": size is not a whole number of " + std::to_string(w) + "x" + std::to_string(h) + " 4:2:0 frames");
  std::vector<YuvFrame> out(b.size() / fs);
  for (size_t f = 0; f < out.size(); ++f) {
    const uint8_t* p = &b[f * fs];
    YuvFrame& F = out[f];
    F.sample_bytes = int(bytes);
    F.y.assign(p, p + ys);
    if (layout == YuvLayout::YUV420P) {
      F.u.assign(p + ys, p + ys + cs);
      F.v.assign(p + ys + cs, p + fs);
    } else {
      F.u.resize(cs);
      F.v.resize(cs);
      for (size_t i = 0; i < cs; ++i) {
        const size_t pair = i / bytes * 2 * bytes + i % bytes;
        F.u[i] = p[ys + pair];
        F.v[i] = p[ys + pair + bytes];
      }
    }
  }
  return out;
}

DecodeCompare decode_compare(const std::vector<YuvFrame>& src, const std::vector<YuvFrame>& dec, bool search, int window,
                             int threads, bool quality_detail) {
  DecodeCompare r;
  r.source_frames = src.size();
  r.decoded_frames = dec.size();
  r.searched = search;
  r.window = search ? window : 0;
  const YuvFrame* shape = !src.empty() ? &src[0] : !dec.empty() ? &dec[0] : nullptr;
  if (shape && (shape->y.empty() || shape->u.empty() || shape->v.empty())) throw std::runtime_error("yuv frame without samples");
  for (const auto* list : {&src, &dec})
    for (const auto& f : *list)
      if (f.y.size() != shape->y.size() || f.u.size() != shape->u.size() || f.v.size() != shape->v.size() ||
          f.sample_bytes != shape->sample_bytes)
        throw std::runtime_error("yuv frame sizes differ");
  const int sample_bytes = shape ? shape->sample_bytes : 1;
  if (quality_detail && sample_bytes != 1) throw std::runtime_error("yuv: the quality detail is for samples of 8 bits");
  size_t n = std::min(src.size(), dec.size());
  r.frames.resize(n);
  if (quality_detail) r.quality.resize(n);
  auto planes = [](const YuvFrame& f) { return std::array<const std::vector<uint8_t>*, 3>{&f.y, &f.u, &f.v}; };
  std::atomic<size_t> next{0};
  auto work = [&]() {
    for (size_t i; (i = next.fetch_add(1)) < n;) {
      DecodeCompare::Frame& F = r.frames[i];
      auto s = planes(src[i]), d = planes(dec[i]);
      for (int p = 0; p < 3; ++p) {
        F.own_mse[size_t(p)] = plane_mse(*s[size_t(p)], *d[size_t(p)], sample_bytes);
        F.plane_psnr_db[size_t(p)] = psnr(F.own_mse[size_t(p)]);
        F.best_other_mse[size_t(p)] = std::numeric_limits<double>::infinity();
        F.nearest_source[size_t(p)] = i;
      }
      if (quality_detail) {
        auto& q = r.quality[i];
        const auto prev_s = i ? planes(src[i - 1]) : s;
        const auto prev_d = i ? planes(dec[i - 1]) : d;
        if (i) q.source_held = true;
        for (size_t p = 0; p < 3; ++p) {
          const auto& a = *s[p];
          const auto& b = *d[p];
          uint64_t sum = 0;
          for (size_t k = 0; k < a.size(); ++k) {
            const int residual = int(b[k]) - int(a[k]);
            if (std::abs(residual) > q.peak_code[p]) {
              q.peak_code[p] = std::abs(residual);
              q.peak_sample[p] = k;
            }
            if (i) {
              if (a[k] != (*prev_s[p])[k]) q.source_held = false;
              const int delta = residual - (int((*prev_d[p])[k]) - int((*prev_s[p])[k]));
              sum += uint64_t(delta * delta);
            }
          }
          if (i) q.residual_delta_rms[p] = std::sqrt(double(sum) / double(a.size()));
        }
      }
      if (!search) continue;
      size_t lo = window > 0 && i > size_t(window) ? i - size_t(window) : 0;
      size_t hi = window > 0 ? std::min(src.size(), i + size_t(window) + 1) : src.size();
      std::array<double, 3> nearest = F.own_mse;
      for (size_t k = lo; k < hi; ++k) {
        if (k == i) continue;
        auto o = planes(src[k]);
        for (int p = 0; p < 3; ++p) {
          double m = plane_mse(*o[size_t(p)], *d[size_t(p)], sample_bytes);
          double& best = F.best_other_mse[size_t(p)];
          if (m < best) best = m;
          if (m < nearest[size_t(p)]) {
            nearest[size_t(p)] = m;
            F.nearest_source[size_t(p)] = k;
          }
        }
      }
    }
  };
  int T = std::min<int>(resolve_threads(threads), int(std::max<size_t>(n, 1)));
  std::vector<std::thread> pool;
  for (int t = 1; t < T; ++t) pool.emplace_back(work);
  work();
  for (auto& t : pool) t.join();
  r.bit_exact = n > 0 && src.size() == dec.size();
  r.all_nearest_own = search && n > 0;
  for (const auto& F : r.frames)
    for (int p = 0; p < 3; ++p) {
      if (const auto& v = F.plane_psnr_db[size_t(p)]) {
        r.bit_exact = false;
        r.min_plane_psnr_db = r.min_plane_psnr_db ? std::min(*r.min_plane_psnr_db, *v) : *v;
      }
      if (!(F.own_mse[size_t(p)] < F.best_other_mse[size_t(p)])) r.all_nearest_own = false;
    }
  return r;
}

std::vector<std::pair<long long, long long>> read_timestamps(const std::string& path) {
  std::vector<uint8_t> b = read_file(path);
  std::string text(b.begin(), b.end());
  std::vector<std::pair<long long, long long>> out;
  size_t pos = 0;
  int line = 0;
  while (pos < text.size()) {
    size_t e = text.find('\n', pos);
    std::string l = text.substr(pos, e == std::string::npos ? std::string::npos : e - pos);
    pos = e == std::string::npos ? text.size() : e + 1;
    ++line;
    if (l.find_first_not_of(" \t\r") == std::string::npos) continue;
    long long pts = 1, num = 0, den = 1;
    char tail = 0;
    auto where = [&]() { return path + ":" + std::to_string(line) + ": "; };
    errno = 0;
    if (std::sscanf(l.c_str(), "%lld %lld/%lld %c", &pts, &num, &den, &tail) == 3) {
      if (num <= 0) throw std::runtime_error(where() + "the time base must be positive");
    } else if (std::sscanf(l.c_str(), "%lld/%lld %c", &num, &den, &tail) == 2) {
      pts = 1;
    } else {
      throw std::runtime_error(where() + "expected 'PTS NUM/DEN' or 'NUM/DEN'");
    }
    if (errno == ERANGE) throw std::runtime_error(where() + "a value is out of range");
    if (den <= 0) throw std::runtime_error(where() + "the denominator must be positive");
    __int128 n = __int128(pts) * num, d = den;
    __int128 a = n < 0 ? -n : n, g = d;
    while (a) {
      __int128 t = g % a;
      g = a;
      a = t;
    }
    n /= g;
    d /= g;
    if (n > __int128(std::numeric_limits<long long>::max()) || n < __int128(std::numeric_limits<long long>::min()))
      throw std::runtime_error(where() + "the time is out of range");
    out.push_back({(long long)n, (long long)d});
  }
  return out;
}

bool Verdict::pass() const {
  for (const auto& c : checks)
    if (!c.pass) return false;
  return true;
}

std::vector<std::string> image_profiles() { return {"within-1", "xbackend-3d", "psnr-48", "f-abut-white"}; }
std::vector<std::string> coverage_profiles() { return {"f-coverage"}; }
std::vector<std::string> decode_profiles() { return {"decode", "decode-scene", "lossless"}; }

namespace {
void psnr_at_least(const CodeDiff& d, double bar, Verdict& out) {
  bool ok = !d.psnr_db || *d.psnr_db >= bar;
  out.checks.push_back({"psnr_db >= " + fmt("%g", bar), ok, d.psnr_db ? fmt("%.3f dB", *d.psnr_db) : "identical"});
}
}  // namespace

bool apply_image_profile(const std::string& p, const CodeDiff& d, const std::optional<Bleed>& b,
                         const std::optional<EntityDiff>& e, Verdict& out, const std::vector<IsolatedPixel>* beyond8) {
  if (p == "within-1") {
    out.checks.push_back({"max_abs_code <= 1", d.max_abs_code <= 1, std::to_string(d.max_abs_code)});
  } else if (p == "xbackend-3d") {
    size_t px = size_t(d.width) * size_t(d.height);
    double frac = px ? double(d.over(1)) / double(px) : 0.0;
    out.checks.push_back({"fraction of pixels beyond 1 code <= 0.0001", frac <= 1e-4, fmt("%.6g", frac)});
    if (beyond8) {
      if (beyond8->size() != d.over(8)) throw std::runtime_error("the pixels beyond 8 codes are not of this comparison's images");
      const size_t clustered = size_t(std::count_if(beyond8->begin(), beyond8->end(), [](const IsolatedPixel& p) { return !p.isolated; }));
      out.checks.push_back({"none beyond 8 codes except an isolated pixel", clustered == 0,
                            std::to_string(d.max_abs_code) + " max; " + std::to_string(beyond8->size() - clustered) +
                                " isolated, " + std::to_string(clustered) + " not"});
    } else {
      out.checks.push_back({"max_abs_code <= 8", d.max_abs_code <= 8, std::to_string(d.max_abs_code)});
    }
    if (!e) throw std::runtime_error("profile xbackend-3d needs the entity measure (--entity)");
    if (e->pixels != px) throw std::runtime_error("the entity buffers are not the colour frame's size");
    out.checks.push_back({"entity fraction differing <= 0.00001", e->fraction() <= 1e-5, fmt("%.6g", e->fraction())});
  } else if (p == "psnr-48") {
    psnr_at_least(d, 48.0, out);
  } else if (p == "f-abut-white") {
    if (!b) throw std::runtime_error("profile f-abut-white needs the bleed measure (--interior)");
    if (b->erode != 1) throw std::runtime_error("profile f-abut-white is registered with an erosion of 1 pixel");
    out.checks.push_back({"zero bleed on the eroded interior", b->zero_bleed(),
                          std::to_string(b->bleed_code[0]) + "," + std::to_string(b->bleed_code[1]) + "," +
                              std::to_string(b->bleed_code[2]) + " over " + std::to_string(b->interior_pixels) + " px"});
    psnr_at_least(d, 48.0, out);
  } else {
    return false;
  }
  return true;
}

bool apply_coverage_profile(const std::string& p, const CoverageError& c, Verdict& out) {
  if (p != "f-coverage") return false;
  out.checks.push_back({"coverage error max <= 0.12", c.max <= 0.12, fmt("%.5f", c.max)});
  out.checks.push_back({"coverage error RMS over edge pixels <= 0.025", c.rms_edge <= 0.025, fmt("%.5f", c.rms_edge)});
  return true;
}

bool apply_decode_profile(const std::string& p, const DecodeCompare& d, Verdict& out) {
  auto count = [&]() {
    out.checks.push_back({"frame counts equal and non-zero", d.source_frames == d.decoded_frames && d.decoded_frames > 0,
                          std::to_string(d.source_frames) + " sources, " + std::to_string(d.decoded_frames) + " decoded"});
  };
  auto planes = [&]() {
    bool ok = d.decoded_frames > 0 && (!d.min_plane_psnr_db || *d.min_plane_psnr_db >= 35.0);
    out.checks.push_back({"every plane >= 35 dB", ok, d.min_plane_psnr_db ? fmt("min %.3f dB", *d.min_plane_psnr_db) : "identical"});
  };
  if (p == "decode") {
    if (!d.searched || d.window != 0)
      throw std::runtime_error("profile decode needs the nearest-source search over every source (no --window)");
    count();
    planes();
    out.checks.push_back({"every plane nearest its own source", d.all_nearest_own, ""});
  } else if (p == "decode-scene") {
    if (!d.timestamps_equal) throw std::runtime_error("profile decode-scene needs the timestamps (--timestamps)");
    count();
    out.checks.push_back({"timestamps exact", *d.timestamps_equal, ""});
    planes();
  } else if (p == "lossless") {
    count();
    out.checks.push_back({"bit for bit", d.bit_exact, ""});
  } else {
    return false;
  }
  return true;
}

}  // namespace palladion::reference
