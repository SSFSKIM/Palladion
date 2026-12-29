#include "palladion/render/coverage2d/frame_data.h"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <stdexcept>
#include <unordered_set>
#include <utility>

#include "node_parts.h"
#include "palladion/render/coverage2d/drawn_soft.h"
#include "palladion/render/coverage2d/image.h"
#include "palladion/render/coverage2d/layer_view.h"
#include "palladion/render/coverage2d/on_processor.h"
#include "palladion/render/coverage2d/soft.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/worker.h"
#include "resident_pictures.h"
#include "wide.h"
#include "palladion/scene/compose.h"

namespace palladion::render::coverage2d {
std::vector<bool> PictureHistory::standing(const std::vector<std::pair<Draw, ir::Hash>>& now, bool unknown) {
  std::vector<bool> out;
  std::map<Draw, ir::Hash> next(now.begin(), now.end());
  std::lock_guard lock(mutex_);
  for (const auto& [draw, name] : now) {
    const auto was = last_.find(draw);
    out.push_back(was == last_.end() ? unknown : was->second == name);
  }
  last_ = std::move(next);
  return out;
}

struct FrameData::Slot {
  ir::Hash hash;
  std::once_flag once, finish, front_once, shaders_once;
  std::vector<ShaderPicture> shaders;
  std::atomic<bool> ready{false}, front_ready{false};
  std::atomic<size_t> bytes{0};
  StepData data;
  Overlay pixels;
  FrontData front;
  const DrawnLayers::Picture* picture = nullptr;  // null: it is of the frame's steps
  std::unique_ptr<const CpuFrame> alone;          // a picture's own
};

std::shared_ptr<const FieldInputs> field_inputs(const scene::FrameDescription& frame, const FrameLayers* layers, std::vector<graph::LayeredStep>& read,
                                                int width,int height,const CpuResources& resources,SoftStore& store) {
  if (!frame.view) return {};
  const float unit=float(width)/frame.view->frame_size[0];
  std::shared_ptr<FieldInputs> out;
  const auto of=[&](const scene::OverlayStep& step, const StepLayers* laid) {
    std::vector<ir::Hash> names;
    if (out) if (auto it=out->reads.find(step.hash);it!=out->reads.end()) return it->second;
    size_t group=0, hidden=0;
    for (size_t i=0;i<step.draws.size();++i) {
      const auto* d=step.draws[i];
      if (!d->form || !d->form->wide || !scene::composed_shows(*d,step.header) || (laid && laid->of(*d))) continue;
      for (;group<step.groups.size() && step.groups[group].first<=i;++group)
        if (step.groups[group].opacity==0) hidden=std::max(hidden,size_t(step.groups[group].last));
      if (i<hidden) continue;
      Placed placed;
      try {
        paint_draw(*d,to_pixels(*d,step.header,unit,width,height,aside_of(*frame.view,unit)),width,height,resources,store,placed,step.over_scene);
      } catch (const std::exception&) {
        continue;  // the member that actually draws the paint reports its error
      }
      for (const auto& f:placed.forms) if (f.wide && !f.wide->name.is_zero()) {
        if (!out) out=std::make_shared<FieldInputs>();
        if (std::ranges::find(names,f.wide->name)!=names.end()) continue;
        names.push_back(f.wide->name);
        out->fields.try_emplace(f.wide->name,f.wide);
      }
    }
    if (!names.empty()) out->reads.emplace(step.hash,names);
    return names;
  };
  for (size_t k=0;k<frame.overlay.size();++k) {
    if (layers && layers->steps[k].stack) {
      for(size_t r=0;r<read[k].runs.size();++r) {
        const auto index=layers->steps[k].first+r;
        read[k].runs[r].fields=of(*layers->drawn->overlay[index],&layers->read[index]);
      }
    } else if (frame.overlay[k]) {
      auto names=of(*frame.overlay[k],layers ? &layers->read[layers->steps[k].first] : nullptr);
      if (names.empty()) continue;
      if (read.empty()) read.resize(frame.overlay.size());
      read[k].fields=std::move(names);
    }
  }
  return out;
}
std::span<const ir::Hash> FrameData::field_names(const ir::Hash& step) const {
  if (fields_) if (auto it=fields_->reads.find(step);it!=fields_->reads.end()) return it->second;
  return {};
}

FrameData::FrameData() = default;
FrameData::~FrameData() = default;

std::shared_ptr<const FrameData> FrameData::make(std::shared_ptr<const scene::FrameDescription> frame,
                                                 std::shared_ptr<OutlineStore> outlines, std::shared_ptr<CpuReuse> reuse,
                                                 std::shared_ptr<bin::PathStore> paths, LightSteps light,
                                                 std::shared_ptr<SoftStore> soft, const KeepPictures* keep,
                                                 std::shared_ptr<const FrameLayers> layers, std::shared_ptr<const DrawnLayers> pictures,
                                                 std::shared_ptr<const FieldInputs> fields) {
  auto out = open(std::move(frame), std::move(outlines), std::move(reuse), std::move(paths), std::move(soft), keep, std::move(layers), std::move(pictures), false, UINT64_MAX, std::move(fields));
  out->settle(light, keep);
  return out;
}

std::shared_ptr<FrameData> FrameData::open(std::shared_ptr<const scene::FrameDescription> frame, std::shared_ptr<OutlineStore> outlines,
                                           std::shared_ptr<CpuReuse> reuse, std::shared_ptr<bin::PathStore> paths, std::shared_ptr<SoftStore> soft,
                                           const KeepPictures* keep, std::shared_ptr<const FrameLayers> layers, std::shared_ptr<const DrawnLayers> pictures,
                                           bool device, uint64_t most, std::shared_ptr<const FieldInputs> fields) {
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
    // A step's kernels would read the plane's numbers as a net's, whose counts and addresses they are not.
    if (std::ranges::any_of(steps[k]->draws, [](const scene::Draw2* d) { return d->rest && d->rest->plane; }))
      throw std::invalid_argument("coverage2d: a drawing laid out for a plane (plane_drawing) in a flat step; it is drawn as a card (plane_card)");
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
  out->fields_ = std::move(fields);
  out->soft_ = soft ? std::move(soft) : std::make_shared<SoftStore>();
  if (keep) {
    std::vector<std::pair<PictureHistory::Draw, ir::Hash>> names;
    std::vector<PaintsWith> words;
    const auto look = [&](uint32_t step, uint32_t reader, const std::vector<DrawnPicture>& drawn) {
      std::map<uint32_t, uint32_t> of;  // an entity's pictures so far
      for (const DrawnPicture& d : drawn) {
        const uint32_t nth = of[d.entity]++;
        for (uint32_t k = 0; const auto& w : d.picture.sources()) {
          if (w) names.push_back({{step, d.entity, nth, k}, w->name}), words.push_back({w, d.entity, reader});
          ++k;
        }
      }
    };
    for (const auto& s : out->slots_)
      look(s->data.step, 0, pictures_of(*out->drawn(), s->data.step, keep->width, keep->height, keep->resources, *out->soft_, out->read(s->data.step)));
    for (uint32_t i = 0; i < out->picture_slots_.size(); ++i) {
      const DrawnLayers::Picture& p = *out->picture_slots_[i]->picture;
      look(1u << 31 | i, i + 1, pictures_of(*p.frame, 0, int(p.width), int(p.height), keep->resources, *out->soft_, p.read()));
    }
    // One that no frame before showed is as likely the first of many. Of a lit body that moves that is one for every part and step of the
    // shutter, whose cells take the processor seconds each and the card nothing: so it is only kept once it has stood.
    const auto stands = keep->history.standing(names, !device);
    std::unordered_set<ir::Hash, NameHash> known;
    for (size_t i = 0; i < words.size(); ++i)
      if ((stands[i] || words[i].words->drawing) && known.insert(words[i].words->name).second) out->standing_.push_back(words[i]);
    if (device) {
      std::vector<std::shared_ptr<const PictureWords>> changing;
      for (size_t i = 0; i < words.size(); ++i)
        if (known.insert(words[i].words->name).second) changing.push_back(words[i].words);
      out->drawn_soft_ = DrawnSoft::make(changing, keep->resources, *out->soft_, paths.get(), most);
      if (out->drawn_soft_) {  // one that stands may lie in the content of another that doesn't
        ResidentPlaces drawn;
        out->drawn_soft_->places(0, drawn);
        std::erase_if(out->standing_, [&](const auto& p) { return drawn.contains(p.words->name); });
        // An image that paints their contents stands however they change. The parts of a body may all read one, a megabyte and more, in each
        // step, and every frame under way would hold a copy for each.
        for (const DrawnSoft::Picture& p : out->drawn_soft_->pictures())
          for (const auto& s : p.upload.paints.sources)
            if (!s.resident && s.of->drawing && known.insert(s.of->name).second) out->standing_.push_back({s.of});
      }
    }
    out->going_ = std::move(words);
  }
  out->outlines_ = std::move(outlines);
  out->reuse_ = std::move(reuse);
  out->paths_ = std::move(paths);
  return out;
}

void FrameData::settle(LightSteps light, const KeepPictures* keep) {
  light_ = light;
  if (keep) {
    auto lie = keep_pictures(keep->store, standing_, keep->room);
    residents_ = std::move(lie.set), resident_ = std::move(lie.places);
  }
  standing_.clear();
  if (drawn_soft_) {
    drawn_soft_->places(residents_ ? uint32_t(residents_->size()) : 0, resident_);
    if (residents_) drawn_soft_->reside(resident_);
  }
  // The others go with the frame. Blurred ones are drawn here, and the store has them for the one thread that writes all
  // frames, which would draw them else; where the frames under way together take little of what it holds (soft.h).
  std::map<ir::Hash, const PictureWords*> blurred;
  size_t bytes = 0;
  for (const PaintsWith& w : going_)
    if (!resident_.contains(w.words->name) && dynamic_cast<const Later<Cells>*>(w.words.get()) && blurred.try_emplace(w.words->name, w.words.get()).second) bytes += w.words->words * 4;
  if (bytes <= size_t(8) << 20)
    for (const auto& [name, of] : blurred) of->make();
  going_.clear();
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
  const std::string_view why = !u ? std::string_view(u.refusal) : u.paints.place_count() > parts::kMostPlaces ? "pictures" : p ? "" : "a dispatch";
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
      if (!s->picture) d.lists.paints.field_products(field_names(s->hash));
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
      if (!p) u.paints.field_products(field_names(s->hash));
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

const std::vector<ShaderPicture>& FrameData::shaders(const ir::Hash& step, const regions::FrameContext& context) const {
  Slot* s = slot(step);
  if (!s) throw std::invalid_argument("coverage2d: the frame has no overlay step of the node's hash");
  std::call_once(s->shaders_once, [&] {
    const int width = int(context.settings.output_width), height = int(context.settings.output_height);
    const float unit = float(width) / drawn()->view->frame_size[0];
    s->shaders = shader_pictures(*drawn()->overlay[s->data.step], unit, width, height, context.resources, aside_of(*drawn()->view, unit));
  });
  return s->shaders;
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

uint64_t FrameData::next_serial() {
  static std::atomic<uint64_t> next{0};
  return ++next;
}

size_t FrameData::bytes() const {
  size_t n = sizeof(FrameData);
  for (const auto* all : {&slots_, &picture_slots_})
    for (const auto& s : *all) n += sizeof(Slot) + s->bytes.load();
  return n;
}

}  // namespace palladion::render::coverage2d
