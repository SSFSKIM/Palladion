#include "palladion/daemon/jobs/jobs.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <flatbuffers/flatbuffers.h>

#include "palladion/daemon/jobs/build.h"
#include "palladion/daemon/lint/lint.h"
#include "palladion/daemon/jobs/schema_id.h"
#include "palladion/daemon/jobs/wire/jobs_generated.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/render/delegate/delegate.h"
#include "frame_files.h"
#include "png.h"

namespace palladion::daemon::jobs {

namespace W = palladion::daemon::jobs::wire;
namespace dl = palladion::render::delegate;
namespace fs = std::filesystem;
namespace lint = palladion::daemon::lint;
namespace S = palladion::schema;

std::string_view jobs_schema_id() noexcept { return kJobsSchemaId; }


namespace {

// ------------------------------------------------------------------ the daemon's GPU

struct Gpu {
  std::atomic<std::uint32_t> errors{0};
  std::unique_ptr<rhi::Device> device;
  // Renderers by preset key, the most recently used first: each holds its compiled pipelines,
  // frame slots at the preset's output size and its own Tier-0 workers, so only the last few
  // stay (a run alternates a preview and a master preset; each --size is another key). A
  // renderer outlives its job: once K2.g makes FrameRenderer::finish and read throw
  // frame::FrameFailed for a failed submission, the job that meets it drops that renderer.
  static constexpr std::size_t kDelegates = 2;
  std::vector<std::pair<std::string, std::unique_ptr<dl::RenderDelegate>>> delegates;
};

bool env_on(const char* name) {
  const char* v = std::getenv(name);
  return v && std::string(v) == "1";
}

// Never destroyed: at exit the GPU driver's own teardown may already have run (the L4's
// Vulkan driver segfaulted under a static Gpu's destructor), and the daemon is crash-only, so
// the process's end releases the device.
Gpu& gpu() {
  static Gpu& g = *new Gpu;
  if (!g.device) {
#ifdef __APPLE__
    const rhi::Backend backend = rhi::Backend::Metal;
    const bool validation = env_on("MTL_DEBUG_LAYER");
#else
    const rhi::Backend backend = rhi::Backend::Vulkan;
    const bool validation = env_on("PALLADION_GPU_VALIDATION");
#endif
    rhi::DeviceOptions o;
    o.validation = validation;
    o.onError = [](const char* m) {
      if (g.errors.fetch_add(1) < 20) std::fprintf(stderr, "palladiond: backend error: %s\n", m);
    };
    g.device = rhi::createDevice(backend, o);
    if (!g.device) throw JobError(std::string("no ") + rhi::backendName(backend) + " device on this host");
    // A device whose creation reported an error is not used: a job's baseline would absorb it.
    if (const std::uint32_t e = std::max(g.errors.load(), g.device->errorCount()); e != 0) {
      g.device.reset();
      g.errors = 0;
      throw JobError(std::string("the ") + rhi::backendName(backend) + " device reported " + std::to_string(e) +
                     " error(s) while it was created (see palladiond's log); the next job tries again");
    }
  }
  return g;
}

std::uint32_t backend_errors(Gpu& g) { return std::max(g.errors.load(), g.device->errorCount()); }

// A job whose renders raised a backend error fails whole, before it writes a manifest or returns
// pixels: a failed GPU submission can still hand back an output (on Metal the wait returns
// normally after a failed command buffer), so nothing of such a job may be published or reused.
// Until the RHI refuses the frame itself (K2.g), the job is the guard.
// Every renderer goes with it: one may hold GPU resources (a mesh cache's buffers, say) that a
// failed submission left incomplete and marked reusable, which a later job would draw from.
bool drop_renderers_on_backend_errors(Gpu& g, std::uint32_t before) {
  if (backend_errors(g) == before) return false;
  g.delegates.clear();
  return true;
}

void refuse_on_backend_errors(Gpu& g, std::uint32_t before, const char* job) {
  const std::uint32_t now = backend_errors(g);
  if (drop_renderers_on_backend_errors(g, before))
    throw JobError(std::string(job) + ": the GPU backend reported " + std::to_string(now - before) +
                   " error(s) during this job (see palladiond's log), so its frames are not trusted and "
                   "nothing was published");
}

// The request's preset resolved against this device, before any renderer is made for it.
rhi::ResolvedPreset resolve_preset(Gpu& g, const W::RenderSettings* s) {
  const std::string name = s && s->preset() && s->preset()->size() ? s->preset()->str() : "preview";
  const std::uint32_t w = s ? s->width() : 0, h = s ? s->height() : 0;
  std::string error;
  std::optional<rhi::ResolvedPreset> preset = dl::resolve_builtin(name, g.device->caps(), w, h, &error);
  if (!preset) throw JobError("preset " + name + ": " + error);
  return std::move(*preset);
}

dl::RenderDelegate& delegate_for(Gpu& g, rhi::ResolvedPreset preset, ir::Diagnostics& d) {
  const std::string key = preset.key.hex();
  auto it = std::find_if(g.delegates.begin(), g.delegates.end(), [&](const auto& e) { return e.first == key; });
  if (it != g.delegates.end()) {
    std::rotate(g.delegates.begin(), it, it + 1);
  } else {
    if (g.delegates.size() >= Gpu::kDelegates) g.delegates.pop_back();  // before the new one takes its memory
    render::frame::FrameOptions o;
    g.delegates.emplace(g.delegates.begin(), key, std::make_unique<dl::RenderDelegate>(*g.device, std::move(preset), o));
  }
  (void)d;
  return *g.delegates.front().second;
}

// ------------------------------------------------------------------ requests and replies

template <class T>
const T& request(const JobRequest& q) {
  const T& r = *flatbuffers::GetRoot<T>(q.payload.data());
  const std::string_view id = r.jobs_schema() ? r.jobs_schema()->string_view() : std::string_view();
  if (id != jobs_schema_id())
    throw JobError("the request was written for jobs schema " + std::string(id.empty() ? "(none)" : id) +
                   "; this daemon reads " + std::string(jobs_schema_id()) +
                   ": the client's source tree and the daemon come from different builds");
  return r;
}

fs::path resolve(const JobRequest& q, const flatbuffers::String* p, const char* what) {
  if (p == nullptr || p->size() == 0) throw JobError(std::string("the request names no ") + what);
  fs::path path(p->str());
  if (path.is_relative()) {
    if (q.roots.output.empty()) throw JobError(std::string(what) + " is relative and the request has no output root");
    path = q.roots.output / path;
  }
  return path;
}

std::vector<std::string> json_of(const ir::Diagnostics& d) {
  std::vector<std::string> out;
  for (const ir::Diagnostic& x : d.items()) out.push_back(x.to_json());
  return out;
}

flatbuffers::Offset<W::Outcome> outcome(flatbuffers::FlatBufferBuilder& fbb, bool ok, const ir::Diagnostics& d) {
  const std::vector<std::string> j = json_of(d);
  return W::CreateOutcome(fbb, ok, fbb.CreateVectorOfStrings(j));
}

template <class T>
JobReply reply_of(flatbuffers::FlatBufferBuilder& fbb, flatbuffers::Offset<T> root) {
  fbb.Finish(root);
  JobReply r;
  r.payload.assign(fbb.GetBufferPointer(), fbb.GetBufferPointer() + fbb.GetSize());
  return r;
}

void write(const fs::path& path, std::span<const std::uint8_t> bytes) {
  std::string error;
  std::error_code ec;
  fs::create_directories(path.parent_path(), ec);
  if (!ir::write_file_atomic(path, bytes, error)) throw JobError("writing " + path.string() + ": " + error);
}

}  // namespace

namespace detail {

void link_frame(const fs::path& existing, const fs::path& path, std::span<const std::uint8_t> bytes) {
  std::error_code ec;
  if (fs::equivalent(existing, path, ec)) return;  // renaming one inode's name over another leaves both
  const fs::path tmp = path.string() + ".link.tmp";
  fs::remove(tmp, ec);
  ec.clear();
  fs::create_hard_link(existing, tmp, ec);
  if (!ec) fs::rename(tmp, path, ec);
  if (ec) {
    fs::remove(tmp, ec);
    write(path, bytes);  // the fast path's fallback: the frame's bytes, written as a rendered frame is
  }
}

}  // namespace detail

namespace {

void write(const fs::path& path, const std::string& text) {
  write(path, std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text.data()), text.size()));
}

