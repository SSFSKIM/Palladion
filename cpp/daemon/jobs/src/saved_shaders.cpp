#include "saved_shaders.h"

#include <sys/stat.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <exception>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <system_error>
#include <thread>

#include "palladion/ir/container.h"
#include "palladion/ir/diagnostics.h"
#include "palladion/ir/shader_source.h"

namespace palladion::daemon::jobs::detail {
namespace {

namespace S = palladion::schema;

// Four authors' scenes. One of more bytes is not copied for this: its own build takes far longer than its shaders.
constexpr std::size_t kScenes = 4, kLargest = std::size_t(64) << 20;
constexpr auto kEvery = std::chrono::milliseconds(50);
constexpr auto kIdle = std::chrono::minutes(30);

std::int64_t now() { return std::chrono::steady_clock::now().time_since_epoch().count(); }

std::optional<std::string> text_of(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  std::ostringstream s;
  if (!f || !(s << f.rdbuf())) return std::nullopt;
  // The SDK reads a line's end of any kind as "\n".
  std::string out;
  char before = 0;
  for (const char c : s.view()) {
    if (c != '\n' || before != '\r') out += c == '\r' ? '\n' : c;
    before = c;
  }
  return out;
}

}  // namespace

// Whether the file holds another text than the last time.
bool SavedShaders::saved(Text& t) {
  struct stat s {};
  if (::stat(t.file.c_str(), &s) != 0) return false;  // between an editor's two steps, or gone
#ifdef __APPLE__
  const timespec m = s.st_mtimespec;
#else
  const timespec m = s.st_mtim;
#endif
  const std::int64_t changed = std::int64_t(m.tv_sec) * 1'000'000'000 + m.tv_nsec, size = s.st_size;
  if (changed == t.changed && size == t.size) return false;
  std::optional<std::string> text = text_of(t.file);
  if (!text) return false;
  t.changed = changed, t.size = size;
  if (*text == t.text) return false;
  t.text = std::move(*text);
  return true;
}

std::vector<std::uint8_t> SavedShaders::Source::bytes() const {
  std::vector<std::pair<std::string, std::string>> all;
  for (std::size_t k = 0; k < files.size(); ++k) all.emplace_back(names[k], files[k].text);
  return ir::shader_source_bytes(all);
}

void SavedShaders::built(const std::string& package, std::span<const std::uint8_t> wire, const BuildOptions& options, const std::vector<std::string>& files) {
  if (files.empty() || wire.size() > kLargest) return;
  ir::Diagnostics d;
  const auto c = ir::parse_container(wire, ir::Verify::Structure, d);
  if (!c || !c->package()->composition() || !c->package()->composition()->nodes()) return;
  auto scene = std::make_shared<Scene>();
  for (const S::Node* n : *c->package()->composition()->nodes()) {
    const S::Shader* s = n->kind_as_Shader();
    if (!s || !s->source() || s->source()->index() >= c->resources.size()) continue;
    const std::uint32_t at = s->source()->index();
    if (std::any_of(scene->sources.begin(), scene->sources.end(), [&](const Source& x) { return x.resource == at; })) continue;
    const auto bytes = c->resource(at);
    flatbuffers::Verifier v(bytes.data(), bytes.size());
    if (!v.VerifyBuffer<S::ShaderSource>(nullptr)) continue;
    const auto* texts = flatbuffers::GetRoot<S::ShaderSource>(bytes.data())->files();
    if (!texts || !texts->size()) continue;
    for (const std::string& first : files) {
      Source x{at, {}, {}};
      for (const S::ShaderFile* f : *texts) {
        if (!f->path() || !f->text()) break;
        x.names.push_back(f->path()->str());
        x.files.push_back({std::filesystem::path(first).parent_path() / x.names.back(), 0, -1, f->text()->str()});
      }
      // A name alone may be another directory's too. A text saved since the script read it is still this scene's, so the
      // file need not hold the wire's.
      if (x.files.size() != texts->size() || x.files[0].file != std::filesystem::path(first)) continue;
      if (!std::ranges::equal(x.bytes(), bytes)) break;  // written by another hand: what is made here would be another shader's
      scene->sources.push_back(std::move(x));
      break;
    }
  }
  if (scene->sources.empty()) return;
  scene->package = package;
  scene->wire.assign(wire.begin(), wire.end());
  scene->options = options;
  scene->options.stage_seconds = nullptr;
  scene->options.threads = std::max(1u, std::thread::hardware_concurrency() / 4);
  const std::lock_guard lock(m_);
  asked_ = now();
  scenes_.remove_if([&](const auto& s) { return s->package == package; });
  scenes_.push_front(std::move(scene));
  if (scenes_.size() > kScenes) scenes_.pop_back();
  begin();
}

void SavedShaders::look() {
  std::vector<std::shared_ptr<Scene>> scenes;
  {
    const std::lock_guard lock(m_);
    scenes.assign(scenes_.begin(), scenes_.end());
  }
  for (const auto& scene : scenes) {  // a scene's texts are this thread's alone
    bool any = false;
    for (Source& x : scene->sources)
      for (Text& t : x.files) any |= saved(t);
    if (!any) continue;
    ir::Diagnostics d;
    const auto c = ir::parse_container(scene->wire, ir::Verify::Structure, d);
    std::vector<std::span<const std::uint8_t>> resources;
    for (std::size_t k = 0; k < c->resources.size(); ++k) resources.push_back(c->resource(k));
    std::vector<std::vector<std::uint8_t>> texts;
    for (const Source& x : scene->sources) texts.push_back(x.bytes());
    for (std::size_t k = 0; k < texts.size(); ++k) resources[scene->sources[k].resource] = texts[k];
    const auto wire = ir::serialize_container(c->ir, resources, {}, c->flags, {});
    try {
      if (const auto built = build_package(wire, d, scene->options); built && made_) made_(*built);
    } catch (const std::exception&) {  // the author's build meets it too, or it was this one's alone
    }
  }
}

void SavedShaders::begin() {
  if (looking_ || !watches_) return;
  try {
    std::thread([this] {
      for (;; std::this_thread::sleep_for(kEvery)) {
        look();
        const std::lock_guard lock(m_);
        if (now() - asked_ < std::chrono::steady_clock::duration(kIdle).count()) continue;
        scenes_.clear();
        looking_ = false;
        return;
      }
    }).detach();
    looking_ = true;
  } catch (const std::system_error&) {  // no thread to be had
  }
}

}  // namespace palladion::daemon::jobs::detail
