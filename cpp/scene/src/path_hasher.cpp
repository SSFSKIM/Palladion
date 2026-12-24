#include "path_hasher.h"

#include <algorithm>
#include <cstring>

#include "blake3_many.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene::detail {

namespace {

constexpr std::size_t kHead = 8 + kPath32Domain.size();  // the domain behind its length

}  // namespace

PathHasher::PathHasher() : together_(std::clamp<std::size_t>(blake3_simd_degree(), 1, kMost)) {}

std::uint8_t* PathHasher::stage(std::size_t length, Hash* out) {
  if (length > kChunk || together_ < 2) {
    ++counts_.alone;
    return nullptr;
  }
  const std::size_t blocks = (length + kBlock - 1) / kBlock;
  Staged& s = staged_[blocks];
  if (s.bytes.empty()) s.bytes.resize(together_ * blocks * kBlock);
  s.length[s.count] = std::uint32_t(length);
  s.out[s.count] = out;
  std::uint8_t* at = s.bytes.data() + s.count * blocks * kBlock;
  std::memset(at + length, 0, blocks * kBlock - length);
  return at;
}

void PathHasher::staged(std::size_t length) {
  const std::size_t blocks = (length + kBlock - 1) / kBlock;
  if (++staged_[blocks].count == together_) make(blocks);
}

void PathHasher::add(std::span<const std::uint8_t> verbs, std::span<const Vec2> points, Hash* out, std::span<const float> widths) {
  if (!widths.empty()) {
    ++counts_.alone;
    *out = path32_hash(verbs, points, nullptr, widths);
    return;
  }
  // path32_hash's parts: the domain, the verbs behind their count, the points behind theirs.
  const std::size_t length = kHead + 8 + verbs.size() + 8 + points.size_bytes();
  std::uint8_t* q = stage(length, out);
  if (!q) {
    *out = path32_hash(verbs, points);
    return;
  }
  const auto put = [&](const void* p, std::size_t n) {
    if (n) std::memcpy(q, p, n);
    q += n;
  };
  const std::uint64_t domain = kPath32Domain.size(), nv = verbs.size(), np = points.size();
  put(&domain, 8);
  put(kPath32Domain.data(), kPath32Domain.size());
  put(&nv, 8);
  put(verbs.data(), verbs.size());
  put(&np, 8);
  put(points.data(), points.size_bytes());
  staged(length);
}

void PathHasher::add(const Draw3& d, Hash* out) {
  const std::size_t length = draw3_length(d);
  if (std::uint8_t* at = stage(length, out)) {
    put_draw3(d, at);
    staged(length);
  } else {
    *out = draw3_hash(d);
  }
}

void PathHasher::make(std::size_t blocks) {
  Staged& s = staged_[blocks];
  namespace F = blake3_flags;
  std::array<std::uint32_t[8], kMost> cv;
  std::array<const std::uint8_t*, kMost> in;
  for (std::size_t k = 0; k < s.count; ++k) in[k] = s.bytes.data() + k * blocks * kBlock;
  auto* const cvs = reinterpret_cast<std::uint8_t*>(cv.data());
  if (std::all_of(s.length.begin(), s.length.begin() + s.count, [&](std::uint32_t n) { return n == blocks * kBlock; })) {
    blake3_hash_many(in.data(), s.count, blocks, F::kIv, 0, false, 0, F::kChunkStart, F::kChunkEnd | F::kRoot, cvs);
    for (std::size_t k = 0; k < s.count; ++k) std::memcpy(s.out[k]->bytes.data(), cv[k], 32);
    counts_.together += s.count;
    s.count = 0;
    return;
  }
  const std::size_t whole = blocks - 1;
  if (whole) {
    blake3_hash_many(in.data(), s.count, whole, F::kIv, 0, false, 0, F::kChunkStart, 0, cvs);
  } else {
    for (std::size_t k = 0; k < s.count; ++k) std::memcpy(cv[k], F::kIv, sizeof F::kIv);
  }
  for (std::size_t k = 0; k < s.count; ++k) {
    blake3_compress_in_place(cv[k], s.bytes.data() + k * blocks * kBlock + whole * kBlock,
                             std::uint8_t(s.length[k] - whole * kBlock), 0,
                             std::uint8_t(F::kChunkEnd | F::kRoot | (whole ? 0 : F::kChunkStart)));
    std::memcpy(s.out[k]->bytes.data(), cv[k], 32);
  }
  counts_.together += s.count;
  s.count = 0;
}

void PathHasher::finish() {
  for (std::size_t blocks = 1; blocks < staged_.size(); ++blocks)
    if (staged_[blocks].count) make(blocks);
}

std::size_t PathHasher::bytes() const {
  std::size_t out = sizeof *this;
  for (const Staged& s : staged_) out += s.bytes.capacity();
  return out;
}

}  // namespace palladion::scene::detail