std::string json_escape(std::string_view s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\', o += c;
    else if (static_cast<unsigned char>(c) < 0x20) {
      char b[8];
      std::snprintf(b, sizeof b, "\\u%04x", c);
      o += b;
    } else o += c;
  }
  return o + "\"";
}

std::vector<std::int64_t> frames_of(const flatbuffers::Vector<std::int64_t>* v, const dl::PackageFrames& pkg) {
  std::vector<std::int64_t> out;
  if (v && v->size()) {
    for (std::int64_t f : *v) {
      if (f < 0 || f >= pkg.frame_count())
        throw JobError("frame " + std::to_string(f) + " is outside the scene's " + std::to_string(pkg.frame_count()) +
                       " frames");
      out.push_back(f);
    }
  } else {
    for (std::int64_t f = 0; f < pkg.frame_count(); ++f) out.push_back(f);
  }
  return out;
}

std::string device_name(const rhi::Device& dev) {
  return std::string(rhi::backendName(dev.caps().backend)) + " " + dev.caps().adapter;
}

std::string frame_name(std::int64_t f) {
  char b[32];
  std::snprintf(b, sizeof b, "%06lld", static_cast<long long>(f));
  return b;
}

ir::Hash build_id(const JobRequest& q) {
  std::optional<ir::Hash> h = ir::Hash::from_hex(q.build_id);
  if (!h) throw JobError("the daemon's build id is not 64 hex digits");
  return *h;
}

