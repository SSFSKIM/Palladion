#include "tier0n/cpu/reuse.h"

#include <chrono>
#include <cstring>
#include <functional>
#include <stdexcept>
#include <string>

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

Key128 path_content_hash(const curve::Path& p) {
  Hasher h(1);
  h.bytes(p.verbs().data(), p.verbs().size());
  h.word(p.verbs().size());
  h.bytes(p.points().data(), p.points().size() * sizeof(curve::Point));
  return h.done();
}

void PathHashes::bind(const std::vector<curve::Path>& paths) {
  base_ = paths.data();
  n_ = paths.size();
  h_.resize(n_);
  for (size_t i = 0; i < n_; ++i) h_[i] = path_content_hash(paths[i]);
}

Key128 PathHashes::get(const curve::Path* p) {
  if (base_ && p >= base_ && p < base_ + n_) return h_[size_t(p - base_)];
  auto it = other_.find(p);
  if (it != other_.end()) return it->second;
  Key128 k = path_content_hash(*p);
  other_.emplace(p, k);
  return k;
}

ReusingBuilder::ReusingBuilder(int threads, bool production)
    : fast_(production ? 1 : threads), pool_(production ? threads : 1), prod_(pool_), production_(production) {}

void ReusingBuilder::parallel(int n, const std::function<void(int, int)>& f) {
  if (production_) pool_.parallel_for(n, f);
  else fast_.parallel(n, f);
}

namespace {
constexpr size_t kKeyChunk = 1024;
inline bool shows(const Draw& d) { return d.path && d.color[3] != 0 && !d.path->empty(); }
}  // namespace

// The key: a hash of the frame's fields and of per-chunk keys of the draws (1024 draws a chunk, hashed in
// parallel, combined in order).
Key128 ReusingBuilder::key(const DisplayList& list, const Config& c, bool content) {
  const size_t nd = list.draws.size(), nch = (nd + kKeyChunk - 1) / kKeyChunk;
  chunk_keys_.resize(nch);
  if (rows_) draw_keys_.resize(nd);
  parallel(int(nch), [&](int ch, int) {
    Hasher h(3 + uint64_t(ch));
    const size_t b = size_t(ch) * kKeyChunk, e = std::min(nd, b + kKeyChunk);
    for (size_t i = b; i < e; ++i) {
      const Draw& d = list.draws[i];
      if (!shows(d)) {  // production drops it: one bit, so that a later draw's paint index is in the key
        h.word(0);
        continue;
      }
      Key128 pk = content ? path_content_hash(*d.path) : paths_.get(d.path);
      h.word(1);
      h.word(pk.a);
      h.word(pk.b);
      uint32_t m[6];
      std::memcpy(m, &d.transform, sizeof m);
      h.word(uint64_t(m[0]) | (uint64_t(m[1]) << 32));
      h.word(uint64_t(m[2]) | (uint64_t(m[3]) << 32));
      h.word(uint64_t(m[4]) | (uint64_t(m[5]) << 32));
      h.word(uint64_t(d.rule));
      if (rows_) {  // the draw's own geometry key, for per-row reuse
        Hasher g(11);
        g.word(pk.a);
        g.word(pk.b);
        g.word(uint64_t(m[0]) | (uint64_t(m[1]) << 32));
        g.word(uint64_t(m[2]) | (uint64_t(m[3]) << 32));
        g.word(uint64_t(m[4]) | (uint64_t(m[5]) << 32));
        g.word(uint64_t(d.rule));
        draw_keys_[i] = g.done();
      }
    }
    chunk_keys_[size_t(ch)] = h.done();
  });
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
  h.word(nd);
  h.bytes(chunk_keys_.data(), nch * sizeof(Key128));
  return h.done();
}

const StripBuffer& ReusingBuilder::build(const DisplayList& list, const Config& config, Class* cls, bool content) {
  double t0 = now_ms();
  Key128 k = key(list, config, content);
  double t1 = now_ms();
  key_ms = t1 - t0;
  paints_ms = build_ms = 0;
  if (have_ && k == key_) {
    // The paints of the draws that show, as production's prepare computes them, in parallel chunks
    // (validation included); the draws that show are the cached frame's, so their count is known.
    const size_t nd = list.draws.size(), nch = (nd + kKeyChunk - 1) / kKeyChunk;
    chunk_visible_.assign(nch + 1, 0);
    parallel(int(nch), [&](int ch, int) {
      const size_t b = size_t(ch) * kKeyChunk, e = std::min(nd, b + kKeyChunk);
      uint32_t v = 0;
      for (size_t i = b; i < e; ++i) {
        const auto& c = list.draws[i].color;
        if (!(c[3] >= 0 && c[3] <= 1) || !(c[0] >= 0 && c[0] <= c[3]) || !(c[1] >= 0 && c[1] <= c[3]) ||
            !(c[2] >= 0 && c[2] <= c[3]))
          throw std::invalid_argument("draw " + std::to_string(i) + " has a colour that is not premultiplied in [0, 1]");
        v += shows(list.draws[i]);
      }
      chunk_visible_[size_t(ch) + 1] = v;
    });
    for (size_t ch = 0; ch < nch; ++ch) chunk_visible_[ch + 1] += chunk_visible_[ch];
    paints_tmp_.resize(chunk_visible_[nch]);
    parallel(int(nch), [&](int ch, int) {
      const size_t b = size_t(ch) * kKeyChunk, e = std::min(nd, b + kKeyChunk);
      uint32_t at = chunk_visible_[size_t(ch)];
      for (size_t i = b; i < e; ++i) {
        const Draw& d = list.draws[i];
        if (!shows(d)) continue;
        const auto& c = d.color;
        Paint& p = paints_tmp_[at++];
        p = Paint{};
        p.flags = c[3] == 1.f ? kPaintOpaque : 0;
        p.entity = d.entity;
        for (int j = 0; j < 4; ++j) p.color[j] = c[size_t(j)] == 0.f ? 0.f : c[size_t(j)];
        for (int j = 0; j < 4; ++j) p.fixed[j] = to_fixed(p.color[j]);
      }
    });
    const bool same = paints_tmp_.size() == cache_.paints.size() &&
                      std::memcmp(paints_tmp_.data(), cache_.paints.data(), paints_tmp_.size() * sizeof(Paint)) == 0;
    if (!same) cache_.paints.swap(paints_tmp_);
    paints_ms = now_ms() - t1;
    if (cls) *cls = same ? kNothing : kPaint;
    return cache_;
  }
  have_ = false;  // a build that throws leaves no entry behind: the next frame rebuilds
  if (production_) prod_.build(list, config, cache_);
  else fast_.build(list, config, cache_, nullptr, rows_ ? draw_keys_.data() : nullptr);
  build_ms = now_ms() - t1;
  key_ = k;
  have_ = true;
  if (cls) *cls = kGeometry;
  return cache_;
}

}  // namespace tier0n::cpu
