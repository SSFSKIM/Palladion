// Trial only: what the loop is refused and starts again for.
#pragma once
#include <atomic>
#include <chrono>
#include <cstdio>
#include <string>
inline void told(const std::string& what) {
  static std::atomic<unsigned> n{0};
  static const auto begun = std::chrono::steady_clock::now();
  const unsigned k = n++;
  if (k < 260 || k % 5000 < 40)
    std::fprintf(stderr, "told %u %.3f %s\n", k, std::chrono::duration<double>(std::chrono::steady_clock::now() - begun).count(), what.c_str());
}
