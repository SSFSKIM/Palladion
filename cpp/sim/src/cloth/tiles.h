// A cloth's mesh as the kernels read it: tiles of 64 points that follow one another, each with the points round it that its own
// feel (its rim), its faces and hinges by local number, and for each of its own points where its forces lie.
#pragma once
#include <array>
#include <cstdint>
#include <vector>

#include "palladion/sim/cloth.h"

namespace palladion::sim::cloth {

constexpr std::uint32_t kMostPoints = 224, kMostFaces = 224, kMostHinges = 400;  // of a tile, its rim with it: shaders/sim/cloth_step.slang
constexpr std::uint32_t kMostTouching = 256;  // points, rim and all, faces and edges of any tile in contact, the bodies' too: cloth_scene.slang's tileAt, cloth_touch.slang

struct Tile {  // cloth_scene.slang
  std::uint32_t own0, own, rim0, rim, tri0, tris, hin0, hins, off0, gat0, otri0, otris, oedge0, oedges, none[2];
};
using Hinge = std::array<std::uint32_t, 4>;  // an edge of two faces, and the point across it in each

struct Edges {
  std::vector<std::array<std::uint32_t, 2>> edges;  // ascending
  std::vector<Hinge> hinges;                        // of the edges with two faces, in their order
};
Edges edges_of(const std::vector<std::array<std::uint32_t, 3>>& faces);

struct Tiles {
  std::vector<Tile> tiles;
  std::vector<std::uint32_t> rim, tri, hin, otri, near;  // near: 16 a tile
  std::vector<std::uint16_t> off, gat, oedge;
  std::vector<std::uint32_t> face_of, hinge_of;          // of each entry of tri and hin, which it is
};
/// Throws std::runtime_error where a tile has more than the kernels hold.
Tiles tiles_of(std::uint32_t points, const std::vector<std::array<std::uint32_t, 3>>& faces, const Edges& edges);

/// A body's tiles, for contact alone: they own points, faces and edges and have no hinges. Its points are put in an order of which
/// those of a tile lie together, each tile's from a whole 64 on, the first of all at `base`.
struct BodyTiles {
  Tiles tiles;
  std::vector<std::uint32_t> points;  // of each place in that order, which of the body's points: ~0 none
};
BodyTiles body_tiles(const ClothBody& body, std::uint32_t base);

/// Of each hinge its four weights, so that a bend costs half the square of their sum over the places: by lengths and angles
/// inside each face, so that a seam does no harm.
std::vector<std::array<double, 4>> folds_of(const ClothMesh& mesh, const Edges& edges, double warp, double weft);

/// The fastest wobbles of the flat sheet, in its plane and across it, radians a second. `mass` a point.
struct Wobble {
  double along, across;
};
Wobble fastest_of(const ClothMesh& mesh, const Edges& edges, const std::vector<std::array<double, 4>>& folds, const std::vector<double>& mass,
                  const std::array<double, 3>& stretch);

double cross2(const std::array<double, 2>& a, const std::array<double, 2>& b);
double area_of(const ClothMesh& mesh, std::size_t face);  // in the pattern

}  // namespace palladion::sim::cloth
