// The pipelines, and the shader compiler's answers, that a user's daemons keep for each other (render_job.h).
#include <algorithm>
#include <chrono>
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
  let_go_of_old(folder, std::uintmax_t(512) << 20, std::chrono::hours(24 * 14));  // a shader's is .1 to 3 MB
  shaderc::Client::shared().keep_in(folder);
#endif
}

std::size_t let_go_of_old(const fs::path& folder, std::uintmax_t most, std::chrono::hours unused) {
  struct File {
    fs::path path;
    std::uintmax_t bytes;
    bool ages;
    fs::file_time_type used;
  };
  std::vector<File> files;
  std::vector<fs::path> seeds;  // what the others of its folder are read with (palladion/gpu/kept_pipeline.h): goes after the last of them
  std::uintmax_t bytes = 0;
  std::error_code ec;
  for (fs::recursive_directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
    std::error_code gone;  // another daemon's, moved to its place meanwhile
    if (!it->is_regular_file(gone) || gone) continue;
    if (it->path().extension() == ".seed") {
      seeds.push_back(it->path());
      continue;
    }
    File f{it->path(), it->file_size(gone), it->path().parent_path().filename().string().starts_with("vulkan-"), {}};
    if (!gone) f.used = it->last_write_time(gone);
    if (!gone) bytes += f.bytes, files.push_back(std::move(f));
  }
  std::ranges::sort(files, {}, &File::used);
  const std::uintmax_t down = bytes > most ? most / 4 * 3 : most;
  const fs::file_time_type since = fs::file_time_type::clock::now() - unused;
  std::size_t went = 0;
  for (const File& f : files) {
    if (bytes <= down && !(f.ages && f.used < since)) continue;
    std::error_code gone;
    went += fs::remove(f.path, gone);
    bytes -= f.bytes;
  }
  for (const fs::path& seed : seeds) {
    const auto depends = [&](const fs::directory_entry& e) { return e.path() != seed; };
    std::error_code gone;
    if (std::none_of(fs::directory_iterator(seed.parent_path(), gone), {}, depends) && !gone) went += fs::remove(seed, gone);
  }
  return went;
}

}  // namespace palladion::daemon::jobs::detail
