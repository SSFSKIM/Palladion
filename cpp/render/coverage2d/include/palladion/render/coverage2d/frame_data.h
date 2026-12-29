// N5 G.1: the overlay node's CPU half for one frame, in the shared frame
// context (regions::Producers::coverage). The source makes it with the
// context, giving it the job's outline store and the stream's reuse; the
// node builds from `sizes` and reads in its CPU work and record.
//
// One entry per distinct overlay step, by the step's hash, drawn from the
// first step that has it, so the ids are the earliest step's (an entity
// enters no hash). An entry is made once, whoever asks, and kept through
// retries: the streams' contents, or why there are none.
#pragma once
#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

#include "palladion/ir/hash.h"
#include "palladion/graph/today.h"
#include "palladion/render/coverage2d/bin.h"
#include "palladion/render/coverage2d/drawn_layers.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/streams.h"

namespace palladion::render::regions {
class FrameContext;
}

namespace palladion::render::loop {
class ResidentSet;
class ResidentStore;
}

namespace palladion::render::coverage2d {

// The identity group of engine.overlay2d that reads this data. The source
// makes it only for frames whose preset resolved this group.
inline constexpr char kGroup[] = "coverage2d";

struct StepData {
  uint32_t step = 0;  // of the description
  // Not empty: the step could not be drawn. Nothing below is set then.
  std::string error;
  const CpuStep* drawn = nullptr;
  TileLists lists;
  bool fresh_executor = false;  // no worker's executor was at hand
};

// The step as the front passes take it (bin.h), for the member that draws
// the coverage on the GPU too. Its refusal says why another member has to.
struct FrontData {
  uint32_t step = 0;
  bin::Upload upload;
};

// Who draws the steps of a frame of fewer path points than CostRow::front_from, where the
// front passes could. The pixels are the same. Cpu: where the frame's 3D view
// is what the GPU is busy with.
enum class LightSteps : uint8_t { Cpu, Gpu };

// Which picture each draw of the frame described last was painted by. The frames of a job share one.
class PictureHistory {
 public:
  using Draw = std::array<uint32_t, 4>;  // the step, the entity, which of its pictures, and which of that one's words
  // Whether each stands still: its draw had the same before; of one that is not known, `unknown`. They are the last from here on.
  std::vector<bool> standing(const std::vector<std::pair<Draw, ir::Hash>>& now, bool unknown = true);

 private:
  std::mutex mutex_;
  std::map<Draw, ir::Hash> last_;
};
// To keep a frame's standing pictures in the device's resident memory, where each is written once and not with every
// frame. One that has just changed goes with the frame, or is drawn there, as all do without this, unless it is a drawing (PictureWords::drawing):
// a figure shows each of its drawings for some frames, and again when its walk comes round. The pixels are the same. The loop
// lets go of what was read longest ago.
struct KeepPictures {
  loop::ResidentStore& store;
  PictureHistory& history;
  int width, height;
  CpuResources resources;
  uint64_t room = uint64_t(1) << 30;  // bytes of that memory they may take; the others go with the frame too
};

// One shared graph product per receiver, not per frame or overlay. Each
// step's order here is the order of its fields on the paints port.
inline constexpr char kFieldForm[]="coverage2d.field.v1";
struct FieldInputs {
  std::unordered_map<ir::Hash,std::shared_ptr<const WideField>,NameHash> fields;
  std::unordered_map<ir::Hash,std::vector<ir::Hash>,NameHash> reads;
};
std::shared_ptr<const FieldInputs> field_inputs(const scene::FrameDescription&, const FrameLayers*, std::vector<graph::LayeredStep>&,
                                                int width, int height, const CpuResources&, SoftStore&);

class ProcessorFrame;
class DrawnSoft;
struct PaintsWith;

class FrameData {
 public:
  // Any store may be missing: strokes are then expanded, tiles drawn, paths
  // laid out or blurred pictures made afresh, to the same bytes. `layers`: the
  // frame's, as its nodes name them (frame_layers); without them kept pictures
  // are drawn on the frame's own pixels. With them the steps below are those
  // of FrameLayers::drawn, but for `cut` and `laid`. `pictures`: of the layers
  // that change (engine.layers2d).
  static std::shared_ptr<const FrameData> make(std::shared_ptr<const scene::FrameDescription> frame,
                                               std::shared_ptr<OutlineStore> outlines = nullptr,
                                               std::shared_ptr<CpuReuse> reuse = nullptr,
                                               std::shared_ptr<bin::PathStore> paths = nullptr,
                                               LightSteps light = LightSteps::Cpu,
                                               std::shared_ptr<SoftStore> soft = nullptr, const KeepPictures* keep = nullptr,
                                               std::shared_ptr<const FrameLayers> layers = nullptr,
                                               std::shared_ptr<const DrawnLayers> pictures = nullptr,
                                               std::shared_ptr<const FieldInputs> fields = nullptr);
  const FieldInputs* fields() const { return fields_.get(); }
  std::span<const ir::Hash> field_names(const ir::Hash& step) const;
  // The same in two parts, for whoever makes the frame's graph between them: engine.overlay2d and engine.layers2d then read
  // the nodes of soft(). `keep`: what is known of a frame's pictures by its store alone is asked for by `settle`. `device`:
  // those that change are drawn there, not by the CPU, and of its buffers it binds `most` bytes at once.
  static std::shared_ptr<FrameData> open(std::shared_ptr<const scene::FrameDescription> frame, std::shared_ptr<OutlineStore> outlines,
                                         std::shared_ptr<CpuReuse> reuse, std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft,
                                         const KeepPictures* keep, std::shared_ptr<const FrameLayers> layers,
                                         std::shared_ptr<const DrawnLayers> pictures, bool device, uint64_t most = UINT64_MAX,
                                         std::shared_ptr<const FieldInputs> fields = nullptr);
  void settle(LightSteps light, const KeepPictures* keep);
  ~FrameData();

