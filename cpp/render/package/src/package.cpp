#include "palladion/render/package/package.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <mutex>
#include <stdexcept>
#include <tuple>
#include <utility>

#include "palladion/eval/shaders.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/shaders.h"
#include "palladion/shaderc/kernels.h"
#include "palladion/shaderc/passes.h"

namespace palladion::render::package {
namespace {
#ifdef __APPLE__
constexpr auto kHere = schema::ShaderTarget::Metal;
#else
constexpr auto kHere = schema::ShaderTarget::Spirv;
#endif
}  // namespace

class PassRules {
 public:
  PassRules(std::span<const std::uint8_t> code, const schema::BakedShader& row, const std::string& name) {
    std::vector<std::uint32_t> words(code.size() / 4);
    std::memcpy(words.data(), code.data(), words.size() * 4);
    std::uint32_t numbers = 0;
    if (row.fields())
      for (const schema::ShaderField* f : *row.fields())
        if (f->type() <= schema::ShaderFieldType::Bool) numbers += std::uint32_t(f->size()) * f->elements();
        else if (const std::uint32_t axes = eval::grid_axes(f->type())) numbers += scene::field_words(axes);
    shaderc::Fault why;
    rule_ = shaderc::PassRule::open(words, numbers, {}, why);
    if (!rule_) throw std::runtime_error("the package's rule for the passes of \"" + name + "\" " + why.what + "; build it again");
  }
  std::shared_ptr<const Passes> of(std::vector<std::uint32_t> numbers, std::uint32_t width, std::uint32_t height, float step, const std::string& name) {
    const std::lock_guard lock(m_);
    auto key = std::tuple(std::move(numbers), width, height, step);
    if (const auto at = had_.find(key); at != had_.end()) return at->second;
    shaderc::Fault why;
    auto all = rule_->run(std::get<0>(key), width, height, step, why);
    if (!all) throw std::runtime_error("the shader \"" + name + "\" " + why.what);
    if (had_.size() >= 64) had_.clear();  // a count that moves with each frame is asked for a few times and never again
    return had_.emplace(std::move(key), std::make_shared<const Passes>(Passes{std::move(all->each), all->sized})).first->second;
  }

