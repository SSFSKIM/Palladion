#include "palladion/render/package/package.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <stdexcept>
#include <utility>

#include "palladion/scene/hashes.h"

namespace palladion::render::package {
namespace {

namespace S = schema;

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

/// The kernel that holds the shader where it draws (cpp/shaderc/src/wrapper.h kernel_name).
const char* kernel_of(S::ShaderPoint p, bool half) {
  return p == S::ShaderPoint::FrameEffect ? "frame_effect" : p == S::ShaderPoint::FrameFilter ? "frame_filter" : half ? "data_texel.half" : "data_texel";
}
bool half(S::TexelFormat f) { return f <= S::TexelFormat::Half4; }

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
  std::map<std::pair<std::uint32_t, std::string_view>, std::set<S::TexelFormat>> stored;
  for (const S::Node* n : *comp.nodes())
    if (const S::Shader* s = n->kind_as_Shader(); s && s->point() == S::ShaderPoint::DataTexel) stored[{s->source()->index(), text(s->type_name())}].insert(s->format());
  for (const S::BakedShader* row : *baked->shaders()) {
    const auto own = copied(*row);
    const auto texels = stored.find({row->source()->index(), text(row->type_name())});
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
      x.program = scene::shader_program_hash(hash_of(row->source()), x.name, hash_of(build.module_()), text(build.compiler()));
      x.row = own;
      const std::string kernel = kernel_of(x.point, of_half);
      auto module = std::make_shared<gpu::ShaderModule>();
      std::string entry;
      std::vector<std::uint8_t> id;
      for (const S::ShaderCode* c : *row->codes()) {
        if (text(c->kernel()) != kernel || c->engine()) continue;
        const ir::Hash code = hash_of(c->code());
        const auto bytes = container.resource(c->code()->index());
        flatbuffers::Verifier v(bytes.data(), bytes.size());
        if (bytes.empty() || !v.VerifyBuffer<S::ShaderBinary>(nullptr)) throw std::runtime_error("the package's code for \"" + x.name + "\" is no ShaderBinary");
        const S::ShaderBinary& b = *flatbuffers::GetRoot<S::ShaderBinary>(bytes.data());
        entry = text(b.entry());
        id.insert(id.end(), code.bytes.begin(), code.bytes.end());
        if (c->target() == S::ShaderTarget::Spirv) module->spirv.assign(b.code()->begin(), b.code()->end());
        else module->msl.assign(reinterpret_cast<const char*>(b.code()->data()), b.code()->size());
      }
      if (module->spirv.empty() || module->msl.empty())
        throw std::runtime_error("the package holds no " + kernel + " of \"" + x.name + "\" for " + (module->spirv.empty() ? "Vulkan" : "Metal") + "; build it again");
      module->id = "package." + kernel + "." + ir::blake3(id).hex().substr(0, 32);
      module->noContract = true;
      gpu::ShaderEntry e;
      e.name = entry;
      e.threads[0] = e.threads[1] = 8;
      module->entries = {e};
      x.module = std::move(module);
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
