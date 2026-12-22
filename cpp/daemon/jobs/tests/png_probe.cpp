// Writes PNGs from raw pixels for tests/png_test.py, which reads them back with Python's zlib: a decoder that shares
// nothing with the writer. `png_probe <raw> <width> <height> <channels> <out.png> [repeats]` prints the median ms.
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
  std::vector<double> ms;
  std::vector<std::uint8_t> png;
  for (std::uint32_t k = 0, r = argc > 6 ? std::max(1u, n(6)) : 1; k < r; ++k) {
    const auto t0 = std::chrono::steady_clock::now();
    png = palladion::daemon::jobs::encode_png(raw, n(2), n(3), n(4));
    ms.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
  }
  std::ofstream(argv[5], std::ios::binary).write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
  std::sort(ms.begin(), ms.end());
  std::printf("%.3f\n", ms[ms.size() / 2]);
}
