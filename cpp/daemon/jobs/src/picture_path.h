// What the picture jobs (jobs.cpp: render, sheet, frame, keys) ask of a frame path: the keys of a package's frames, and
// their pixels, in the order asked for. jobs.cpp has the rest for both paths: the request, the files, the reply.
// pictures_present.cpp is the present renderer, pictures_loop.cpp the frame loop.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/hash.h"
#include "palladion/render/delegate/delegate.h"
#include "palladion/render/tier0/thread_pool.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

// Who makes a request's pictures, and at which size: known before anything is drawn.
struct PictureMaker {
  ir::Hash render_epoch, preset_key;
  std::string device;
  std::uint32_t width = 0, height = 0;
};

// Rows from the top.
struct Pixels {
  std::uint32_t width = 0, height = 0;
  std::span<const std::uint8_t> rgba8;
  std::span<const std::uint32_t> entity;  // empty unless asked for
};

struct Picture {
  std::int64_t frame = 0;
  ir::Hash frame_key, render_key;
  dl::FrameSource source = dl::FrameSource::Rendered;
  // Of a Reused one that does not follow its like (PictureOrder::repeat): the frame it repeats, whose pixels it has. -1:
  // it has pixels of its own, a Reused one those of the picture before it.
  std::int64_t repeats = -1;
  bool has_3d = false;               // the frame draws in the 3D pass; false where it came from the cache
  std::optional<ir::Hash> digest;    // of the pixels, where it is known already
  // Its pixels, during the call that delivers it.
  std::function<Pixels()> pixels;
};

struct PictureOrder {
  bool reuse = true;    // a row of frames of one key is drawn once
  bool repeat = false;  // with reuse: so are equal frames apart from each other
  bool cache = true;    // the frame cache may serve and keep them
  bool many = false;    // nobody waits to see one: these give way on a busy host
  // For a picture somebody waits for: where given, the path puts there what it would still do with the pictures once they
  // are delivered (the cache's entries), to be run after the reply (JobReply::after). It then holds their pixels.
  std::function<void()>* later = nullptr;
};

// One request's.
class PicturePath {
 public:
  virtual ~PicturePath() = default;
  virtual const PictureMaker& maker() const = 0;
  // Errors the backend has reported since this was made.
  virtual std::uint32_t errors() const = 0;
  // The frames' keys, drawing nothing: those draw() gives them. Nothing, with the reason, where a frame has none.
  virtual std::optional<std::vector<ir::Hash>> keys(std::span<const std::int64_t> frames, ir::Diagnostics&) = 0;
  // Makes what draws, and refuses what cannot be drawn: before the job changes a file.
  virtual void ready(ir::Diagnostics&) = 0;
  // Free during a delivery and between draws, for the job's own work on the pixels. After ready().
  virtual render::tier0::ThreadPool& threads() = 0;
  // Delivers a picture for each of `frames`, in order, one at a time from a thread of the path's. JobError when one fails
  // or the backend reports an error: then none of those delivered is to be trusted.
  virtual dl::RenderStats draw(std::span<const std::int64_t> frames, const PictureOrder&,
                               const std::function<void(const Picture&)>& deliver, ir::Diagnostics&) = 0;
  // Which entity each of these pixels is of (their places in rows from the top), at the frame's opening: PictureAsk::opening.
  virtual std::vector<std::uint32_t> pick(std::int64_t frame, std::span<const std::uint64_t> pixels, ir::Diagnostics&) = 0;
};

struct PictureAsk {
  const JobRequest& q;
  const char* job;  // which opens the messages
  const dl::PackageFrames& package;
  const W::RenderSettings* settings;
  bool entity = false;   // the entity ids too, those of the first step of a blurred frame
  bool opening = false;  // the frames' openings, whatever blur the settings ask for
  bool measured = false;  // no pictures: their pixels are engine.meter's numbers (render/view3d/meter.h). The loop's alone
  Laps* laps = nullptr;  // told the parts of a path that has several
  // Where not empty, the pictures are these, each made of two of `packages` (mixed.h), and a path's "frames" are places
  // among them. `package` is the first of them then. The loop's alone.
  std::span<const W::MixedFrame> mixed = {};
  std::span<const std::unique_ptr<dl::PackageFrames>> packages = {};
  // The files of `packages`, or of `package` alone, where pictures are drawn of them: scene_name's.
  std::vector<std::filesystem::path> files = {};
};
std::unique_ptr<PicturePath> present_pictures(const PictureAsk&);
std::unique_ptr<PicturePath> loop_pictures(const PictureAsk&);

}  // namespace palladion::daemon::jobs::detail
