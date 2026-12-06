// CPU implementation of the strip-buffer resolve. Mirrors shaders/resolve.slang op for op
// (same fragment capacity, same merge policy) so GPU output can be checked against it, and
// with a large fragment capacity it is the exact per-sample composite of the masks.
#include "resolve_cpu.h"
#include "filter_plan.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace s1 {

static inline void unpack8(uint32_t v, float c[4]) { for (int i = 0; i < 4; i++) c[i] = float((v >> (8 * i)) & 255) / 255.f; }
static inline uint32_t pack8(const float c[4]) {
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) v |= uint32_t(std::lround(std::min(1.f, std::max(0.f, c[i])) * 255.f)) << (8 * i);
  return v;
}

static float spread_t(float t, uint32_t spread) {
  if (spread == 1) { float u = std::fmod(std::fabs(t), 2.f); return u > 1.f ? 2.f - u : u; }
  if (spread == 2) return t - std::floor(t);
  return std::min(1.f, std::max(0.f, t));
}

static void ramp_sample(const std::vector<uint32_t>& ramps, uint32_t base, float t, float c[4]) {
  float x = t * 255.f;
  int i0 = std::min(254, std::max(0, int(std::floor(x))));
  float f = std::min(1.f, std::max(0.f, x - float(i0)));
  float a[4], b[4];
  unpack8(ramps[base + i0], a); unpack8(ramps[base + i0 + 1], b);
  for (int k = 0; k < 4; k++) c[k] = a[k] + (b[k] - a[k]) * f;
}

// Paint colour at a pixel centre (premultiplied). b4 receives the per-sample alpha of image paints.
static void eval_paint(const FrameBuffers& fb, const std::vector<uint32_t>* images, const GpuPaint& p, int px, int py,
                       float c[4], float b4[4], bool& has_b4) {
  has_b4 = false;
  uint32_t kind = p.kind & 255;
  float x = px + 0.5f, y = py + 0.5f;
  if (kind == PK_SOLID) { memcpy(c, p.color, 16); return; }
  if (kind == PK_IMAGE) {
    int lx = px - int(p.g0[0]), ly = py - int(p.g0[1]), w = int(p.g0[2]), h = int(p.g0[3]);
    if (lx < 0 || ly < 0 || lx >= w || ly >= h || !images) { c[0] = c[1] = c[2] = c[3] = 0; return; }
    size_t idx = p.ramp + 2 * (size_t(ly) * w + lx);
    unpack8((*images)[idx], c);
    for (int k = 0; k < 4; k++) c[k] *= p.opacity;
    if (p.image_b4) { unpack8((*images)[idx + 1], b4); for (int k = 0; k < 4; k++) b4[k] *= p.opacity; has_b4 = true; }
    return;
  }
  float t;
  if (kind == PK_LINEAR) t = p.g0[0] * x + p.g0[1] * y + p.g0[2];
  else {
    float qx = p.g0[0] * x + p.g0[1] * y + p.g0[2], qy = p.g1[0] * x + p.g1[1] * y + p.g1[2];
    float cx = p.g2[0], cy = p.g2[1], r = p.g2[2], fx = p.g3[0], fy = p.g3[1], fr = p.g3[2];
    float dcx = cx - fx, dcy = cy - fy, dr = r - fr, pfx = qx - fx, pfy = qy - fy;
    float a = dcx * dcx + dcy * dcy - dr * dr, b = pfx * dcx + pfy * dcy + fr * dr, cc = pfx * pfx + pfy * pfy - fr * fr;
    if (std::fabs(a) < 1e-6f) {
      if (b == 0) { c[0] = c[1] = c[2] = c[3] = 0; return; }
      t = cc / (2 * b);
    } else {
      float disc = b * b - a * cc;
      if (disc < 0) { c[0] = c[1] = c[2] = c[3] = 0; return; }
      float s = std::sqrt(disc), t1 = (b + s) / a, t2 = (b - s) / a;
      t = std::max(t1, t2);
      if (fr + t * dr < 0) t = std::min(t1, t2);
      if (fr + t * dr < 0) { c[0] = c[1] = c[2] = c[3] = 0; return; }
    }
  }
  t = spread_t(t, (p.kind >> 16) & 3);
  ramp_sample(fb.ramps, p.ramp, t, c);
  for (int k = 0; k < 4; k++) c[k] *= p.opacity;
}

