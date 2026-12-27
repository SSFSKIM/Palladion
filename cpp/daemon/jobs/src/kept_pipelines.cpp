// The pipelines, and the shader compiler's answers, that a user's daemons keep for each other (render_job.h).
#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#include "palladion/shaderc/client.h"
#include "render_job.h"

namespace palladion::daemon::jobs::detail {

namespace {

// Of every project and build, made here: ${XDG_CACHE_HOME:-~/.cache}/palladion/<name>. "" where there is no place for it.
std::string users_folder(const char* name) {
  const auto set = [](const char* name) {
    const char* v = std::getenv(name);
    return v && *v ? v : nullptr;
  };
  fs::path dir;
  if (const char* cache = set("XDG_CACHE_HOME")) dir = cache;
  else if (const char* home = set("HOME")) dir = fs::path(home) / ".cache";
  else return {};
  dir = dir / "palladion" / name;
  std::error_code ec;
  fs::create_directories(dir, ec);
  return ec ? std::string() : dir.string();
}

}  // namespace

std::string kept_pipelines() {
#ifndef __APPLE__
  return users_folder("pipelines");
#else
  return {};
#endif
}

void keep_answers() {
#ifndef __APPLE__
  const std::string folder = users_folder("shaders");
  if (folder.empty()) return;
  let_go_of_old(folder, std::uintmax_t(512) << 20);  // a shader's is .1 to 3 MB
  shaderc::Client::shared().keep_in(folder);
#endif
}

std::size_t let_go_of_old(const fs::path& folder, std::uintmax_t most) {
  struct File {
    fs::path path;
    std::uintmax_t bytes;
    fs::file_time_type used;
  };
  std::vector<File> files;
  std::uintmax_t bytes = 0;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code gone;  // another daemon's, moved to its place meanwhile
    if (!it->is_regular_file(gone) || gone) continue;
    File f{it->path(), it->file_size(gone), {}};
    if (!gone) f.used = it->last_write_time(gone);
    if (!gone) bytes += f.bytes, files.push_back(std::move(f));
  }
  if (bytes <= most) return 0;
  std::ranges::sort(files, {}, &File::used);
  std::size_t went = 0;
  for (const File& f : files) {
    if (bytes <= most / 4 * 3) break;
    std::error_code gone;
    went += fs::remove(f.path, gone);
    bytes -= f.bytes;
  }
  return went;
}

}  // namespace palladion::daemon::jobs::detail
