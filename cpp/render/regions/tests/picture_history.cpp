// CPU payload study: immutable tile records and one directly indexed
// table per picture. No renderer path, GPU timing or entity reuse.
#include <algorithm>
#include <array>
#include <cstdint>
#include <deque>
#include <iostream>
#include <span>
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
  int width, height;
  A budget;
  std::vector<Image> frames;
  A bytes() const { return A(width) * height * sizeof(U) * frames.size(); }
  bool save(const Image& image) {
    if (bytes() + image.size() * sizeof(U) > budget) return false;
    frames.push_back(image);
    return true;
  }
  Image get(U frame) const { return frames.at(frame); }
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
  History<16, 8> hst{w, h, limit, {}};
  require(hst.save(a) && hst.save(b), "two sparse pictures should fit");
  const A before = hst.bytes();
  require(!hst.save(c) && hst.bytes() == before, "a full history keeps no partial edit");
  require(hst.save(b), "unchanged version did not share its tiles");
  Image clear(w * h, 0xff00ff00);
  require(hst.save(clear) && hst.bytes() == limit, "solid colour needs only a table");
  require(hst.get(3) == clear && hst.get(1) == b && hst.get(0) == a && hst.get(2) == b,
          "random access after edits or eviction refusal");
  std::cout << "ragged, budget, random access exact\n";
}
}  // namespace
int main() try {
  controls();
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
