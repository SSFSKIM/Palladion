// N4's per-frame inputs. Only the factory constructing a frame needs to link
// the composite implementation; readers depend on pld_render_context alone.
#pragma once
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "palladion/ir/resource_fn.h"
#include "palladion/render/regions/composite.h"

namespace palladion::render {
namespace overlay2d { struct FrameData; }
namespace exprnodes { struct FrameData; }
namespace view3d { struct FrameData; struct ShutterData; struct Copies; struct ViewLines; }
namespace coverage2d { class FrameData; class LayerData; class DrawnCards; class FrameParts; class ProcessorFrame; }
namespace rays { struct FrameData; }
namespace clear { struct Solids; }
namespace package { class FrameData; }
namespace materials { class FrameData; }
namespace rows { struct FrameData; }
namespace shapes { class FrameData; }
namespace world2d { struct FrameWorld; }
namespace strands { struct FrameStrands; }

namespace regions {

// The opened package must stay pinned while the function or its result is
// used. A description built by the scene worker already pins its package.
using ResourceFn = ir::ResourceFn;

// Each producer defines its own prepared state. An absent node needs none.
// No recording addresses or borrowed worker scratch live in a frame.
struct Producers {
  std::shared_ptr<const overlay2d::FrameData> overlay;
  std::shared_ptr<const exprnodes::FrameData> expressions;
  std::shared_ptr<const view3d::FrameData> view;
  std::shared_ptr<const coverage2d::FrameData> coverage{};  // N5's group of the overlay
  std::shared_ptr<const view3d::ShutterData> shutter{};     // of `view`, for engine.shutter
  std::shared_ptr<const rays::FrameData> rays{};            // of a frame that asks rays of its scene
  std::shared_ptr<const rays::FrameData> around{};          // of one that asks them of all that stands in the light from all round
  std::shared_ptr<const package::FrameData> shaders{};      // of the package's own
  std::shared_ptr<const materials::FrameData> materials{};  // of the surfaces that wear one of those
  std::shared_ptr<const rows::FrameData> rows{};            // of its tables
  std::shared_ptr<const view3d::Copies> copies{};           // of `view`
  std::shared_ptr<const view3d::ViewLines> lines{};         // of the frame, in its views
  std::shared_ptr<const view3d::ViewLines> whole_lines{};   // and as one picture has the whole shutter, where some glow in a frame whose steps have their own
  std::shared_ptr<const strands::FrameStrands> strands{};   // and its strands, in the picture
  std::shared_ptr<const coverage2d::LayerData> layers{};    // for engine.layer2d
  std::shared_ptr<const world2d::FrameWorld> world{};       // for engine.world2d and engine.lens2d
  std::shared_ptr<const coverage2d::DrawnCards> drawn{};    // for engine.cards2d
  std::vector<std::shared_ptr<const coverage2d::DrawnCards>> drawn_steps{};  // where the steps have their own
  std::shared_ptr<const coverage2d::FrameParts> parts{};    // for engine.parts2d
  std::shared_ptr<const shapes::FrameData> shapes{};        // of its meshes whose points are data over time
  std::shared_ptr<coverage2d::ProcessorFrame> on_processor{};  // where a job counts what the front passes refused
  std::shared_ptr<const clear::Solids> clear{};             // for engine.clear
};

class FrameContext final : public CompositeFrame {
 public:
  FrameContext(std::shared_ptr<const scene::FrameDescription> d, const schema::PresetSettingsT& s,
               ResourceFn lookup = {}, Producers data = {}, const Footprint& bounds = {}, bool restrict = false,
               OverlaySource source = OverlaySource::Unknown)
      : CompositeFrame(d ? *d : throw std::invalid_argument("missing frame description"), s, bounds, restrict, source),
        description(std::move(d)), settings(s), resources(std::move(lookup)), producers(std::move(data)) {}

  // Pass this base pointer for both InstanceContext::frame and frame_at.
  // The loop retains each owner through final completion, including retries.
  const CompositeFrame* context() const { return this; }

  static const FrameContext& from(const void* frame) {
    const auto* f = dynamic_cast<const FrameContext*>(static_cast<const CompositeFrame*>(frame));
    if (!f) throw std::invalid_argument("producer requires the shared frame context");
    return *f;
  }

  const std::shared_ptr<const scene::FrameDescription> description;
  const schema::PresetSettingsT settings;
  const ResourceFn resources;
  const Producers producers;
};

}  // namespace regions
}  // namespace palladion::render
