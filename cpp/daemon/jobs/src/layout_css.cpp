// The CSS of the layout request: layout_css.h.
#include "layout_css.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>

namespace palladion::daemon::jobs::layout {

namespace S = palladion::schema;

namespace {

// `v` fixed-point with `places` decimals, and with as many more as keep a nonzero value nonzero
// where those would print it as zero.
std::string decimal(double v, int places) {
  auto print = [&](int n) {
    const int size = std::snprintf(nullptr, 0, "%.*f", n, v);
    std::string out(std::size_t(size) + 1, '\0');
    std::snprintf(out.data(), out.size(), "%.*f", n, v);
    out.pop_back();
    return out;
  };
  std::string out = print(places);
  if (v != 0 && std::isfinite(v) && out.find_first_of("123456789") == std::string::npos)
    out = print(places + int(std::ceil(-std::log10(std::abs(v)))) + 1);
  return out;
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

// What composes one node's declarations: its lengths are multiplied by `k`, and a number the
// library cannot carry is recorded as a fault (its text is then never sent).
struct Out {
  double k;
  Faults& faults;
  std::string length(const char* member, double scaled) {
    if (const std::optional<std::string> why = uncarried(scaled, true)) {
      faults.push_back({member, *why});
      return "0em";
    }
    return em(scaled, k);
  }
  std::string number(const char* member, double v) {
    if (const std::optional<std::string> why = uncarried(v, false)) {
      faults.push_back({member, *why});
      return "0";
    }
    return factor(v);
  }
  bool count(const char* member, std::size_t n, const char* what) {
    if (n <= kMaxTracks) return true;
    faults.push_back({member, std::to_string(n) + " " + what + ", beyond the " + std::to_string(kMaxTracks) +
                                  " tracks the layout holds on an axis"});
    return false;
  }
};

std::string tracks_css(const flatbuffers::Vector<flatbuffers::Offset<S::GridTrack>>& tracks, const char* member,
                       Out& out) {
  std::string s;
  for (const S::GridTrack* t : tracks) {
    if (!s.empty()) s += ' ';
    switch (t->sizing()) {
      case S::TrackSizing::Fixed: s += out.length(member, t->value() * out.k); break;
      case S::TrackSizing::Fraction: s += out.number(member, t->value()) + "fr"; break;
      case S::TrackSizing::MinContent: s += "min-content"; break;
      case S::TrackSizing::MaxContent: s += "max-content"; break;
      default: s += "auto";
    }
  }
  return s;
}

std::string autos(std::uint32_t n) {
  std::string s;
  for (std::uint32_t i = 0; i < n; ++i) s += i ? " auto" : "auto";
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

std::string factor(double v) { return v == 0 ? "0" : decimal(v, 9); }

std::optional<std::string> uncarried(double v, bool length) {
  char text[32];
  std::snprintf(text, sizeof text, "%g", v);
  if (!(std::abs(v) <= double(std::numeric_limits<float>::max())))
    return std::string(text) + " in the request, which is not finite in the layout's single precision";
  if (!length && v != 0 && float(v) == 0)
    return std::string(text) + " in the request, which rounds to zero in the layout's single precision";
  return std::nullopt;
}

std::string container_css(const Container& c, const Values& v, double k, Faults& faults) {
  Out out{k, faults};
  std::string s;
  if (c.grid) {
    std::string cols;
    if (c.column_tracks && c.column_tracks->size()) {
      if (out.count("GridContainer.column_tracks", c.column_tracks->size(), "tracks"))
        cols = tracks_css(*c.column_tracks, "GridContainer.column_tracks", out);
    } else if (out.count("GridContainer.columns", c.columns, "tracks")) {
      cols = autos(c.columns);
    }
    s = "display: grid; grid-template-columns: " + cols +
        "; column-gap: " + out.length("GridContainer.column_gap", v(c.a) * k) +
        "; row-gap: " + out.length("GridContainer.row_gap", v(c.b) * k);
    if (c.row_tracks && c.row_tracks->size()) {
      if (out.count("GridContainer.row_tracks", c.row_tracks->size(), "tracks"))
        s += "; grid-template-rows: " + tracks_css(*c.row_tracks, "GridContainer.row_tracks", out);
    } else if (c.rows && out.count("GridContainer.rows", c.rows, "tracks")) {
      s += "; grid-template-rows: " + autos(c.rows);
    }
    if (!c.areas.empty() && out.count("GridContainer.areas", c.areas.size(), "rows") &&
        out.count("GridContainer.areas", cells_of(c.areas.front())->size(), "columns"))
      s += "; grid-template-areas: " + areas_css(c.areas);
    // Stretch, the default, is CSS's `normal`: stated as nothing, as a grid always was.
    if (c.align != S::FlexAlign::Stretch) s += std::string("; align-items: ") + grid_align(c.align);
    if (c.justify_items != S::FlexAlign::Stretch)
      s += std::string("; justify-items: ") + grid_align(c.justify_items);
    if (c.padding.present) s += "; padding: " + out.length("GridContainer.padding", v(c.padding) * k);
    if (c.width.present) s += "; width: " + out.length("GridContainer.width", v(c.width) * k);
    if (c.height.present) s += "; height: " + out.length("GridContainer.height", v(c.height) * k);
  } else {
    s = std::string("display: flex; flex-direction: ") + (c.direction == S::FlexDirection::Column ? "column" : "row") +
        "; flex-wrap: " + (c.wrap ? "wrap" : "nowrap") + "; align-items: " + flex_align(c.align) +
        "; justify-content: " + justify_css(c.justify) + "; gap: " + out.length("FlexContainer.gap", v(c.a) * k) +
        "; padding: " + out.length("FlexContainer.padding", v(c.b) * k);
    if (c.width.present) s += "; width: " + out.length("FlexContainer.width", v(c.width) * k);
    if (c.height.present) s += "; height: " + out.length("FlexContainer.height", v(c.height) * k);
  }
  return s;
}

std::string item_css(const Member& m, bool grid, const std::optional<std::array<double, 2>>& size, const Values& v,
                     double k, Faults& faults) {
  Out out{k, faults};
  std::string s;
  if (size) {
    s = "width: " +
        (m.width.present ? out.length("LayoutItem.width", v(m.width) * k) : out.length("measured width", (*size)[0])) +
        "; height: " +
        (m.height.present ? out.length("LayoutItem.height", v(m.height) * k)
                          : out.length("measured height", (*size)[1])) +
        "; ";
  } else {
    if (m.width.present) s += "width: " + out.length("LayoutItem.width", v(m.width) * k) + "; ";
    if (m.height.present) s += "height: " + out.length("LayoutItem.height", v(m.height) * k) + "; ";
  }
  if (grid) {
    s += "flex-shrink: 0";  // unread in a grid: the literal the request has always carried
  } else {
    s += "flex-shrink: " + out.number("LayoutItem.shrink", m.shrink);
    if (m.grow != 0) s += "; flex-grow: " + out.number("LayoutItem.grow", m.grow);
    if (m.basis.present) s += "; flex-basis: " + out.length("LayoutItem.basis", v(m.basis) * k);
  }
  if (m.align_self != S::ItemAlign::Auto) s += std::string("; align-self: ") + self_align(m.align_self, grid);
  if (grid) {
    if (m.justify_self != S::ItemAlign::Auto) s += std::string("; justify-self: ") + self_align(m.justify_self, true);
    if (m.area) {
      // By the lines of its checked rectangle, never by its name, which CSS could read as a keyword.
      s += "; grid-row: " + std::to_string(m.area->r0 + 1) + " / " + std::to_string(m.area->r1 + 2) +
           "; grid-column: " + std::to_string(m.area->c0 + 1) + " / " + std::to_string(m.area->c1 + 2);
    } else {
      // A start line with its span reaches track start + span - 1; a span alone, its span.
      auto line = [&](const char* start_member, const char* span_member, std::uint32_t start,
                      std::uint32_t span) -> std::string {
        const std::uint64_t reach = start > 0 ? std::uint64_t(start) + span - 1 : span;
        if (reach > kMaxTracks) {
          faults.push_back({start > 0 ? start_member : span_member,
                            "reaches track " + std::to_string(reach) + ", beyond the " + std::to_string(kMaxTracks) +
                                " tracks the layout holds on an axis"});
          return "";
        }
        if (start > 0) return std::to_string(start) + " / span " + std::to_string(span);
        return span > 1 ? "span " + std::to_string(span) : "";
      };
      if (const std::string l = line("LayoutItem.column", "LayoutItem.column_span", m.column, m.column_span);
          !l.empty())
        s += "; grid-column: " + l;
      if (const std::string l = line("LayoutItem.row", "LayoutItem.row_span", m.row, m.row_span); !l.empty())
        s += "; grid-row: " + l;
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

std::optional<Area> area_of(std::span<const std::string> rows, std::string_view name) {
  std::optional<Area> found;
  if (name.empty()) return found;
  for (std::uint32_t r = 0; r < rows.size(); ++r) {
    const auto cells = cells_of(rows[r]);
    if (!cells) continue;
    for (std::uint32_t c = 0; c < cells->size(); ++c) {
      if ((*cells)[c] != name) continue;
      if (!found) found = Area{r, r, c, c};
      found->r0 = std::min(found->r0, r), found->r1 = std::max(found->r1, r);
      found->c0 = std::min(found->c0, c), found->c1 = std::max(found->c1, c);
    }
  }
  return found;
}

}  // namespace palladion::daemon::jobs::layout
