// See s1util.h.
#include "s1util.h"

#include <zlib.h>
#include <sys/resource.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

namespace {

// ---- persistent thread pool: parallel_for(n, f) runs f(0..n-1) on all workers + caller ----
class Pool {
 public:
  void init(int n) {
    if (n <= 0) n = int(std::thread::hardware_concurrency());
    if (n < 1) n = 1;
    stop_all();
    nthreads_ = n;
    for (int i = 1; i < n; i++) workers_.emplace_back([this] { loop(); });
  }
  int threads() const { return nthreads_; }
  // Safe to call from several threads: a caller that finds the pool busy runs its loop serially.
  void parallel_for(int n, const std::function<void(int)>& f) {
    if (n <= 0) return;
    std::unique_lock<std::mutex> busy(busy_, std::try_to_lock);
    if (!busy.owns_lock() || nthreads_ <= 1 || n == 1) { for (int i = 0; i < n; i++) f(i); return; }
    {
      std::lock_guard<std::mutex> lk(m_);
      job_ = &f; n_ = n; next_.store(0); active_ = nthreads_ - 1; gen_++;
    }
    cv_.notify_all();
    run();
    std::unique_lock<std::mutex> lk(m_);
    done_cv_.wait(lk, [this] { return active_ == 0; });
    job_ = nullptr;
  }
  ~Pool() { stop_all(); }

