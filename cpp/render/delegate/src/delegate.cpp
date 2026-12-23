#include "palladion/render/delegate/delegate.h"

#include <algorithm>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <utility>

#include "palladion/ir/snapshot.h"
#include "palladion/render/frame/view_transform.h"
#include "palladion/render/tier1/tier1.h"

namespace palladion::render::delegate {

namespace {

ir::Hash tagged(std::string_view domain, std::span<const std::string_view> parts) {
  std::vector<std::uint8_t> b(domain.begin(), domain.end());
  b.push_back(0);
  for (std::string_view p : parts) {
    const std::uint64_t n = p.size();
    for (int i = 0; i < 8; ++i) b.push_back(std::uint8_t(n >> (8 * i)));
    b.insert(b.end(), p.begin(), p.end());
  }
  return ir::blake3(b);
}

std::string join(const ir::Diagnostics& d) {
  std::string s;
  for (const ir::Diagnostic& x : d.items()) {
    if (!s.empty()) s += "; ";
    s += std::string(x.code->code) + ": " + x.message;
  }
  return s;
}

}  // namespace

std::uint32_t max_texture_dimension(const rhi::Caps& device) {
  for (const auto& [name, value] : device.manifest)
    if (name == "max_image_dimension_2d") {
      std::uint64_t v = 0;
      if (value.empty() || value.size() > 10) break;
      for (char c : value) {
        if (c < '0' || c > '9') return 0;
        v = v * 10 + std::uint64_t(c - '0');
      }
      return v <= 0xFFFFFFFFu ? std::uint32_t(v) : 0;
    }
  // The Metal backend reports no figure: every device it accepts is of the Apple7 family or
  // later, whose 2D textures Apple's feature set tables bound at 16384 a side. A Vulkan device
  // that reports none gets the core specification's guaranteed minimum.
  return device.backend == rhi::Backend::Metal ? 16384u : 4096u;
}

const rhi::VariantRegistry& registry() {
  static const rhi::VariantRegistry r = [] {
    rhi::VariantRegistry x;
    tier1::registerTier1Variants(x);
    return x;
  }();
  return r;
}

namespace {

// Whether the frame states a shadow: a lamp that casts, and a lit draw that does.
bool states_shadows(std::span<const std::uint8_t> snapshot) {
  const schema::Tier1Section* t = flatbuffers::GetRoot<schema::FrameSnapshot>(snapshot.data())->tier1();
  return t && t->lamps() && t->draws() && std::ranges::any_of(*t->lamps(), [](const auto* l) { return l->casts_shadows(); }) &&
         std::ranges::any_of(*t->draws(), [](const auto* w) { return w->casts_shadows(); });
}

// The request's size replaces the preset's only when both sides are given.
void replace_size(schema::PresetT& p, std::uint32_t width, std::uint32_t height) {
  if (width != 0 && height != 0 && p.settings) {
    p.settings->output_width = width;
    p.settings->output_height = height;
  }
}

}  // namespace

std::optional<std::array<std::uint32_t, 2>> builtin_output_size(std::string_view name, std::uint32_t width,
                                                                std::uint32_t height) {
  std::optional<schema::PresetT> p = rhi::builtinPreset(name, registry());
  if (!p || !p->settings) return std::nullopt;
  replace_size(*p, width, height);
  return std::array<std::uint32_t, 2>{p->settings->output_width, p->settings->output_height};
}

std::optional<rhi::ResolvedPreset> resolve_builtin(std::string_view name, const rhi::Caps& device, std::uint32_t width,
                                                   std::uint32_t height, std::string* error,
                                                   const std::function<void(schema::PresetSettingsT&)>& change) {
  std::optional<schema::PresetT> p = rhi::builtinPreset(name, registry());
  if (!p) {
    if (error) {
      *error = "no built-in preset \"" + std::string(name) + "\" (built-in:";
      for (const std::string& n : rhi::builtinPresetNames()) *error += " " + n;
      *error += ")";
    }
    return std::nullopt;
  }
  replace_size(*p, width, height);
  if (change && p->settings) change(*p->settings);
  // The output is a 2D render target: a side the device cannot allocate is refused here, as
  // the preset is resolved and before any renderer is made, rather than failing the allocation.
  if (p->settings) {
    const std::uint32_t limit = max_texture_dimension(device), w = p->settings->output_width,
                        h = p->settings->output_height;
    if (w == 0 || h == 0 || w > limit || h > limit) {
      if (error)
        *error = "output size " + std::to_string(w) + "x" + std::to_string(h) + " is outside this device's " +
                 "2D texture limit: each side from 1 to " + std::to_string(limit) + " pixels";
      return std::nullopt;
    }
  }
  return rhi::resolvePreset(*p, registry(), device, error);
}

// The bound, in one place. With the frame fw x fh units and the output w x h pixels, each side
// is within a pixel of the side the frame's aspect implies for the other:
//   |w - h * fw / fh| < 1  <=>  (w - 1) * fh < h * fw < (w + 1) * fh   (the width, for this height)
//   |h - w * fh / fw| < 1  <=>  (h - 1) * fw < w * fh < (h + 1) * fw   (the height, for this width)
// For a frame at least as wide as high (fw >= fh) the first implies the second, and for a taller
// one the second implies the first, so the decision is the first for fw >= fh and the second,
// its axes swapped, otherwise. Each side is then its implied side rounded down or up (854 x 480
// at 16:9, where 480 lines are 853.33 wide), and a side a whole pixel from it is refused.
//
// The endpoints are compared, not a difference of products with the bound: each product is
// rounded once, and rounding is monotone, so a strict comparison of two rounded products never
// passes a size the exact products refuse; a size exactly on the bound has equal products in
// exact arithmetic and so equal rounded ones (1081 x 1080 of a square frame of any units is
// (w - 1) * fh against h * fw, the same product twice), and is refused. Only a size whose exact
// products lie within one rounding of each other (a relative 2^-53) can be refused although
// inside. With integer frame sides (16 x 9) every product is an integer below 2^53 and the
// comparison is exact. The same values decide the same way on every host (root I3's
// -ffp-contract=off).
bool output_matches_frame(const std::array<double, 2>& frame_size, std::uint32_t width, std::uint32_t height,
                          std::string* error) {
  const double fw = frame_size[0], fh = frame_size[1];
  if (!(std::isfinite(fw) && std::isfinite(fh) && fw > 0 && fh > 0)) return true;
  const double w = width, h = height;
  const bool fits = fw >= fh ? (w - 1) * fh < h * fw && h * fw < (w + 1) * fh
                             : (h - 1) * fw < w * fh && w * fh < (h + 1) * fw;
  if (fits) return true;
  if (error) {
    char text[256];
    std::snprintf(text, sizeof text,
                  "output size %ux%u (aspect %.4f) is not the frame's aspect %.4f (%g x %g units) to within a pixel "
                  "of rounding: at %u pixels high the frame is %.2f wide. A frame renders at its own aspect; another "
                  "aspect is another frame",
                  width, height, h > 0 ? w / h : 0.0, fw / fh, fw, fh, height, h * fw / fh);
    *error = text;
  }
  return false;
}

ir::Hash shader_pack_hash() {
  static const std::string_view parts[] = {"compiled into the engine image; named by the engine build id"};
  return tagged("palladion.shader-pack.v1", parts);
}

ir::DeviceFingerprint fingerprint(const rhi::Caps& device) {
  ir::DeviceFingerprint f;
  f.backend = device.backend == rhi::Backend::Metal ? schema::Backend::Metal : schema::Backend::Vulkan;
  f.adapter = device.adapter;
  f.driver = device.driverVersion;
  return f;
}

ir::Hash render_epoch(const ir::Hash& engine_build_id, const rhi::Caps& device) {
  ir::RenderEpochInputs in;
  in.engine_build_id = engine_build_id;
  // Invariant (C1's ruling on FD6): every shader is compiled into the image the engine build id
  // hashes, so the shader pack is a fixed tagged value. A pack that ships apart from the image
  // (a file read at run time, a downloaded cache) puts its own hash here.
  in.shader_pack = shader_pack_hash();
  // K6.b's: every OpenColorIO view's config, its generated GPU code and its tables.
  in.colour_config = frame::colour_configuration_hash();
  in.device = fingerprint(device);
  return ir::render_epoch(in);
}

// ------------------------------------------------------------------ PackageFrames

std::unique_ptr<PackageFrames> PackageFrames::open(std::vector<std::uint8_t> bytes, ir::Diagnostics& diagnostics) {
  return open(eval::OpenedPackage::open(std::move(bytes), diagnostics), diagnostics);
}

std::unique_ptr<PackageFrames> PackageFrames::open(std::shared_ptr<const eval::OpenedPackage> package,
                                                   ir::Diagnostics& diagnostics) {
  if (!package) return nullptr;
  if (!package->container().built()) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), "a wire container, not a built package: build it first");
    return nullptr;
  }
  std::unique_ptr<PackageFrames> p(new PackageFrames());
  p->evaluator_ = package->evaluator(diagnostics);
  if (!p->evaluator_) return nullptr;
  p->package_ = std::move(package);
  return p;
}