static inline int popc(const uint32_t* m, int n) { int s = 0; for (int i = 0; i < n; i++) s += __builtin_popcount(m[i]); return s; }

struct PixelState {
  int mw, kf;
  uint32_t fm[64][8];
  float fc[64][4];
  uint32_t clip[8];
  float clip_alpha;
  float b4[4];
  uint64_t overflows = 0;
};

static void blend(float* dst, const float* c) { float k = 1 - c[3]; for (int i = 0; i < 4; i++) dst[i] = c[i] + k * dst[i]; }

// Apply paint colour c on samples M (opaque: every covered sample becomes exactly c).
static void apply_mask(PixelState& s, const uint32_t* M, const float* c, bool opaque) {
  const int mw = s.mw, kf = s.kf;
  bool anyM = false;
  for (int w = 0; w < mw; w++) anyM |= M[w] != 0;
  if (!anyM) return;
  if (opaque) {
    int same = -1, freeslot = -1;
    for (int f = 0; f < kf; f++) {
      bool nz = false;
      for (int w = 0; w < mw; w++) { s.fm[f][w] &= ~M[w]; nz |= s.fm[f][w] != 0; }
      if (nz && same < 0 && memcmp(s.fc[f], c, 16) == 0) same = f;
      if (!nz && freeslot < 0) freeslot = f;
    }
    int g = same >= 0 ? same : freeslot;
    if (g < 0) {  // overflow: merge into the fragment of nearest colour
      float best = 1e30f;
      for (int f = 0; f < kf; f++) {
        float d = 0; for (int i = 0; i < 4; i++) d += (s.fc[f][i] - c[i]) * (s.fc[f][i] - c[i]);
        if (d < best) { best = d; g = f; }
      }
      int pg = popc(s.fm[g], mw), pm = popc(M, mw);
      for (int i = 0; i < 4; i++) s.fc[g][i] = (s.fc[g][i] * pg + c[i] * pm) / float(pg + pm);
      for (int w = 0; w < mw; w++) s.fm[g][w] |= M[w];
      s.overflows++;
      return;
    }
    if (g == freeslot) memcpy(s.fc[g], c, 16);
    for (int w = 0; w < mw; w++) s.fm[g][w] |= M[w];
    return;
  }
  uint32_t occ = 0;
  for (int f = 0; f < kf; f++) { bool nz = false; for (int w = 0; w < mw; w++) nz |= s.fm[f][w] != 0; if (nz) occ |= 1u << f; }
  uint32_t taken = occ;
  for (int f = 0; f < kf; f++) {
    if (!((occ >> f) & 1)) continue;
    uint32_t in[8], outm[8]; bool anyin = false, anyout = false;
    for (int w = 0; w < mw; w++) { in[w] = s.fm[f][w] & M[w]; outm[w] = s.fm[f][w] & ~M[w]; anyin |= in[w] != 0; anyout |= outm[w] != 0; }
    if (!anyin) continue;
    float nc[4]; memcpy(nc, s.fc[f], 16); blend(nc, c);
    if (!anyout) { memcpy(s.fc[f], nc, 16); continue; }
    int g = -1;
    for (int k = 0; k < kf; k++) if (!((taken >> k) & 1)) { g = k; break; }
    if (g >= 0) {
      taken |= 1u << g;
      memcpy(s.fm[g], in, 4 * mw); memcpy(s.fc[g], nc, 16);
      memcpy(s.fm[f], outm, 4 * mw);
    } else {
      int pi = popc(in, mw), po = popc(outm, mw);
      for (int i = 0; i < 4; i++) s.fc[f][i] = (s.fc[f][i] * po + nc[i] * pi) / float(pi + po);
      s.overflows++;
    }
  }
}

