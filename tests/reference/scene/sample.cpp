#include "sample.h"

namespace palladion::reference::scene {
namespace {

struct Primitive {
  int degree;
  std::uint32_t inner;  // the polynomial's inner coefficients
  std::uint32_t m[8];
};
constexpr Primitive kPrimitives[kDimensions - 1] = {
    {1, 0, {1}},          {2, 1, {1, 3}},           {3, 1, {1, 3, 1}},         {3, 2, {1, 1, 1}},          {4, 1, {1, 1, 3, 3}},
    {4, 4, {1, 3, 5, 13}}, {5, 2, {1, 1, 5, 5, 17}}, {5, 4, {1, 1, 5, 5, 5}},   {5, 7, {1, 1, 7, 11, 19}},  {5, 11, {1, 1, 5, 1, 1}},
    {5, 13, {1, 1, 1, 3, 11}}, {5, 14, {1, 3, 5, 5, 31}}, {6, 1, {1, 3, 3, 9, 7, 49}}, {6, 13, {1, 1, 1, 15, 21, 21}},
    {6, 16, {1, 3, 1, 13, 27, 49}}};

}  // namespace

const std::array<std::array<std::uint32_t, 32>, kDimensions>& sobol_directions() {
  static const auto table = [] {
    std::array<std::array<std::uint32_t, 32>, kDimensions> v{};
    for (int i = 0; i < 32; ++i) v[0][std::size_t(i)] = 1u << (31 - i);
    for (std::size_t d = 1; d < std::size_t(kDimensions); ++d) {
      const Primitive& p = kPrimitives[d - 1];
      for (int i = 0; i < 32; ++i) {
        std::uint32_t& out = v[d][std::size_t(i)];
        if (i < p.degree) {
          out = p.m[i] << (31 - i);
          continue;
        }
        const std::uint32_t back = v[d][std::size_t(i - p.degree)];
        out = back ^ (back >> p.degree);
        for (int k = 1; k < p.degree; ++k)
          if (p.inner >> (p.degree - 1 - k) & 1) out ^= v[d][std::size_t(i - k)];
      }
    }
    return v;
  }();
  return table;
}

}  // namespace palladion::reference::scene
