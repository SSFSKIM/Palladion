// The build job's side of the shader compiler (C12 N6): a process of its own, pld-shaderc, started at the first request
// and again after it ends, which it does when idle. No frame's path calls this.
#pragma once
#include <array>
#include <condition_variable>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>

#include "palladion/shaderc/wire/shaderc_generated.h"

namespace palladion::shaderc {

/// The published module's text, which the shaders are compiled against, and what of the engine decides their code beside
/// it (package.fbs ShaderBuild).
std::string_view published_module();
const std::array<unsigned char, 32>& generator();

class Client {
 public:
  /// The one this process shares. Its program is $PALLADION_SHADERC, else pld-shaderc beside this process's own, else the
  /// one this library was built with.
  static Client& shared();
  explicit Client(std::string program = {});
  ~Client();
  Client(const Client&) = delete;

  /// Has the answers kept in `folder`, which is there, and takes from it what another client of the same program was answered: the
  /// next process then compiles no shader that this one did. Before the first question. An answer is a function of the question and the
  /// program, whose bytes are in its file's name; one that the machine had a part in (Ended) is not kept.
  void keep_in(std::string folder);
  /// Answers from any thread, side by side. Throws std::runtime_error where there is no compiler to ask; what a shader does
  /// to it is in the reply (Ended).
  std::unique_ptr<wire::ReplyT> ask(const wire::RequestT& request);
  /// The compiler's version, starting it the first time.
  std::string version();
  /// The process's id, or -1.
  int process() const;

 private:
  struct Link;
  std::shared_ptr<Link> link();
  std::unique_ptr<wire::ReplyT> asked(std::string_view request);
  /// The file that holds the answer to this, or "" where none is kept: no folder, or the program is not what it was as this began.
  std::string kept(std::string_view request) const;

  std::string program_;
  std::string folder_;
  std::array<std::uint8_t, 32> program_is_{};  // the digest of its bytes
  std::string program_was_;                    // and which file that was, for a build beside this process puts another there
  mutable std::mutex m_;
  std::shared_ptr<Link> link_;
  std::string version_;
};

}  // namespace palladion::shaderc
