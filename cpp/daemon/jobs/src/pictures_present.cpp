// Pictures drawn by the present renderer (picture_path.h): dl::render_frames.
#include <algorithm>
#include <mutex>

#include "palladion/ir/keys.h"
#include "picture_path.h"

namespace palladion::daemon::jobs::detail {
namespace {

class PresentPictures final : public PicturePath {
 public:
  explicit PresentPictures(const PictureAsk& a)
      : a_(a), g_(gpu()), errors_(backend_errors(g_)), preset_(resolve_preset(g_, a.settings)) {
    m_.render_epoch = dl::render_epoch(build_id(a.q), g_.device->caps());
    m_.preset_key = preset_.key;
    m_.device = device_name(*g_.device);
    m_.width = preset_.table.settings->output_width;
    m_.height = preset_.table.settings->output_height;
  }

  const PictureMaker& maker() const override { return m_; }
  std::uint32_t errors() const override { return backend_errors(g_) - errors_; }

  std::optional<std::vector<ir::Hash>> keys(std::span<const std::int64_t> frames, ir::Diagnostics& d) override {
    std::vector<ir::Hash> out;
    const eval::Shutter shutter = eval::Shutter::of(*preset_.table.settings);
    for (const std::int64_t f : frames) {
      const auto snapshot = a_.package.snapshot(f, shutter, d);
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
    dl::RenderStats stats;
    try {
      stats = dl::render_frames(*delegate_, a_.package, frames, [&](const dl::FrameResult& f) {
        deliver({f.frame, f.frame_key, f.render_key, f.source, f.repeats, f.output && f.output->stats.tier1, f.digest,
                 [&f] {
                   const render::frame::CpuFrame& px = f.pixels();
                   return Pixels{px.width, px.height, px.rgba8, px.entity};
                 }});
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
    return stats;
  }

 private:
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
