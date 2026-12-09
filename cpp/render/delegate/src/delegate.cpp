#include "palladion/render/delegate/delegate.h"

#include <algorithm>
#include <condition_variable>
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

std::optional<rhi::ResolvedPreset> resolve_builtin(std::string_view name, const rhi::Caps& device, std::uint32_t width,
                                                   std::uint32_t height, std::string* error) {
  std::optional<schema::PresetT> p = rhi::builtinPreset(name, registry());
  if (!p) {
    if (error) {
      *error = "no built-in preset \"" + std::string(name) + "\" (built-in:";
      for (const std::string& n : rhi::builtinPresetNames()) *error += " " + n;
      *error += ")";
    }
    return std::nullopt;
  }
  if (width != 0 && height != 0 && p->settings) {
    p->settings->output_width = width;
    p->settings->output_height = height;
  }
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
  std::unique_ptr<PackageFrames> p(new PackageFrames());
  p->bytes_ = std::move(bytes);
  std::optional<ir::Container> c = ir::parse_container(p->bytes_, ir::Verify::Full, diagnostics);
  if (!c) return nullptr;
  if (!c->built()) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), "a wire container, not a built package: build it first");
    return nullptr;
  }
  p->container_ = std::move(*c);
  p->evaluator_ = eval::SceneEvaluator::create(p->container_, diagnostics);
  if (!p->evaluator_) return nullptr;
  return p;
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

