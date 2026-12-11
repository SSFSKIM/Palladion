#include "tier0n/cpu/reuse.h"

#include <chrono>
#include <cstring>

namespace tier0n::cpu {
using namespace palladion::render::tier0;
namespace curve = palladion::curve;

namespace {
double now_ms() {
  return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
inline uint64_t rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
inline uint64_t fmix(uint64_t k) {
  k ^= k >> 33;
  k *= 0xff51afd7ed558ccdull;
  k ^= k >> 33;
  k *= 0xc4ceb9fe1a85ec53ull;
  k ^= k >> 33;
  return k;
}
struct Hasher {  // murmur3-x64-128-like lanes over 8-byte words
  uint64_t h1, h2, n = 0;
  explicit Hasher(uint64_t seed) : h1(seed ^ 0x9e3779b97f4a7c15ull), h2(seed ^ 0x6a09e667f3bcc909ull) {}
  void word(uint64_t w) {
    h1 ^= rotl(w * 0x87c37b91114253d5ull, 31) * 0x4cf5ad432745937full;
    h1 = rotl(h1, 27) + h2;
    h1 = h1 * 5 + 0x52dce729;
    h2 ^= rotl(w * 0x4cf5ad432745937full, 33) * 0x87c37b91114253d5ull;
    h2 = rotl(h2, 31) + h1;
    h2 = h2 * 5 + 0x38495ab5;
    n += 8;
  }
  void bytes(const void* p, size_t len) {
    const unsigned char* c = static_cast<const unsigned char*>(p);
    size_t i = 0;
    for (; i + 8 <= len; i += 8) {
      uint64_t w;
      std::memcpy(&w, c + i, 8);
      word(w);
    }
    if (i < len) {
      uint64_t w = 0;
      std::memcpy(&w, c + i, len - i);
      word(w ^ (uint64_t(len - i) << 56));
    }
  }
  Key128 done() const {
    uint64_t a = h1 ^ n, b = h2 ^ n;
    a += b;
    b += a;
    a = fmix(a);
    b = fmix(b);
    a += b;
    b += a;
    return {a, b};
  }
};
}  // namespace

Key128 hash_bytes(const void* p, size_t n, uint64_t seed) {
  Hasher h(seed);
  h.bytes(p, n);
  return h.done();
}

Key128 PathHashes::get(const curve::Path* p) {
  auto it = cache_.find(p);
  if (it != cache_.end()) return it->second;
  Hasher h(1);
  h.bytes(p->verbs().data(), p->verbs().size());
  h.word(p->verbs().size());
  h.bytes(p->points().data(), p->points().size() * sizeof(curve::Point));
  Key128 k = h.done();
  cache_.emplace(p, k);
  return k;
}

Key128 geometry_key(const DisplayList& list, const Config& c, PathHashes& paths, bool content) {
  Hasher h(7);
  h.word(uint64_t(uint32_t(list.width)) | (uint64_t(uint32_t(list.height)) << 32));
  h.word(uint64_t(c.mode) | (uint64_t(uint32_t(c.wide_w)) << 8));
  uint32_t tol;
  std::memcpy(&tol, &c.tolerance, 4);
  h.word(tol);
  const SamplePattern& sp = c.pattern ? *c.pattern : standard_pattern();
  h.bytes(sp.x.data(), sizeof sp.x);
  h.bytes(sp.y.data(), sizeof sp.y);
  for (int b : sp.bits) h.word(uint64_t(b));
  for (const Draw& d : list.draws) {
    if (!d.path || d.color[3] == 0 || d.path->empty()) continue;  // invisible draws are not in the strips
    Key128 pk;
    if (content) {
      Hasher ph(1);
      ph.bytes(d.path->verbs().data(), d.path->verbs().size());
      ph.word(d.path->verbs().size());
      ph.bytes(d.path->points().data(), d.path->points().size() * sizeof(curve::Point));
      pk = ph.done();
    } else {
      pk = paths.get(d.path);
    }
    h.word(pk.a);
    h.word(pk.b);
    uint32_t m[6];
    std::memcpy(m, &d.transform, sizeof m);
    h.word(uint64_t(m[0]) | (uint64_t(m[1]) << 32));
    h.word(uint64_t(m[2]) | (uint64_t(m[3]) << 32));
    h.word(uint64_t(m[4]) | (uint64_t(m[5]) << 32));
    h.word(uint64_t(d.rule));
  }
  return h.done();
}

ReusingBuilder::Class ReusingBuilder::build(const DisplayList& list, const Config& config, StripBuffer& out,
                                            bool content_hash) {
  double t0 = now_ms();
  Key128 k = geometry_key(list, config, paths_, content_hash);
  double t1 = now_ms();
  key_ms = t1 - t0;
  paints_ms = build_ms = 0;
  if (have_ && k == key_) {
    // The paints of the visible draws, as production's prepare computes them (validation included).
    paints_tmp_.clear();
    for (size_t i = 0; i < list.draws.size(); ++i) {
      const Draw& d = list.draws[i];
      const auto& c = d.color;
      if (!(c[3] >= 0 && c[3] <= 1) || !(c[0] >= 0 && c[0] <= c[3]) || !(c[1] >= 0 && c[1] <= c[3]) ||
          !(c[2] >= 0 && c[2] <= c[3]))
        throw std::invalid_argument("draw " + std::to_string(i) + " has a colour that is not premultiplied in [0, 1]");
      if (c[3] == 0 || !d.path || d.path->empty()) continue;
      Paint p;
      p.flags = c[3] == 1.f ? kPaintOpaque : 0;
      p.entity = d.entity;
      for (int j = 0; j < 4; ++j) p.color[j] = c[size_t(j)] == 0.f ? 0.f : c[size_t(j)];
      for (int j = 0; j < 4; ++j) p.fixed[j] = to_fixed(p.color[j]);
      paints_tmp_.push_back(p);
    }
    const bool same = paints_tmp_.size() == out.paints.size() &&
                      std::memcmp(paints_tmp_.data(), out.paints.data(), paints_tmp_.size() * sizeof(Paint)) == 0;
    if (!same) out.paints.swap(paints_tmp_);
    paints_ms = now_ms() - t1;
    return same ? kNothing : kPaint;
  }
  if (production_) prod_.build(list, config, out);
  else fast_.build(list, config, out);
  build_ms = now_ms() - t1;
  key_ = k;
  have_ = true;
  return kGeometry;
}

}  // namespace tier0n::cpu
