// The engine's parts of kernels, compiled (splice.h), kept as files between edits, processes and checkouts. A shell is what its text, the
// engine's modules and the compiler make of it, so one that is found is the one that would be made: what a package holds never hangs on
// whether it was there.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace palladion::shaderc {

class Shells {
 public:
  /// `folder`: made here; empty: none are kept. `made_by`: what decides a shell beside its text.
  Shells(std::string folder, std::string made_by) : folder_(std::move(folder)), made_by_(std::move(made_by)) {}
  /// ${XDG_CACHE_HOME:-~/.cache}/palladion/shells, beside the pipelines that a user's daemons keep. Empty where there is neither.
  static std::string folder();

  /// The shell of `text`, by `make` where it is not kept. Who asks for one that another is making waits for that one. Empty where `make` gives none.
  std::vector<std::uint32_t> get(std::string_view text, const std::function<std::vector<std::uint32_t>()>& make) const;
  /// Whether one of its name is there, or none would be kept: so that it isn't worth a process of its own to make it.
  bool has(std::string_view text) const;

 private:
  std::string path_of(std::string_view known) const;
  void let_go_of_old() const;
  const std::string folder_, made_by_;
};

}  // namespace palladion::shaderc