std::vector<std::int64_t> spread(std::int64_t n, std::uint32_t cells) {
  std::vector<std::int64_t> frames;
  for (std::uint32_t k = 0; k < cells; ++k)
    frames.push_back(cells == 1 || n <= 1 ? 0 : std::int64_t(std::llround(double(k) * double(n - 1) / double(cells - 1))));
  return frames;
}

// ------------------------------------------------------------------ build

JobReply build_job(const JobRequest& q) {
  const W::BuildRequest& r = request<W::BuildRequest>(q);
  if (q.resources.size() != 1) throw JobError("build takes the wire container as its one resource");
  const fs::path out = resolve(q, r.package(), "package");
  const std::uint64_t calls = typeset_calls();
  ir::Diagnostics d;
  BuildOptions o;
  o.threads = r.threads();
  o.blob_root = q.roots.blobs;
  std::optional<ir::BuiltPackage> built = build_package(q.resources[0], d, o);
  flatbuffers::FlatBufferBuilder fbb;
  if (!built) {
    const auto oc = outcome(fbb, false, d);
    W::BuildReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_typeset_calls(typeset_calls() - calls);
    return reply_of(fbb, b.Finish());
  }
  write(out, built->file);
  std::int64_t frames = 0, num = 0, den = 1;
  {
    ir::Diagnostics dd;
    std::optional<ir::Container> c = ir::parse_container(built->file, ir::Verify::Structure, dd);
    if (c && c->package()->frame_rate()) {
      num = c->package()->frame_rate()->num();
      den = c->package()->frame_rate()->den();
    }
    if (const auto* b = c ? c->package()->baked() : nullptr; b && b->solved() && c->package()->composition() &&
                                                              c->package()->composition()->timing()) {
      const std::uint32_t root = c->package()->composition()->timing()->root();
      if (root < b->solved()->size()) frames = b->solved()->Get(root)->end();
    }
  }
  const auto oc = outcome(fbb, true, d);
  const auto path = fbb.CreateString(out.string());
  const auto ph = fbb.CreateString(built->package_hash.hex());
  const auto ih = fbb.CreateString(built->ir_hash.hex());
  W::BuildReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_package(path);
  b.add_package_hash(ph);
  b.add_ir_hash(ih);
  b.add_frames(frames);
  b.add_rate_num(num);
  b.add_rate_den(den);
  b.add_typeset_calls(typeset_calls() - calls);
  return reply_of(fbb, b.Finish());
}

// Y8: a replayable job's effects are fixed by its request, not by what the file holds when the
// job runs (on replay, or after the queue), so a request names its package's hash too.
bool same_package(const flatbuffers::String* want, const ir::Hash& have, ir::Diagnostics& d) {
  const std::string_view w = want ? want->string_view() : std::string_view();
  if (w == have.hex()) return true;
  d.add(ir::code("PACKAGE_CHANGED"), w.empty() ? "the request names no package hash"
                                               : "the request names package " + std::string(w) +
                                                     "; the file now holds package " + have.hex());
  return false;
}

