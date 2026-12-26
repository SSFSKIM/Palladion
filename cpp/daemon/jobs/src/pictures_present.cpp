// Pictures drawn by the present renderer (picture_path.h): dl::render_frames.
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <mutex>

#include "frame_keys.h"
#include "palladion/ir/keys.h"
#include "palladion/render/delegate/frame_bound.h"
#include "picture_path.h"

namespace palladion::daemon::jobs::detail {
namespace {

class PresentPictures final : public PicturePath {
 public:
  explicit PresentPictures(const PictureAsk& a)
      : a_(a), g_(gpu()), errors_(backend_errors(g_)), preset_(resolve_preset(g_, a.settings, a.opening)) {
    m_.render_epoch = dl::render_epoch(build_id(a.q), g_.device->caps());
    m_.preset_key = preset_.key;
    m_.device = device_name(*g_.device);
    m_.width = preset_.table.settings->output_width;
    m_.height = preset_.table.settings->output_height;
  }

  ~PresentPictures() override {
    if (delegate_) KeepsPipelines{g_};
  }

  const PictureMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return backend_errors(g_) - errors_; }

  std::optional<std::vector<ir::Hash>> keys(std::span<const std::int64_t> frames, ir::Diagnostics& d) override {
    std::vector<ir::Hash> out;
    const eval::Shutter shutter = eval::Shutter::of(*preset_.table.settings);
    eval::LooseCurves loose;
    for (const std::int64_t f : frames) {
      const auto snapshot = a_.package.snapshot(f, shutter, d, &loose);
      if (!snapshot) return std::nullopt;
      out.push_back(*ir::frame_key(*snapshot));
    }
    return out;
  }

  void ready(ir::Diagnostics& d) override {
    if (!alone_.owns_lock()) alone_.lock();
    delegate_ = &delegate_for(g_, preset_, d);
  }

  render::tier0::ThreadPool& threads() override { return delegate_->workers(); }

  dl::RenderStats draw(std::span<const std::int64_t> frames, const PictureOrder& order,
                       const std::function<void(const Picture&)>& deliver, ir::Diagnostics& d) override {
    ready(d);
    const std::optional<dl::FrameCache> cache = cache_of(a_.q, order.cache, m_.render_epoch);
    dl::RenderOptions o = render_options(g_, errors_, m_.render_epoch, cache);
    o.entity = a_.entity;
    o.reuse = order.reuse;
    o.repeat = order.repeat;
    const bool later = order.later && cache && !a_.entity;
    if (later) o.cache_write = false;
    std::vector<Kept> kept;
    dl::RenderStats stats;
    try {
      stats = dl::render_frames(*delegate_, a_.package, frames, [&](const dl::FrameResult& f) {
        deliver({f.frame, f.frame_key, f.render_key, f.source, f.repeats, f.output && f.output->stats.tier1, f.digest,
                 [&f] {
                   const render::frame::CpuFrame& px = f.pixels();
                   return Pixels{px.width, px.height, px.rgba8, px.entity};
                 }});
        if (later && f.source == dl::FrameSource::Rendered) kept.push_back({f.frame, f.render_key, f.shared_pixels()});
      }, o);
    } catch (const render::frame::Refused& e) {
      drop_renderers_on_backend_errors(g_, errors_);
      throw JobError(std::string("the renderer refused a frame: ") + e.what());
    } catch (const std::runtime_error& e) {
      drop_renderers_on_backend_errors(g_, errors_);
      throw JobError(e.what());
    }
    refuse_on_backend_errors(g_, errors_, a_.job);
    report_store_errors(stats, d);
    report_loose(a_.package, stats.loose, d);
    if (!kept.empty()) *order.later = [cache = *cache, kept = std::move(kept)] { store(cache, kept); };
    return stats;
  }

  std::vector<std::uint32_t> pick(std::int64_t frame, std::span<const std::uint64_t> pixels, ir::Diagnostics& d) override {
    ready(d);
    std::vector<std::uint32_t> out;
    try {
      const std::int64_t frames[] = {frame};
      dl::render_frames(*delegate_, a_.package, frames, [&](const dl::FrameResult& f) {
        // IDs are frame-local: neither a cache hit nor a repeated frame can supply this output.
        out = delegate_->read_entities(*f.output, pixels);
      }, true, false);
    } catch (const render::frame::Refused& e) {
      drop_renderers_on_backend_errors(g_, errors_);
      throw JobError(std::string("the renderer refused a frame: ") + e.what());
    } catch (const std::runtime_error& e) {
      drop_renderers_on_backend_errors(g_, errors_);
      throw JobError(e.what());
    }
    refuse_on_backend_errors(g_, errors_, a_.job);
    return out;
  }

 private:
  struct Kept {
    std::int64_t frame;
    ir::Hash render_key;
    std::shared_ptr<const render::frame::CpuFrame> pixels;
  };

  // The entries of frames known good: the job's last look at the backend's errors came before.
  static void store(const dl::FrameCache& cache, const std::vector<Kept>& kept) {
    for (const Kept& k : kept) {
      std::string why;
      if (!cache.store(k.render_key, k.pixels->width, k.pixels->height, k.pixels->rgba8, &why)) {
        std::fprintf(stderr, "palladiond: frame %lld's cache entry %s could not be written (only a later miss): %s\n",
                     static_cast<long long>(k.frame), k.render_key.hex().c_str(), why.c_str());
        continue;
      }
      std::error_code gone;
      const std::uint64_t bytes = std::filesystem::file_size(cache.path_of(k.render_key), gone);
      dl::frame_cache_grew(cache.dir().parent_path(), gone ? 0 : bytes);
    }
  }

  const PictureAsk a_;
  Gpu& g_;
  const std::uint32_t errors_;
  const rhi::ResolvedPreset preset_;
  PictureMaker m_;
  std::unique_lock<std::mutex> alone_{g_.use, std::defer_lock};
  dl::RenderDelegate* delegate_ = nullptr;
};

}  // namespace

std::unique_ptr<PicturePath> present_pictures(const PictureAsk& a) { return std::make_unique<PresentPictures>(a); }

}  // namespace palladion::daemon::jobs::detail
