// What gives off light in a scene, as bodies: found when its package is built, so that every frame adds their light up in the
// same cells (cpp/render/glow).
//
// A body is surfaces that keep their place to one another through the whole film and stand near each other; what bends or is
// copied is one of its own. Its cells rest in the frame that it moves with, so that a thing which moves as a whole keeps them,
// and their size is one number for the whole film, so that nothing changes while the film goes on.
#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "palladion/eval/scene.h"
#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

struct Glows {
  struct Body {
    std::uint32_t frame = 0xFFFFFFFF;  // the node whose turn and place it goes with; that number: it keeps still
    std::uint32_t bits = 0;            // along each axis 2^bits halves of cells hold it
    std::array<double, 3> low{};       // the low corner of its box in that frame (resting)
    double side = 0;                   // of its cells, a power of two
    double light = 0;                  // the most that it gives: area times emission times opacity, as one number
    std::uint32_t rank = 0;            // by that among them all, from 0 (held_glows)
  };
  struct Of {
    std::uint32_t node = 0, body = 0;
  };
  std::vector<Body> bodies;  // near ones beside each other
  std::vector<Of> surfaces;  // by node
  std::uint32_t cells = 0, pieces = 0;  // about the most in a frame

  /// The body of a surface, or null.
  const Of* of(std::uint32_t node) const {
    const auto at = std::ranges::lower_bound(surfaces, node, {}, &Of::node);
    return at != surfaces.end() && at->node == node ? &*at : nullptr;
  }
};

/// The turn and the place of a transform, without its scale, its shear or its mirroring: x as it is, y as near as it goes.
Mat4 resting(const Mat4& m);

/// Whether a surface gives off light that reaches others, as far as what the package states of it says.
bool wants_glows(const schema::ScenePackage& package);
/// Before its shaders are baked: whether one might, by a surface that wears one.
bool may_want_glows(const schema::ScenePackage& package);
/// Of a package with its other bakes.
std::optional<Glows> bake_glows(const ir::Container& package, ir::Diagnostics& diagnostics);

/// The ones that a built package holds; null where it has none. An error where they are not what a build writes.
std::shared_ptr<const Glows> held_glows(const ir::Container& package, std::string& error);

}  // namespace palladion::eval