static void apply_all(PixelState& s, const float* c, bool opaque) {  // full coverage, no clip
  if (opaque) {
    for (int f = 0; f < s.kf; f++) for (int w = 0; w < s.mw; w++) s.fm[f][w] = 0;
    for (int w = 0; w < s.mw; w++) s.fm[0][w] = ~0u;
    memcpy(s.fc[0], c, 16);
    return;
  }
  for (int f = 0; f < s.kf; f++) blend(s.fc[f], c);
}

static void b4_update(PixelState& s, float a, unsigned bits, const float* ib4, bool has_ib4) {
  for (int k = 0; k < 4; k++) {
    if (!((bits >> k) & 1)) continue;
    float ak = has_ib4 ? ib4[k] : a;
    s.b4[k] = ak + (1 - ak) * s.b4[k];
  }
}

void resolve_target_cpu(const FrameBuffers& fb, int ti, const std::vector<uint32_t>* images, int kf,
                        std::vector<float>& out_rgba, std::vector<float>& out_b4, uint64_t* overflows, ThreadPool* pool) {
  const Target& T = fb.targets[ti];
  const int w = T.x1 - T.x0, h = T.y1 - T.y0;
  out_rgba.assign(size_t(w) * h * 4, 0.f);
  out_b4.assign(size_t(w) * h * 4, 0.f);
  const int mw = fb.mw32 == 0 ? 2 : fb.mw32;  // analytic buffers resolve with the 64-sample simple kernel's clip width
  const bool analytic = fb.mw32 == 0;
  int msb[4];
  for (int k = 0; k < 4; k++) msb[k] = int((fb.msaa_bits >> (8 * k)) & 255);
  float init[4];
  if (ti == 0) memcpy(init, fb.background, 16); else init[0] = init[1] = init[2] = init[3] = 0;
  std::vector<uint64_t> ovf(pool ? pool->size() : 1, 0);
  std::vector<uint8_t> cplx(size_t(T.tiles_x) * T.tiles_y, 0);
  if (!analytic) for (uint32_t i = 0; i < T.n_complex; i++) cplx[fb.cmds[T.complex_base + i]] = 1;
  auto do_tile_row = [&](int ty, int tid) {
    PixelState* sp = new PixelState;
    PixelState& s = *sp;
    s.mw = mw;
    for (int tx = 0; tx < T.tiles_x; tx++) {
      const bool simple = !cplx[size_t(ty) * T.tiles_x + tx];
      s.kf = simple ? 1 : kf;
      uint32_t tb = T.tile_base + 3 * uint32_t(ty * T.tiles_x + tx);
      uint32_t start = fb.cmds[tb], count = fb.cmds[tb + 1], dbase = fb.cmds[tb + 2];
      for (int ly = 0; ly < 4; ly++) for (int lx = 0; lx < fb.wide_w; lx++) {
        int px = T.x0 + tx * fb.wide_w + lx, py = T.y0 + ty * 4 + ly;
        for (int f = 0; f < s.kf; f++) { for (int k = 0; k < mw; k++) s.fm[f][k] = 0; memset(s.fc[f], 0, 16); }  // empty fragments' colours enter acc as 0 * fc
        for (int k = 0; k < mw; k++) { s.fm[0][k] = ~0u; s.clip[k] = ~0u; }
        memcpy(s.fc[0], init, 16);
        s.clip_alpha = 1; bool clip_on = false; unsigned clip_b4 = 15;
        for (int k = 0; k < 4; k++) s.b4[k] = init[3];
        for (uint32_t i = start; i < start + count;) {
          uint32_t w0 = fb.cmds[i];
          uint32_t op = w0 & 15, x0 = (w0 >> 4) & 63, x1 = (w0 >> 10) & 63, paint = w0 >> 16;
          uint32_t off = op_words(op) == 2 ? fb.cmds[i + 1] : 0;
          i += op_words(op);
          if (op == OP_CLIP_PUSH) { for (int k = 0; k < mw; k++) s.clip[k] = 0; s.clip_alpha = 1; clip_b4 = 15; clip_on = true; continue; }
          if (op == OP_CLIP_POP) { for (int k = 0; k < mw; k++) s.clip[k] = ~0u; s.clip_alpha = 1; clip_b4 = 15; clip_on = false; continue; }
          if (uint32_t(lx) < x0 || uint32_t(lx) > x1) continue;
          uint32_t col = uint32_t(lx) - x0;
          if (op == OP_CLIP_FILL) { for (int k = 0; k < mw; k++) s.clip[k] = ~0u; s.clip_alpha = 1; clip_b4 = 15; continue; }
          if (op == OP_CLIP_MASK) { const uint32_t* m = &fb.data[dbase + off + (col * 4 + ly) * mw]; for (int k = 0; k < mw; k++) s.clip[k] = m[k]; s.clip_alpha = 1; clip_b4 = 15; continue; }
          if (op == OP_CLIP_ALPHA) {
            uint32_t aw = fb.data[dbase + off + col * 2], bw = fb.data[dbase + off + col * 2 + 1];
            for (int k = 0; k < mw; k++) s.clip[k] = ~0u;
            s.clip_alpha = float((aw >> (8 * ly)) & 255) / 255.f;
            clip_b4 = (bw >> (4 * ly)) & 15;  // b_s is point-sampled: the clip is binary at each MSAA position
            continue;
          }
          const GpuPaint& p = fb.paints[paint];
          float c[4], ib4[4]; bool has_ib4;
          eval_paint(fb, images, p, px, py, c, ib4, has_ib4);
          bool opaque = (p.kind & PK_OPAQUE) != 0;
          // clip as a mask; the per-MSAA-sample clip bits
          bool clip_partial = false;
          unsigned clipbits = 15;
          if (clip_on) {
            for (int k = 0; k < mw; k++) clip_partial |= s.clip[k] != ~0u;
            clipbits = 0; for (int k = 0; k < 4; k++) clipbits |= ((s.clip[msb[k] >> 5] >> (msb[k] & 31)) & 1u) << k;
            clipbits &= clip_b4;
          }
          float ca = s.clip_alpha;
          if (simple) {
            float cov; unsigned bits;
            if (op == OP_FILL) { cov = clip_partial ? float(popc(s.clip, mw)) / float(32 * mw) : 1.f; bits = clipbits; }
            else if (op == OP_MASK) {
              const uint32_t* m = &fb.data[dbase + off + (col * 4 + ly) * mw];
              uint32_t M[8]; bits = 0;
              for (int k = 0; k < mw; k++) M[k] = m[k] & s.clip[k];
              for (int k = 0; k < 4; k++) bits |= ((M[msb[k] >> 5] >> (msb[k] & 31)) & 1u) << k;
              bits &= clipbits;
              cov = float(popc(M, mw)) / float(32 * mw);
            } else {
              uint32_t aw = fb.data[dbase + off + col * 2], bw = fb.data[dbase + off + col * 2 + 1];
              cov = float((aw >> (8 * ly)) & 255) / 255.f;
              if (clip_partial) cov *= float(popc(s.clip, mw)) / float(32 * mw);
              bits = ((bw >> (4 * ly)) & 15) & clipbits;
            }
            cov *= ca;
            float cc[4]; for (int k = 0; k < 4; k++) cc[k] = c[k] * cov;
            if (opaque && cov >= 1.f) memcpy(s.fc[0], cc, 16); else blend(s.fc[0], cc);
            b4_update(s, c[3], bits, ib4, has_ib4 && op != OP_ALPHA);
            continue;
          }
          if (op == OP_FILL) {
            if (ca < 1) {
              float cc[4]; for (int k = 0; k < 4; k++) cc[k] = c[k] * ca;
              apply_all(s, cc, false);
              b4_update(s, c[3], clipbits, ib4, has_ib4);
            } else if (clip_partial) {
              apply_mask(s, s.clip, c, opaque);
              b4_update(s, c[3], clipbits, ib4, has_ib4);
            } else {
              apply_all(s, c, opaque);
              b4_update(s, c[3], 15, ib4, has_ib4);
            }
          } else if (op == OP_MASK) {
            const uint32_t* m = &fb.data[dbase + off + (col * 4 + ly) * mw];
            uint32_t M[8]; unsigned bits = 0;
            for (int k = 0; k < mw; k++) M[k] = m[k] & s.clip[k];
            for (int k = 0; k < 4; k++) bits |= ((M[msb[k] >> 5] >> (msb[k] & 31)) & 1u) << k;
            float cc[4]; for (int k = 0; k < 4; k++) cc[k] = c[k] * ca;
            apply_mask(s, M, cc, opaque && ca >= 1);
            b4_update(s, c[3], bits & clipbits, ib4, has_ib4);
          } else if (op == OP_ALPHA) {
            uint32_t aw = fb.data[dbase + off + col * 2], bw = fb.data[dbase + off + col * 2 + 1];
            float a = float((aw >> (8 * ly)) & 255) / 255.f * ca;
            if (clip_partial) a *= float(popc(s.clip, mw)) / float(32 * mw);
            unsigned bits = ((bw >> (4 * ly)) & 15) & clipbits;
            float cc[4]; for (int k = 0; k < 4; k++) cc[k] = c[k] * a;
            apply_all(s, cc, opaque && a >= 1);
            b4_update(s, c[3], bits, ib4, false);
          }
        }
        float acc[4] = {0, 0, 0, 0};
        if (simple) memcpy(acc, s.fc[0], 16);
        else {
          for (int f = 0; f < s.kf; f++) { float n = float(popc(s.fm[f], mw)); for (int k = 0; k < 4; k++) acc[k] += n * s.fc[f][k]; }
          for (int k = 0; k < 4; k++) acc[k] /= float(32 * mw);
        }
        size_t o = (size_t(py - T.y0) * w + (px - T.x0)) * 4;
        memcpy(&out_rgba[o], acc, 16);
        memcpy(&out_b4[o], s.b4, 16);
      }
    }
    ovf[tid] += s.overflows;
    delete sp;
  };
  if (pool) pool->parallel_for(T.tiles_y, do_tile_row);
  else for (int ty = 0; ty < T.tiles_y; ty++) do_tile_row(ty, 0);
  if (overflows) { *overflows = 0; for (auto v : ovf) *overflows += v; }
}

