// The readers' accessors (readers.h): the abort that names an inexact read (D19's first trap).
#include "readers.h"

#include <cstdio>
#include <cstdlib>

namespace palladion::scene::detail {

const char* reader_name(Reader r) {
  switch (r) {
    case Reader::E3: return "E3 (a curve's sampling tolerance)";
    case Reader::E4: return "E4 (a geometry step's world bounds)";
    case Reader::W1: return "W1 (K5.d's cheap test)";
    case Reader::W2: return "W2 (a draw past the switch)";
    case Reader::W3: return "W3 (a draw in view at exceptional values)";
    case Reader::W4: return "W4 (a clipped curve's cut)";
    case Reader::W5: return "W5 (a lattice)";
    case Reader::W6: return "W6 (the unresolved gate)";
    case Reader::W7: return "W7 (a direct or own stroke's width)";
    case Reader::W8: return "W8 (the header)";
    case Reader::W9: return "W9 (the camera, a Tier-1 surface, a card's root, a light)";
    case Reader::W10: return "W10 (the self-check)";
    case Reader::Direct: return "a draw outside the view group";
  }
  return "an unnamed reader";
}

void inexact_read(std::uint32_t node, const char* field, Reader reader) {
  std::fprintf(stderr,
               "palladion: N1 asked for the %s of node %u, which is under the moving view group and is no read node "
               "(D19: it is not evaluated on a camera frame), by reader %s\n",
               field, node, reader_name(reader));
  std::abort();
}

eval::EvaluatedNode with_exact(const NodeRef& r) {
  eval::EvaluatedNode out = r.n;
  out.world = r.x->world;
  out.stroke_scale = r.x->stroke_scale;
  out.bounds = r.x->bounds;
  return out;
}

}  // namespace palladion::scene::detail