// The package of a render-side request, or the outcome that says why there is none.
template <class R>
std::unique_ptr<dl::PackageFrames> open_package(const JobRequest& q, const R& r, ir::Diagnostics& d) {
  std::unique_ptr<dl::PackageFrames> pkg = dl::PackageFrames::open(resolve(q, r.package(), "package"), d);
  if (pkg && !same_package(r.package_hash(), pkg->container().package_hash, d)) return nullptr;
  return pkg;
}

// Every frame-making job needs a frame to make (frame 0 of an empty scene is not one).
void require_frames(const dl::PackageFrames& pkg, const char* job) {
  if (pkg.frame_count() <= 0) throw JobError(std::string(job) + ": the package has no frames (its scene lasts 0 frames)");
}

// ------------------------------------------------------------------ render

JobReply render_job(const JobRequest& q) {
  const W::RenderRequest& r = request<W::RenderRequest>(q);
  const std::uint64_t calls = typeset_calls();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::RenderReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "render");
  const fs::path out = resolve(q, r.out(), "output directory");
  Gpu& g = gpu();
  const std::uint32_t errors = backend_errors(g);
  dl::RenderDelegate& delegate = delegate_for(g, resolve_preset(g, r.settings()), d);
  const std::vector<std::int64_t> frames = frames_of(r.frames(), *pkg);
  const ir::Hash epoch = dl::render_epoch(build_id(q), g.device->caps());

  // An older manifest names files this render overwrites: it goes before the first frame does,
  // and the new one appears by rename once every frame it names is written.
  {
    std::error_code ec;
    fs::remove(out / "frames.json", ec);
    if (ec) throw JobError("removing the old " + (out / "frames.json").string() + ": " + ec.message());
  }
  std::string manifest;
  std::uint32_t width = 0, height = 0;
  dl::RenderStats stats;
  // A reused frame is its render key's one file: another name for the frame it repeats, so an
  // output directory costs its distinct frames, not its length.
  std::string previous;
  try {
    stats = dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
      width = f.pixels->width;
      height = f.pixels->height;
      const std::string name = frame_name(f.frame);
      if (!f.rendered && !previous.empty()) {
        detail::link_frame(out / "frames" / (previous + ".rgba"), out / "frames" / (name + ".rgba"),
                           f.pixels->rgba8);
        if (r.entity())
          detail::link_frame(out / "frames" / (previous + ".entity"), out / "frames" / (name + ".entity"),
                             std::span<const std::uint8_t>(
                                 reinterpret_cast<const std::uint8_t*>(f.pixels->entity.data()),
                                 f.pixels->entity.size() * 4));
      } else {
        write(out / "frames" / (name + ".rgba"), f.pixels->rgba8);
        if (r.entity())
          write(out / "frames" / (name + ".entity"),
                std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(f.pixels->entity.data()),
                                              f.pixels->entity.size() * 4));
      }
      previous = name;
      if (!manifest.empty()) manifest += ",\n";
      manifest += "    {\"frame\": " + std::to_string(f.frame) + ", \"file\": \"frames/" + name +
                  ".rgba\", \"frame_key\": \"" + f.frame_key.hex() + "\", \"render_key\": \"" +
                  ir::render_key(f.frame_key, delegate.preset().key, epoch).hex() + "\", \"blake3\": \"" +
                  ir::blake3(f.pixels->rgba8).hex() + "\", \"rendered\": " + (f.rendered ? "true" : "false") + "}";
    }, r.entity(), r.reuse());
  } catch (const render::frame::Refused& e) {
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(std::string("the renderer refused a frame: ") + e.what());
  } catch (const std::runtime_error& e) {
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(e.what());
  }
  refuse_on_backend_errors(g, errors, "render");  // the frames written stay unnamed by any manifest
  write(out / "frames.json", "{\n  \"format\": \"palladion.raw-frames/0\",\n  \"layout\": \"rgba8\",\n  \"width\": " +
                                 std::to_string(width) + ",\n  \"height\": " + std::to_string(height) +
                                 ",\n  \"preset_key\": \"" + delegate.preset().key.hex() + "\",\n  \"render_epoch\": \"" +
                                 epoch.hex() + "\",\n  \"device\": " + json_escape(device_name(*g.device)) +
                                 ",\n  \"frames\": [\n" + manifest + "\n  ]\n}\n");
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(epoch.hex());
  const auto pk = fbb.CreateString(delegate.preset().key.hex());
  const auto dev = fbb.CreateString(device_name(*g.device));
  W::RenderReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_frames(stats.frames);
  b.add_rendered(stats.rendered);
  b.add_reused(stats.reused);
  b.add_width(width);
  b.add_height(height);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_device(dev);
  b.add_typeset_calls(typeset_calls() - calls);
  b.add_backend_errors(backend_errors(g) - errors);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ sheet

