// STAND-IN for the advisor's shared frame context (draft pull request #393, head 5c17a5a8e:
// cpp/render/regions/include/palladion/render/regions/context.h, target pld_render_context). It
// mirrors that header's names so that switching to the real one is mechanical: delete this
// directory, and link pld_render_context where pld_overlay2d_context_standin is linked. It lives
// in N4's 2D lane's own paths because cpp/render/regions is another lane's.
//
// The one difference: the CompositeFrame on this branch has no virtual destructor (#393 adds it),
// so `from` cannot dynamic_cast; it static_casts, and so does not refuse another frame type.
#pragma once
#include <functional>
#include <memory>
#include <span>
#include <stdexcept>
#include <utility>

#include "palladion/render/regions/composite.h"

namespace palladion::render {
namespace overlay2d { struct FrameData; }
namespace exprnodes { struct FrameData; }
namespace view3d { struct FrameData; }

namespace regions {

using ResourceFn = std::function<std::span<const std::uint8_t>(const ir::Hash&)>;

struct Producers {
  std::shared_ptr<const overlay2d::FrameData> overlay;
  std::shared_ptr<const exprnodes::FrameData> expressions;
  std::shared_ptr<const view3d::FrameData> view;
};

class FrameContext final : public CompositeFrame {
 public:
  FrameContext(std::shared_ptr<const scene::FrameDescription> d, const schema::PresetSettingsT& s,
               ResourceFn lookup = {}, Producers data = {}, const Footprint& bounds = {}, bool restrict = false)
      : CompositeFrame(d ? *d : throw std::invalid_argument("missing frame description"), s, bounds, restrict),
        description(std::move(d)), settings(s), resources(std::move(lookup)), producers(std::move(data)) {}

  const CompositeFrame* context() const { return this; }

  static const FrameContext& from(const void* frame) {
    if (!frame) throw std::invalid_argument("producer requires the shared frame context");
    return *static_cast<const FrameContext*>(static_cast<const CompositeFrame*>(frame));
  }

  const std::shared_ptr<const scene::FrameDescription> description;
  const schema::PresetSettingsT settings;
  const ResourceFn resources;
  const Producers producers;
};

}  // namespace regions
}  // namespace palladion::render
