#include "palladion/daemon/ipc/frame_path.h"

#include <cstdlib>
#include <stdexcept>
#include <string_view>

namespace palladion::daemon::ipc {

std::string overlay_from_env() {
  const char* v = std::getenv(kOverlayVar);
  return v ? v : "";
}

std::string renderer_from_env() {
  const char* v = std::getenv(kFramePathVar);
  const std::string_view text = v ? v : "";
  if (text.empty() || text == "loop" || text == "present") return std::string(text);
  throw std::invalid_argument(std::string(kFramePathVar) + "=" + std::string(text.substr(0, 40)) +
                              (text.size() > 40 ? "..." : "") +
                              " names no renderer: \"loop\" is the frame loop, \"present\" the present renderer, and unset leaves it to "
                              "the command");
}

FramePath frame_path_from_env() { return renderer_from_env() == "loop" ? FramePath::Loop : FramePath::Any; }

const char* name_of(FramePath p) { return p == FramePath::Loop ? "loop" : "each request's"; }

std::string socket_name(const std::string& build_id, FramePath p) {
  return std::string("palladiond-") + (p == FramePath::Loop ? "loop-" : "") + build_id.substr(0, 32) + ".sock";
}

}  // namespace palladion::daemon::ipc