 private:
  std::mutex m_;
  std::unique_ptr<shaderc::PassRule> rule_;
  std::map<std::tuple<std::vector<std::uint32_t>, std::uint32_t, std::uint32_t, float>, std::shared_ptr<const Passes>> had_;
};

namespace {

namespace S = schema;

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

/// The kernel that holds the shader where it draws (cpp/shaderc/src/wrapper.h kernel_name).
const char* kernel_of(S::ShaderPoint p, bool half, bool repeats) {
  if (p == S::ShaderPoint::SurfaceMaterial) return shaderc::surface_kernel();
  if (p == S::ShaderPoint::PaintedSurface) return shaderc::painted_kernel();
  if (p == S::ShaderPoint::AlongRay) return "along_ray.v1";
  if (p == S::ShaderPoint::Matter) return shaderc::matter_kernel();
  if (p == S::ShaderPoint::Paint) return "paint.v2";
  if (repeats) return p != S::ShaderPoint::DataTexel ? "frame_passes" : half ? "data_passes.half" : "data_passes";
  return p == S::ShaderPoint::FrameEffect ? "frame_effect" : p == S::ShaderPoint::FrameFilter ? "frame_filter" : half ? "data_texel.half" : "data_texel";
}
bool half(S::TexelFormat f) { return f <= S::TexelFormat::Half4; }

/// Null where the resource is none.
const S::ShaderBinary* binary_of(const ir::Container& container, const S::ResourceRef& r) {
  const auto bytes = container.resource(r.index());
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  if (bytes.empty() || !v.VerifyBuffer<S::ShaderBinary>(nullptr)) return nullptr;
  const auto* b = flatbuffers::GetRoot<S::ShaderBinary>(bytes.data());
  return b->code() ? b : nullptr;
}

std::shared_ptr<const S::BakedShader> copied(const S::BakedShader& row) {
  S::BakedShaderT all;
  row.UnPackTo(&all);
  flatbuffers::FlatBufferBuilder b;
  b.Finish(S::BakedShader::Pack(b, &all));
  const auto bytes = std::make_shared<const flatbuffers::DetachedBuffer>(b.Release());
  return {bytes, flatbuffers::GetRoot<S::BakedShader>(bytes->data())};
}

}  // namespace

std::shared_ptr<const Package> Package::open(const ir::Container& container) {
  const S::ScenePackage& package = *container.package();
  const S::Baked* baked = package.baked();
  if (!baked || !baked->shaders() || !baked->shaders()->size()) return nullptr;
  const S::Composition& comp = *package.composition();
  const auto hash_of = [&](const S::ResourceRef* r) { return container.resources[r->index()].hash; };
  const S::ShaderBuild& build = *baked->shader_build();
  auto out = std::make_shared<Package>();
  ir::Hash generator;
  std::memcpy(generator.bytes.data(), build.generator()->bytes()->data(), 32);
  out->generators_ = {generator};
  // What its texels are stored in, by row.
  std::map<std::tuple<std::uint32_t, std::string_view, ir::Hash>, std::set<S::TexelFormat>> stored;
  for (const S::Node* n : *comp.nodes())
    if (const S::Shader* s = n->kind_as_Shader(); s && s->point() == S::ShaderPoint::DataTexel) stored[{s->source()->index(), text(s->type_name()), eval::key_of(s->formula_key())}].insert(s->format());
  for (const S::BakedShader* row : *baked->shaders()) {
    const auto own = copied(*row);
    const auto texels = stored.find({row->source()->index(), text(row->type_name()), eval::key_of(row->formula_key())});
    for (const bool of_half : {true, false}) {
      Shader x;
      x.point = row->point();
      if (x.point == S::ShaderPoint::DataTexel) {
        if (texels != stored.end())
          for (const S::TexelFormat f : texels->second)
            if (half(f) == of_half) x.formats.insert(f);
        if (x.formats.empty()) continue;
      } else if (!of_half) {
        continue;
      }
      x.name = text(row->type_name());
      x.program = scene::shader_program_hash(hash_of(row->source()), x.name, hash_of(build.module_()), text(build.compiler()), eval::key_of(row->formula_key()));
      x.row = own;
      if (row->passes()) {
        const S::ShaderBinary* b = binary_of(container, *row->passes());
        if (!b) throw std::runtime_error("the package's rule for the passes of \"" + x.name + "\" is no ShaderBinary");
        x.passes = std::make_shared<PassRules>(std::span(b->code()->data(), b->code()->size()), *own, x.name);
      }
      // The code of a kernel of it; null where it has none. It must be there for the backend of this host and is named by that one's: a package that
      // is only drawn here has none for the other, and the pipelines made for it serve the whole one that follows.
      const auto module_of = [&](const std::string& kernel, std::uint32_t threads) -> std::shared_ptr<const gpu::ShaderModule> {
        auto module = std::make_shared<gpu::ShaderModule>();
        std::string entry;
        std::vector<std::uint8_t> id;
        bool has = false;
        for (const S::ShaderCode* c : *row->codes()) {
          if (text(c->kernel()) != kernel || c->engine()) continue;
          has = true;
          const ir::Hash code = hash_of(c->code());
          const S::ShaderBinary* found = binary_of(container, *c->code());
          if (!found) throw std::runtime_error("the package's code for \"" + x.name + "\" is no ShaderBinary");
          const S::ShaderBinary& b = *found;
          entry = text(b.entry());
          if (c->target() == kHere) id.insert(id.end(), code.bytes.begin(), code.bytes.end());
          if (c->target() == S::ShaderTarget::Spirv) module->spirv.assign(b.code()->begin(), b.code()->end());
          else module->msl.assign(reinterpret_cast<const char*>(b.code()->data()), b.code()->size());
        }
        if (!has) return nullptr;
        if (id.empty()) throw std::runtime_error("the package holds no " + kernel + " of \"" + x.name + "\" for " + (kHere == S::ShaderTarget::Spirv ? "Vulkan" : "Metal") + "; build it again");
        module->id = "package." + kernel + "." + ir::blake3(id).hex().substr(0, 32);
        module->noContract = true;
        gpu::ShaderEntry e;
        e.name = entry;
        e.threads[0] = e.threads[1] = 8;
        if (threads) e.threads[0] = threads, e.threads[1] = 1;
        module->entries = {e};
        return module;
      };
      const std::string kernel = kernel_of(x.point, of_half, row->passes());
      // As wrapper.cpp has them (shipped_surface's kPldThreads): Metal's code doesn't say, and a dispatch there is told.
      const bool once = x.point != S::ShaderPoint::Matter && (row->reads() & eval::kAskedOnce);
      x.module = module_of(kernel, !eval::on_surface(x.point) ? 0 : once ? 64 : 32);
      if (!x.module) throw std::runtime_error("the package holds no " + kernel + " of \"" + x.name + "\"; build it again");
      if (x.point == S::ShaderPoint::PaintedSurface) x.place = module_of(eval::kPlaceKernel, 64);
      if (eval::on_surface(x.point)) x.first = module_of(kernel + shaderc::kFirst, 64);
      out->shaders_.push_back(std::move(x));
    }
  }
  return out;
}

std::shared_ptr<const Package> Package::join(std::span<const std::shared_ptr<const Package>> packages) {
  auto out = std::make_shared<Package>();
  std::set<ir::Hash> generators;
  for (const auto& p : packages) {
    if (!p) continue;
    generators.insert(p->generators_.begin(), p->generators_.end());
    for (const Shader& s : p->shaders_) {
      const auto had = std::find_if(out->shaders_.begin(), out->shaders_.end(), [&](const Shader& x) { return x.program == s.program && x.module->id == s.module->id; });
      if (had == out->shaders_.end()) out->shaders_.push_back(s);
      else had->formats.insert(s.formats.begin(), s.formats.end());
    }
  }
  if (out->shaders_.empty()) return nullptr;
  out->generators_.assign(generators.begin(), generators.end());
  return out;
}

std::int64_t Package::find(const scene::ShaderCall& c) const {
  for (std::size_t k = 0; k < shaders_.size(); ++k)
    if (const Shader& s = shaders_[k]; s.program == c.program && s.point == c.point && (c.point != S::ShaderPoint::DataTexel || s.formats.count(c.format))) return std::int64_t(k);
  return -1;
}

std::shared_ptr<const Passes> Package::passes(const scene::ShaderCall& c, std::uint32_t width, std::uint32_t height, double frame_height) const {
  const std::int64_t at = find(c);
  if (at < 0) throw std::runtime_error("the package holds no code of a shader its frame calls (program " + c.program.hex() + ")");
  const Shader& s = shaders_[std::size_t(at)];
  if (!s.passes) return nullptr;
  const bool data = s.point == S::ShaderPoint::DataTexel;  // of a size of its own, in no frame's units
  return s.passes->of(scene::params_words(*s.row, c), data ? c.width : width, data ? c.height : height, data ? 0 : float(frame_height / height), s.name);
}

std::int64_t Package::find(const Shader& shader) const {
  for (std::size_t k = 0; k < shaders_.size(); ++k)
    if (const Shader& s = shaders_[k]; s.program == shader.program && s.module->id == shader.module->id) return std::int64_t(k);
  return -1;
}

ir::Hash render_epoch(const ir::Hash& epoch, const Package* package) {
  if (!package) return epoch;
  std::vector<std::uint8_t> all(epoch.bytes.begin(), epoch.bytes.end());
  for (const ir::Hash& g : package->generators()) all.insert(all.end(), g.bytes.begin(), g.bytes.end());
  return ir::blake3(all);
}

}  // namespace palladion::render::package