PackageFrames::~PackageFrames() {
  if (evaluator_) evaluator_->release_scratch();
}

std::unique_ptr<PackageFrames> PackageFrames::open(const std::filesystem::path& path, ir::Diagnostics& diagnostics) {
  std::string error;
  std::optional<std::vector<std::uint8_t>> bytes = ir::read_file(path, error);
  if (!bytes) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), path.string() + ": " + error);
    return nullptr;
  }
  return open(std::move(*bytes), diagnostics);
}

std::int64_t PackageFrames::frame_count() const { return evaluator_->duration(); }

std::array<double, 2> PackageFrames::frame_size() const {
  const schema::Composition* c = container().package() ? container().package()->composition() : nullptr;
  const schema::Vec2* f = c ? c->frame_size() : nullptr;
  return f ? std::array<double, 2>{f->x(), f->y()} : std::array<double, 2>{0, 0};
}

std::optional<std::vector<std::uint8_t>> PackageFrames::snapshot(std::int64_t frame, const eval::Shutter& shutter,
                                                                 ir::Diagnostics& diagnostics) const {
  return evaluator_->snapshot(frame, shutter, diagnostics);
}

std::span<const std::uint8_t> PackageFrames::resource(const ir::Hash& hash) const {
  std::optional<std::span<const std::uint8_t>> r = evaluator_->resource(hash);
  return r ? *r : std::span<const std::uint8_t>();
}

