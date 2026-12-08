// The CSS of the layout request: layout_css.h.
#include "layout_css.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace palladion::daemon::jobs::layout {

namespace S = palladion::schema;

namespace {

// A factor with no unit (flex-grow, flex-shrink, fr): fixed-point, since the library reads a
// letter after the digits as a unit, so an exponent would not parse.
std::string factor(double v) {
  if (v == 0) return "0";
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.9f", v);
  return buf;
}

const char* flex_align(S::FlexAlign a) {
  switch (a) {
    case S::FlexAlign::Center: return "center";
    case S::FlexAlign::End: return "flex-end";
    case S::FlexAlign::Stretch: return "stretch";
    case S::FlexAlign::Baseline: return "baseline";
    default: return "flex-start";
  }
}

const char* grid_align(S::FlexAlign a) {
  switch (a) {
    case S::FlexAlign::Center: return "center";
    case S::FlexAlign::End: return "end";
    case S::FlexAlign::Stretch: return "stretch";
    case S::FlexAlign::Baseline: return "baseline";
    default: return "start";
  }
}

// An item's own alignment (not Auto) in a flex container or a grid.
const char* self_align(S::ItemAlign a, bool grid) {
  switch (a) {
    case S::ItemAlign::Center: return "center";
    case S::ItemAlign::End: return grid ? "end" : "flex-end";
    case S::ItemAlign::Stretch: return "stretch";
    case S::ItemAlign::Baseline: return "baseline";
    default: return grid ? "start" : "flex-start";
  }
}

const char* justify_css(S::FlexJustify j) {
  switch (j) {
    case S::FlexJustify::Center: return "center";
    case S::FlexJustify::End: return "flex-end";
    case S::FlexJustify::SpaceBetween: return "space-between";
    case S::FlexJustify::SpaceAround: return "space-around";
    case S::FlexJustify::SpaceEvenly: return "space-evenly";
    default: return "flex-start";
  }
}

std::string tracks_css(const flatbuffers::Vector<flatbuffers::Offset<S::GridTrack>>& tracks, double k) {
  std::string s;
  for (const S::GridTrack* t : tracks) {
    if (!s.empty()) s += ' ';
    switch (t->sizing()) {
      case S::TrackSizing::Fixed: s += em(t->value() * k, k); break;
      case S::TrackSizing::Fraction: s += factor(t->value()) + "fr"; break;
      case S::TrackSizing::MinContent: s += "min-content"; break;
      case S::TrackSizing::MaxContent: s += "max-content"; break;
      default: s += "auto";
    }
  }
  return s;
}

// A row's cells: names, and "" for a `.` cell (CSS: a run of dots is one empty cell); nothing
// where the row holds anything else.
std::optional<std::vector<std::string>> cells_of(std::string_view row) {
  std::vector<std::string> out;
  std::size_t i = 0;
  while (i < row.size()) {
    if (row[i] == ' ') {
      ++i;
      continue;
    }
    std::size_t j = i;
    while (j < row.size() && row[j] != ' ') ++j;
    const std::string_view token = row.substr(i, j - i);
    if (token.find_first_not_of('.') == std::string_view::npos)
      out.emplace_back();
    else if (area_name(token))
      out.emplace_back(token);
    else
      return std::nullopt;
    i = j;
  }
  return out;
}

// The checked rows as the request states them: each cell a name or one `.`, one space apart.
std::string areas_css(std::span<const std::string> rows) {
  std::string s;
  for (const std::string& row : rows) {
    std::string cells;
    const std::optional<std::vector<std::string>> checked = cells_of(row);
    for (const std::string& c : *checked) cells += (cells.empty() ? "" : " ") + (c.empty() ? "." : c);
    s += (s.empty() ? "\"" : " \"") + cells + "\"";
  }
  return s;
}

}  // namespace

std::string em(double v, double k) {
  const int places = k < 1 ? 9 + int(std::ceil(-std::log10(k))) : 9;
  char buf[64];
  std::snprintf(buf, sizeof buf, "%.*fem", places, v);
  return buf;
}

