// engine.shapes: meshes whose points are data over time (package.fbs SampledMesh) or come from a rig (SkinnedMesh), at the
// moments that a frame is described at. It reads the blocks of the samples round each moment as they lie in their files
// (ir/shape_block.h), or what the stages of a skin make of its points on the processor (eval/skin.h), and writes posed points
// (layout.h), which raster, light and rays take as they take a mesh's vertices.
//
//   id engine.shapes; stage Data; no input ports; one parameter, a value: what groups.h's group_hash says of the group
//   Output: Data, Records; its form posed.points.v1. Reuse::Shared; no ids; not stochastic; not frame_cache.
//
// Two passes, each a line of units of 64 vertices: `shapes.places` finds every vertex between its samples, with the number
// that its colour follows, or from the shares of a skin's points that its last stage gives it, and `shapes.normals` makes the normals from the places, which a producer of its own places can use
// as it is: a normal is the mean over the triangles that share it, each by its angle there. Normals that the samples bring
// are mixed by the first.
//
// engine.form_boxes: the box of each form of the meshes that one posing node wrote, over the shutter (form.h). Its input is that
// node's product, whichever kind it is of; its parameter what boxes_hash says. Who draws copies takes it for the box of what is copied.
#pragma once
#include <map>
#include <memory>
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
inline constexpr char kBoxesImplementation[] = "shapes.boxes";
inline constexpr char kBlockLayout[] = "shapes.block";
inline constexpr char kSharesLayout[] = "shapes.shares";  // a skin's last stage: where each point's begin, then a point and its share by turns

/// Why a frame's shapes cannot be drawn yet, by name, or empty.
std::string refusal(const scene::FrameDescription&, bool blobs);

/// What the node reads of the device's kept memory for some scenes that a frame draws or lights by: the faces of their
/// meshes and the blocks, in one set. `rest`: their first samples too, for rays (groups.h, at_rest).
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

 private:
  std::shared_ptr<const loop::ResidentSet> set_;
  std::map<ir::Hash, std::uint32_t> faces_, blocks_, shares_;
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
    std::vector<std::shared_ptr<const std::vector<float>>> points;  // of one that a rig bends, at each step: x, y, z of what its shares are of
  };
  struct Prepared {
    ir::Hash hash;
    std::vector<Entry> entries;
    std::uint64_t bytes = 0;
    std::uint64_t units = 0;  // of 64 vertices, over all entries and steps
    std::uint64_t floats = 0;  // of the entries' points
  };
  static std::shared_ptr<const FrameData> make(const scene::Scene3&, std::shared_ptr<const Residents>);
  const Prepared* find(const ir::Hash& hash) const;
  const Residents& residents() const { return *residents_; }
  /// What a node of boxes reads: the members of a group that are worked out.
  struct Boxed {
    ir::Hash hash;
    std::vector<Member> members;
    std::uint32_t boxes = 0;
  };
  const Boxed* boxed(const ir::Hash& hash) const;

 private:
  std::vector<Prepared> prepared_;
  std::vector<Boxed> boxed_;
  std::shared_ptr<const Residents> residents_;
};

void register_kind(graph::Registry&);
void register_shapes(graph::Registry&);

}  // namespace palladion::render::shapes
