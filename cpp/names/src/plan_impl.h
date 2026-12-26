// What the planners share.
#pragma once
#include <algorithm>
#include <cmath>
#include <span>
#include <utility>
#include <vector>

#include "palladion/names/plan.h"

namespace palladion::names {

/// The part of a shot between two cuts, every place's position smooth and finite. Instants count from its first.
struct Take {
  const Shot* shot = nullptr;
  std::size_t first = 0, instants = 0;
  std::size_t step = 1;                             // choices are weighed at every step-th instant
  std::vector<std::vector<Vec2>> near;              // of each word: its place, or the middle of its seen ones, hardly smoothed
  std::vector<std::vector<Vec2>> smooth;            // and calm enough to decide by
  std::vector<std::vector<std::pair<std::size_t, std::size_t>>> on;  // of each word: the stretches it is to be there
  std::vector<Area> reach;                          // of each instant
  double rate() const { return shot->rate; }
  std::size_t weighed() const { return (instants + step - 1) / step; }
};

/// The planners add each word's pieces, in instants of the take.
using Pieces = std::vector<std::vector<Piece>>;
bool margins_hold(const Take& take);
void margins(const Take& take, Pieces& out);
void beside(const Take& take, Pieces& out);

inline double ease(double x) { return x = std::clamp(x, 0., 1.), x * x * (3 - 2 * x); }

/// Averaged over time by a bell of this deviation, in instants; past an end stands what is there at it.
std::vector<double> bell(std::span<const double> values, double deviation);
std::vector<Vec2> bell(std::span<const Vec2> values, double deviation);

/// The cheapest course through choices whose costs at each moment are given row by row; a change costs `change`.
std::vector<std::size_t> course(std::span<const double> costs, std::size_t choices, double change);

/// Whether the ways from p to a and from q to b cross.
bool cross(const Vec2& p, const Vec2& a, const Vec2& q, const Vec2& b);

/// The stretch of a piece from `first` to `last` of a take: at a cut and at the shot's ends it is there at once, and
/// between two pieces of a name it changes faster than where its place comes or goes.
Stretch stretch(const Take& take, std::size_t first, std::size_t last, bool after_another, bool before_another);

}  // namespace palladion::names
