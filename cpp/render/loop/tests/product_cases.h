// Ordered DAGs with two levels of Shared products: a frame
// reads 1..3 roots, each with 0..2 inputs. Leaves can be shared.
#pragma once
#include "product_model.h"

namespace palladion::render::loop::products {
inline std::vector<Scenario> shapes() {
  std::vector<Scenario> result;
  for (unsigned n = 1; n <= 4; ++n)
    for (unsigned r = 1; r <= std::min(n, 3u); ++r) {
      const unsigned leaves = n - r;
      if (leaves > 2) continue;
      Scenario s;
      s.n = n;
      s.roots = bit(n) - bit(leaves);
      for (unsigned wiring = 0; wiring < bit(r * leaves); ++wiring) {
        unsigned used = 0;
        for (unsigned j = 0; j < r; ++j) {
          auto mask = (wiring >> (j * leaves)) & (bit(leaves) - 1);
          s.inputs[leaves + j] = mask;
          used |= mask;
        }
        // Root order is observable: in particular, a producer with
        // inputs before a bare sibling differs from the reverse. Keep
        // every wiring of the ordered roots, even for reflected leaves.
        if (used != bit(leaves) - 1) continue;
        result.push_back(s);
      }
    }
  return result;
}

inline void states(Scenario& s, unsigned code) {
  for (unsigned i = 0; i < s.n; ++i, code /= 3) s.state[i] = Availability(code % 3);
}

inline void limits(Scenario& s, unsigned edge) {
  s.limit = 0;
  for (unsigned i = 0; i < s.n; ++i) s.limit += s.charge(i);
  s.limit -= 128 * edge;
}

// There is no frame-pool chunking for a product: reserveProduct
// rounds each component to 256. At full sum or half a quantum below it
// every strict subset fits strictly. A full quantum below, equality means
// precisely one omitted size-one product: keep every size-one mask.
// Also retain unaligned values, a swapped id assignment, and different
// representatives of 2/3. No state or refusal permutations are folded.
template<class F>
void representatives(F emit) {
  for (auto s : shapes()) {
    unsigned count = 1;
    for (unsigned i = 0; i < s.n; ++i) count *= 3;
    for (unsigned a = 0; a < count; ++a) {
      states(s, a);
      for (s.refuse = -1; s.refuse < int(s.n); ++s.refuse)
        for (unsigned edge = 0; edge < 3; ++edge)
          for (unsigned mask = 0; mask < (edge == 2 ? bit(s.n) : 1); ++mask)
            for (unsigned variant = 0; variant < 2; ++variant) {
              s.reverse = variant;
              for (unsigned i = 0; i < s.n; ++i) {
                const unsigned q = edge == 2 ? (mask & bit(i) ? 1 : 2 + (i + variant) % 2)
                                             : 1 + (i + variant) % 3;
                s.bytes[i] = 256 * q - (variant ? i + 1 : 0);
              }
              limits(s, edge);
              emit(s);
            }
    }
  }
}
}  // namespace palladion::render::loop::products