// Gaussian per PDL-FORMAT.md, separable, transparent outside [0,w) x [0,h).
static void gauss_1d(std::vector<float>& img, int w, int h, int ch, float sigma, bool horiz, ThreadPool* pool) {
  int r = int(std::ceil(3 * sigma));
  std::vector<float> k(2 * r + 1);
  float sum = 0;
  for (int i = -r; i <= r; i++) { k[i + r] = std::exp(-float(i * i) / (2 * sigma * sigma)); sum += k[i + r]; }
  for (auto& v : k) v /= sum;
  std::vector<float> src = img;
  int lines = horiz ? h : w, len = horiz ? w : h;
  auto f = [&](int l, int) {
    for (int x = 0; x < len; x++) {
      float acc[4] = {0, 0, 0, 0};
      for (int i = -r; i <= r; i++) {
        int xx = x + i;
        if (xx < 0 || xx >= len) continue;
        size_t idx = horiz ? (size_t(l) * w + xx) : (size_t(xx) * w + l);
        for (int c = 0; c < ch; c++) acc[c] += k[i + r] * src[idx * ch + c];
      }
      size_t o = horiz ? (size_t(l) * w + x) : (size_t(x) * w + l);
      for (int c = 0; c < ch; c++) img[o * ch + c] = acc[c];
    }
  };
  if (pool) pool->parallel_for(lines, f); else for (int l = 0; l < lines; l++) f(l, 0);
}

