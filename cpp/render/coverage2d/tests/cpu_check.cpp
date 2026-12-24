// Untimed. Cover every frame, not just the pairs sampled for cost.
#include "cpu_corpus.h"

#include <iostream>

namespace c = palladion::render::coverage2d;

int main(int argc, char** argv) try {
  if (argc < 4) throw std::invalid_argument("usage: THREADS all|first FILE...");
  const int n = std::stoi(argv[1]);
  const std::string mode = argv[2];
  if (n < 2 || (mode != "all" && mode != "first")) throw std::invalid_argument("bad threads or mode");
  c::t0::ThreadPool pool(n);
  c::CpuExecutor one(1), many(n);
  for (int a = 3; a < argc; ++a) {
    c::corpus::Corpus input(argv[a]);
    if (!input.source.frame_count) throw std::invalid_argument("empty corpus");
    for (int scale : {1, 2}) {
      const uint32_t count = mode == "all" ? input.source.frame_count : 1;
      for (uint32_t i = 0; i < count; ++i) try {
        auto [list, maps, desc] = input.picture(i, float(scale));
        c::Output ref;
        c::Model(pool).render(list, ref, {}, c::kCurveTolerance, maps);
        for (auto* executor : {&one, &many}) {
          c::CpuFrame frame(desc, list.width, list.height);
          c::corpus::compare(frame.sizes(0, *executor), ref);
        }
      } catch (const std::exception& e) {
        std::cerr << argv[a] << " scale=" << scale << " frame=" << i << ": ";
        throw;
      }
      std::cout << argv[a] << " scale=" << scale << " frames=" << count << " workers=1," << n
                << " keys/records/Y5/id exact" << std::endl;
    }
  }
} catch (const std::exception& e) {
  std::cerr << e.what() << '\n';
  return 1;
}
