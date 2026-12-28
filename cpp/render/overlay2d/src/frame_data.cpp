#include "palladion/render/overlay2d/frame_data.h"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <functional>
#include <stdexcept>

#include "palladion/render/overlay2d/adapter.h"
#include "palladion/render/regions/context.h"
#include "palladion/render/regions/counters.h"
#include "palladion/render/regions/worker.h"
#include "palladion/render/tier0/thread_pool.h"

namespace palladion::render::overlay2d {

namespace {

tier0::Mode mode_of(schema::Tier0Mode m) {
  switch (m) {
    case schema::Tier0Mode::Mask64: return tier0::Mode::Mask64;
    case schema::Tier0Mode::Analytic: return tier0::Mode::Analytic;
    default: return tier0::Mode::Hybrid64;
  }
}

void finish(Section& s) {
  const tier0::StripBuffer& b = s.strips;
  StepUniforms& u = s.uniforms;
  u = {};
  u.tiles_x = std::uint32_t(b.tiles_x);
  u.wide_w = std::uint32_t(b.wide_w);
  u.width = std::uint32_t(b.width);
  u.height = std::uint32_t(b.height);
  std::uint64_t at = 0;
  const auto take = [&](const std::vector<std::uint32_t>& v) {
    const std::uint64_t base = at;
    at += v.size();
    return std::uint32_t(std::min<std::uint64_t>(base, UINT32_MAX));
  };
  u.tile_base = take(b.tiles);
  u.cmd_base = take(b.commands);
  u.data_base = take(b.data);
  u.simple_base = take(b.simple);
  u.simple_n = std::uint32_t(b.simple.size());
  u.complex_base = take(b.complex);
  u.complex_n = std::uint32_t(b.complex.size());
  u.paint_base = 0;
  u.sample_bits = b.sample_bits;
  u.out_base = 0;
  s.words = at;
  s.paints = b.paints.size();
  s.work = work_of(b, false);  // the fragment bounds where a row prices them (node.cpp's sizes)
}

}  // namespace

void pack(const Section& s, std::span<std::uint32_t> words, std::span<tier0::Paint> paints) {
  const tier0::StripBuffer& b = s.strips;
  if (words.size() < s.words || paints.size() < s.paints) throw std::length_error("overlay2d: stream regions too small");
  std::uint32_t* w = words.data();
  for (const std::vector<std::uint32_t>* v : {&b.tiles, &b.commands, &b.data, &b.simple, &b.complex}) {
    if (!v->empty()) std::memcpy(w, v->data(), v->size() * sizeof(std::uint32_t));
    w += v->size();
  }
  if (!b.paints.empty()) std::memcpy(paints.data(), b.paints.data(), b.paints.size() * sizeof(tier0::Paint));
}

// A step of the overlay, and past the last, what is fixed over the frame's finish; null for none.
static const scene::OverlayStep* step_at(const scene::FrameDescription& d, std::uint32_t k) {
  return k < d.overlay.size() ? d.overlay[k].get() : d.finish ? d.finish->fixed.get() : nullptr;
}

std::shared_ptr<const FrameData> FrameData::make(const scene::FrameDescription& d, int wide_w) {
  if (wide_w != 8 && wide_w != 16 && wide_w != 32 && wide_w != 64)
    throw std::invalid_argument("overlay2d: a wide-tile width of 8, 16, 32 or 64");
  auto f = std::make_shared<FrameData>();
  f->wide_w_ = wide_w;
  for (std::uint32_t k = 0; k <= d.overlay.size(); ++k) {
    if (!step_at(d, k)) continue;
    const ir::Hash& h = step_at(d, k)->hash;
    if (std::any_of(f->slots_.begin(), f->slots_.end(), [&](const auto& s) { return s->hash == h; })) continue;
    auto slot = std::make_unique<Slot>();
    slot->hash = h;
    slot->step = k;
    f->slots_.push_back(std::move(slot));
  }
  return f;
}

const Section* FrameData::find(const ir::Hash& h) const {
  for (const auto& s : slots_)
    if (s->hash == h) return s->ready.load(std::memory_order_acquire) ? &s->section : nullptr;
  return nullptr;
}

FrameData::Slot* FrameData::slot(const ir::Hash& h) const {
  for (const auto& s : slots_)
    if (s->hash == h) return s.get();
  return nullptr;
}

void FrameData::fill(Slot& slot, const std::function<void(Section&, PathCache&)>& strips) {
  std::call_once(slot.once, [&] {
    using Clock = std::chrono::steady_clock;
    regions::ProducerCounts* const counts = regions::CounterScope::current();
    const Clock::time_point start = counts ? Clock::now() : Clock::time_point{};
    Section& sec = slot.section;
    sec.step = slot.step;
    PathCache& cache = thread_path_cache();
    const std::uint64_t parsed = cache.parses();
    try {
      strips(sec, cache);
      if (counts) {
        counts->flat_segments += sec.strips.stats.segments;
        counts->strip_commands += sec.strips.commands.size() / 2;
      }
      // Every wide tile in exactly one list (strips.cpp), checked before anything indexes the strips by a listed tile
      // (finish's counts): the lists together write every pixel once, which the boundary cut's two passes rely on
      // (neither clears what the other leaves). A failure is the section's, by name, as any build failure is.
      if (std::string why = partition_error(sec.strips); !why.empty()) throw std::runtime_error(why);
      finish(sec);
    } catch (const std::exception& e) {
      sec = Section{};
      sec.step = slot.step;
      sec.error = e.what();
    }
    if (counts) {  // a failed build counts too: its work was done, though it left no strips
      counts->overlay_prepare_ns += std::chrono::duration_cast<std::chrono::nanoseconds>(Clock::now() - start).count();
      ++counts->strip_builds;
      counts->path_parses += cache.parses() - parsed;
    }
    slot.ready.store(true, std::memory_order_release);
  });
}

const Section* FrameData::build(const ir::Hash& h, const scene::Vec2& frame_size, const regions::FrameContext& ctx) const {
  Slot* s = slot(h);
  if (!s) return nullptr;
  fill(*s, [&](Section& sec, PathCache& cache) {
    const scene::FrameDescription& d = *ctx.description;
    StepList list;
    display_list(*step_at(d, s->step), s->step, frame_size, int(ctx.settings.output_width),
                 int(ctx.settings.output_height), ctx.resources.bytes(), cache, tier0::kFlattenTolerance, list, d.view->middle);
    tier0::Config cfg;
    cfg.mode = mode_of(ctx.settings.tier0_mode);
    cfg.wide_w = wide_w_;
    regions::WorkerLease lease;
    if (tier0::StripBuilder* b = lease.strips()) {
      b->build(list.list, cfg, sec.strips);
    } else {
      if (auto* counts = regions::CounterScope::current()) ++counts->fresh_builders;
      tier0::ThreadPool pool(1);
      tier0::StripBuilder fresh(pool);
      fresh.build(list.list, cfg, sec.strips);
    }
  });
  return &s->section;
}

bool FrameData::build_from(const ir::Hash& h, tier0::StripBuffer strips) const {
  Slot* s = slot(h);
  if (!s || s->ready.load(std::memory_order_acquire)) return false;
  bool used = false;
  fill(*s, [&](Section& sec, PathCache&) {
    sec.strips = std::move(strips);
    used = true;
  });
  return used;
}

}  // namespace palladion::render::overlay2d
