#include "palladion/render/coverage2d/frame_data.h"

#include <algorithm>
#include <atomic>
#include <stdexcept>

#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/strips.h"

namespace palladion::render::coverage2d {

struct FrameData::Slot {
  ir::Hash hash;
  std::once_flag once, finish, front_once;
  std::atomic<bool> ready{false}, front_ready{false};
  std::atomic<size_t> bytes{0};
  StepData data;
  Overlay pixels;
  FrontData front;
};

FrameData::FrameData() = default;
FrameData::~FrameData() = default;

std::shared_ptr<const FrameData> FrameData::make(std::shared_ptr<const scene::FrameDescription> frame,
                                                 std::shared_ptr<OutlineStore> outlines, std::shared_ptr<CpuReuse> reuse,
                                                 std::shared_ptr<bin::PathStore> paths, LightSteps light,
                                                 std::shared_ptr<SoftStore> soft,
                                                 std::shared_ptr<const std::vector<StepLayers>> layers) {
  if (!frame) throw std::invalid_argument("coverage2d: missing frame");
  if (layers && layers->size() != frame->overlay.size()) throw std::invalid_argument("coverage2d: another frame's layers");
  std::shared_ptr<FrameData> out(new FrameData);
  for (uint32_t k = 0; k < frame->overlay.size(); ++k) {
    if (!frame->overlay[k] || out->slot(frame->overlay[k]->hash)) continue;
    auto s = std::make_unique<Slot>();
    s->hash = frame->overlay[k]->hash;
    s->data.step = s->front.step = k;
    out->slots_.push_back(std::move(s));
  }
  out->frame_ = std::move(frame);
  out->outlines_ = std::move(outlines);
  out->reuse_ = std::move(reuse);
  out->light_ = light;
  out->paths_ = std::move(paths);
  out->layers_ = std::move(layers);
  out->soft_ = soft ? std::move(soft) : std::make_shared<SoftStore>();
  return out;
}

FrameData::Slot* FrameData::slot(const ir::Hash& step) const {
  const auto it = std::ranges::find_if(slots_, [&](const auto& s) { return s->hash == step; });
  return it == slots_.end() ? nullptr : it->get();
}

const StepData* FrameData::build(const ir::Hash& step, const regions::FrameContext& context) const {
  Slot* s = slot(step);
  if (!s) return nullptr;
  if (context.description != frame_) throw std::invalid_argument("coverage2d: another frame's context");
  std::call_once(s->once, [&] {
    auto& d = s->data;
    try {
      std::call_once(once_, [&] {
        drawn_ = std::make_unique<const CpuFrame>(frame_, int(context.settings.output_width), int(context.settings.output_height),
                                                  context.resources, tier0::kFlattenTolerance, Keys::Write, reuse_, outlines_, soft_.get(), layers_);
      });
      regions::WorkerLease lease;
      std::unique_ptr<CpuExecutor> own;
      CpuExecutor* executor = lease.coverage();
      if (!executor) {
        d.fresh_executor = true;
        own = std::make_unique<CpuExecutor>();
        executor = own.get();
      }
      const CpuStep& drawn = drawn_->sizes(d.step, *executor);
      s->bytes += drawn.kept_bytes();
      d.lists = tile_lists(drawn);
      s->bytes += d.lists.tiles.capacity() * 4;
      d.drawn = &drawn;
    } catch (const std::exception& e) {
      d.lists = {};
      d.error = *e.what() ? e.what() : "coverage2d: a step could not be drawn";
    }
    s->ready.store(true, std::memory_order_release);
  });
  return &s->data;
}

const StepData* FrameData::find(const ir::Hash& step) const {
  const Slot* s = slot(step);
  return s && s->ready.load(std::memory_order_acquire) ? &s->data : nullptr;
}

const FrontData* FrameData::front(const ir::Hash& step, const regions::FrameContext& context) const {
  Slot* s = slot(step);
  if (!s) return nullptr;
  if (context.description != frame_) throw std::invalid_argument("coverage2d: another frame's context");
  std::call_once(s->front_once, [&] {
    auto& u = s->front.upload;
    try {
      u = bin::build(*frame_, s->front.step, int(context.settings.output_width), int(context.settings.output_height),
                     context.resources, tier0::kFlattenTolerance, paths_.get(), true, soft_.get(), layers_ ? &(*layers_)[s->front.step] : nullptr);
    } catch (const std::exception& e) {
      u = {};
      u.refusal = *e.what() ? e.what() : "coverage2d: a step could not be laid out";
    }
    s->bytes += u.draws.capacity() * sizeof(bin::Draw) + u.tables.capacity() * 4 + u.paths.capacity() * sizeof(bin::Path);
    s->front_ready.store(true, std::memory_order_release);
  });
  return &s->front;
}

uint64_t FrameData::points(const ir::Hash& step, const regions::FrameContext& context) const {
  const Slot* s = slot(step);
  return s ? bin::drawn_points(*frame_, s->front.step, context.resources) : 0;
}

const FrontData* FrameData::find_front(const ir::Hash& step) const {
  const Slot* s = slot(step);
  return s && s->front_ready.load(std::memory_order_acquire) ? &s->front : nullptr;
}

const Overlay* FrameData::finished(const ir::Hash& step) const {
  Slot* s = slot(step);
  if (!s || !s->ready.load(std::memory_order_acquire) || !s->data.drawn) return nullptr;
  std::call_once(s->finish, [&] {
    s->pixels = s->data.drawn->finish();
    s->bytes += s->pixels.pixels.size() * sizeof(Y5) + s->pixels.entity.size() * 4;
  });
  return &s->pixels;
}

size_t FrameData::steps() const { return slots_.size(); }

size_t FrameData::bytes() const {
  size_t n = sizeof(FrameData);
  for (const auto& s : slots_) n += sizeof(Slot) + s->bytes.load();
  return n;
}

}  // namespace palladion::render::coverage2d
