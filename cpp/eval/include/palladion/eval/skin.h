// The points of a mesh that a rig bends (resources.fbs SkinData), at one instant: the plain form of its stages, on the processor. Who draws
// takes it, and who asks about the points without drawing them: a cloth that lies on them, a test.
#pragma once
#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

/// How many points a skin's first `stages` leave; all of them where there are fewer.
std::size_t skin_points(const schema::SkinData&, std::size_t stages = ~std::size_t(0));

/// Where they are, x, y, z each, in `out`. `bent`: each joint's matrix, twelve numbers column after column, then the other numbers, as
/// NodeGeometry::bent has them. The skin is one that skin_data_problem finds nothing wrong with, and no SkinDivide is among the stages
/// (divided_skin has worked it out).
void pose_skin(const schema::SkinData&, std::span<const float> bent, std::vector<float>& out, std::size_t stages = ~std::size_t(0));

/// A joint's matrix (twelve numbers, as in `bent`) as a skin of `SkinJoints.turns` blends it: what it stretches first, column after
/// column, then its turn and its place as a dual quaternion, w first in both halves.
struct JointTurn {
  std::array<float, 9> stretch;
  std::array<float, 4> q, d;
};
JointTurn joint_turn(const float* matrix);

/// What a skin comes to whose last stage divides faces: a skin whose last stage is SkinShares, and each slot's faces as a ShapeMesh of
/// its points.
struct DividedSkin {
  std::vector<std::uint8_t> skin;
  std::vector<std::vector<std::uint8_t>> meshes;
};
DividedSkin divided_skin(const schema::SkinData&);

}  // namespace palladion::eval
