// Loads each PDL file given on the command line with common/pdl.h and prints its counts.
#include "../../common/pdl.h"
#include <cstdio>
int main(int argc, char** argv) {
  int rc = 0;
  for (int i = 1; i < argc; i++) {
    try {
      pdl::DisplayList d = pdl::load(argv[i]);
      size_t layers = 0, draws = 0;
      for (auto& n : d.nodes) { layers += n.type == pdl::PushLayer; draws += n.type == pdl::Draw; }
      for (auto& p : d.paths) if (p.verb_start + p.verb_count > d.verbs.size() || 2 * size_t(p.point_start + p.point_count) > d.points.size()) throw std::runtime_error("path out of range");
      printf("%s: pdl.h ok paths=%zu verbs=%zu points=%zu nodes=%zu draws=%zu layers=%zu groups=%u frames=%u\n", argv[i], d.paths.size(),
             d.verbs.size(), d.points.size() / 2, d.nodes.size(), draws, layers, d.n_groups, d.frame_count);
    } catch (std::exception& e) { printf("%s: FAIL %s\n", argv[i], e.what()); rc = 1; }
  }
  return rc;
}
