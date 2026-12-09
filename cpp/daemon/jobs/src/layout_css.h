// The layout stage's reading of a package's layout members (FlexContainer, GridContainer,
// LayoutItem) and the CSS each becomes in the library's layout request. layout.cpp's header
// comment states what each member means; this file states only the CSS.
#pragma once
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/ir/build.h"

namespace palladion::daemon::jobs::layout {

/// A length of the layout (a Value with baked_sink): absent, a constant, or output `slot` of the
/// stage's swept program.
struct Input {
  bool present = false;
  double constant = 0;
  int slot = -1;
};

/// A named area's rectangle in its grid's areas: rows r0 to r1 and columns c0 to c1, 0-based and
/// inclusive.
struct Area {
  std::uint32_t r0 = 0, r1 = 0, c0 = 0, c1 = 0;
};

/// A grid's checked areas (check_areas): its rows and columns, the value the request states for
/// grid-template-areas, and each name's rectangle, so placement reads what the check read.
struct Areas {
  std::size_t rows = 0, columns = 0;
  std::string css;
  std::map<std::string, Area, std::less<>> named;
};

/// A flex or grid container's members.
struct Container {
  std::uint32_t node = 0;
  bool grid = false;
  // Flex
  schema::FlexDirection direction = schema::FlexDirection::Row;
  bool wrap = false;
  // align-items, the grid's too. Read from the package for either kind (a flex container's default
  // is Start); a grid's default is Stretch, CSS's `normal`, which its request leaves unstated.
  schema::FlexAlign align = schema::FlexAlign::Stretch;
  schema::FlexJustify justify = schema::FlexJustify::Start;
  // Grid
  std::uint32_t columns = 1, rows = 0;
  const flatbuffers::Vector<flatbuffers::Offset<schema::GridTrack>>* column_tracks = nullptr;
  const flatbuffers::Vector<flatbuffers::Offset<schema::GridTrack>>* row_tracks = nullptr;
  Areas areas;  // checked by check_areas; none where `rows` is 0
  schema::FlexAlign justify_items = schema::FlexAlign::Stretch;  // the grid's default, unstated
  // gap, padding (flex) or column_gap, row_gap (grid); the grid's padding; the border box
  Input a, b, padding, width, height;
};


/// The tracks the library holds on an axis from the grid's first line (taffy's MAX_GRID_TRACKS):
/// a line, a span, a count of tracks or of area rows or columns beyond it is clamped there.
inline constexpr std::uint32_t kMaxTracks = 10000;

/// A number of the request the library cannot carry: the member, and why.
struct Fault {
  std::string member;
  std::string why;
};
using Faults = std::vector<Fault>;

/// Why the library cannot carry `v` as it is: a length after the nested scale (`length`) beyond
/// the range of its single precision (above the largest float in magnitude, so not taken as it
/// is), or a factor beyond that range or nonzero and rounding to zero there; nothing when it can.
/// (A length under the request's text resolution is sent as zero, as it always was.)
std::optional<std::string> uncarried(double v, bool length);

/// An item's members (Node.layout_item; the defaults where it has none).
struct Member {
  bool in_flow = true;
  std::int32_t order = 0;
  double grow = 0, shrink = 0;
  Input basis, width, height;
  schema::ItemAlign align_self = schema::ItemAlign::Auto, justify_self = schema::ItemAlign::Auto;
  std::optional<Area> area;  // a grid item's named area, resolved against its grid's areas
  std::uint32_t column = 0, row = 0, column_span = 1, row_span = 1;
};

/// An Input's value at the pose being composed.
using Values = std::function<double(const Input&)>;

/// A length of the request at `k`, the product of nested scales where it lies: nine decimals,
/// and as many more as k is below 1 takes away, so a length in a container scaled down keeps
/// its significant digits (at k = 1 the text is exactly what it always was). A length under
/// that resolution is sent as zero, as it always was.
std::string em(double v, double k);

/// A factor with no unit (flex-grow, flex-shrink, fr), fixed-point (the library reads a letter
/// after the digits as a unit, so never an exponent): nine decimals, and more where nine do not
/// read back to the same single-precision value; 0 is "0".
std::string factor(double v);

/// The container's own declarations, its lengths multiplied by `k` (its own coordinates' scale).
/// A number the library cannot carry is added to `faults`, and the text is then not a request.
std::string container_css(const Container& c, const Values& v, double k, Faults& faults);

/// An item's declarations in a container (`grid` when the container is a grid), its lengths
/// multiplied by `k` (the container's coordinates' scale). `size` is a sized box's measured box in
/// the request's em (already multiplied by k), which the item's own `width` and `height` replace
/// where stated. Without one (a nested container, a typeset leaf) only a stated `width` and
/// `height` are declared, and the rest sizes itself (a nested container never has them: they are
/// not read for one).
std::string item_css(const Member& m, bool grid, const std::optional<std::array<double, 2>>& size, const Values& v,
                     double k, Faults& faults);

/// Checks the rows of a grid's `areas` against CSS grid-template-areas: each row is names and
/// `.` cells separated by spaces, every row has the same number of cells, and every name covers
/// one rectangle. Returns what is wrong, or nothing, having filled `out`. A name is a letter or
/// `_`, then letters, digits, `_` and `-` (ASCII); a run of dots is one empty cell: nothing else
/// reaches the request's CSS.
std::optional<std::string> check_areas(std::span<const std::string> rows, Areas& out);

/// Whether `name` is a name `check_areas` accepts (an item's `area`).
bool area_name(std::string_view name);


}  // namespace palladion::daemon::jobs::layout