constexpr std::uint32_t kSheetCells = 1024, kSheetSide = 16384;
constexpr std::uint64_t kSheetPixels = std::uint64_t(1) << 26;  // 64 Mpx, 192 MiB of RGB

// The cell's pixels: the frame box-filtered down to cw x ch (sRGB-encoded values averaged as
// they are stored; a review artifact).
void downscale(const render::frame::CpuFrame& f, std::uint32_t cw, std::uint32_t ch, std::vector<std::uint8_t>& sheet,
               std::uint32_t sheet_w, std::uint32_t x0, std::uint32_t y0) {
  for (std::uint32_t y = 0; y < ch; ++y) {
    const std::uint32_t sy0 = std::uint32_t(std::uint64_t(y) * f.height / ch);
    const std::uint32_t sy1 = std::max(sy0 + 1, std::uint32_t(std::uint64_t(y + 1) * f.height / ch));
    for (std::uint32_t x = 0; x < cw; ++x) {
      const std::uint32_t sx0 = std::uint32_t(std::uint64_t(x) * f.width / cw);
      const std::uint32_t sx1 = std::max(sx0 + 1, std::uint32_t(std::uint64_t(x + 1) * f.width / cw));
      std::uint32_t acc[3] = {0, 0, 0}, n = 0;
      for (std::uint32_t sy = sy0; sy < sy1; ++sy)
        for (std::uint32_t sx = sx0; sx < sx1; ++sx, ++n)
          for (int c = 0; c < 3; ++c) acc[c] += f.rgba8[(std::size_t(sy) * f.width + sx) * 4 + c];
      std::uint8_t* dst = &sheet[(std::size_t(y0 + y) * sheet_w + x0 + x) * 3];
      for (int c = 0; c < 3; ++c) dst[c] = std::uint8_t((acc[c] + n / 2) / n);
    }
  }
}

