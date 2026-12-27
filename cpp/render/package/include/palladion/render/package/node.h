// The nodes a package's shaders are (C12 N6, M3): their kinds, which every registry has, and their code, which one made for
// a package adds. A node is one call: its parameter is the call's hash, and what the hash stands for is in the frame's data.
//
//   package.effect        the picture and the textures other shaders make for it; the picture
//   package.filter        likewise, reading the pixels within its reach
//   package.texel.<form>  a texture of its own extent, shared by every frame whose call is the same
//
//   package.paint         what a shader paints one draw of the overlay with: the pixels it shows in, by the maps from them to the
//                         shape's own space and its box; shared likewise, so a shape that only another one covers is not painted again
//
// A surface's material is no node here: cpp/render/materials runs all of a view's in one.
//
// A shader with several passes is one node of several passes, which hand on their work in textures of the node's own: two that take
// turns, or one for each where the author gives them sizes. No key and no store knows of these.
//
// The picture they write has 16 bits a number. The kernels are as cpp/shaderc/src/wrapper.h writes them: one pushed block,
// of which the values are in memory where there are many.
#pragma once
#include <array>
#include <cstdint>
#include <map>
#include <memory>
#include <vector>

#include "palladion/graph/exec.h"
#include "palladion/graph/registry.h"
#include "palladion/render/loop/residency.h"
#include "palladion/render/package/package.h"
#include "palladion/scene/description.h"

namespace palladion::render::package {

/// The kinds and the forms they store, in the registry every package's is made from.
void register_kinds(graph::Registry& r);
/// One implementation for each kind the package's shaders are of, with a pipeline for each of them, and the preset's line
/// for it.
void add_shaders(graph::Registry& r, std::shared_ptr<const Package> package);

/// The forms of what its kinds make for others to read.
std::vector<std::string> texel_forms();
void ensure_texel_forms(graph::Registry& r);  // who reads them may be registered before who makes them

/// What an operation and a texel's read are held to take of a device of this class: what a pass that runs a package's shader is
/// planned by.
graph::Cost::Fs operation_price(gpu::DeviceClass);
graph::Cost::Fs read_price();

/// The pictures and the samples of fields that a frame's shaders and formula surfaces read, those of its views from other times
/// (scene::Around) too, for the store: with whatever else the frame reads, in one request.
std::vector<loop::ResidentRequest> pictures(const scene::FrameDescription& d, const Package& package, const ResourceFn& resources);

/// The prepared state of one frame (regions::Producers::shaders).
class FrameData {
 public:
  struct Call {
    std::shared_ptr<const scene::ShaderCall> of;
    std::uint32_t shader = 0;              // its place in the package
    std::vector<std::uint32_t> words;      // its numbers as the kernel takes them (scene::params_words), one unused at the end where their count is odd
    std::vector<std::vector<std::uint32_t>> later;  // only when its numbers change within the shutter
    const std::vector<std::uint32_t>& words_at(std::size_t moment) const {
      return !moment || later.empty() ? words : later.at(moment - 1);
    }
    std::vector<std::int64_t> images;      // by its textures: the place in the resident set, or -1 for one a shader makes
    std::vector<std::uint64_t> samplers;   // handles
    std::shared_ptr<const Passes> passes;  // null for a shader that runs once
  };
  /// `residents` holds what pictures(d) asked for from its `first`-th content on; null where that is nothing. `output`: the
  /// frame's size in pixels.
  FrameData(const scene::FrameDescription& d, std::shared_ptr<const Package> package, std::shared_ptr<const loop::ResidentSet> residents, std::size_t first,
            const loop::ResidentStore& store, std::array<std::uint32_t, 2> output);

  const Call* find(const ir::Hash& call) const;
  const Package& package() const { return *package_; }
  const loop::ResidentSet* residents() const { return residents_.get(); }
  double frame_height() const { return frame_height_; }
  /// Where a sample that a surface's formula reads is in the resident set.
  std::size_t place(const scene::FieldSample& sample) const { return samples_.at(sample.hash); }

 private:
  std::shared_ptr<const Package> package_;
  std::shared_ptr<const loop::ResidentSet> residents_;
  std::map<ir::Hash, Call> calls_;
  std::map<ir::Hash, std::size_t> samples_;
  double frame_height_ = 8;
};

}  // namespace palladion::render::package
