// Microbenchmark of the shared filters. c++ -O3 -march=native -std=c++20 blur_bench.cpp ../common/s1util.cpp -lz
#include <cstdio>
#include <cstdlib>
#include <vector>
#include "../common/s1util.h"
int main(int argc, char** argv) {
  int w = argc > 1 ? atoi(argv[1]) : 3840, h = argc > 2 ? atoi(argv[2]) : 1288;
  float sigma = argc > 3 ? atof(argv[3]) : 6;
  int threads = argc > 4 ? atoi(argv[4]) : 0;
  s1_pool_init(threads);
  std::vector<uint8_t> px(size_t(w) * h * 4);
  for (size_t i = 0; i < px.size(); i += 4) { uint8_t a = (i / 4 % w) < size_t(w / 2) ? 255 : 0; px[i] = px[i + 1] = px[i + 2] = px[i + 3] = a; }
  float col[4] = {10, 10, 40, 120};
  for (int rep = 0; rep < 5; rep++) {
    double t0 = s1_now_ms();
    s1_blur(px.data(), w, h, size_t(w) * 4, sigma);
    double t1 = s1_now_ms();
    s1_drop_shadow(px.data(), w, h, size_t(w) * 4, sigma, 3, 6, col);
    double t2 = s1_now_ms();
    printf("threads %d %dx%d sigma %.1f: blur %.2f ms, shadow %.2f ms\n", s1_pool_threads(), w, h, sigma, t1 - t0, t2 - t1);
  }
}