JobReply sheet_job(const JobRequest& q) {
  const W::SheetRequest& r = request<W::SheetRequest>(q);
  const std::uint64_t calls = typeset_calls();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::SheetReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "sheet");
  const fs::path out = resolve(q, r.out(), "sheet");
  const std::uint32_t cells = std::max(1u, r.cells()), columns = std::max(1u, std::min(r.columns(), cells));
  const std::uint32_t rows = (cells + columns - 1) / columns, cw = std::max(8u, r.cell_width());
  if (cells > kSheetCells || cw > kSheetSide)
    throw JobError("a sheet takes at most " + std::to_string(kSheetCells) + " cells of at most " +
                   std::to_string(kSheetSide) + " pixels wide; the request asks for " + std::to_string(r.cells()) +
                   " of " + std::to_string(r.cell_width()));
  const std::vector<std::int64_t> frames = spread(pkg->frame_count(), cells);

  Gpu& g = gpu();
  const std::uint32_t errors = backend_errors(g);
  rhi::ResolvedPreset preset = resolve_preset(g, r.settings());
  const auto& settings = *preset.table.settings;
  // In 64 bits, and bounded before anything is allocated: the cell's height follows the output's
  // aspect, which a narrow portrait size makes as large as it likes.
  const double cell_h = std::max(1.0, std::round(double(cw) * settings.output_height / std::max(1u, settings.output_width)));
  const std::uint64_t gap = 4, sw64 = std::uint64_t(columns) * cw + (columns + 1) * gap,
                      sh64 = cell_h > kSheetSide ? ~std::uint64_t(0) : rows * std::uint64_t(cell_h) + (rows + 1) * gap;
  if (sw64 > kSheetSide || sh64 > kSheetSide || sw64 * sh64 > kSheetPixels)
    throw JobError("the sheet would be larger than " + std::to_string(kSheetSide) + " pixels a side or " +
                   std::to_string(kSheetPixels) + " pixels: ask for fewer or narrower cells");
  const std::uint32_t ch = std::uint32_t(cell_h), sw = std::uint32_t(sw64), sh = std::uint32_t(sh64);
  // Only a sheet that can be made takes (or evicts) a renderer.
  dl::RenderDelegate& delegate = delegate_for(g, std::move(preset), d);
  std::vector<std::uint8_t> sheet(std::size_t(sw) * sh * 3, 48);
  std::uint32_t index = 0;
  try {
    dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
      const std::uint32_t col = index % columns, row = index / columns;
      downscale(*f.pixels, cw, ch, sheet, sw, std::uint32_t(gap + col * (cw + gap)), std::uint32_t(gap + row * (ch + gap)));
      ++index;
    }, false, true);
  } catch (const render::frame::Refused& e) {
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(std::string("the renderer refused a frame: ") + e.what());
  } catch (const std::runtime_error& e) {
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(e.what());
  }
  refuse_on_backend_errors(g, errors, "sheet");
  // The old sidecar names the old image's frames: it goes before the image is replaced, and the
  // new one is written after it.
  const fs::path sidecar(out.string() + ".json");
  {
    std::error_code ec;
    fs::remove(sidecar, ec);
    if (ec) throw JobError("removing the old " + sidecar.string() + ": " + ec.message());
  }
  write(out, encode_png(sheet, sw, sh, 3));
  std::string cells_json;
  const auto& grid = pkg->evaluator().grid();
  for (std::uint32_t k = 0; k < cells; ++k) {
    if (k) cells_json += ",\n";
    char t[64];
    std::snprintf(t, sizeof t, "%.4f", eval::FrameGrid::seconds(grid.frame_start(frames[k])));
    cells_json += "    {\"cell\": " + std::to_string(k) + ", \"frame\": " + std::to_string(frames[k]) +
                  ", \"seconds\": " + t + "}";
  }
  write(sidecar, "{\n  \"format\": \"palladion.sheet/0\",\n  \"columns\": " + std::to_string(columns) +
                     ",\n  \"cells\": [\n" + cells_json + "\n  ]\n}\n");
  const auto oc = outcome(fbb, true, d);
  const auto o = fbb.CreateString(out.string());
  const auto fv = fbb.CreateVector(frames);
  W::SheetReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_out(o);
  b.add_frames(fv);
  b.add_typeset_calls(typeset_calls() - calls);
  b.add_backend_errors(backend_errors(g) - errors);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ keys

