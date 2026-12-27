// Meshes whose points move among themselves (package.fbs SampledMesh and SkinnedMesh): what they come to at one instant.
#pragma once
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/schema.h"
#include "world.h"

namespace palladion::reference::scene {

/// The points of a ShapeMesh at an instant.
struct Posed {
  std::vector<Vec> places;
  std::vector<Vec> normals;    // of length 1, or 0 where one is none; or empty: the triangles make them
  std::vector<double> values;  // the number a colour or a material reads, or empty
};
/// One sample of points over time, read from its block (palladion/ir/shape_block.h).
struct ShapeAt {
  std::vector<Vec> places, speeds, normals;
  std::vector<double> values;
};
/// `value`: which of the `values` numbers at each point; past those, none. Throws std::runtime_error where the block is none, or is
/// of other points or numbers than so many.
ShapeAt read_shape(std::span<const std::uint8_t> block, std::uint32_t points, std::uint32_t values, std::uint32_t value);
/// Between two samples that lie `seconds` apart, `share` of the way. Carried: each point on the cubic that leaves a's place with a's
/// speed and comes to b's with b's. Else the places are mixed evenly. The normals and values that a sample has are mixed evenly.
Posed between(const ShapeAt& a, const ShapeAt& b, double share, double seconds, bool carried);
/// One sample so many `seconds` from its moment, before it below 0: each point goes on at its speed.
Posed gone_on(const ShapeAt& a, double seconds);

/// The triangles over these points, a corner for each of the mesh's vertices. Where the points bring no normals, each vertex has the
/// mean of its triangles', each by its angle there; those that ShapeMesh.shares gives one number have the mean over all of theirs. They
/// are of length 1, so that none counts more than another between corners, and one that comes out as none takes its face's: where a
/// vertex has several faces it is then a corner of its own for each.
std::shared_ptr<Shape> shape_of(const schema::ShapeMesh& mesh, const Posed& points);

}  // namespace palladion::reference::scene
