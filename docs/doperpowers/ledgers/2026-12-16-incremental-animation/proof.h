// Private study: inputs are *validated*, one-step, device-space overlay PDLs,
// same scale (1), renderer, sample pattern and configuration. No rendered data.
#pragma once
#include <algorithm>
#include <cstring>
#include <span>
#include <vector>
#include "palladion/perf/pdl.h"

namespace proof {
using namespace palladion;
using perf::pdl::File;
using curve::Path;
using curve::Point;
using curve::Verb;

struct Decision {
  bool coverage = false;  // same Hybrid64 strip commands and data, not paints
  bool picture = false;   // same float picture within each renderer
  bool ordinal = false;   // same winning draw slots, NOT live entity numbers
  size_t draws = 0, path_bytes = 0, skipped_blocks = 0;
  std::vector<unsigned> paint_slots;  // compact strip indices, not draw indices
};

template<class T> bool equal(std::span<const T> a, std::span<const T> b) {
  return a.size() == b.size() && (a.empty() || !std::memcmp(a.data(), b.data(), a.size_bytes()));
}

struct Block {
  std::span<const Verb> verbs;
  std::span<const Point> points;
};

// A Move delimits the whole dependency (including the implicit closing
// edge, explicit Close, and any continuation from the closed origin).
struct Walk {
  std::span<const Verb> v;
  std::span<const Point> p;
  bool polygon = true;

  Block next(int bottom, Decision& d) {
    while (!v.empty()) {
      size_t i = 0, n = 0;
      do {
        auto op = v[i++];
        if (op == Verb::Quad || op == Verb::Cubic) {
          polygon = false;  // control bounds alone need not bound rounded vertices
          return {};
        }
        n += op != Verb::Close;
      } while (i < v.size() && v[i] != Verb::Move);
      Block block{v.first(i), p.first(n)};
      v = v.subspan(i);
      p = p.subspan(n);
      bool above = true, below = true;
      for (Point q : block.points) {
        above &= q.y <= -1.f;
        below &= q.y >= float(bottom + 1);
      }
      if (!above && !below) return block;
      ++d.skipped_blocks;
    }
    return {};
  }
};

inline bool same_path(const Path& a, const Path& b, int bottom, Decision& d) {
  // Logical input volume, charging both paths in full even on early exits.
  d.path_bytes += a.verbs().size() + b.verbs().size() +
                  sizeof(Point) * (a.points().size() + b.points().size());
  if (equal<Verb>(a.verbs(), b.verbs()) && equal<Point>(a.points(), b.points())) return true;
  Walk x{a.verbs(), a.points()}, y{b.verbs(), b.points()};
  while (true) {
    auto l = x.next(bottom, d), r = y.next(bottom, d);
    if (!x.polygon || !y.polygon || !equal(l.verbs, r.verbs) || !equal(l.points, r.points)) return false;
    if (l.verbs.empty()) return true;
  }
}

inline bool supported(const File& f) {
  return f.frame_count == 1 && !f.layers && f.groups.size() == 1 &&
         f.groups[0].m == curve::Affine{} && f.groups[0].opacity == 1.f;
}

inline Decision compare(const File& a, const File& b) {
  Decision d;
  if (!supported(a) || !supported(b) || a.width != b.width || a.height != b.height ||
      a.draws.size() != b.draws.size()) return d;
  int bottom = (perf::pdl::frame_height(a, 1) + 3) & ~3;
  unsigned slot = 0;
  for (size_t i = 0; i < a.draws.size(); ++i) {
    ++d.draws;
    const auto &x = a.draws[i], &y = b.draws[i];
    if (x.local != curve::Affine{} || y.local != curve::Affine{} || x.rule != y.rule) return d;
    const auto &p = a.paths[x.path], &q = b.paths[y.path];
    const auto &c = a.solid[x.paint], &e = b.solid[y.paint];
    if (c[3] != 255 || e[3] != 255 || p.empty() != q.empty() ||
        (x.opacity == 0) != (y.opacity == 0)) return d;
    if (!same_path(p, q, bottom, d)) return d;
    if (!p.empty() && x.opacity != 0) {
      if (c != e || x.opacity != y.opacity) d.paint_slots.push_back(slot);
      ++slot;
    }
  }
  d.coverage = d.ordinal = true;
  d.picture = d.paint_slots.empty() && a.background == b.background;
  return d;
}
}  // namespace proof
