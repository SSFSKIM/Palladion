// pld-n5-illustrations WIDTH HEIGHT FILE.draws...: which member draws each
// picture (node.h) and what its choice asks of the CPU. A line a file:
//   file draws points groups refusal cpu_us front_us tiles steps_words covers pixels cover_words
// `groups`: those that clip or set draws apart; the times are one thread's
// CPU time, the lesser of three, with nothing kept from another picture.
#include <ctime>
#include <iostream>

#include "draws_file.h"
#include "palladion/render/coverage2d/bin.h"

using namespace palladion;
using namespace palladion::render::coverage2d;

namespace {
double thread_us() {
  timespec t;
  clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
  return double(t.tv_sec) * 1e6 + double(t.tv_nsec) * 1e-3;
}
template <class F>
double least(F&& f) {
  double best = 1e30;
  for (int k = 0; k < 3; ++k) {
    const double start = thread_us();
    f();
    best = std::min(best, thread_us() - start);
  }
  return best;
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 4) throw std::runtime_error("usage: pld-n5-illustrations WIDTH HEIGHT FILE.draws...");
  const int w = std::stoi(argv[1]), h = std::stoi(argv[2]);
  for (int i = 3; i < argc; ++i) try {
    const auto frame = testing::read_draws(argv[i], w, h);
    bin::Upload u;
    std::string error;
    const double front = least([&] { u = bin::build(*frame, 0, w, h); });
    const double cpu = least([&] {
      try {
        const CpuFrame drawn(frame, w, h);
        CpuExecutor worker;
        drawn.sizes(0, worker);
      } catch (const std::exception& e) { error = e.what(); }
    });
    size_t groups = 0;
    for (const auto& g : frame->overlay[0]->groups) groups += g.isolated() || g.clipped;
    const auto& b = u.bounds;
    std::cout << argv[i] << '\t' << frame->overlay[0]->draws.size() << '\t' << bin::drawn_points(*frame, 0) << '\t' << groups << '\t'
              << (u.refusal.empty() ? error.empty() ? "-" : error : u.refusal) << '\t' << int(cpu) << '\t' << int(front) << '\t' << b.path_tiles << '\t' << b.step_words << '\t'
              << b.covers << '\t' << b.pixels << '\t' << b.cover_words << '\n';
  } catch (const std::exception& e) {
    std::cerr << argv[i] << ": " << e.what() << '\n';
  }
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
