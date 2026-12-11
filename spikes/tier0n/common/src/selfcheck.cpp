// tier0n-selfcheck FILE.pdl [scale]: production's builder at 1 thread and at the hardware's count,
// compared with tier0n::compare (layout-independent) and through the CPU mirror. Exit 0 when equal.
#include <cstdio>
#include <string>

#include "palladion/perf/pdl.h"
#include "tier0n/compare.h"

using namespace palladion;
using namespace palladion::render::tier0;

int main(int argc, char** argv) {
  if (argc < 2) {
    std::fprintf(stderr, "usage: tier0n-selfcheck FILE.pdl [scale]\n");
    return 2;
  }
  const float scale = argc > 2 ? std::stof(argv[2]) : 1.f;
  perf::pdl::File file = perf::pdl::read(argv[1]);
  ThreadPool p1(1), pn(0);
  StripBuilder b1(p1), bn(pn);
  int bad = 0;
  for (uint32_t f = 0; f < file.frame_count; f += std::max(1u, file.frame_count / 4)) {
    DisplayList dl = perf::pdl::frame(file, f, scale);
    StripBuffer s1, sn;
    b1.build(dl, Config{}, s1);
    bn.build(dl, Config{}, sn);
    std::string d = tier0n::compare(s1, sn);
    Overlay o1, on;
    resolve(s1, p1, o1);
    resolve(sn, pn, on);
    std::string d2 = tier0n::compare(o1, on);
    std::printf("frame %u: strips %s, overlay %s, hash %016llx\n", f, d.empty() ? "equal" : d.c_str(),
                d2.empty() ? "equal" : d2.c_str(), (unsigned long long)tier0n::decoded_hash(sn));
    bad += !d.empty() || !d2.empty();
  }
  return bad ? 1 : 0;
}
