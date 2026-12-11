#include "model.h"

#include <algorithm>
#include <bit>
#include <cstring>
#include <unordered_map>

#include "palladion/render/tier0/fixed.h"

namespace tier0n::h1 {
namespace {

using t0::kFragments;
constexpr float kInvSamples = 1.f / 64.f;
constexpr float kInvFixedOne = 1.f / float(t0::kFixedOne);

int popc(const uint32_t* m) { return std::popcount(m[0]) + std::popcount(m[1]); }

// Production's complex-pixel state and its operations (resolve.cpp, copied).
struct Frag {
  uint32_t fm[kFragments][2];
  uint32_t fc[kFragments][4];
  void reset() {
    std::memset(fm, 0, sizeof fm);
    std::memset(fc, 0, sizeof fc);
    fm[0][0] = fm[0][1] = ~0u;
  }
};

void apply_mask(Frag& s, const uint32_t* M, const uint32_t* c, bool opaque, uint64_t& overflows) {
  if (!(M[0] | M[1])) return;
  const int kf = kFragments;
  if (opaque) {
    int same = -1, free_slot = -1;
    for (int f = 0; f < kf; ++f) {
      s.fm[f][0] &= ~M[0];
      s.fm[f][1] &= ~M[1];
      bool nz = (s.fm[f][0] | s.fm[f][1]) != 0;
      if (nz && same < 0 && std::memcmp(s.fc[f], c, 16) == 0) same = f;
      if (!nz && free_slot < 0) free_slot = f;
    }
    int g = same >= 0 ? same : free_slot;
    if (g < 0) {
      uint32_t best = UINT32_MAX;
      for (int f = 0; f < kf; ++f) {
        uint32_t d = t0::distance_fixed(s.fc[f], c);
        if (d < best) {
          best = d;
          g = f;
        }
      }
      t0::mean_fixed(s.fc[g], uint32_t(popc(s.fm[g])), c, uint32_t(popc(M)));
      s.fm[g][0] |= M[0];
      s.fm[g][1] |= M[1];
      ++overflows;
      return;
    }
    if (g == free_slot) std::memcpy(s.fc[g], c, 16);
    s.fm[g][0] |= M[0];
    s.fm[g][1] |= M[1];
    return;
  }
  uint32_t occupied = 0;
  for (int f = 0; f < kf; ++f)
    if (s.fm[f][0] | s.fm[f][1]) occupied |= 1u << f;
  uint32_t taken = occupied;
  for (int f = 0; f < kf; ++f) {
    if (!((occupied >> f) & 1)) continue;
    uint32_t in[2] = {s.fm[f][0] & M[0], s.fm[f][1] & M[1]};
    uint32_t out[2] = {s.fm[f][0] & ~M[0], s.fm[f][1] & ~M[1]};
    if (!(in[0] | in[1])) continue;
    uint32_t nc[4];
    t0::blend_fixed(nc, s.fc[f], c);
    if (!(out[0] | out[1])) {
      std::memcpy(s.fc[f], nc, 16);
      continue;
    }
    int g = -1;
    for (int k = 0; k < kf; ++k)
      if (!((taken >> k) & 1)) {
        g = k;
        break;
      }
    if (g >= 0) {
      taken |= 1u << g;
      std::memcpy(s.fm[g], in, sizeof in);
      std::memcpy(s.fc[g], nc, 16);
      std::memcpy(s.fm[f], out, sizeof out);
    } else {
      t0::mean_fixed(s.fc[f], uint32_t(popc(out)), nc, uint32_t(popc(in)));
      ++overflows;
    }
  }
}

}  // namespace

void model_resolve(const FrameGeom& g, t0::Overlay& out, ModelStats& st) {
  const int W = g.W, H = g.H, WA = g.WA, nt4 = WA / 4;
  st = ModelStats{};
  out.width = W;
  out.height = H;
  const size_t npx = size_t(W) * size_t(H);
  std::vector<float> sc(4 * npx, 0.f), tt(4 * npx, 1.f);
  std::vector<uint32_t> ent(npx, 0);
  std::unordered_map<uint32_t, Frag> frags;
  int sb[4];
  for (int k = 0; k < 4; ++k) sb[k] = int((g.sample_bits >> (8 * k)) & 255);

  // items' pieces are contiguous and in paint order
  size_t pi = 0;
  std::vector<std::vector<uint32_t>> by_row;
  std::vector<int32_t> diff, wind;  // per column of the row's span, 64 counters
  while (pi < g.pieces.size()) {
    const uint32_t item = g.pieces[pi].item;
    size_t pe = pi;
    while (pe < g.pieces.size() && g.pieces[pe].item == item) ++pe;
    const t0::Paint& paint = g.paints[item];
    const int rule = g.items[item].rule;
    const bool opaque = (paint.flags & t0::kPaintOpaque) != 0;
    // pieces by pixel row
    int ymin = 1 << 30, ymax = -1;
    for (size_t k = pi; k < pe; ++k) {
      ymin = std::min(ymin, g.pieces[k].y);
      ymax = std::max(ymax, g.pieces[k].y);
    }
    by_row.assign(size_t(ymax - ymin + 1), {});
    for (size_t k = pi; k < pe; ++k) by_row[size_t(g.pieces[k].y - ymin)].push_back(uint32_t(k));
    for (int y = ymin; y <= ymax; ++y) {
      const auto& list = by_row[size_t(y - ymin)];
      if (list.empty() || y >= H) continue;  // rows of HA beyond H: production's resolve skips them too
      int xmin = 1 << 30, right = g.right[list[0]];
      for (uint32_t k : list) xmin = std::min(xmin, std::max(g.pieces[k].j0, 0));
      if (xmin > right) continue;
      const int n = right - xmin + 1;
      diff.assign(size_t(n + 1) * 64, 0);
      for (uint32_t k : list) {
        const Piece& p = g.pieces[k];
        const int a = std::max(p.j0, 0);
        st.fragments += uint64_t(right - a + 1);
        // fragments had the span run to the item's right frame edge (bbox clamp): counted roughly as to WA - 1
        st.fragments_bbox += uint64_t(WA - a);
        const int te = std::min(p.j1, right);
        for (int j = a; j <= te; ++j) {  // tested columns: one column's mask, placed as +m at j and -m at j+1
          uint64_t m = piece_mask(p, j);
          ++st.tested;
          for (int s = 0; s < 64; ++s)
            if ((m >> s) & 1) {
              diff[size_t(j - xmin) * 64 + size_t(s)] += p.dir;
              diff[size_t(j + 1 - xmin) * 64 + size_t(s)] -= p.dir;
            }
        }
        if (p.j1 < right) {  // the full range from max(j1 + 1, a) to right
          int f0 = std::max(p.j1 + 1, a);
          uint64_t rm = piece_mask(p, p.j1 + 1);
          for (int s = 0; s < 64; ++s)
            if ((rm >> s) & 1) {
              diff[size_t(f0 - xmin) * 64 + size_t(s)] += p.dir;
              diff[size_t(right + 1 - xmin) * 64 + size_t(s)] -= p.dir;
            }
        }
      }
      wind.assign(64, 0);
      for (int x = xmin; x <= right; ++x) {
        uint64_t cov = 0;
        for (int s = 0; s < 64; ++s) {
          wind[size_t(s)] += diff[size_t(x - xmin) * 64 + size_t(s)];
          int w = wind[size_t(s)];
          st.max_abs_winding = std::max(st.max_abs_winding, w < 0 ? -w : w);
          bool c = rule ? (w & 1) != 0 : w != 0;
          cov |= uint64_t(c) << s;
        }
        if (x >= W) continue;
        ++st.item_pixels;
        if (!cov) continue;
        ++st.applied;
        const size_t q = size_t(y) * size_t(W) + size_t(x);
        uint32_t M[2] = {uint32_t(cov), uint32_t(cov >> 32)};
        unsigned bits = 0;
        for (int k = 0; k < 4; ++k) bits |= unsigned((cov >> sb[k]) & 1) << k;
        const bool cx = g.complex4[size_t(y / 4) * size_t(nt4) + size_t(x / 4)] != 0;
        if (!cx) {
          const float cv = float(std::popcount(cov)) * kInvSamples;
          float cc[4];
          for (int k = 0; k < 4; ++k) cc[k] = paint.color[k] * cv;
          float* d = &sc[4 * q];
          if (opaque && cv >= 1.f) std::memcpy(d, cc, 16);
          else {
            float kk = 1 - cc[3];
            for (int i = 0; i < 4; ++i) d[i] = cc[i] + kk * d[i];
          }
        } else {
          ++st.complex_px;
          auto [itf, fresh] = frags.try_emplace(uint32_t(q));
          if (fresh) itf->second.reset();
          uint32_t fx[4];
          std::memcpy(fx, paint.fixed, 16);
          apply_mask(itf->second, M, fx, opaque, st.overflows);
        }
        float a = paint.color[3];
        for (int k = 0; k < 4; ++k)
          if ((bits >> k) & 1) tt[4 * q + size_t(k)] = tt[4 * q + size_t(k)] * (1 - a);
        if ((bits & 1) && a > 0) ent[q] = paint.entity;
      }
    }
    pi = pe;
  }
  out.rgba.assign(4 * npx, 0.f);
  out.alpha_at.assign(4 * npx, 0.f);
  out.entity = ent;
  out.overflows = st.overflows;
  for (size_t q = 0; q < npx; ++q) {
    const int x = int(q % size_t(W)), y = int(q / size_t(W));
    const bool cx = g.complex4[size_t(y / 4) * size_t(nt4) + size_t(x / 4)] != 0;
    if (cx) {
      auto it = frags.find(uint32_t(q));
      if (it != frags.end()) {
        uint32_t sum[4] = {0, 0, 0, 0};
        for (int f = 0; f < kFragments; ++f) {
          uint32_t nn = uint32_t(popc(it->second.fm[f]));
          for (int k = 0; k < 4; ++k) sum[k] += nn * it->second.fc[f][k];
        }
        for (int k = 0; k < 4; ++k) out.rgba[4 * q + size_t(k)] = float((sum[k] + 32) >> 6) * kInvFixedOne;
      }
    } else {
      std::memcpy(&out.rgba[4 * q], &sc[4 * q], 16);
    }
    for (int k = 0; k < 4; ++k) out.alpha_at[4 * q + size_t(k)] = 1 - tt[4 * q + size_t(k)];
  }
}

}  // namespace tier0n::h1