 private:
  void run() {
    for (;;) {
      int i = next_.fetch_add(1);
      if (i >= n_) break;
      (*job_)(i);
    }
  }
  void loop() {
    uint64_t seen = 0;
    for (;;) {
      {
        std::unique_lock<std::mutex> lk(m_);
        cv_.wait(lk, [&] { return quit_ || gen_ != seen; });
        if (quit_) return;
        seen = gen_;
      }
      run();
      std::lock_guard<std::mutex> lk(m_);
      if (--active_ == 0) done_cv_.notify_one();
    }
  }
  void stop_all() {
    { std::lock_guard<std::mutex> lk(m_); quit_ = true; }
    cv_.notify_all();
    for (auto& t : workers_) t.join();
    workers_.clear();
    quit_ = false;
  }
  std::vector<std::thread> workers_;
  std::mutex m_, busy_;
  std::condition_variable cv_, done_cv_;
  const std::function<void(int)>* job_ = nullptr;
  std::atomic<int> next_{0};
  int n_ = 0, active_ = 0, nthreads_ = 1;
  uint64_t gen_ = 0;
  bool quit_ = false;
};

Pool& pool() {
  static Pool p;
  return p;
}

// Discrete kernel h[m], m in [lo, hi], for out(x) = sum_m h[m] * in(x - m): the PDL Gaussian
// (radius ceil(3 sigma), normalised) followed by a shift. A fractional shift is bilinear
// resampling (PDL-FORMAT: shadow_out(p) = bilinear(shadow, p - d)), i.e. the Gaussian convolved
// with the 2-tap kernel [1 - f, f].
struct Kernel {
  int lo = 0, hi = 0;
  std::vector<float> w;
};
Kernel make_kernel(float sigma, float shift) {
  std::vector<double> g;
  int r = 0;
  if (sigma > 0.f) {
    r = int(std::ceil(3.0 * sigma));
    double sum = 0;
    for (int j = -r; j <= r; j++) { double v = std::exp(-double(j) * j / (2.0 * double(sigma) * sigma)); g.push_back(v); sum += v; }
    for (double& v : g) v /= sum;
  } else {
    g = {1.0};
  }
  const double fl = std::floor(double(shift)), f = double(shift) - fl;
  Kernel k;
  k.lo = int(fl) - r;
  k.hi = int(fl) + r + (f > 0 ? 1 : 0);
  k.w.assign(size_t(k.hi - k.lo + 1), 0.f);
  for (int j = 0; j <= 2 * r; j++) {
    k.w[j] += float((1.0 - f) * g[j]);
    if (f > 0) k.w[j + 1] += float(f * g[j]);
  }
  return k;
}

// Separable convolution of C channels (C=4: all; C=1: alpha byte only) of an 8-bit image.
// Processes vertical strips in parallel; for every output row of a strip calls
// emit(y, x0, x1, vals) with vals = (x1-x0)*C floats (0..255 scale), or vals = nullptr when the
// whole row segment is zero. Rows of zeros are skipped in both passes.
template <int C, class Emit>
void sep_conv(const uint8_t* src, int w, int h, size_t stride, const Kernel& kx, const Kernel& ky,
              Emit emit) {
  const int nt = pool().threads();
  int sw = (w + 2 * nt - 1) / (2 * nt);              // >= 2 strips per thread
  sw = std::max(C == 4 ? 16 : 64, std::min(C == 4 ? 64 : 256, (sw + 15) & ~15));
  const int nstrips = (w + sw - 1) / sw;
  pool().parallel_for(nstrips, [&](int s) {
    const int x0 = s * sw, x1 = std::min(w, x0 + sw), n = x1 - x0;
    // input columns needed: [x0 - hi, x1 - 1 - lo]
    const int ix0 = x0 - kx.hi, ix1 = x1 - 1 - kx.lo;
    const int in_n = ix1 - ix0 + 1;
    std::vector<float> row(size_t(in_n) * C);
    std::unique_ptr<float[]> T(new float[size_t(h) * n * C]);
    std::vector<int> nz(size_t(h) + 1, 0);  // prefix count of non-zero rows of T
    std::vector<float> acc(size_t(n) * C);
    const int ntap = int(kx.w.size());
    const int cx0 = std::max(0, ix0), cx1 = std::min(w - 1, ix1);
    // horizontal pass, all rows
    for (int y = 0; y < h; y++) {
      const uint8_t* srow = src + size_t(y) * stride;
      bool any = false;
      if (C == 4) {
        const uint32_t* p = reinterpret_cast<const uint32_t*>(srow);
        for (int x = cx0; x <= cx1 && !any; x++) any = p[x] != 0;
      } else {
        for (int x = cx0; x <= cx1 && !any; x++) any = srow[size_t(x) * 4 + 3] != 0;
      }
      nz[y + 1] = nz[y] + (any ? 1 : 0);
      if (!any) continue;
      for (int i = 0; i < in_n; i++) {
        int x = ix0 + i;
        if (x < 0 || x >= w) {
          for (int c = 0; c < C; c++) row[size_t(i) * C + c] = 0.f;
        } else if (C == 4) {
          const uint8_t* p = srow + size_t(x) * 4;
          for (int c = 0; c < 4; c++) row[size_t(i) * 4 + c] = float(p[c]);
        } else {
          row[i] = float(srow[size_t(x) * 4 + 3]);
        }
      }
      float* a = &T[size_t(y) * n * C];
      std::fill(a, a + n * C, 0.f);
      // out(x) = sum_m h[m] in(x - m): in index (x - m) - ix0
      for (int j = 0; j < ntap; j++) {
        const int m = kx.lo + j;
        const float wj = kx.w[j];
        const float* in = &row[size_t(x0 - m - ix0) * C];
        for (int i = 0; i < n * C; i++) a[i] += wj * in[i];
      }
    }
    // vertical pass: out(y) = sum_m h[m] T(y - m), rows y - hi .. y - lo
    const int ntapy = int(ky.w.size());
    for (int y = 0; y < h; y++) {
      const int r0 = std::max(0, y - ky.hi), r1 = std::min(h - 1, y - ky.lo);
      if (r0 > r1 || nz[r1 + 1] - nz[r0] == 0) { emit(y, x0, x1, nullptr); continue; }
      std::fill(acc.begin(), acc.end(), 0.f);
      for (int j = 0; j < ntapy; j++) {
        const int sy = y - (ky.lo + j);
        if (sy < 0 || sy >= h || nz[sy + 1] == nz[sy]) continue;
        const float wj = ky.w[j];
        const float* in = &T[size_t(sy) * n * C];
        float* a = acc.data();
        for (int i = 0; i < n * C; i++) a[i] += wj * in[i];
      }
      emit(y, x0, x1, acc.data());
    }
  });
}

// Copy rows back into the image in parallel.
void copy_back(uint8_t* px, const uint8_t* out, int w, int h, size_t stride) {
  const int chunk = 64;
  pool().parallel_for((h + chunk - 1) / chunk, [&](int c) {
    for (int y = c * chunk; y < std::min(h, (c + 1) * chunk); y++)
      std::memcpy(px + size_t(y) * stride, out + size_t(y) * stride, size_t(w) * 4);
  });
}

bool filter_log() {
  static const bool on = getenv("S1_FILTER_LOG") != nullptr;
  return on;
}

inline uint8_t q8(float v) {
  v = v + 0.5f;
  if (v <= 0.f) return 0;
  if (v >= 255.f) return 255;
  return uint8_t(v);
}

}  // namespace