  // Draws the step on the first call, with this worker's executor
  // (regions::WorkerLease) or one made for the call; every call gives the
  // same entry. `context` must be the frame's own. Null: no such step.
  const StepData* build(const ir::Hash& step, const regions::FrameContext& context) const;
  // The entry if it has been built, else null.
  const StepData* find(const ir::Hash& step) const;
  // The same for the front passes' input, which draws nothing on the CPU.
  // Content that cannot be drawn at all is a refusal too: the other member
  // then names the error.
  const FrontData* front(const ir::Hash& step, const regions::FrameContext& context) const;
  const FrontData* find_front(const ir::Hash& step) const;
  // Of the pictures of the layers that change, by their places there: as build and find, front and find_front.
  const std::shared_ptr<const DrawnLayers>& pictures() const { return pictures_; }  // null: none
  const StepData& build_picture(size_t picture, const regions::FrameContext& context) const;
  const StepData* find_picture(size_t picture) const;
  const FrontData& front_picture(size_t picture, const regions::FrameContext& context) const;
  const FrontData* find_front_picture(size_t picture) const;
  // What a step of the frame is laid of, if it is cut (LayerStack); null: it is drawn as it is.
  const FrameLayers::Step* cut(const ir::Hash& step) const;
  // The layers that a step or a run reads as it is; null: none are kept.
  const StepLayers* reads(const ir::Hash& step) const;
  // What shaders of the package make for the draws of a step or a run (coverage2d::shader_pictures), as its node reads them.
  const std::vector<ShaderPicture>& shaders(const ir::Hash& step, const regions::FrameContext& context) const;
  // bin::drawn_points of a step; 0 for one the frame does not have.
  uint64_t points(const ir::Hash& step, const regions::FrameContext& context) const;
  uint64_t points(const regions::FrameContext& context) const;  // of all of its steps, equal ones once
  // The finished pixels of a built step, for the member that needs no GPU
  // coverage. Made on the first call. Null: not built, or built with an error.
  const Overlay* finished(const ir::Hash& step) const;
  // The same of a step that is cut, its runs built first, for the tests; nullopt: one has an error, or the step isn't cut.
  std::optional<Overlay> laid(const ir::Hash& step, const regions::FrameContext& context) const;

  // The description that the steps are of. What is fixed over a finish (scene::Finish::fixed) is the last of them.
  const std::shared_ptr<const scene::FrameDescription>& drawn() const { return layers_ ? layers_->drawn : all_ ? all_ : frame_; }
  LightSteps light_steps() const { return light_; }
  // Another number for every one that is made in this process.
  uint64_t serial() const { return serial_; }
  // The pictures that the frame reads from resident memory; null: none.
  const std::shared_ptr<const loop::ResidentSet>& residents() const { return residents_; }
  // The blurred pictures that the frame draws for itself; null: none.
  std::shared_ptr<const DrawnSoft> soft() const { return drawn_soft_; }
  size_t steps() const;
  size_t bytes() const;  // host memory held now

 private:
  struct Slot;
  FrameData();
  Slot* slot(const ir::Hash& step) const;
  const StepData& draw(Slot&, const regions::FrameContext&) const;
  const FrontData& lay_out(Slot&, const regions::FrameContext&) const;
  void tell_refusal(const Slot&, const ProcessorFrame&) const;

  std::shared_ptr<const scene::FrameDescription> frame_, all_;  // all_: with that last step; null where there is none
  std::shared_ptr<OutlineStore> outlines_;
  std::shared_ptr<CpuReuse> reuse_;
  std::shared_ptr<bin::PathStore> paths_;
  std::shared_ptr<SoftStore> soft_;
  const StepLayers* read(uint32_t step) const { return layers_ ? &layers_->read[step] : nullptr; }
  std::shared_ptr<const FrameLayers> layers_;
  std::shared_ptr<const loop::ResidentSet> residents_;
  // By picture that lies in the device's memory where: in a range of that set, or, numbered from its size on, of the product
  // of one of drawn_soft_'s nodes.
  ResidentPlaces resident_;
  uint64_t serial_ = next_serial();
  static uint64_t next_serial();
  std::shared_ptr<DrawnSoft> drawn_soft_;
  std::vector<PaintsWith> standing_, going_;  // the pictures that stand, and all of the frame's; until `settle`
  LightSteps light_ = LightSteps::Cpu;
  mutable std::once_flag once_, points_once_;
  mutable uint64_t points_ = 0;
  mutable std::unique_ptr<const CpuFrame> drawn_;  // needs the context's extent
  std::vector<std::unique_ptr<Slot>> slots_;
  std::shared_ptr<const DrawnLayers> pictures_;
  std::shared_ptr<const FieldInputs> fields_;
  std::vector<std::unique_ptr<Slot>> picture_slots_;
};

}  // namespace palladion::render::coverage2d
