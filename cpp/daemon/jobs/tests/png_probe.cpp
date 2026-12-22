// Writes PNGs from raw pixels for tests/png_test.py, which reads them back with Python's zlib: a decoder that shares
// nothing with the writer. `png_probe <raw> <width> <height> <channels> <out.png> [repeats [threads]]` prints the median
// ms on that many threads (1 when it is not given), and fails if the calling thread alone gives other bytes.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

#include "png.h"

int main(int argc, char** argv) {
  if (argc < 6) return 2;
  std::ifstream in(argv[1], std::ios::binary);
  const std::vector<std::uint8_t> raw{std::istreambuf_iterator<char>(in), {}};
  const auto n = [&](int i) { return std::uint32_t(std::strtoul(argv[i], nullptr, 10)); };
  palladion::render::tier0::ThreadPool pool(argc > 7 ? int(std::max(1u, n(7))) : 1);
  std::vector<double> ms;
  std::vector<std::uint8_t> png;
  for (std::uint32_t k = 0, r = argc > 6 ? std::max(1u, n(6)) : 1; k < r; ++k) {
    const auto t0 = std::chrono::steady_clock::now();
    png = palladion::daemon::jobs::encode_png(raw, n(2), n(3), n(4), &pool);
    ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  }
  if (png != palladion::daemon::jobs::encode_png(raw, n(2), n(3), n(4))) {
    std::fputs("png_probe: the bytes are not those of the calling thread alone\n", stderr);
    return 1;
  }
  std::ofstream(argv[5], std::ios::binary).write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
  std::sort(ms.begin(), ms.end());
  std::printf("%.3f\n", ms[ms.size() / 2]);
}
