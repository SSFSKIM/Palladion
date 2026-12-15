// CPU payload study: immutable tile records and one directly indexed
// table per picture. No renderer path, GPU timing or entity reuse.
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <iostream>
#include <blake3.h>
#include <set>
#include <stdexcept>
#include <string_view>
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

template<int W, int H, int Side = 1>
struct History {
  using Tile = std::array<U, W * H>;
  using Page = std::array<U, Side * Side>;
  static constexpr U solid = 0xff000000u;
  int width, height;
  A budget;
  std::vector<Image> frames;
  std::deque<Tile> pool;
  std::deque<Page> pages;

  History(int w, int h, A limit) : width(w), height(h), budget(limit) {}
  A roots() const { return A((width + W * Side - 1) / (W * Side)) * ((height + H * Side - 1) / (H * Side)); }
  A maps() const { return roots() * sizeof(U) * frames.size() + pages.size() * sizeof(Page); }
  A bytes() const { return maps() + pool.size() * sizeof(Tile); }

  template<class Visit>
  void visit(size_t index, Visit fn) const {
    const int cols = (width + W * Side - 1) / (W * Side);
    const int x0 = int(index % cols) * W * Side, y0 = int(index / cols) * H * Side;
    for (int y = 0; y < Side && y0 + H * y < height; ++y)
      for (int x = 0; x < Side && x0 + W * x < width; ++x)
        fn(y * Side + x, x0 + W * x, y0 + H * y);
  }
  const Page& page(U ref, Page& scratch) const {
    if constexpr (Side == 1) {
      scratch[0] = ref;
      return scratch;
    } else {
      return pages.at(ref);
    }
  }
  bool save(const Image& image) {
    require(image.size() == A(width) * height, "changed extent");
    const auto start = pool.size(), page_start = pages.size();
    const A header = roots() * sizeof(U);
    if (bytes() + header > budget) return false;
    Image table(roots());
    for (size_t p = 0; p < table.size(); ++p) {
      Page next{}, scratch{};
      const Page* old = frames.empty() ? nullptr : &page(frames.back()[p], scratch);
      visit(p, [&](int j, int x, int y) {
        const U first = image[A(y) * width + x];
        Tile tile;
        tile.fill(first);
        for (int dy = 0; dy < std::min(H, height - y); ++dy)
          std::copy_n(&image[A(y + dy) * width + x], std::min(W, width - x), tile.data() + dy * W);
        if (first >= solid && std::ranges::all_of(tile, [first](U a) { return a == first; })) {
          next[j] = first;
        } else if (old && (*old)[j] < solid && pool.at((*old)[j]) == tile) {
          next[j] = (*old)[j];
        } else {
          require(pool.size() < solid, "tile index exhausted");
          next[j] = U(pool.size());
          pool.push_back(tile);
        }
      });
      if constexpr (Side == 1) {
        table[p] = next[0];
      } else if (old && *old == next) {
        table[p] = frames.back()[p];
      } else {
        require(pages.size() < UINT32_MAX, "page index exhausted");
        table[p] = U(pages.size());
        pages.push_back(next);
      }
      // A private page of staging is not a retained allocation.
      if (bytes() + header > budget) {
        pool.resize(start);
        pages.resize(page_start);
        return false;
      }
    }
    frames.push_back(std::move(table));
    return true;
  }
  Image get(U frame) const {
    const auto& table = frames.at(frame);
    Image result(A(width) * height);
    for (size_t p = 0; p < table.size(); ++p) {
      Page scratch;
      const auto& entries = page(table[p], scratch);
      visit(p, [&](int j, int x, int y) {
        const auto ref = entries[j];
        for (int dy = 0; dy < std::min(H, height - y); ++dy) {
          auto* dst = &result[A(y + dy) * width + x];
          const int count = std::min(W, width - x);
          if (ref >= solid) std::fill_n(dst, count, ref);
          else std::copy_n(pool.at(ref).data() + dy * W, count, dst);
        }
      });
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
  History<16, 8> hst{w, h, limit};
  require(hst.save(a) && hst.save(b), "two sparse pictures should fit");
  const A before = hst.bytes();
  require(!hst.save(c) && hst.bytes() == before, "a full history keeps no partial edit");
  require(hst.save(b), "unchanged version did not share its tiles");
  Image clear(w * h, 0xff00ff00);
  require(hst.save(clear) && hst.bytes() == limit, "solid colour needs only a table");
  require(hst.get(3) == clear && hst.get(1) == b && hst.get(0) == a && hst.get(2) == b,
          "random access after edits or eviction refusal");
  History<16,8> one{w, h, 4 * (6 + 16 * 8)};
  require(!one.save(b) && !one.bytes() && one.save(a) && one.get(0) == a, "partial allocation was not rolled back");
  // Two 64x64 pages. A second version can afford another root but
  // not space for a second copy of the unchanged first page.
  constexpr A cap = 4 * (2 * 2 + 2 * 64 + 64);
  History<8, 8, 8> paged{65, 64, cap};
  Image x(65 * 64, 0xff000000u);
  x[0] ^= 1;
  require(paged.save(x) && paged.save(x), "unchanged page repeated");
  Image y = x;
  y.back() ^= 1;
  require(!paged.save(y) && paged.get(1) == x, "failed paged edit changed old image");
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

template<int Side>
void measure(const char* path, int scale, bool compact) {
  using namespace palladion;
  using namespace render::tier0;
  const auto scene = perf::pdl::read(path);
  const int w = perf::pdl::frame_width(scene, scale), h = perf::pdl::frame_height(scene, scale);
  constexpr A budget = 256ull << 20;
  History<Side == 1 ? 8 : 4, Side == 1 ? 8 : 4, Side> small{w,h,budget};
  History<Side == 1 ? 16 : 8, 8, Side> medium{w,h,budget};
  History<Side == 1 ? 32 : 16, Side == 1 ? 16 : 8, Side> large{w,h,budget};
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
    builder.build(perf::pdl::frame(scene, i, scale), {.wide_w = 16}, strips);
    resolve(strips, pool, layer);
    const auto full = pack(layer, background);
    digests.push_back(digest(full));
    auto record = [&](auto& history) {
      if (history.frames.size() != i) return;
      if (history.save(full)) require(history.get(i) == full, "inserted picture differs");
    };
    record(small);
    if (!compact) {
      record(medium);
      record(large);
    }
    if (small.frames.size() <= i && medium.frames.size() <= i && large.frames.size() <= i) break;
  }
  auto report = [&](const auto& history, const char* shape) {
    const U n = U(history.frames.size());
    for (U i = n; i > 0; --i)
      require(digest(history.get(i-1)) == digests[i-1], "earlier version changed");
    const std::set unique(digests.begin(), digests.begin() + n);
    std::cout << path << " " << w << "x" << h << " page_side=" << Side << " tile=" << shape << " exact=" << n << "/" << scene.frame_count
              << " distinct=" << unique.size() << " unique_bytes=" << 4ull * w * h * unique.size()
              << " raw=" << 4ull * w * h * n << " retained=" << history.bytes()
              << " maps=" << history.maps() << " payload_tiles=" << history.pool.size() << std::endl;
  };
  report(small, Side == 1 ? "8x8" : "4x4");
  if (compact) return;
  report(medium, Side == 1 ? "16x8" : "8x8");
  report(large, Side == 1 ? "32x16" : "16x8");
}

}  // namespace
int main(int argc, char** argv) try {
  controls();
  const std::string_view mode = argc > 1 ? argv[1] : "";
  const bool flat = mode == "--flat", compact = mode == "--compact" || mode == "--compact-4k";
  for (int j = (flat || compact) ? 2 : 1; j < argc; ++j) {
    if (flat) measure<1>(argv[j], 1, false);
    else measure<8>(argv[j], mode == "--compact-4k" ? 2 : 1, compact);
  }
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
