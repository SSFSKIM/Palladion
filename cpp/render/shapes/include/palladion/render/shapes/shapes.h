// engine.shapes: meshes whose points are data over time (package.fbs SampledMesh) or come from a rig (SkinnedMesh), at the
// moments that a frame is described at. It reads the blocks of the samples round each moment as they lie in their files
// (ir/shape_block.h), or bends a skin's points by what its rig says at each, and writes posed points
// (layout.h), which raster, light and rays take as they take a mesh's vertices.
//
//   id engine.shapes; stage Data; no input ports; one parameter, a value: what groups.h's group_hash says of the group
//   Output: Data, Records; its form posed.points.v1. Reuse::Shared; no ids; not stochastic; not frame_cache.
//
// Two passes, each a line of units of 64 vertices: `shapes.places` finds every vertex between its samples, with the number
// that its colour follows, or where a skin's keys and joints carry it (eval/skin.h). A skin with other stages, a lattice or a
// smoothing, is bent on the processor up to its shares, and the pass takes those. `shapes.normals` makes the normals from the places,
// which a producer of its own places can use as it is: a normal is the mean over the triangles that share it, each by its angle there. Normals that the samples bring
// are mixed by the first.
//
// engine.form_boxes: the box of each form of the meshes that one posing node wrote, over the shutter (form.h). Its inputs are that
// node's product, whichever kind it is of, and, of meshes that bend, theirs at rest; its parameter what boxes_hash says. Who draws copies takes it for the box of what is copied.
//
// engine.copy_forms: which form each row's copy has, for all of the frame's copied draws that have several (form.h). No input; its
// parameter what table_hash says. Whoever reads a copy's form reads it here.
#pragma once
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/graph/registry.h"
#include "palladion/ir/blobs.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/shapes/faces.h"
#include "palladion/render/shapes/form.h"
#include "palladion/render/shapes/groups.h"

namespace palladion::render::shapes {

inline constexpr char kImplementation[] = "shapes.posed";
inline constexpr char kGroup[] = "shapes";
inline constexpr char kBoxesImplementation[] = "shapes.boxes", kTableImplementation[] = "shapes.copy_forms";
inline constexpr char kBlockLayout[] = "shapes.block";
inline constexpr char kSkinLayout[] = "shapes.skin";      // a skin of keys and joints alone (SkinLoader, node.cpp)
inline constexpr char kSharesLayout[] = "shapes.shares";  // a skin's last stage: where each point's begin, then a point and its share by turns

/// Why a frame's shapes cannot be drawn yet, by name, or empty.
std::string refusal(const scene::FrameDescription&, bool blobs);

/// What the node reads of the device's kept memory for some scenes that a frame draws or lights by: the faces of their
/// meshes and the blocks, in one set. `rest`: the samples that they rest at too, for rays (groups.h, at_rest).
class Residents {
 public:
  /// Null where there are none. Throws std::runtime_error, naming it, for a mesh or a block that is none.
  static std::shared_ptr<const Residents> of(loop::ResidentStore&, std::span<const scene::Scene3* const>, const regions::ResourceFn&,
                                             std::shared_ptr<const ir::Blobs>, bool rest);
  const std::shared_ptr<const loop::ResidentSet>& set() const { return set_; }
  std::uint32_t faces(const ir::Hash& mesh) const { return faces_.at(mesh); }  // places in it
  std::uint32_t block(const ir::Hash& sample) const { return blocks_.at(sample); }
  bool has(const ir::Hash& sample) const { return blocks_.contains(sample); }
  const schema::SkinData& skin(const ir::Hash& skin) const { return *skins_.at(skin); }
  /// The place of its last stage's shares, where that is one of shares: the card works that one out.
  std::optional<std::uint32_t> shares(const ir::Hash& skin) const;
  /// The place of all of it, where the card bends it.
  std::optional<std::uint32_t> bends(const ir::Hash& skin) const;

 private:
  std::shared_ptr<const loop::ResidentSet> set_;
  std::map<ir::Hash, std::uint32_t> faces_, blocks_, shares_, bends_;
  std::map<ir::Hash, const schema::SkinData*> skins_;  // in the resources' bytes
};

/// The frame context's `shapes` (regions/context.h): what each node of one scene works out.
class FrameData {
 public:
  struct Entry {
    scene::Shape shape;
    PosedLayout layout;
    std::uint64_t offset = 0;
    std::uint32_t value = kNoValue;
    // Of one that a rig bends, at each step: what the card bends it by, each joint and then each number; or, where the processor
    // bends it, x, y, z of what its shares are of.
    std::vector<std::shared_ptr<const std::vector<float>>> points;
  };
  struct Prepared {
    ir::Hash hash;
    std::vector<Entry> entries;
    std::uint64_t bytes = 0;
    std::uint64_t units = 0;  // of 64 vertices, over all entries and steps
    std::uint64_t floats = 0;  // of the entries' points
  };
  static std::shared_ptr<const FrameData> make(const scene::Scene3&, std::shared_ptr<const Residents>);
  /// A group's, or a shape's at rest: that is prepared by who first asks for it, since what rays keep of one is made once.
  const Prepared* find(const ir::Hash& hash) const;
  const Residents& residents() const { return *residents_; }
  /// What a node of boxes reads: the members of a group that are worked out.
  struct Boxed {
    ir::Hash hash;
    struct Of {
      Member member;
      ir::Hash mesh;
      std::uint32_t triangles = 0;
      std::optional<Member> rest;  // where it lies in the second input
    };
    std::vector<Of> members;
    std::uint32_t boxes = 0;
  };
  const Boxed* boxed(const ir::Hash& hash) const;
  /// And one of the table of forms.
  std::span<const FormWords> table(const ir::Hash& hash) const;

 private:
  struct AtRest {
    scene::Shape shape;
    std::once_flag once;
    Prepared prepared;
  };
  std::vector<Prepared> prepared_;
  std::vector<Boxed> boxed_;
  std::vector<FormWords> table_;
  ir::Hash table_hash_;
  std::map<ir::Hash, std::unique_ptr<AtRest>> at_rest_;
  std::shared_ptr<const Residents> residents_;
};

void register_kind(graph::Registry&);
void register_shapes(graph::Registry&);

}  // namespace palladion::render::shapes
