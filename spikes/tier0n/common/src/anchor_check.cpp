// tier0n-anchor-check DATA_DIR: the deep-zoom precision fixture (tools/gen_anchor.py; design v3, 4.3 rule 5)
// through production's PDL reader, builder and CPU mirror (G1 computes the same function from the same
// device transforms). Per form: the shared edge's device endpoints as each draw's transform places them
// against binary64 truth (worst error in px), the two draws' disagreement, and the pixels within 16 px of
// the edge and 150 px or more from its ends whose overlay alpha differs from the draws' own (128/255) by more than 1e-6 (a gap or an overlap; one
// sample is 0.0078).
#include <cmath>
#include <cstdio>
#include <fstream>
#include <string>

#include "palladion/perf/pdl.h"
#include "palladion/render/tier0/resolve.h"

using namespace palladion;
using namespace palladion::render::tier0;

int main(int argc, char** argv) {
  if (argc < 2) return std::fprintf(stderr, "usage: tier0n-anchor-check DATA_DIR\n"), 2;
  const std::string dir = argv[1];
  double T[4];
  {
    std::ifstream t(dir + "/Z-truth.txt");
    t >> T[0] >> T[1] >> T[2] >> T[3];
  }
  for (const char* form : {"V0a", "V0b", "V1", "V2"}) {
    perf::pdl::File f = perf::pdl::read(dir + "/Z-" + form + ".pdl");
    DisplayList dl = perf::pdl::frame(f, 0, 1.f);
    // Shared edge: triangle points 0 (P) and 1 (Q); polyline points 1 (P) and 0 (Q).
    const curve::Point tp = dl.draws[0].transform.apply(dl.draws[0].path->points()[0]);
    const curve::Point tq = dl.draws[0].transform.apply(dl.draws[0].path->points()[1]);
    const curve::Point lp = dl.draws[1].transform.apply(dl.draws[1].path->points()[1]);
    const curve::Point lq = dl.draws[1].transform.apply(dl.draws[1].path->points()[0]);
    auto err = [](curve::Point p, double x, double y) { return std::hypot(double(p.x) - x, double(p.y) - y); };
    const double worst = std::max({err(tp, T[0], T[1]), err(tq, T[2], T[3]), err(lp, T[0], T[1]), err(lq, T[2], T[3])});
    const double disagree = std::max(std::hypot(double(tp.x) - lp.x, double(tp.y) - lp.y),
                                     std::hypot(double(tq.x) - lq.x, double(tq.y) - lq.y));
    ThreadPool pool(0);
    StripBuilder b(pool);
    StripBuffer sb;
    b.build(dl, Config{}, sb);
    Overlay o;
    resolve(sb, pool, o);
    const float A = dl.draws[0].color[3];  // both draws' alpha (128/255): a pixel covered once reads it
    long checked = 0, off = 0;
    double worst_code = 0;
    const double dx = T[2] - T[0], dy = T[3] - T[1], L = std::hypot(dx, dy);
    for (int y = 0; y < dl.height; ++y)
      for (int x = 0; x < dl.width; ++x) {
        const double px = x + 0.5 - T[0], py = y + 0.5 - T[1];
        const double along = (px * dx + py * dy) / L, across = std::fabs(px * dy - py * dx) / L;
        if (along < 150 || along > L - 150 || across > 16) continue;
        const float a = o.rgba[4 * (size_t(y) * dl.width + x) + 3];
        ++checked;
        if (std::fabs(a - A) > 1e-6f) ++off;
        worst_code = std::max(worst_code, std::fabs(double(a) - A) * 255.0);
      }
    std::printf("%-4s worst endpoint error %10.4f px, draws disagree by %9.4f px; band pixels %6ld, alpha != a: %5ld (worst %.2f codes)\n",
                form, worst, disagree, checked, off, worst_code);
  }
  return 0;
}
