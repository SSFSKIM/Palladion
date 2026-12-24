// Figures lit from their forms (form_stream.h), drawn by the CPU executor. Out: `width x height` pixels of three bytes.
//   pld-n5-form-film IN OUT [REPEATS]
#include <chrono>
#include <cstdio>

#include "form_stream.h"
#include "palladion/render/coverage2d/cpu.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/coverage2d/transfer.h"

using namespace palladion;
using namespace palladion::render::coverage2d;

int main(int argc, char** argv) {
  if (argc < 3) return std::fprintf(stderr, "usage: pld-n5-form-film IN OUT [REPEATS]\n"), 2;
  const testing::FormStream in(argv[1]);
  const uint32_t W = in.width, H = in.height;
  constexpr std::array<std::array<float, 3>, 1> kOne{{{0, 0, 1}}};
  const auto frame = in.frame(float(W), float(H), kOne);
  const CpuResources of = in.resources();
  SoftStore store;
  CpuExecutor by;
  std::vector<Y5> pixels;
  double best = 1e9;
  for (int k = 0; k < (argc > 3 ? std::atoi(argv[3]) : 1); ++k) {
    const auto now = [] { return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count(); };
    const double t0 = now();
    const CpuFrame made(frame, int(W), int(H), of, .05f, Keys::Write, nullptr, nullptr, &store);
    pixels = made.sizes(0, by).finish().pixels;
    best = std::min(best, now() - t0);
  }
  std::printf("%u x %u: %.1f ms\n", W, H, best);
  std::ofstream to(argv[2], std::ios::binary);
  for (const Y5& c : pixels)
    for (const uint32_t half : {c[0] & 0xffffu, c[0] >> 16, c[1] & 0xffffu}) to.put(char(std::lround(std::clamp(double(from_half(uint16_t(half))), 0., 1.) * 255)));
}
