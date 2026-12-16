// Compare in argument order. No filename, frame number or renderer is an input to compare.
#include <cstdio>
#include <exception>
#include "proof.h"

int main(int argc, char** argv) try {
  if (argc < 3) {
    std::fprintf(stderr, "usage: replay a.pdl b.pdl [...]\n");
    return 2;
  }
  auto previous = palladion::perf::pdl::read(argv[1]);
  std::puts("transition,picture,coverage,ordinal,paint_slots,draws,path_bytes,excluded_blocks");
  for (int i = 2; i < argc; ++i) {
    auto current = palladion::perf::pdl::read(argv[i]);
    auto d = proof::compare(previous, current);
    std::printf("%d,%d,%d,%d,%zu,%zu,%zu,%zu\n", i - 1, d.picture, d.coverage, d.ordinal,
                d.coverage ? d.paint_slots.size() : 0, d.draws, d.path_bytes, d.skipped_blocks);
    previous = std::move(current);
  }
} catch (const std::exception& e) {
  std::fprintf(stderr, "%s\n", e.what());
  return 1;
}
