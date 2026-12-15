// CPU payload study: immutable tile records and one directly indexed
// table per picture. No renderer path, GPU timing or entity reuse.
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <iostream>
#include <blake3.h>
#include <stdexcept>
#include <vector>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"

namespace {
using U = std::uint32_t;
using A = std::uint64_t;
using Image = std::vector<U>;
void require(bool ok, const char* why) {
  if (!ok) throw std::runtime_error(why);
}

template<int W, int H>
struct History {
  using Tile = std::array<U, W * H>;
  static constexpr U solid = 0xff000000u;  // alpha is always opaque at this sink
  int width, height;
  A budget;
  std::vector<Image> frames;
  std::deque<Tile> pool;
  A references() const { return A((width + W - 1) / W) * ((height + H - 1) / H); }
  A bytes() const { return references() * sizeof(U) * frames.size() + pool.size() * sizeof(Tile); }

  bool save(const Image& image) {
    require(image.size() == A(width) * height, "changed extent");
    const A maps = references() * sizeof(U) * (frames.size() + 1);
    if (maps + pool.size() * sizeof(Tile) > budget) return false;
    const auto start = pool.size();
    Image table;
    table.reserve(references());
    for (int y = 0; y < height; y += H) for (int x = 0; x < width; x += W) {
      const U first = image[A(y) * width + x];
      Tile tile;
      tile.fill(first);  // the clipped region cannot make a solid edge tile non-solid
      for (int dy = 0; dy < std::min(H, height - y); ++dy)
        std::copy_n(&image[A(y + dy) * width + x], std::min(W, width - x), tile.data() + dy * W);
      if ((first & solid) == solid && std::ranges::all_of(tile, [first](U a) { return a == first; })) {
        table.push_back(first);
        continue;
      }
      if (!frames.empty()) {
        const U old = frames.back()[table.size()];
        if (old < solid && pool.at(old) == tile) {
          table.push_back(old);
          continue;
        }
      }
      if (pool.size() >= solid || maps + (pool.size() + 1) * sizeof(Tile) > budget) {
        pool.resize(start);
        return false;
      }
      table.push_back(U(pool.size()));
      pool.push_back(tile);
    }
    frames.push_back(std::move(table));
    return true;
  }
  Image get(U frame) const {
    const auto& table = frames.at(frame);
    Image result(A(width) * height);
    size_t n = 0;
    for (int y = 0; y < height; y += H) for (int x = 0; x < width; x += W) {
      const auto ref = table.at(n++);
      for (int dy = 0; dy < std::min(H, height - y); ++dy) {
        auto* dst = &result[A(y + dy) * width + x];
        const int count = std::min(W, width - x);
        if (ref >= solid) std::fill_n(dst, count, ref);
        else std::copy_n(pool.at(ref).data() + dy * W, count, dst);
      }
    }
    return result;
  }
};

void controls() {
  constexpr U w = 35, h = 11;
  Image a(w * h, 0xff040302), b, c;
  a.front() = 0xff040303;
  b = a;
  b.back() = 0xff050302;
  c = b;
  c[w * 8 + 16] = 0xff040402;
  // Each frame pays its own six references. Two distinct nonuniform
  // tiles fit; one more does not. A failed insertion must change nothing.
  constexpr A limit = 4 * (4 * 6 + 2 * 16 * 8);
  History<16, 8> hst{w, h, limit, {}, {}};
  require(hst.save(a) && hst.save(b), "two sparse pictures should fit");
  const A before = hst.bytes();
  require(!hst.save(c) && hst.bytes() == before, "a full history keeps no partial edit");
  require(hst.save(b), "unchanged version did not share its tiles");
  Image clear(w * h, 0xff00ff00);
  require(hst.save(clear) && hst.bytes() == limit, "solid colour needs only a table");
  require(hst.get(3) == clear && hst.get(1) == b && hst.get(0) == a && hst.get(2) == b,
          "random access after edits or eviction refusal");
  History<16,8> one{w, h, 4 * (6 + 16 * 8), {}, {}};
  require(!one.save(b) && !one.bytes() && one.save(a) && one.get(0) == a, "partial allocation was not rolled back");
  std::cout << "ragged, budget, random access exact\n";
}

// Exactly the overlay-over-background arithmetic in pld-tier0, then
// round encoded values to nearest byte. Not the GPU or the video sink.
Image pack(const palladion::render::tier0::Overlay& layer, std::array<float, 4> background) {
  Image packed(layer.rgba.size() / 4);
  for (size_t i = 0; i < packed.size(); ++i) {
    const float* rgba = layer.rgba.data() + 4 * i;
    for (U k = 0; k < 4; ++k) {
      const float v = rgba[k] + (1 - rgba[3]) * background[k];
      packed[i] |= U(std::clamp(v, 0.f, 1.f) * 255 + .5f) << (8 * k);
    }
  }
  return packed;
}

void measure(const char* path) {
  using namespace palladion;
  using namespace render::tier0;
  const auto scene = perf::pdl::read(path);
  const int w = perf::pdl::frame_width(scene, 1), h = perf::pdl::frame_height(scene, 1);
  constexpr A budget = 256ull << 20;
  History<8,8> small{w,h,budget,{},{}};
  History<16,8> medium{w,h,budget,{},{}};
  History<32,16> large{w,h,budget,{},{}};
  ThreadPool pool(1);
  StripBuilder builder(pool);
  StripBuffer strips;
  Overlay layer;
  const auto background = perf::pdl::background(scene);
  std::vector<std::array<uint8_t,32>> digests;
  auto digest = [](const Image& pixels) {
    std::array<uint8_t,32> result;
    blake3_hasher h;
    blake3_hasher_init(&h);
    blake3_hasher_update(&h, pixels.data(), pixels.size() * sizeof(U));
    blake3_hasher_finalize(&h, result.data(), result.size());
    return result;
  };
  for (U i = 0; i < scene.frame_count; ++i) {
    builder.build(perf::pdl::frame(scene, i, 1), {.wide_w = 16}, strips);
    resolve(strips, pool, layer);
    const auto full = pack(layer, background);
    digests.push_back(digest(full));
    auto record = [&](auto& history) {
      if (history.frames.size() != i) return;
      if (history.save(full)) require(history.get(i) == full, "inserted picture differs");
    };
    record(small);
    record(medium);
    record(large);
    if (small.frames.size() <= i && medium.frames.size() <= i && large.frames.size() <= i) break;
  }
  auto report = [&](const auto& history, const char* shape) {
    const U n = U(history.frames.size());
    for (U i = n; i > 0; --i)
      require(digest(history.get(i-1)) == digests[i-1], "earlier version changed");
    std::cout << path << " " << w << "x" << h << " tile=" << shape << " exact=" << n << "/" << scene.frame_count
              << " raw=" << 4ull * w * h * n << " retained=" << history.bytes()
              << " maps=" << history.references() * 4 * n << " payload_tiles=" << history.pool.size() << std::endl;
  };
  report(small, "8x8");
  report(medium, "16x8");
  report(large, "32x16");
}

}  // namespace
int main(int argc, char** argv) try {
  controls();
  for (int j = 1; j < argc; ++j) measure(argv[j]);
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