frame::ResourceFn PackageFrames::resources() const {
  return [this](const ir::Hash& h) { return resource(h); };
}

// ------------------------------------------------------------------ RenderDelegate

RenderDelegate::RenderDelegate(rhi::Device& device, rhi::ResolvedPreset preset, frame::FrameOptions options)
    : device_(device), preset_(std::move(preset)),
      renderer_(std::make_unique<frame::FrameRenderer>(device, preset_, options)) {}

RenderDelegate::~RenderDelegate() = default;

eval::Shutter RenderDelegate::shutter() const {
  return preset_.table.settings ? eval::Shutter::of(*preset_.table.settings) : eval::Shutter{};
}

std::uint32_t RenderDelegate::slots() const { return renderer_->slots(); }

frame::Ticket RenderDelegate::submit(std::span<const std::uint8_t> snapshot, const frame::ResourceFn& resources,
                                     bool entity) {
  frame::FrameInput in;
  in.snapshot = snapshot;
  in.resources = resources;
  in.entity = entity;
  return renderer_->submit(in);
}

frame::FrameOutput RenderDelegate::finish(frame::Ticket ticket) { return renderer_->finish(ticket); }

frame::CpuFrame RenderDelegate::read(const frame::FrameOutput& output) { return renderer_->read(output); }

std::vector<std::uint32_t> RenderDelegate::read_entities(const frame::FrameOutput& output, std::span<const std::uint64_t> pixels) {
  return renderer_->read_entities(output, pixels);
}

