#include "palladion/render/delegate/delegate.h"

#include <deque>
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

ir::Hash colour_config_hash() {
  std::vector<std::string_view> parts;
  for (const frame::ViewTransformEntry& e : frame::view_transforms()) {
    parts.push_back(e.name);
    parts.push_back(e.definition);
  }
  return tagged("palladion.colour-config.v1", parts);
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
  // Provisional: a stand-in until K6.b's frame::colour_configuration_hash() is on trunk, which
  // replaces this call one for one (same signature). Keys made with the stand-in are simply
  // never hit again after the swap.
  in.colour_config = colour_config_hash();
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

RenderStats render_frames(RenderDelegate& delegate, const PackageFrames& package, std::span<const std::int64_t> frames,
                          const std::function<void(const FrameResult&)>& deliver, bool entity, bool reuse) {
  struct Pending {
    std::int64_t frame;
    ir::Hash key;
    std::optional<frame::Ticket> ticket;  // none: the previous frame's pixels
  };
  RenderStats stats;
  std::deque<Pending> pending;
  std::size_t in_flight = 0;
  frame::CpuFrame last;
  const frame::ResourceFn resources = package.resources();
  const std::uint32_t steps = delegate.shutter_steps();

  auto deliver_front = [&] {
    Pending p = std::move(pending.front());
    pending.pop_front();
    FrameResult r;
    r.frame = p.frame;
    r.frame_key = p.key;
    if (p.ticket) {
      --in_flight;
      last = delegate.read(delegate.finish(*p.ticket));
      r.rendered = true;
      ++stats.rendered;
    } else {
      ++stats.reused;
    }
    r.pixels = &last;
    ++stats.frames;
    deliver(r);
  };

  bool have_previous = false;
  ir::Hash previous;
  // With the entity buffer, a frame reuses the previous one's only when their snapshots are
  // equal, entity ids included: the frame key leaves the ids out (they are non_semantic).
  std::vector<std::uint8_t> previous_snapshot;
  try {
    for (std::int64_t f : frames) {
      ir::Diagnostics d;
      std::optional<std::vector<std::uint8_t>> snap = package.snapshot(f, steps, d);
      if (!snap) throw std::runtime_error("frame " + std::to_string(f) + ": no snapshot: " + join(d));
      const std::optional<ir::Hash> key = ir::frame_key(*snap);
      if (!key) throw std::runtime_error("frame " + std::to_string(f) + ": the snapshot does not verify");
      if (reuse && have_previous && *key == previous && (!entity || *snap == previous_snapshot)) {
        pending.push_back({f, *key, std::nullopt});
      } else {
        while (in_flight >= delegate.slots()) deliver_front();
        const frame::Ticket t = delegate.submit(*snap, resources, entity);
        ++in_flight;
        pending.push_back({f, *key, t});
      }
      previous = *key;
      have_previous = true;
      if (entity) previous_snapshot = std::move(*snap);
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
    throw;
  }
  return stats;
}

}  // namespace palladion::render::delegate