JobReply keys_job(const JobRequest& q) {
  const W::KeysRequest& r = request<W::KeysRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::KeysReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  Gpu& g = gpu();
  // The preset is resolved for this device without building a renderer: keys render nothing.
  const W::RenderSettings* s = r.settings();
  const std::string name = s && s->preset() && s->preset()->size() ? s->preset()->str() : "preview";
  std::string error;
  std::optional<rhi::ResolvedPreset> preset =
      dl::resolve_builtin(name, g.device->caps(), s ? s->width() : 0, s ? s->height() : 0, &error);
  if (!preset) throw JobError("preset " + name + ": " + error);
  const ir::Hash epoch = dl::render_epoch(build_id(q), g.device->caps());
  const std::uint32_t steps = preset->table.settings ? std::max(1u, preset->table.settings->shutter_steps) : 1u;
  const std::vector<std::int64_t> frames = frames_of(r.frames(), *pkg);
  std::vector<std::string> fk, rk;
  for (std::int64_t f : frames) {
    std::optional<std::vector<std::uint8_t>> snap = pkg->snapshot(f, steps, d);
    if (!snap) {
      const auto oc = outcome(fbb, false, d);
      W::KeysReplyBuilder b(fbb);
      b.add_outcome(oc);
      return reply_of(fbb, b.Finish());
    }
    const ir::Hash k = *ir::frame_key(*snap);
    fk.push_back(k.hex());
    rk.push_back(ir::render_key(k, preset->key, epoch).hex());
  }
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(epoch.hex());
  const auto pk = fbb.CreateString(preset->key.hex());
  const auto fv = fbb.CreateVector(frames);
  const auto fkv = fbb.CreateVectorOfStrings(fk);
  const auto rkv = fbb.CreateVectorOfStrings(rk);
  W::KeysReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_frames(fv);
  b.add_frame_keys(fkv);
  b.add_render_keys(rkv);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ lint and dump

JobReply lint_job(const JobRequest& q) {
  const W::LintRequest& r = request<W::LintRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (pkg) lint::lint(pkg->container(), pkg->evaluator(), d);
  std::uint32_t errors = 0, warnings = 0;
  for (const ir::Diagnostic& x : d.items()) (x.severity() == ir::Severity::Error ? errors : warnings) += 1;
  const auto oc = outcome(fbb, pkg && errors == 0, d);
  W::LintReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_errors(errors);
  b.add_warnings(warnings);
  return reply_of(fbb, b.Finish());
}

JobReply dump_job(const JobRequest& q) {
  const W::DumpRequest& r = request<W::DumpRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::DumpReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "dump");
  const fs::path out = resolve(q, r.out(), "dump");
  const std::vector<std::int64_t> frames =
      r.frames() && r.frames()->size() ? frames_of(r.frames(), *pkg) : spread(pkg->frame_count(), 12);
  write(out, lint::layout_dump(pkg->container(), pkg->evaluator(), frames));
  const auto oc = outcome(fbb, true, d);
  const auto o = fbb.CreateString(out.string());
  const auto fv = fbb.CreateVector(frames);
  W::DumpReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_out(o);
  b.add_frames(fv);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ pick

JobReply pick_job(const JobRequest& q) {
  const W::PickRequest& r = request<W::PickRequest>(q);
  const std::uint64_t calls = typeset_calls();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::unique_ptr<dl::PackageFrames> pkg = open_package(q, r, d);
  if (!pkg) {
    const auto oc = outcome(fbb, false, d);
    W::PickReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  require_frames(*pkg, "pick");
  if (r.frame() < 0 || r.frame() >= pkg->frame_count())
    throw JobError("frame " + std::to_string(r.frame()) + " is not a frame of the package (0 to " +
                   std::to_string(pkg->frame_count() - 1) + ")");
  if (!r.points() || r.points()->size() % 2) throw JobError("pick takes points as x, y pairs");
  Gpu& g = gpu();
  const std::uint32_t errors = backend_errors(g);
  dl::RenderDelegate& delegate = delegate_for(g, resolve_preset(g, r.settings()), d);
  std::vector<std::uint32_t> entity;
  std::uint32_t width = 0, height = 0;
  try {
    const std::int64_t frames[] = {r.frame()};
    dl::render_frames(delegate, *pkg, frames, [&](const dl::FrameResult& f) {
      width = f.pixels->width;
      height = f.pixels->height;
      entity = f.pixels->entity;
    }, true, false);
  } catch (const render::frame::Refused& e) {
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(std::string("the renderer refused a frame: ") + e.what());
  } catch (const std::runtime_error& e) {
    drop_renderers_on_backend_errors(g, errors);
    throw JobError(e.what());
  }
  refuse_on_backend_errors(g, errors, "pick");
  const S::ScenePackage& sp = *pkg->container().package();
  const auto* entities = sp.entities();
  const auto* nodes = sp.composition() ? sp.composition()->nodes() : nullptr;
  std::vector<flatbuffers::Offset<W::Picked>> picked;
  for (std::uint32_t k = 0; k + 1 < r.points()->size(); k += 2) {
    const std::uint32_t x = r.points()->Get(k), y = r.points()->Get(k + 1);
    if (x >= width || y >= height)
      throw JobError("point " + std::to_string(x) + "," + std::to_string(y) + " is outside the " +
                     std::to_string(width) + "x" + std::to_string(height) + " output");
    const std::uint32_t e = entity[std::size_t(y) * width + x];
    flatbuffers::Offset<flatbuffers::String> id, type, key, file;
    std::int32_t node = -1, sub = -1;
    std::uint32_t line = 0;
    if (e != 0 && entities && e < entities->size()) {
      const S::Entity* en = entities->Get(e);
      node = std::int32_t(en->node());
      sub = en->sub_element();
      char hex[24];
      std::snprintf(hex, sizeof hex, "%016llx", static_cast<unsigned long long>(en->node_id()));
      id = fbb.CreateString(hex);
      const S::Provenance* p = en->provenance();
      if (nodes && en->node() < nodes->size()) {
        const S::Node* n = nodes->Get(en->node());
        if (n->type_name()) type = fbb.CreateString(n->type_name()->str());
        if (n->key()) key = fbb.CreateString(n->key()->str());
        if (!p) p = n->provenance();
      }
      if (p) {
        if (p->file()) file = fbb.CreateString(p->file()->str());
        line = p->line();
      }
    }
    W::PickedBuilder b(fbb);
    b.add_x(x);
    b.add_y(y);
    b.add_entity(e);
    b.add_node(node);
    b.add_sub_element(sub);
    if (!id.IsNull()) b.add_node_id(id);
    if (!type.IsNull()) b.add_type(type);
    if (!key.IsNull()) b.add_key(key);
    if (!file.IsNull()) b.add_file(file);
    b.add_line(line);
    picked.push_back(b.Finish());
  }
  const auto oc = outcome(fbb, true, d);
  const auto v = fbb.CreateVector(picked);
  W::PickReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_width(width);
  b.add_height(height);
  b.add_picked(v);
  b.add_typeset_calls(typeset_calls() - calls);
  b.add_backend_errors(backend_errors(g) - errors);
  return reply_of(fbb, b.Finish());
}

// ------------------------------------------------------------------ blobs

JobReply blobs_job(const JobRequest& q) {
  const W::BlobsRequest& r = request<W::BlobsRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::optional<ir::Container> c;
  std::vector<std::uint8_t> bytes;
  {
    const fs::path path = resolve(q, r.package(), "package");
    std::ifstream in(path, std::ios::binary);
    if (!in) throw JobError("cannot read the package " + path.string());
    bytes.assign(std::istreambuf_iterator<char>(in), {});
    // Full: a built container whose package hash describes its IR, as the other readers require.
    c = ir::parse_container(bytes, ir::Verify::Full, d);
    if (c && !c->built()) {
      d.add(ir::code("PACKAGE_INVALID"), "a wire container, not a built package: build it first");
      c.reset();
    }
    // The build path's semantic checks (a blob with a digest, the table sorted), which
    // list_blobs relies on.
    if (c && (!ir::check_structure(*c->package(), d) || !same_package(r.package_hash(), c->package_hash, d))) c.reset();
  }
  std::vector<flatbuffers::Offset<W::BlobInfo>> infos;
  if (c) {
    for (const BlobEntry& e : list_blobs(*c->package(), q.roots.blobs)) {
      const auto id = fbb.CreateString(e.id);
      const auto role = fbb.CreateString(e.role);
      W::BlobInfoBuilder b(fbb);
      b.add_id(id);
      b.add_size(e.size);
      b.add_role(role);
      b.add_present(e.present);
      b.add_stored(e.stored);
      infos.push_back(b.Finish());
    }
  }
  const auto oc = outcome(fbb, c.has_value(), d);
  const auto store = fbb.CreateString(q.roots.blobs.string());
  const auto v = fbb.CreateVector(infos);
  W::BlobsReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_store(store);
  b.add_blobs(v);
  return reply_of(fbb, b.Finish());
}

void register_k9_jobs(JobRegistry& registry) { register_jobs(registry); }

}  // namespace

void register_jobs(JobRegistry& registry) {
  registry.add_flatbuffer<W::BuildRequest>("build", Replay::Yes, build_job);
  registry.add_flatbuffer<W::RenderRequest>("render", Replay::Yes, render_job);
  registry.add_flatbuffer<W::SheetRequest>("sheet", Replay::Yes, sheet_job);
  registry.add_flatbuffer<W::KeysRequest>("keys", Replay::Yes, keys_job);
  registry.add_flatbuffer<W::LintRequest>("lint", Replay::Yes, lint_job);
  // No: a dump writes each node's provenance (file, line), which the package hash leaves out,
  // so the request's hash does not fix the bytes it writes (Y8's condition for Replay::Yes).
  registry.add_flatbuffer<W::DumpRequest>("dump", Replay::No, dump_job);
  registry.add_flatbuffer<W::BlobsRequest>("blobs", Replay::Yes, blobs_job);
  registry.add_flatbuffer<W::PickRequest>("pick", Replay::Yes, pick_job);
}

PALLADION_DAEMON_JOBS(register_k9_jobs);

}  // namespace palladion::daemon::jobs