std::optional<frame::PendingRead> RenderDelegate::read_async(const frame::FrameOutput& output, std::uint32_t buffers) {
  return renderer_->read_async(output, buffers);
}
bool RenderDelegate::read_completed(const frame::PendingRead& read) { return renderer_->read_completed(read); }
frame::ReadPixels RenderDelegate::map_read(const frame::PendingRead& read) { return renderer_->map_read(read); }
void RenderDelegate::cancel_read(const frame::PendingRead& read) { renderer_->cancel_read(read); }
void RenderDelegate::wait_read_released(std::uint32_t buffers) { renderer_->wait_read_released(buffers); }
void RenderDelegate::trim_reads() { renderer_->trim_reads(); }

// ------------------------------------------------------------------ render_frames

RenderStats render_frames(RenderDelegate& delegate, const PackageFrames& package, std::span<const std::int64_t> frames,
                          const std::function<void(const FrameResult&)>& deliver, bool entity, bool reuse) {
  RenderOptions o;
  o.entity = entity;
  o.reuse = reuse;
  return render_frames(delegate, package, frames, deliver, o);
}

RenderStats render_frames(RenderDelegate& delegate, const PackageFrames& package, std::span<const std::int64_t> frames,
                          const std::function<void(const FrameResult&)>& deliver, const RenderOptions& o) {
  struct Pending {
    std::int64_t frame;
    ir::Hash key, render_key;
    FrameSource source;
    std::optional<frame::Ticket> ticket;  // Rendered
    std::vector<std::uint8_t> cached;     // Cached: the entry's pixels
    std::optional<ir::Hash> digest;
    std::int64_t repeats = -1;            // Reused, not adjacent
  };
  // The frame the next Reused one repeats: on the GPU until read, or from the cache.
  struct Last {
    std::optional<frame::FrameOutput> output;
    // Shared with the cache's writers (an entry holds these pixels until it is written), so a new
    // frame's pixels take a new buffer rather than overwriting one a writer may still read.
    std::shared_ptr<frame::CpuFrame> cpu;
    bool have_cpu = false;
  };
  RenderStats stats;
  std::deque<Pending> pending;
  std::size_t in_flight = 0, held = 0;
  Last last;
  const frame::ResourceFn resources = package.resources();
  const eval::Shutter shutter = delegate.shutter();
  const auto& settings = delegate.preset().table.settings;
  const std::uint32_t width = settings ? settings->output_width : 0, height = settings ? settings->output_height : 0;
  // #360: the renderers map the frame to the output by its width alone, so an output of another
  // aspect would show more or less than the frame. Refused here, where the delegate's output size
  // first meets the package, before anything is rendered; nothing downstream sees the output's
  // aspect.
  if (std::string error; settings && !output_matches_frame(package.frame_size(), width, height, &error))
    throw std::runtime_error(error);
  const bool use_cache = o.cache != nullptr && !o.entity;
  const bool read_cache = use_cache && o.cache_read;
  // A frame's entry is pushed once the frame is known to have completed (finish and read returned
  // it, frame.h's device-failure gate included) and published in frame order while `may_store`
  // holds (EntryWriter).
  std::optional<EntryWriter> writer;
  if (use_cache && o.cache_write) writer.emplace(*o.cache, width, height, o.may_store, o.cache_writers);
  // At most this many entries' pixels wait in `pending` behind a frame in flight.
  constexpr std::size_t kHeld = 4;
  // The asynchronous store route (RenderOptions::cache_store_sync false): a stored frame's copy is
  // submitted after its delivery and not waited for; its entry joins `stores`, which goes to the
  // writer in frame order, each entry once its copy has completed (polled, never waited for, while
  // frames are recorded), so the writers read the pixels in the read buffer. The renderer keeps
  // `ring` read buffers: one per writer thread, which holds a buffer while it encodes, and two for
  // the copies in flight. Mapping stays on this thread (rhi.h's threads: mapRead is a Device call).
  struct Store {
    std::int64_t frame;
    ir::Hash render_key;
    std::optional<frame::PendingRead> read;  // its copy, or
    std::shared_ptr<frame::CpuFrame> cpu;    // the pixels the consumer read itself
  };
  std::deque<Store> stores;
  const bool store_async = writer && !o.cache_store_sync;
  const std::uint32_t ring = writer ? writer->counts().threads + 2 : 0;
  // Queues the oldest store's entry, waiting for its copy when it has not completed. A copy that
  // failed (FrameFailed, as read() throws) ends publication at its frame, as a failed read did.
  auto retire_store = [&] {
    Store s = std::move(stores.front());
    stores.pop_front();
    if (s.cpu) {
      writer->push(s.frame, s.render_key, std::shared_ptr<const std::vector<std::uint8_t>>(s.cpu, &s.cpu->rgba8));
      return;
    }
    frame::ReadPixels px;
    try {
      px = delegate.map_read(*s.read);
    } catch (...) {
      writer->end_before(s.frame);
      throw;
    }
    writer->push(s.frame, s.render_key, std::move(px.pixels), px.row_bytes);
  };
  auto retire_completed = [&] {
    while (!stores.empty() && (stores.front().cpu || delegate.read_completed(*stores.front().read))) retire_store();
  };

  const std::function<const std::shared_ptr<frame::CpuFrame>&()> fetch = [&]() -> const std::shared_ptr<frame::CpuFrame>& {
    if (!last.have_cpu) {
      last.cpu = std::make_shared<frame::CpuFrame>(delegate.read(*last.output));
      last.have_cpu = true;
      stats.readback_bytes += last.cpu->rgba8.size();
    }
    return last.cpu;
  };
  const std::function<const std::shared_ptr<frame::CpuFrame>&()> no_pixels = []() -> const std::shared_ptr<frame::CpuFrame>& {
    throw std::logic_error("a repeated frame has no pixels of its own: they are its first frame's");
  };

  auto deliver_one = [&] {
    Pending p = std::move(pending.front());
    pending.pop_front();
    FrameResult r;
    r.frame = p.frame;
    r.frame_key = p.key;
    r.render_key = p.render_key;
    r.source = p.source;
    r.rendered = p.source == FrameSource::Rendered;
    r.repeats = p.repeats;
    switch (p.source) {
      case FrameSource::Rendered:
        --in_flight;
        last.output = delegate.finish(*p.ticket);
        last.have_cpu = false;
        ++stats.rendered;
        if (store_async) retire_completed();
        break;
      case FrameSource::Cached:
        --held;
        last.output.reset();
        last.cpu = std::make_shared<frame::CpuFrame>(frame::CpuFrame{width, height, std::move(p.cached), {}});
        last.have_cpu = true;
        r.digest = p.digest;
        ++stats.cached;
        break;
      case FrameSource::Reused:
        ++stats.reused;
        break;
    }
    if (p.repeats >= 0) {
      r.fetch_ = no_pixels;
    } else {
      r.output = last.output ? &*last.output : nullptr;
      r.fetch_ = fetch;
    }
    ++stats.frames;
    deliver(r);
    if (p.source == FrameSource::Rendered && writer && writer->accepting()) {
      if (o.may_store && !o.may_store(p.frame)) {
        while (!stores.empty()) retire_store();  // the frames before it, in order
        writer->end_before(p.frame);  // nothing from this frame on is published
      } else if (!store_async) {
        fetch();
        // The writer shares the pixels (no copy of the frame on this thread).
        writer->push(p.frame, p.render_key, std::shared_ptr<const std::vector<std::uint8_t>>(last.cpu, &last.cpu->rgba8));
      } else if (last.have_cpu) {
        stores.push_back({p.frame, p.render_key, std::nullopt, last.cpu});  // no second copy
      } else {
        for (;;) {
          if (std::optional<frame::PendingRead> r = delegate.read_async(*last.output, ring)) {
            stores.push_back({p.frame, p.render_key, *r, nullptr});
            ++stats.cache_async_copies;
            stats.readback_bytes += std::uint64_t(r->width) * r->height * 4;
            break;
          }
          // Every read buffer is busy: copying (the oldest store's is waited for) or held by a writer.
          ++stats.cache_ring_waits;
          if (!stores.empty())
            retire_store();
          else
            delegate.wait_read_released(ring);
        }
      }
    }
    if (store_async) retire_completed();
    if (writer) writer->publish_ready();
  };
  // Delivers the front frame and every frame behind it that needs no wait, before anything is
  // submitted again: a Reused frame's GPU output is that of the frame before it, whose slot the
  // next submission takes.
  auto deliver_front = [&] {
    deliver_one();
    while (!pending.empty() && !pending.front().ticket) deliver_one();
  };

  bool have_previous = false, previous_repeat = false;
  ir::Hash previous;
  // With the entity buffer, a frame reuses the previous one's only when their snapshots are
  // equal, entity ids included: the frame key leaves the ids out (they are non_semantic).
  std::vector<std::uint8_t> previous_snapshot;
  // Frame key -> its first frame here, kept only when a frame may repeat a non-adjacent one.
  const bool may_repeat = o.reuse && o.repeat && !o.entity;
  std::map<ir::Hash, std::int64_t> first_of;
  try {
    for (std::int64_t f : frames) {
      ir::Diagnostics d;
      std::optional<std::vector<std::uint8_t>> snap = package.snapshot(f, shutter, d);
      if (!snap) throw std::runtime_error("frame " + std::to_string(f) + ": no snapshot: " + join(d));
      const std::optional<ir::Hash> key = ir::frame_key(*snap);
      if (!key) throw std::runtime_error("frame " + std::to_string(f) + ": the snapshot does not verify");
      const ir::Hash rkey = ir::render_key(*key, delegate.preset().key, o.epoch);
      if (states_shadows(*snap)) ++stats.without_shadows;
      bool repeat = false;
      if (o.reuse && have_previous && *key == previous && !previous_repeat &&
          (!o.entity || *snap == previous_snapshot)) {
        pending.push_back({f, *key, rkey, FrameSource::Reused, std::nullopt, {}, std::nullopt, -1});
      } else if (auto it = may_repeat ? first_of.find(*key) : first_of.end(); it != first_of.end()) {
        pending.push_back({f, *key, rkey, FrameSource::Reused, std::nullopt, {}, std::nullopt, it->second});
        repeat = true;
      } else {
        std::optional<FrameCache::Entry> hit;
        if (read_cache) hit = o.cache->load(rkey, width, height);
        if (hit) {
          while (held >= kHeld && !pending.empty()) deliver_front();
          pending.push_back({f, *key, rkey, FrameSource::Cached, std::nullopt, std::move(hit->rgba8), hit->digest, -1});
          ++held;
        } else {
          while (in_flight >= delegate.slots()) deliver_front();
          const frame::Ticket t = delegate.submit(*snap, resources, o.entity);
          ++in_flight;
          pending.push_back({f, *key, rkey, FrameSource::Rendered, t, {}, std::nullopt, -1});
        }
        if (may_repeat) first_of.emplace(*key, f);
      }
      previous = *key;
      previous_repeat = repeat;
      have_previous = true;
      if (o.entity) previous_snapshot = std::move(*snap);
      while (!pending.empty() && !pending.front().ticket) deliver_front();
    }
    while (!pending.empty()) deliver_front();
    while (!stores.empty()) retire_store();
  } catch (...) {
    // The renderer refuses a submit on a slot whose frame is unfinished, and the delegate
    // outlives this call (the daemon keeps one per preset): finish every frame still in flight.
    for (const Pending& p : pending)
      if (p.ticket) try {
          delegate.finish(*p.ticket);
        } catch (...) {
        }
    // What was published stays (each was known good); the staged tail is lost.
    for (const Store& s : stores)
      if (s.read) try {
          delegate.cancel_read(*s.read);
        } catch (...) {
        }
    stores.clear();
    if (writer) writer->finish(false);
    if (store_async) delegate.trim_reads();
    throw;
  }
  if (writer) {
    writer->finish(true);  // the rest, in order, each while may_store holds
    // Every read buffer is free once the writers are joined: none is kept between calls.
    if (store_async) delegate.trim_reads();
    const EntryWriter::Counts c = writer->counts();
    stats.stored = c.published;
    stats.store_errors = c.errors;
    stats.store_error = c.first_error;
    stats.cache_writes = c;
  }
  return stats;
}

}  // namespace palladion::render::delegate
