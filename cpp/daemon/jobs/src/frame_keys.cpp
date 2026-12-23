// frame_keys.h.
#include "frame_keys.h"

#include <algorithm>
#include <atomic>
#include <exception>
#include <mutex>
#include <numeric>
#include <thread>
#include <utility>

#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/scene/scene_cache.h"

namespace palladion::daemon::jobs::detail {

std::shared_ptr<const scene::OpenedScene> opened_scene(const dl::PackageFrames& package) {
  static scene::SceneCache& cache = []() -> scene::SceneCache& {
    auto& made = *new scene::SceneCache(2);  // never destroyed: a package may be being opened at the process's end
    // Ahead of the request only where the loop draws the pictures too: elsewhere few builds are followed by a video.
    if (ipc::frame_path_from_env() == ipc::FramePath::Loop)
      opened_packages().ahead([&made](const std::shared_ptr<const eval::OpenedPackage>& next) {
        ir::Diagnostics said;
        made.open(next, said);
      });
    return made;
  }();
  ir::Diagnostics d;
  std::shared_ptr<const scene::OpenedScene> scene = cache.open(package.package(), d);
  if (scene) return scene;
  std::string why = "the package's scene cannot be opened";
  for (const ir::Diagnostic& i : d.items()) why += "\n" + i.to_json();
  throw JobError(why);
}

Shown shown_by(const scene::FrameDescription& d) {
  return {scene::sections_digest(d), !d.scene3->draws.empty() || !d.scene3->cards.empty()};
}

// Shared out among threads in blocks, since a shot's frames cost many times another's; a worker describes a frame by what
// changed since its last one, so a block of a film's frames is long. A sheet's lie far apart: each is a block of its own.
std::optional<std::vector<Shown>> describe_frames(const std::shared_ptr<const scene::OpenedScene>& scene,
                                                  std::span<const std::int64_t> frames, const eval::Shutter& shutter,
                                                  ir::Diagnostics& d) {
  const std::size_t block = !frames.empty() && std::size_t(frames.back() - frames.front()) >= 2 * frames.size() ? 1 : 128;
  std::vector<Shown> out(frames.size());
  const std::size_t n = std::clamp<std::size_t>((frames.size() + block - 1) / block, 1, std::max(1u, std::thread::hardware_concurrency()));
  std::vector<std::exception_ptr> thrown(n);
  std::vector<ir::Diagnostics> said(n);
  std::atomic<std::size_t> next{0};
  std::atomic<bool> failed{false};
  const auto describe = [&](std::size_t t) {
    try {
      scene::Worker worker(scene, {.memo_entries = 1024, .memo_bytes = std::size_t(8) << 20});
      for (std::size_t first; !failed && (first = next.fetch_add(block)) < frames.size();)
        for (std::size_t i = first; i < std::min(first + block, frames.size()) && !failed; ++i) {
          if (i > first && scene->holds_between(frames[i - 1], frames[i], shutter))
            out[i] = out[i - 1];
          else if (const auto description = worker.describe(frames[i], shutter, said[t]))
            out[i] = shown_by(*description);
          else
            failed = true;
        }
    } catch (...) {
      thrown[t] = std::current_exception();
      failed = true;
    }
  };
  std::vector<std::thread> threads;
  for (std::size_t t = 1; t < n; ++t) threads.emplace_back(describe, t);
  describe(0);
  for (std::thread& t : threads) t.join();
  for (const std::exception_ptr& e : thrown)
    if (e) std::rethrow_exception(e);
  if (!failed) return out;
  for (const ir::Diagnostics& x : said)
    for (const ir::Diagnostic& i : x.items()) d.add(*i.code, i.message);
  return std::nullopt;
}

FrameKeys frame_keys(const dl::PackageFrames& frames_of, const eval::Shutter& shutter, ir::Diagnostics& d) {
  const ir::Hash package = frames_of.container().package_hash;
  struct Kept {
    ir::Hash package;
    eval::Shutter shutter;
    FrameKeys keys;  // 32 bytes a frame
  };
  constexpr std::size_t kFramesKept = std::size_t(1) << 20;  // nearly five hours at 60 a second, a film's shots among them
  static std::mutex m;
  static std::vector<Kept> kept;  // the last used first
  const auto find = [&]() -> FrameKeys {
    const auto it = std::ranges::find_if(kept, [&](const Kept& k) { return k.package == package && k.shutter == shutter; });
    if (it == kept.end()) return nullptr;
    std::rotate(kept.begin(), it, it + 1);
    return kept.front().keys;
  };
  {
    std::lock_guard lock(m);
    if (FrameKeys keys = find()) return keys;
  }
  const std::shared_ptr<const scene::OpenedScene> scene = opened_scene(frames_of);
  std::vector<std::int64_t> frames(std::size_t(scene->duration()));
  std::iota(frames.begin(), frames.end(), std::int64_t(0));
  const std::optional<std::vector<Shown>> shown = describe_frames(scene, frames, shutter, d);
  if (!shown) return nullptr;
  auto keys = std::make_shared<std::vector<ir::Hash>>();
  for (const Shown& s : *shown) keys->push_back(s.key);
  std::lock_guard lock(m);
  if (FrameKeys other = find()) return other;
  kept.insert(kept.begin(), {package, shutter, std::move(keys)});
  std::size_t total = 0;
  std::erase_if(kept, [&](const Kept& k) { return (total += k.keys->size()) > kFramesKept && k.package != package; });
  return kept.front().keys;
}

}  // namespace palladion::daemon::jobs::detail