std::string container_css(const Container& c, const Values& v, double k) {
  std::string s;
  if (c.grid) {
    std::string cols, rows;
    if (c.column_tracks && c.column_tracks->size())
      cols = tracks_css(*c.column_tracks, k);
    else
      for (std::uint32_t i = 0; i < c.columns; ++i) cols += i ? " auto" : "auto";
    s = "display: grid; grid-template-columns: " + cols + "; column-gap: " + em(v(c.a) * k, k) +
        "; row-gap: " + em(v(c.b) * k, k);
    if (c.row_tracks && c.row_tracks->size()) {
      s += "; grid-template-rows: " + tracks_css(*c.row_tracks, k);
    } else if (c.rows) {
      for (std::uint32_t i = 0; i < c.rows; ++i) rows += i ? " auto" : "auto";
      s += "; grid-template-rows: " + rows;
    }
    if (!c.areas.empty()) s += "; grid-template-areas: " + areas_css(c.areas);
    if (c.align != S::FlexAlign::Start) s += std::string("; align-items: ") + grid_align(c.align);
    if (c.justify_items != S::FlexAlign::Start) s += std::string("; justify-items: ") + grid_align(c.justify_items);
    if (c.padding.present) s += "; padding: " + em(v(c.padding) * k, k);
  } else {
    s = std::string("display: flex; flex-direction: ") + (c.direction == S::FlexDirection::Column ? "column" : "row") +
        "; flex-wrap: " + (c.wrap ? "wrap" : "nowrap") + "; align-items: " + flex_align(c.align) +
        "; justify-content: " + justify_css(c.justify) + "; gap: " + em(v(c.a) * k, k) +
        "; padding: " + em(v(c.b) * k, k);
  }
  if (c.width.present) s += "; width: " + em(v(c.width) * k, k);
  if (c.height.present) s += "; height: " + em(v(c.height) * k, k);
  return s;
}

std::string item_css(const Member& m, bool grid, const std::optional<std::array<double, 2>>& size, const Values& v,
                     double k) {
  std::string s;
  if (size)
    s = "width: " + em(m.width.present ? v(m.width) * k : (*size)[0], k) +
        "; height: " + em(m.height.present ? v(m.height) * k : (*size)[1], k) + "; ";
  s += "flex-shrink: " + factor(m.shrink);
  if (!grid) {
    if (m.grow != 0) s += "; flex-grow: " + factor(m.grow);
    if (m.basis.present) s += "; flex-basis: " + em(v(m.basis) * k, k);
  }
  if (m.align_self != S::ItemAlign::Auto) s += std::string("; align-self: ") + self_align(m.align_self, grid);
  if (grid) {
    if (m.justify_self != S::ItemAlign::Auto) s += std::string("; justify-self: ") + self_align(m.justify_self, true);
    if (!m.area.empty()) {
      s += "; grid-area: " + m.area;  // checked against the grid's areas
    } else {
      auto line = [](std::uint32_t start, std::uint32_t span) -> std::string {
        if (start > 0) return std::to_string(start) + " / span " + std::to_string(span);
        return span > 1 ? "span " + std::to_string(span) : "";
      };
      if (const std::string l = line(m.column, m.column_span); !l.empty()) s += "; grid-column: " + l;
      if (const std::string l = line(m.row, m.row_span); !l.empty()) s += "; grid-row: " + l;
    }
  }
  return s;
}

bool area_name(std::string_view name) {
  if (name.empty()) return false;
  auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
  if (!letter(name[0])) return false;
  return std::all_of(name.begin() + 1, name.end(),
                     [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-'; });
}

std::optional<std::string> check_areas(std::span<const std::string> rows) {
  struct Rect {
    std::size_t r0, r1, c0, c1, cells;
  };
  std::map<std::string, Rect> rects;
  std::size_t columns = 0;
  for (std::size_t r = 0; r < rows.size(); ++r) {
    const auto cells = cells_of(rows[r]);
    if (!cells)
      return "row " + std::to_string(r + 1) +
             " of areas holds something that is not an area name or '.': a name is a letter or '_', then letters, "
             "digits, '_' and '-', and cells are separated by spaces";
    if (cells->empty()) return "row " + std::to_string(r + 1) + " of areas is empty";
    if (r == 0) columns = cells->size();
    if (cells->size() != columns)
      return "row " + std::to_string(r + 1) + " of areas has " + std::to_string(cells->size()) +
             " cells and row 1 has " + std::to_string(columns) + ": every row names every column";
    for (std::size_t c = 0; c < cells->size(); ++c) {
      const std::string& name = (*cells)[c];
      if (name.empty()) continue;
      Rect& x = rects.try_emplace(name, Rect{r, r, c, c, 0}).first->second;
      x.r0 = std::min(x.r0, r), x.r1 = std::max(x.r1, r);
      x.c0 = std::min(x.c0, c), x.c1 = std::max(x.c1, c);
      ++x.cells;
    }
  }
  for (const auto& [name, x] : rects)
    if (x.cells != (x.r1 - x.r0 + 1) * (x.c1 - x.c0 + 1))
      return "area '" + name + "' is not one rectangle: its cells must fill the rows and columns it spans";
  return std::nullopt;
}

bool has_area(std::span<const std::string> rows, std::string_view name) {
  for (const std::string& row : rows) {
    const auto cells = cells_of(row);
    if (cells && std::find(cells->begin(), cells->end(), name) != cells->end()) return true;
  }
  return false;
}

}  // namespace palladion::daemon::jobs::layout
