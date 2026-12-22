// The meshes of a package, loaded onto the device before the frame loop has it. While an engine runs, nothing else may
// allocate there, so the store takes no more once sealed, and evicts nothing: a package whose meshes do not fit is
// refused before a frame is drawn. A store that serves a loop as it runs comes later (the plan's NX9).
#pragma once
#include <atomic>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>

#include "palladion/render/loop/residency.h"
#include "palladion/scene/frame_program.h"

namespace palladion::render::source {

class PreloadedStore final : public loop::ResidentStore {
 public:
  // The store goes before the device, and after everything drawn from it.
  explicit PreloadedStore(gpu::Device& device) : device_(device) {}

  // From one thread until seal(). Afterwards from any, and only what is held already is answered.
  loop::ResidentAnswer request(const loop::ResidentRequest&) override;

  // Every mesh of the scene. Throws std::runtime_error: a mesh that is not one, by its name, or meshes that do not fit,
  // with their size and the device's room for them.
  void load(const scene::OpenedScene&);

  // Takes no more. What is left for the engine's own (EngineOptions::core.residentLimit), never 0, which there would
  // mean the whole device's; throws where nothing is left, or an upload failed.
  std::uint64_t seal();
  // Whether an upload failed, or a mesh was asked for that load() did not find. Otherwise what load() or seal() threw says
  // that the scene's meshes are not ones the device can hold.
  bool failed() const { return failed_; }

 private:
  struct Entry;
  gpu::Device& device_;
  bool sealed_ = false;
  std::uint64_t asked_ = 0;   // the bytes of everything asked for
  std::atomic<bool> failed_ = false;
  std::string full_;          // the first refusal for want of room; from then on requests are only measured
  std::map<std::tuple<ir::Hash, std::string, std::uint32_t>, std::shared_ptr<Entry>> entries_;
};

}  // namespace palladion::render::source
