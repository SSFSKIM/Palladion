#include "palladion/render/coverage2d/frame_data.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cstring>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>
#include <utility>

#include "node_parts.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/worker.h"
#include "palladion/scene/encoder.h"

namespace palladion::render::coverage2d {
namespace {

// Pictures that lie in one resident range, one after another: a range costs the driver much the same whatever its size.
struct Run {
  std::vector<std::shared_ptr<const PictureWords>> pictures;
  uint64_t bytes = 0, nanos = 0;
  uint32_t entity = 0;  // that the first of them paints
  ir::Hash name;
};
// What a run takes: one of few sizes, a quarter apart, so that what one shot leaves serves the next.
uint64_t room_of(uint64_t bytes) {
  const uint64_t n = std::max<uint64_t>(bytes, 1 << 14), step = std::bit_floor(n) / 4;
  return (n + step - 1) / step * step;
}
struct Kept {
  std::shared_ptr<const PictureWords> words;
  uint32_t entity;
};
constexpr uint64_t kLongRun = 1 << 20, kAlone = 1 << 19;
uint64_t bytes_of(const PictureWords& p) { return (uint64_t(p.words) * 4 + 15) / 16 * 16; }

// The names say where a run ends, after half a megabyte or 32 pictures on average, so a changed picture changes its own
// run and leaves the others; where they let one grow to a whole megabyte that ends it, and the next begin elsewhere too.
std::vector<Run> runs_of(const std::vector<Kept>& pictures, uint64_t most) {
  std::vector<Run> out;
  Run open;
  uint64_t all = 0;
  const auto close = [&](Run& r) {
    scene::Encoder e("palladion.coverage2d.run.v1");
    for (const auto& p : r.pictures) e.hash(p->name);
    r.name = e.done();
    all += room_of(r.bytes);
    out.push_back(std::exchange(r, {}));
  };
  for (const auto& [p, entity] : pictures) {
    const uint64_t n = bytes_of(*p);
    Run alone;
    Run& to = n >= kAlone ? alone : open;
    if (all + (&to == &alone ? room_of(open.bytes) : 0) + room_of(to.bytes + n) > most) continue;  // it goes with the frame
    if (to.pictures.empty()) to.entity = entity;
    to.pictures.push_back(p), to.bytes += n, to.nanos += n * p->nanos;
    if (&to == &alone) {
      close(alone);
      continue;
    }
    const uint64_t draw = p->name.bytes[30] << 8 | p->name.bytes[31];  // even up to 2^16
    if (open.bytes >= kLongRun || draw * kAlone < (std::max(n, kAlone / 32) << 16)) close(open);
  }
  if (!open.pictures.empty()) close(open);
  return out;
}

class PictureLoader final : public loop::ResidentLoader {
 public:
  explicit PictureLoader(std::vector<Run> runs) {
    for (Run& r : runs) runs_.try_emplace(r.name, std::move(r));
  }
  loop::ResidentLayout measure(const ir::Hash& name) const override {
    const Run& run = runs_.at(name);
    loop::ResidentLayout layout;
    layout.bytes = room_of(run.bytes), layout.writeNs = run.nanos;
    return layout;
  }
  std::string name(const ir::Hash& name) const override {
    const Run& run = runs_.at(name);
    return "the pictures that paint entity " + std::to_string(run.entity) + (run.pictures.size() > 1 ? " and others" : "");
  }
  void write(const ir::Hash& name, const loop::ResidentLayout& layout, std::span<std::byte> to) const override {
    const Run& run = runs_.at(name);
    if (to.size() != layout.bytes || to.size() < run.bytes) throw std::invalid_argument("coverage2d: a resident range of another size");
    size_t at = 0;
    const auto clear = [&](size_t end) { std::memset(to.data() + at, 0, end - at), at = end; };
    for (const auto& p : run.pictures) {
      const auto made = p->make();
      if (made->size() != p->words) throw std::logic_error("coverage2d: a picture is not as large as was said");
      const size_t end = at + bytes_of(*p);
      std::memcpy(to.data() + at, made->data(), made->size() * 4), at += made->size() * 4;
      clear(end);
    }
    clear(to.size());
  }