extern "C" {

void s1_pool_init(int nthreads) { pool().init(nthreads); }
int s1_pool_threads(void) { return pool().threads(); }

void s1_blur(uint8_t* px, int w, int h, size_t stride, float sigma) {
  if (w <= 0 || h <= 0 || !(sigma > 0.f)) return;
  const double t0 = s1_now_ms();
  Kernel k = make_kernel(sigma, 0.f);
  std::unique_ptr<uint8_t[]> out(new uint8_t[size_t(h) * stride]);
  sep_conv<4>(px, w, h, stride, k, k, [&](int y, int x0, int x1, const float* v) {
    uint8_t* d = out.get() + size_t(y) * stride + size_t(x0) * 4;
    const int n = (x1 - x0) * 4;
    if (!v) { std::memset(d, 0, size_t(n)); return; }
    for (int i = 0; i < n; i++) d[i] = q8(v[i]);
    // keep premultiplied invariant (rounding can push a colour 1 above alpha)
    for (int i = 0; i < x1 - x0; i++) {
      uint8_t a = d[i * 4 + 3];
      for (int c = 0; c < 3; c++) d[i * 4 + c] = std::min(d[i * 4 + c], a);
    }
  });
  copy_back(px, out.get(), w, h, stride);
  if (filter_log()) fprintf(stderr, "blur %dx%d sigma %.2f taps %zu: %.2f ms\n", w, h, sigma, k.w.size(), s1_now_ms() - t0);
}

void s1_drop_shadow(uint8_t* px, int w, int h, size_t stride, float sigma, float dx, float dy,
                    const float color[4]) {
  if (w <= 0 || h <= 0) return;
  const double t0 = s1_now_ms();
  Kernel kx = make_kernel(sigma, dx), ky = make_kernel(sigma, dy);
  std::unique_ptr<uint8_t[]> out(new uint8_t[size_t(h) * stride]);
  const float sc[4] = {color[0] / 255.f, color[1] / 255.f, color[2] / 255.f, color[3] / 255.f};
  sep_conv<1>(px, w, h, stride, kx, ky, [&](int y, int x0, int x1, const float* v) {
    const uint8_t* s = px + size_t(y) * stride;
    uint8_t* d = out.get() + size_t(y) * stride;
    if (!v) { std::memcpy(d + size_t(x0) * 4, s + size_t(x0) * 4, size_t(x1 - x0) * 4); return; }
    for (int x = x0; x < x1; x++) {
      const float sa = v[x - x0];  // blurred alpha, 0..255
      const uint8_t* p = s + size_t(x) * 4;
      const float inv = 1.f - p[3] / 255.f;
      uint8_t* q = d + size_t(x) * 4;
      for (int c = 0; c < 4; c++) q[c] = q8(float(p[c]) + sa * sc[c] * inv);
      for (int c = 0; c < 3; c++) q[c] = std::min(q[c], q[3]);
    }
  });
  copy_back(px, out.get(), w, h, stride);
  if (filter_log()) fprintf(stderr, "shadow %dx%d sigma %.2f taps %zu: %.2f ms\n", w, h, sigma, kx.w.size(), s1_now_ms() - t0);
}

void s1_downsample(const uint8_t* src, int sw, int sh, size_t sstride, int k, int bgra, float* dst) {
  const int dw = sw / k, dh = sh / k;
  const float norm = 1.f / (255.f * k * k);
  const int c0 = bgra ? 2 : 0, c2 = bgra ? 0 : 2;
  pool().parallel_for(dh, [&](int y) {
    std::vector<uint32_t> acc(size_t(dw) * 4);
    for (int j = 0; j < k; j++) {
      const uint8_t* s = src + size_t(y * k + j) * sstride;
      for (int x = 0; x < dw; x++) {
        uint32_t a0 = 0, a1 = 0, a2 = 0, a3 = 0;
        const uint8_t* p = s + size_t(x) * k * 4;
        for (int i = 0; i < k; i++) { a0 += p[0]; a1 += p[1]; a2 += p[2]; a3 += p[3]; p += 4; }
        acc[x * 4 + 0] += a0; acc[x * 4 + 1] += a1; acc[x * 4 + 2] += a2; acc[x * 4 + 3] += a3;
      }
    }
    float* d = dst + size_t(y) * dw * 4;
    for (int x = 0; x < dw; x++) {
      d[x * 4 + 0] = acc[x * 4 + c0] * norm;
      d[x * 4 + 1] = acc[x * 4 + 1] * norm;
      d[x * 4 + 2] = acc[x * 4 + c2] * norm;
      d[x * 4 + 3] = acc[x * 4 + 3] * norm;
    }
  });
}

void s1_sample_alpha4(const uint8_t* src, int sw, int sh, size_t sstride, int k, float* dst) {
  static const float P[4][2] = {{0.375f, 0.125f}, {0.875f, 0.375f}, {0.125f, 0.625f}, {0.625f, 0.875f}};
  const int dw = sw / k, dh = sh / k;
  int ox[4], oy[4];
  for (int m = 0; m < 4; m++) { ox[m] = int(std::floor(P[m][0] * k)); oy[m] = int(std::floor(P[m][1] * k)); }
  pool().parallel_for(dh, [&](int y) {
    for (int x = 0; x < dw; x++)
      for (int m = 0; m < 4; m++)
        dst[(size_t(y) * dw + x) * 4 + m] = src[size_t(y * k + oy[m]) * sstride + size_t(x * k + ox[m]) * 4 + 3] / 255.f;
  });
}

void s1_mul_mask(uint8_t* px, const uint8_t* mask, int w, int h, size_t stride, size_t mstride) {
  pool().parallel_for(h, [&](int y) {
    uint8_t* p = px + size_t(y) * stride;
    const uint8_t* m = mask + size_t(y) * mstride;
    for (int x = 0; x < w; x++) {
      const uint32_t a = m[x * 4 + 3];
      for (int c = 0; c < 4; c++) p[x * 4 + c] = uint8_t((p[x * 4 + c] * a + 127) / 255);
    }
  });
}

static void be32(std::vector<uint8_t>& v, uint32_t x) {
  v.push_back(x >> 24); v.push_back(x >> 16); v.push_back(x >> 8); v.push_back(x);
}
static void chunk(FILE* f, const char* type, const uint8_t* data, size_t n) {
  std::vector<uint8_t> hdr;
  be32(hdr, uint32_t(n));
  hdr.insert(hdr.end(), type, type + 4);
  fwrite(hdr.data(), 1, 8, f);
  if (n) fwrite(data, 1, n, f);
  uLong crc = crc32(0, (const Bytef*)type, 4);
  if (n) crc = crc32(crc, data, uInt(n));
  std::vector<uint8_t> c;
  be32(c, uint32_t(crc));
  fwrite(c.data(), 1, 4, f);
}

int s1_write_png(const char* path, const float* rgba, int w, int h) {
  std::vector<uint8_t> raw(size_t(h) * (size_t(w) * 4 + 1));
  for (int y = 0; y < h; y++) {
    uint8_t* r = &raw[size_t(y) * (size_t(w) * 4 + 1)];
    r[0] = 0;
    for (int x = 0; x < w; x++) {
      const float* p = rgba + (size_t(y) * w + x) * 4;
      float a = p[3];
      for (int c = 0; c < 3; c++) r[1 + x * 4 + c] = a > 0 ? q8(std::min(1.f, p[c] / a) * 255.f) : 0;
      r[1 + x * 4 + 3] = q8(a * 255.f);
    }
  }
  uLongf zn = compressBound(uLong(raw.size()));
  std::vector<uint8_t> z(zn);
  if (compress2(z.data(), &zn, raw.data(), uLong(raw.size()), 1) != Z_OK) return -1;
  FILE* f = fopen(path, "wb");
  if (!f) return -1;
  static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
  fwrite(sig, 1, 8, f);
  std::vector<uint8_t> ih;
  be32(ih, uint32_t(w)); be32(ih, uint32_t(h));
  ih.push_back(8); ih.push_back(6); ih.push_back(0); ih.push_back(0); ih.push_back(0);
  chunk(f, "IHDR", ih.data(), ih.size());
  chunk(f, "IDAT", z.data(), zn);
  chunk(f, "IEND", nullptr, 0);
  fclose(f);
  return 0;
}

int s1_write_f32(const char* path, const float* rgba, int w, int h) {
  FILE* f = fopen(path, "wb");
  if (!f) return -1;
  size_t n = size_t(w) * h * 4;
  size_t k = fwrite(rgba, sizeof(float), n, f);
  fclose(f);
  return k == n ? 0 : -1;
}

double s1_now_ms(void) {
  using namespace std::chrono;
  return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

double s1_peak_rss_mb(void) {
  struct rusage ru;
  getrusage(RUSAGE_SELF, &ru);
#ifdef __APPLE__
  return double(ru.ru_maxrss) / (1024.0 * 1024.0);
#else
  return double(ru.ru_maxrss) / 1024.0;
#endif
}

}  // extern "C"