// Mirrors shaders/filter.slang: decimate by F (box), Gaussian at the decimated size, bilinear
// upsample (F = 1: the exact PDL Gaussian). Input is the layer as stored (rgba8 values).
void apply_filter_cpu(const Target& T, std::vector<float>& rgba, ThreadPool* pool, bool exact) {
  FilterPlan P = plan_filter(T, exact);
  const int w = P.w, h = P.h, F = P.factor, lw = P.lw, lh = P.lh;
  const int ch = T.filter == 1 ? 4 : 1;
  std::vector<float> low(size_t(lw) * lh * ch, 0.f);
  for (int y = 0; y < lh; y++) for (int x = 0; x < lw; x++) {
    float acc[4] = {0, 0, 0, 0};
    for (int j = 0; j < F && y * F + j < h; j++) for (int i = 0; i < F && x * F + i < w; i++) {
      const float* p = &rgba[(size_t(y * F + j) * w + (x * F + i)) * 4];
      for (int c = 0; c < 4; c++) acc[c] += p[c];
    }
    for (int c = 0; c < ch; c++) low[(size_t(y) * lw + x) * ch + c] = (ch == 4 ? acc[c] : acc[3]) / float(F * F);
  }
  gauss_1d(low, lw, lh, ch, P.sigma_g, true, pool);
  gauss_1d(low, lw, lh, ch, P.sigma_g, false, pool);
  auto sample = [&](float px, float py, float* o) {
    float fx = (px + 0.5f) / F - 0.5f, fy = (py + 0.5f) / F - 0.5f;
    int x0 = int(std::floor(fx)), y0 = int(std::floor(fy));
    float ax = fx - x0, ay = fy - y0;
    for (int c = 0; c < ch; c++) o[c] = 0;
    for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) {
      int xx = x0 + i, yy = y0 + j;
      if (xx < 0 || yy < 0 || xx >= lw || yy >= lh) continue;
      float wgt = (i ? ax : 1 - ax) * (j ? ay : 1 - ay);
      for (int c = 0; c < ch; c++) o[c] += wgt * low[(size_t(yy) * lw + xx) * ch + c];
    }
  };
  for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
    float* p = &rgba[(size_t(y) * w + x) * 4];
    if (T.filter == 1) sample(float(x), float(y), p);
    else {
      float v; sample(float(x) - T.dx_px, float(y) - T.dy_px, &v);
      float k = 1 - p[3];
      for (int c = 0; c < 4; c++) p[c] += k * T.shadow[c] * v;
    }
  }
}