 private:
  std::unordered_map<ir::Hash, Run, NameHash> runs_;
};

}  // namespace

std::vector<bool> PictureHistory::standing(const std::vector<std::pair<Draw, ir::Hash>>& now) {
  std::vector<bool> out;
  std::map<Draw, ir::Hash> next(now.begin(), now.end());
  std::lock_guard lock(mutex_);
  for (const auto& [draw, name] : now) {
    const auto was = last_.find(draw);
    out.push_back(was == last_.end() || was->second == name);
  }
  last_ = std::move(next);
  return out;
}

struct FrameData::Slot {
  ir::Hash hash;
  std::once_flag once, finish, front_once;
  std::atomic<bool> ready{false}, front_ready{false};
  std::atomic<size_t> bytes{0};
  StepData data;
  Overlay pixels;
  FrontData front;
  const DrawnLayers::Picture* picture = nullptr;  // null: it is of the frame's steps
  std::unique_ptr<const CpuFrame> alone;          // a picture's own
};

FrameData::FrameData() = default;
FrameData::~FrameData() = default;

std::shared_ptr<const FrameData> FrameData::make(std::shared_ptr<const scene::FrameDescription> frame,
                                                 std::shared_ptr<OutlineStore> outlines, std::shared_ptr<CpuReuse> reuse,
                                                 std::shared_ptr<bin::PathStore> paths, LightSteps light,
                                                 std::shared_ptr<SoftStore> soft, const KeepPictures* keep,
                                                 std::shared_ptr<const FrameLayers> layers, std::shared_ptr<const DrawnLayers> pictures) {
  auto out = open(std::move(frame), std::move(outlines), std::move(reuse), std::move(paths), std::move(soft), keep, std::move(layers), std::move(pictures), false);
  out->settle(light, keep);
  return out;
}

std::shared_ptr<FrameData> FrameData::open(std::shared_ptr<const scene::FrameDescription> frame, std::shared_ptr<OutlineStore> outlines,
                                           std::shared_ptr<CpuReuse> reuse, std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft,
                                           const KeepPictures* keep, std::shared_ptr<const FrameLayers> layers, std::shared_ptr<const DrawnLayers> pictures,
                                           bool device, uint64_t most) {
  if (!frame) throw std::invalid_argument("coverage2d: missing frame");
  if (layers && layers->steps.size() != frame->overlay.size()) throw std::invalid_argument("coverage2d: another frame's layers");
  std::shared_ptr<FrameData> out(new FrameData);
  out->frame_ = std::move(frame);
  out->layers_ = std::move(layers);
  if (const auto& finish = out->frame_->finish; finish && finish->fixed) {
    auto all = std::make_shared<scene::FrameDescription>(*out->drawn());
    all->overlay.push_back(finish->fixed);
    out->all_ = std::move(all);
    if (out->layers_) {
      auto with = std::make_shared<FrameLayers>(*out->layers_);
      with->drawn = out->all_, with->read.emplace_back();
      out->layers_ = std::move(with);
    }
  }
  const auto& steps = out->drawn()->overlay;
  for (uint32_t k = 0; k < steps.size(); ++k) {
    if (!steps[k] || out->slot(steps[k]->hash)) continue;
    auto s = std::make_unique<Slot>();
    s->hash = steps[k]->hash;
    s->data.step = s->front.step = k;
    out->slots_.push_back(std::move(s));
  }
  if (pictures)
    for (const DrawnLayers::Picture& p : pictures->pictures()) {
      auto s = std::make_unique<Slot>();
      s->hash = p.frame->overlay.at(0)->hash, s->picture = &p;
      out->picture_slots_.push_back(std::move(s));
    }
  out->pictures_ = std::move(pictures);
  out->soft_ = soft ? std::move(soft) : std::make_shared<SoftStore>();
  if (keep) {
    std::vector<std::pair<PictureHistory::Draw, ir::Hash>> names;
    std::vector<Kept> words;
    const auto look = [&](uint32_t step, const std::vector<DrawnPicture>& drawn) {
      std::map<uint32_t, uint32_t> of;  // an entity's pictures so far
      for (const DrawnPicture& d : drawn) {
        const uint32_t nth = of[d.entity]++;
        for (uint32_t k = 0; const auto& w : d.picture.sources()) {
          if (w) names.push_back({{step, d.entity, nth, k}, w->name}), words.push_back({w, d.entity});
          ++k;
        }
      }
    };
    for (const auto& s : out->slots_)
      look(s->data.step, pictures_of(*out->drawn(), s->data.step, keep->width, keep->height, keep->resources, *out->soft_, out->read(s->data.step)));
    for (uint32_t i = 0; i < out->picture_slots_.size(); ++i) {
      const DrawnLayers::Picture& p = *out->picture_slots_[i]->picture;
      look(1u << 31 | i, pictures_of(*p.frame, 0, int(p.width), int(p.height), keep->resources, *out->soft_, p.read()));
    }
    const auto stands = keep->history.standing(names);
    std::unordered_set<ir::Hash, NameHash> known;
    for (size_t i = 0; i < words.size(); ++i)
      if (stands[i] && known.insert(words[i].words->name).second) out->standing_.push_back({words[i].words, words[i].entity});
    if (device) {
      std::vector<std::shared_ptr<const PictureWords>> changing;
      for (size_t i = 0; i < words.size(); ++i)
        if (known.insert(words[i].words->name).second) changing.push_back(words[i].words);
      out->drawn_soft_ = DrawnSoft::make(changing, keep->resources, *out->soft_, paths.get(), most);
      if (out->drawn_soft_) {  // one that stands may lie in the content of another that doesn't
        ResidentPlaces drawn;
        out->drawn_soft_->places(0, drawn);
        std::erase_if(out->standing_, [&](const auto& p) { return drawn.contains(p.first->name); });
      }
    }
  }
  out->outlines_ = std::move(outlines);
  out->reuse_ = std::move(reuse);
  out->paths_ = std::move(paths);
  return out;
}

void FrameData::settle(LightSteps light, const KeepPictures* keep) {
  light_ = light;
  if (keep) {
    std::vector<Kept> kept;
    for (auto& [words, entity] : standing_) kept.push_back({std::move(words), entity});
    if (auto runs = runs_of(kept, keep->room); !runs.empty()) {
      loop::ResidentRequest ask{"coverage2d.pictures", 1, gpu::ResidentUsage::Bytes, {}, nullptr};
      for (const Run& r : runs) ask.contents.push_back(r.name);
      ask.loader = std::make_shared<PictureLoader>(runs);
      residents_ = keep->store.request(ask);
      if (residents_) for (size_t r = 0; r < runs.size(); ++r)
        for (uint64_t at = 0; const auto& p : runs[r].pictures) resident_[p->name] = {residents_->place(r), at}, at += bytes_of(*p);
    }
  }
  standing_.clear();
  if (drawn_soft_) drawn_soft_->places(residents_ ? uint32_t(residents_->size()) : 0, resident_);
}

FrameData::Slot* FrameData::slot(const ir::Hash& step) const {
  const auto it = std::ranges::find_if(slots_, [&](const auto& s) { return s->hash == step; });
  return it == slots_.end() ? nullptr : it->get();
}

// Of what the CPU has drawn: why the front passes did not, where they were asked. They were if it is laid out for them.
void FrameData::tell_refusal(const Slot& s, const ProcessorFrame& to) const {
  if (!s.front_ready.load(std::memory_order_acquire)) return;
  const bin::Upload& u = s.front.upload;
  const DrawnLayers::Picture* p = s.picture;
  const std::string_view why = !u ? std::string_view(u.refusal) : u.paints.places.size() > parts::kMostPlaces ? "pictures" : p ? "" : "a dispatch";
  if (!why.empty()) to.refused(why, uint32_t((p ? *p->frame->overlay[0] : *drawn()->overlay[s.data.step]).draws.size()));
}

const StepData* FrameData::build(const ir::Hash& step, const regions::FrameContext& context) const {
  Slot* s = slot(step);
  return s ? &draw(*s, context) : nullptr;
}
const StepData& FrameData::build_picture(size_t picture, const regions::FrameContext& context) const { return draw(*picture_slots_.at(picture), context); }

const StepData& FrameData::draw(Slot& own, const regions::FrameContext& context) const {
  Slot* s = &own;
  if (context.description != frame_) throw std::invalid_argument("coverage2d: another frame's context");
  std::call_once(s->once, [&] {
    auto& d = s->data;
    try {
      if (const DrawnLayers::Picture* p = s->picture)
        s->alone = std::make_unique<const CpuFrame>(p->frame, int(p->width), int(p->height), context.resources, kCurveTolerance, Keys::Skip, nullptr,
                                                    outlines_, soft_.get(),
                                                    p->layers ? std::shared_ptr<const std::vector<StepLayers>>(p->layers, &p->layers->read) : nullptr,
                                                    pictures_->above());
      else std::call_once(once_, [&] {
        drawn_ = std::make_unique<const CpuFrame>(drawn(), int(context.settings.output_width), int(context.settings.output_height),
                                                  context.resources, kCurveTolerance, Keys::Write, reuse_, outlines_, soft_.get(),
                                                  layers_ ? std::shared_ptr<const std::vector<StepLayers>>(layers_, &layers_->read) : nullptr);
      });
      regions::WorkerLease lease;
      std::unique_ptr<CpuExecutor> own;
      CpuExecutor* executor = lease.coverage();
      if (!executor) {
        d.fresh_executor = true;
        own = std::make_unique<CpuExecutor>();
        executor = own.get();
      }
      const CpuStep& drawn = (s->alone ? *s->alone : *drawn_).sizes(d.step, *executor);
      s->bytes += drawn.kept_bytes();
      d.lists = tile_lists(drawn, &resident_);
      s->bytes += d.lists.tiles.capacity() * 4;
      d.drawn = &drawn;
      if (context.producers.on_processor) tell_refusal(*s, *context.producers.on_processor);
    } catch (const std::exception& e) {
      d.lists = {};
      d.error = *e.what() ? e.what() : "coverage2d: a step could not be drawn";
    }
    s->ready.store(true, std::memory_order_release);
  });
  return s->data;
}

const StepData* FrameData::find(const ir::Hash& step) const {
  const Slot* s = slot(step);
  return s && s->ready.load(std::memory_order_acquire) ? &s->data : nullptr;
}

const StepData* FrameData::find_picture(size_t picture) const {
  const Slot& s = *picture_slots_.at(picture);
  return s.ready.load(std::memory_order_acquire) ? &s.data : nullptr;
}

const FrontData* FrameData::front(const ir::Hash& step, const regions::FrameContext& context) const {
  Slot* s = slot(step);
  return s ? &lay_out(*s, context) : nullptr;
}
const FrontData& FrameData::front_picture(size_t picture, const regions::FrameContext& context) const { return lay_out(*picture_slots_.at(picture), context); }

const FrontData& FrameData::lay_out(Slot& own, const regions::FrameContext& context) const {
  Slot* s = &own;
  if (context.description != frame_) throw std::invalid_argument("coverage2d: another frame's context");
  std::call_once(s->front_once, [&] {
    auto& u = s->front.upload;
    try {
      const DrawnLayers::Picture* p = s->picture;
      const bool above = p ? pictures_->above() : drawn()->overlay.at(s->front.step)->above;  // as CpuFrame has it
      u = bin::build(p ? *p->frame : *drawn(), s->front.step, int(p ? p->width : context.settings.output_width),
                     int(p ? p->height : context.settings.output_height), context.resources, kCurveTolerance, paths_.get(), true,
                     soft_.get(), &resident_, p ? p->read() : read(s->front.step), p ? pictures_->folds() : above, {}, above, bin::See::Auto,
                     !p);  // of pictures a node draws many at once, and learns nothing of one
    } catch (const std::exception& e) {
      u = {};
      u.refusal = *e.what() ? e.what() : "coverage2d: a step could not be laid out";
    }
    s->bytes += u.draws.capacity() * sizeof(bin::Draw) + u.tables.capacity() * 4 + u.paths.capacity() * sizeof(bin::Path);
    s->front_ready.store(true, std::memory_order_release);
  });
  return s->front;
}

const FrameLayers::Step* FrameData::cut(const ir::Hash& step) const {
  for (size_t k = 0; layers_ && k < frame_->overlay.size(); ++k)
    if (layers_->steps[k].stack && frame_->overlay[k]->hash == step) return &layers_->steps[k];
  return nullptr;
}

const StepLayers* FrameData::reads(const ir::Hash& step) const {
  for (size_t k = 0; layers_ && k < layers_->read.size(); ++k)
    if (layers_->drawn->overlay[k] && layers_->drawn->overlay[k]->hash == step) return &layers_->read[k];
  return nullptr;
}

std::optional<Overlay> FrameData::laid(const ir::Hash& step, const regions::FrameContext& context) const {
  const FrameLayers::Step* of = cut(step);
  if (!of) return std::nullopt;
  std::vector<const Overlay*> runs;
  for (uint32_t r = 0; r < of->runs; ++r) {
    const ir::Hash& run = drawn()->overlay[of->first + r]->hash;
    build(run, context);
    runs.push_back(finished(run));
    if (!runs.back()) return std::nullopt;
  }
  return lay(*of->stack, runs, int(context.settings.output_width), int(context.settings.output_height));
}

uint64_t FrameData::points(const ir::Hash& step, const regions::FrameContext& context) const {
  const Slot* s = slot(step);
  return s ? bin::drawn_points(*drawn(), s->front.step, context.resources) : 0;
}

uint64_t FrameData::points(const regions::FrameContext& context) const {
  std::call_once(points_once_, [&] {
    for (const auto& s : slots_) points_ += bin::drawn_points(*drawn(), s->front.step, context.resources);
  });
  return points_;
}

const FrontData* FrameData::find_front(const ir::Hash& step) const {
  const Slot* s = slot(step);
  return s && s->front_ready.load(std::memory_order_acquire) ? &s->front : nullptr;
}

const FrontData* FrameData::find_front_picture(size_t picture) const {
  const Slot& s = *picture_slots_.at(picture);
  return s.front_ready.load(std::memory_order_acquire) ? &s.front : nullptr;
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
  for (const auto* all : {&slots_, &picture_slots_})
    for (const auto& s : *all) n += sizeof(Slot) + s->bytes.load();
  return n;
}

}  // namespace palladion::render::coverage2d