std::optional<std::vector<std::uint8_t>> PackageFrames::snapshot(std::int64_t frame, std::uint32_t steps,
                                                                 ir::Diagnostics& diagnostics) const {
  return evaluator_->snapshot(frame, steps, diagnostics);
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

std::uint32_t RenderDelegate::shutter_steps() const {
  return preset_.table.settings ? std::max(1u, preset_.table.settings->shutter_steps) : 1u;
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

// ------------------------------------------------------------------ render_frames

namespace {

// Writes frame cache entries on background threads, so compression and the file write stay off
// the recording thread. push() waits while `depth` entries are queued: a writer that cannot
// keep up slows the render rather than holding unbounded frames in memory.
class CacheWriter {
 public:
  CacheWriter(const FrameCache& cache, std::uint32_t width, std::uint32_t height)
      : cache_(cache), width_(width), height_(height) {
    const unsigned hw = std::max(1u, std::thread::hardware_concurrency());
    const unsigned n = std::max(1u, std::min(4u, hw / 2));
    depth_ = 2 * n;
    for (unsigned i = 0; i < n; ++i) threads_.emplace_back([this] { work(); });
  }
  ~CacheWriter() { join(); }

  void push(const ir::Hash& key, std::vector<std::uint8_t> bytes) {
    std::unique_lock<std::mutex> l(m_);
    room_.wait(l, [&] { return queue_.size() < depth_; });
    queue_.push_back({key, std::move(bytes)});
    ready_.notify_one();
  }

  // Waits for every queued entry; idempotent.
  void join() {
    {
      std::lock_guard<std::mutex> l(m_);
      closing_ = true;
    }
    ready_.notify_all();
    for (std::thread& t : threads_) t.join();
    threads_.clear();
  }

  // After join(): what was written.
  std::vector<ir::Hash> stored;
  std::uint64_t errors = 0;
  std::string first_error;

 private:
  struct Item {
    ir::Hash key;
    std::vector<std::uint8_t> bytes;
  };
  void work() {
    for (;;) {
      Item item;
      {
        std::unique_lock<std::mutex> l(m_);
        ready_.wait(l, [&] { return closing_ || !queue_.empty(); });
        if (queue_.empty()) return;
        item = std::move(queue_.front());
        queue_.pop_front();
        room_.notify_one();
      }
      std::string error;
      const bool ok = cache_.store(item.key, width_, height_, item.bytes, &error);
      std::lock_guard<std::mutex> l(m_);
      if (ok) {
        stored.push_back(item.key);
      } else if (errors++ == 0) {
        first_error = error;
      }
    }
  }

  const FrameCache& cache_;
  std::uint32_t width_, height_;
  std::size_t depth_ = 2;
  std::mutex m_;
  std::condition_variable ready_, room_;
  std::deque<Item> queue_;
  bool closing_ = false;
  std::vector<std::thread> threads_;
};

}  // namespace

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
    frame::CpuFrame cpu;
    bool have_cpu = false;
  };
  RenderStats stats;
  std::deque<Pending> pending;
  std::size_t in_flight = 0, held = 0;
  Last last;
  const frame::ResourceFn resources = package.resources();
  const std::uint32_t steps = delegate.shutter_steps();
  const auto& settings = delegate.preset().table.settings;
  const std::uint32_t width = settings ? settings->output_width : 0, height = settings ? settings->output_height : 0;
  const bool use_cache = o.cache != nullptr && !o.entity;
  const bool read_cache = use_cache && o.cache_read;
  std::optional<CacheWriter> writer;
  if (use_cache && o.cache_write) writer.emplace(*o.cache, width, height);
  bool storing = writer.has_value();
  // At most this many entries' pixels wait in `pending` behind a frame in flight.
  constexpr std::size_t kHeld = 4;

  const std::function<const frame::CpuFrame&()> fetch = [&]() -> const frame::CpuFrame& {
    if (!last.have_cpu) {
      last.cpu = delegate.read(*last.output);
      last.have_cpu = true;
    }
    return last.cpu;
  };
  const std::function<const frame::CpuFrame&()> no_pixels = []() -> const frame::CpuFrame& {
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
        break;
      case FrameSource::Cached:
        --held;
        last.output.reset();
        last.cpu = frame::CpuFrame{width, height, std::move(p.cached), {}};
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
    if (p.source == FrameSource::Rendered && storing) {
      if (o.may_store && !o.may_store()) {
        storing = false;
      } else {
        writer->push(p.render_key, fetch().rgba8);
      }
    }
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
  std::map<ir::Hash, std::int64_t> first_of;  // frame key -> its first frame here
  auto withdraw = [&] {
    // Nothing of a call whose GPU reported an error is published (RenderOptions::may_store).
    if (!writer) return;
    writer->join();
    if (o.may_store && !o.may_store()) {
      for (const ir::Hash& k : writer->stored) {
        std::error_code ec;
        std::filesystem::remove(o.cache->path_of(k), ec);
      }
      writer->stored.clear();
    }
  };
  try {
    for (std::int64_t f : frames) {
      ir::Diagnostics d;
      std::optional<std::vector<std::uint8_t>> snap = package.snapshot(f, steps, d);
      if (!snap) throw std::runtime_error("frame " + std::to_string(f) + ": no snapshot: " + join(d));
      const std::optional<ir::Hash> key = ir::frame_key(*snap);
      if (!key) throw std::runtime_error("frame " + std::to_string(f) + ": the snapshot does not verify");
      const ir::Hash rkey = ir::render_key(*key, delegate.preset().key, o.epoch);
      bool repeat = false;
      if (o.reuse && have_previous && *key == previous && !previous_repeat &&
          (!o.entity || *snap == previous_snapshot)) {
        pending.push_back({f, *key, rkey, FrameSource::Reused, std::nullopt, {}, std::nullopt, -1});
      } else if (auto it = first_of.find(*key); o.reuse && o.repeat && !o.entity && it != first_of.end()) {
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
        first_of.emplace(*key, f);
      }
      previous = *key;
      previous_repeat = repeat;
      have_previous = true;
      if (o.entity) previous_snapshot = std::move(*snap);
      while (!pending.empty() && !pending.front().ticket) deliver_front();
    }
    while (!pending.empty()) deliver_front();
  } catch (...) {
    // The renderer refuses a submit on a slot whose frame is unfinished, and the delegate
    // outlives this call (the daemon keeps one per preset): finish every frame still in flight.
    for (const Pending& p : pending)
      if (p.ticket) try {
          delegate.finish(*p.ticket);
        } catch (...) {
        }
    withdraw();
    throw;
  }
  withdraw();
  if (writer) {
    stats.stored = writer->stored.size();
    stats.stored_keys = std::move(writer->stored);
    stats.store_errors = writer->errors;
    stats.store_error = writer->first_error;
  }
  return stats;
}

}  // namespace palladion::render::delegate