void resolve_frame_cpu(const FrameBuffers& fb, int kf, std::vector<float>& rgba, std::vector<float>& b4, uint64_t* overflows, ThreadPool* pool, bool exact_filters) {
  std::vector<uint32_t> pool_img[3];
  for (int d = 1; d <= 2; d++) pool_img[d].assign(std::max<uint32_t>(fb.pool_words[d], 2), 0);
  uint64_t total = 0;
  for (int ti : fb.order) {
    const Target& T = fb.targets[ti];
    std::vector<float> o, ob;
    uint64_t ov = 0;
    const std::vector<uint32_t>* imgs = T.depth < 2 ? &pool_img[T.depth + 1] : nullptr;
    resolve_target_cpu(fb, ti, imgs, kf, o, ob, &ov, pool);
    total += ov;
    if (ti == 0) { rgba.swap(o); b4.swap(ob); break; }
    if (T.filter) {  // filters read the layer as stored (rgba8), as on the GPU
      for (auto& v : o) v = std::round(std::min(1.f, std::max(0.f, v)) * 255.f) / 255.f;
      apply_filter_cpu(T, o, pool, exact_filters);
    }
    // store as the GPU does: rgba8 premultiplied + b4 unorm8x4
    std::vector<uint32_t>& dst = pool_img[T.depth];
    size_t n = o.size() / 4;
    for (size_t i = 0; i < n; i++) { dst[T.out_offset + 2 * i] = pack8(&o[4 * i]); dst[T.out_offset + 2 * i + 1] = pack8(&ob[4 * i]); }
  }
  if (overflows) *overflows = total;
}

}  // namespace s1
