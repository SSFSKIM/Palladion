// The steps over single points of python/palladion/three_d/outlines.py, which NumPy takes one call each for: with that file's
// own operations in its order, so what they decide is the same. No Python here: the binding is module.cpp.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace palladion::pywire {

/// `outlines._needed` from the points it begins with: marks in `keep` those of `points` (two numbers each) without which the
/// line would be more than `error` from where it goes. `length(x, y)` is Python's `math.hypot`, whose last bit is not the C
/// library's.
void needed(std::span<const double> points, std::span<std::uint8_t> keep, double error, const std::function<double(double, double)>& length);

/// `outlines._ears`: the triangles that fill the ring of `points` (two numbers each, in order), as places in that ring.
/// `tol`: twice the area up to which three points count as straight.
std::vector<std::int64_t> ears(std::span<const double> points, double tol);

/// `outlines.crossing`: whether any two of the sides from a point of `from` to the same of `to` cross.
bool crossing(std::span<const double> from, std::span<const double> to, double tol);

}  // namespace palladion::pywire
