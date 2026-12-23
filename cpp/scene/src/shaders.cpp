#include "shaders.h"

#include <algorithm>
#include <cmath>
#include <string_view>

#include "palladion/eval/shaders.h"
#include "palladion/scene/hashes.h"

namespace palladion::scene::detail {
namespace {

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

}  // namespace

std::optional<ShaderPlan> shader_plan(const EvalImpl& e, ir::Diagnostics& diagnostics) {
  ShaderPlan out;
  const S::Composition& comp = *e.pkg->composition();
  const std::vector<std::uint32_t> nodes = eval::shaders_in_use(comp);
  const S::ShaderBuild* build = e.pkg->baked() ? e.pkg->baked()->shader_build() : nullptr;
  const auto hash_of = [&](const S::ResourceRef* r) {  // zero for one that is not there
    return r && r->index() < e.container->resources.size() ? e.container->resources[r->index()].hash : Hash{};
  };
  const auto place = [&](std::uint32_t node) { return std::uint32_t(std::find(nodes.begin(), nodes.end(), node) - nodes.begin()); };
  for (const std::uint32_t i : nodes) {
    const S::Shader& s = *comp.nodes()->Get(i)->kind_as_Shader();
    const std::int64_t row = eval::baked_shader(*e.pkg, i);
    if (row < 0 || !build || hash_of(build->module_()).is_zero() || hash_of(s.source()).is_zero()) {
      diagnostics.add(ir::code("PACKAGE_INVALID"), "node " + std::to_string(i) + " is a shader that the package holds no build of");
      return std::nullopt;
    }
    ShaderPrep& p = out.shaders.emplace_back();
    p.node = i;
    ShaderCall& c = p.fixed;
    c.point = s.point();
    c.shader = std::uint32_t(row);
    c.program = shader_program_hash(hash_of(s.source()), text(s.type_name()), hash_of(build->module_()), text(build->compiler()));
    c.seed = shader_seed(hash_of(s.source()), text(s.type_name()));
    c.format = s.format(), c.width = s.width(), c.height = s.height();
    c.reach_unit = s.reach_unit();
    // check_shaders has held every field to its one giver.
    for (const S::ShaderField* f : *e.pkg->baked()->shaders()->Get(std::uint32_t(row))->fields()) {
      const std::string_view name = text(f->name());
      if (f->type() == S::ShaderFieldType::Sampler) {
        for (const S::ShaderSampler* t : *s.samplers())
          if (text(t->field()) == name) c.samplers.push_back({t->smooth(), t->wrap_u(), t->wrap_v()});
      } else if (!eval::holds_numbers(f->type())) {
        for (const S::ShaderTexture* t : *s.textures())
          if (text(t->field()) == name) {
            c.textures.push_back({t->image() ? hash_of(t->image()) : Hash{}, nullptr});
            p.made.push_back(t->image() ? -1 : std::int32_t(place(t->node())));
          }
      } else {
        const std::size_t first = p.values.size();
        p.values.resize(first + f->elements());
        for (const std::uint32_t n : e.nodes[i].children)
          if (const S::ShaderValue* v = comp.nodes()->Get(n)->kind_as_ShaderValue(); v && text(v->field()) == name)
            p.values[first + v->element()] = {n, f->type(), f->size(), f->range() != nullptr, f->range() ? f->range()->x() : 0, f->range() ? f->range()->y() : 0};
      }
    }
  }
  if (comp.effects())
    for (const std::uint32_t i : *comp.effects()) out.effects.push_back(place(i));
  return out;
}

std::vector<std::shared_ptr<const ShaderCall>> effects_at(const ShaderPlan& plan, const Scene& scene, bool& finite) {
  std::vector<std::shared_ptr<const ShaderCall>> made(plan.shaders.size()), out;
  const auto call = [&](auto&& self, std::uint32_t k) -> const std::shared_ptr<const ShaderCall>& {
    if (made[k]) return made[k];
    const ShaderPrep& p = plan.shaders[k];
    auto c = std::make_shared<ShaderCall>(p.fixed);
    for (const ShaderPrep::Value& v : p.values)
      for (std::uint32_t x = 0; x < v.size; ++x) {
        double given = scene.node(v.node)[S::PropertyId::ShaderElement][x];
        finite = finite && std::isfinite(given) && (v.type != S::ShaderFieldType::Float || std::isfinite(float(given)));
        if (v.held) given = std::clamp(given, v.low, v.high);
        c->values.push_back(std::isfinite(given) ? eval::field_bits(v.type, given) : 0);
      }
    for (std::size_t t = 0; t < p.made.size(); ++t)
      if (p.made[t] >= 0) c->textures[t].made = self(self, std::uint32_t(p.made[t]));
    if (c->point == S::ShaderPoint::FrameFilter) {
      c->reach = float(scene.node(p.node)[S::PropertyId::ShaderReach][0]);
      finite = finite && std::isfinite(c->reach);
      if (!(c->reach > 0)) c->reach = 0;  // one zero
    }
    seal(*c);
    return made[k] = std::move(c);
  };
  for (const std::uint32_t k : plan.effects)
    if (scene.node(plan.shaders[k].node)[S::PropertyId::Visible][0] != 0) out.push_back(call(call, k));
  return out;
}

}  // namespace palladion::scene::detail
