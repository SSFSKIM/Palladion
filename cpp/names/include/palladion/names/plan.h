// Where each name of a shot stands and when it shows, planned over the whole of it, so that names stay clear of each
// other and move calmly: a frame reads the plan and decides nothing. Lengths are in the frame's units (it is 8 high),
// instants are evenly spaced.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

#include "palladion/names/solids.h"

namespace palladion::names {

/// What a place is to the camera at an instant.
enum class Sight : std::uint8_t {
  Out,     // behind the camera or past the frame
  Hidden,  // something stands before it
  Seen,
};

enum class Stand : std::uint8_t {
  Margins,  // in a column left or right of the thing, level with its place or as near as the others allow
  Beside,   // near its place, on a short leader
  On,       // centred on its place, with no leader, while there is room
};

struct Area {
  double left = 0, low = 0, right = 0, high = 0;
};

/// What a name leads to: a point that moves.
struct Place {
  std::vector<Vec2> at;       // of each instant; anything where it is Out
  std::vector<Sight> sight;   // of each instant
  std::vector<double> room;   // Stand::On: the radius of the circle round it that the words have to lie in; empty: any
};

struct Word {
  double width = 0, height = 0;
  std::vector<Place> places;  // one at least
  std::vector<std::size_t> breaks;  // instants, ascending, at which it goes and comes on anew: its leader ends elsewhere then
};

/// How much of the frame the thing covers, in cells from the area's lower left corner, row by row.
struct Cover {
  std::size_t wide = 0, tall = 0;
  std::vector<std::uint8_t> cells;  // 1 where it is
};

/// A stretch of time in which something is there, `first` to `last` in instants. It comes in the time `in` after the first,
/// in seconds, and is gone at the last; 0: at once.
struct Stretch {
  std::size_t first = 0, last = 0;
  double in = 0, out = 0;
  /// Its strength at a time in instants, 0 to 1.
  double at(double instant, double rate) const;
};

/// A stretch in which a name glides in one place.
struct Piece {
  Stretch shown;
  int side = 1;          // the words run to the right of `at` for 1, to the left for -1; 0: they are centred on it
  std::vector<Vec2> at;  // of each instant of the stretch: the middle of the words' edge towards the place
  /// `at` between two instants, in a line.
  Vec2 where(double instant) const;
};

struct Named {
  std::vector<Piece> pieces;                 // in the order of time; none lies on another of the same name
  std::vector<std::vector<Stretch>> places;  // of each place, when it is seen
};

struct Shot {
  double rate = 30;            // instants a second
  std::size_t instants = 0;
  std::vector<std::size_t> cuts;  // instants at which the picture jumps, ascending; nothing is smoothed across one
  Stand stand = Stand::Margins;
  bool keeps_hidden = false;   // a name whose place is hidden stays where it is
  Area area;                   // the names stay in it
  double gap = .14;            // between two names
  double buff = .35;           // between the thing and its margins
  double fade = .3;            // seconds
  std::vector<Word> words;     // the first ones have the first choice
  std::vector<Area> reach;     // of each instant: the thing's; empty: that of the places
  std::vector<Cover> cover;    // of each instant or none
  std::vector<const Named*> others;  // of names planned before, which these keep clear of, with their words
  std::vector<const Word*> other_words;
};

struct Planned {
  std::vector<Named> words;
  bool beside = false;  // Margins were asked for, and the thing leaves no room for them
};

Planned plan(const Shot& shot);

/// The cheapest course through `choices` whose costs at each moment are given row by row: the choice at each. A change
/// costs `change`.
std::vector<std::size_t> cheapest(const std::vector<double>& costs, std::size_t choices, double change);

/// How long a place is hidden, or shows, that it is taken note of, in seconds.
inline constexpr double kShortGap = .35, kShortShow = .8;
/// The time a name takes to go from one of its places, and to come on in the next.
inline constexpr double kChange = .2;

}  // namespace palladion::names
