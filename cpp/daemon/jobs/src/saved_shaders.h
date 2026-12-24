// The files that the last builds' shaders were read from, watched (C12 N6). An author saves a shader and asks for the
// picture a moment later. Meanwhile the scene is built again here with the new text, so that the build that follows finds
// its shaders compiled and tried, and the frame its pipelines made: what those take is then waited for by nobody.
//
// It decides nothing. What it makes is found by content, in the shader stage's answers and the device's own store of
// pipelines, and a build that finds none of it does all of it itself. So it says nothing either: not even that a text
// has a fault, which the author's own build tells.
#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include "palladion/daemon/jobs/build.h"

namespace palladion::daemon::jobs::detail {

class SavedShaders {
 public:
  /// `made`: what is done with a package built ahead, beside building it. `watches`: it looks by itself, a few times a
  /// second while builds come, on a thread that ends with the process; without, whoever has it calls look().
  explicit SavedShaders(std::function<void(const ir::BuiltPackage&)> made = {}, bool watches = false) : made_(std::move(made)), watches_(watches) {}

  /// After a build of `wire` into the file `package`, refused or not. `files`: whole paths, each a shader's first file; one
  /// that is no shader's of this wire is left out.
  void built(const std::string& package, std::span<const std::uint8_t> wire, const BuildOptions& options, const std::vector<std::string>& files);
  /// Looks at every file once, and builds what was saved.
  void look();

 private:
  struct Text {
    std::filesystem::path file;
    std::int64_t changed = 0, size = -1;
    std::string text;
  };
  struct Source {
    std::uint32_t resource = 0;
    std::vector<std::string> names;  // as the shader's text names them, the first file's first
    std::vector<Text> files;
    std::vector<std::uint8_t> bytes() const;
  };
  struct Scene {
    std::string package;
    std::vector<std::uint8_t> wire;
    BuildOptions options;
    std::vector<Source> sources;
  };
  static bool saved(Text&);
  void begin();

  const std::function<void(const ir::BuiltPackage&)> made_;
  const bool watches_;
  std::mutex m_;
  std::list<std::shared_ptr<Scene>> scenes_;  // the last built first
  std::int64_t asked_ = 0;                    // when a build last came
  bool looking_ = false;
};

/// The daemon's (loop_request.cpp). It makes the pipelines too, where the frame loop has a device.
SavedShaders& saved_shaders();

}  // namespace palladion::daemon::jobs::detail
