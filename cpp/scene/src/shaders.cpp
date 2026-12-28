#include "shaders.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <string_view>

#include "lease.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/point_order.h"
#include "palladion/ir/light.h"
#include "palladion/scene/hashes.h"
#include "palladion/scene/shaders.h"

namespace palladion::scene::detail {
namespace {

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

}  // namespace

std::optional<ShaderPlan> shader_plan(const EvalImpl& e, ir::Diagnostics& diagnostics) {
  ShaderPlan out;
  out.nodes = e.nodes;
  const S::Composition& comp = *e.pkg->composition();
  const std::vector<std::uint32_t> nodes = eval::shaders_in_use(comp);
  const S::ShaderBuild* build = e.pkg->baked() ? e.pkg->baked()->shader_build() : nullptr;
  const auto hash_of = [&](const S::ResourceRef* r) {  // zero for one that is not there
    return r && r->index() < e.container->resources.size() ? e.container->resources[r->index()].hash : Hash{};
  };
  const auto place = [&](std::uint32_t node) { return std::uint32_t(std::find(nodes.begin(), nodes.end(), node) - nodes.begin()); };
  std::map<std::uint32_t, std::shared_ptr<const FieldPrep>> fields;
  const auto field_of = [&](std::uint32_t node) {
    auto& at = fields[node];
    if (at) return at;
    const S::SampledField& f = *comp.nodes()->Get(node)->kind_as_SampledField();
    auto p = std::make_shared<FieldPrep>();
    p->node = node;
    p->rows = std::make_shared<const eval::RowTable>(f, eval::PackageResources{[&e](std::uint32_t r) { return e.container->resource(r); }, std::uint32_t(e.container->resources.size())});
    for (const auto part : {0, 1, 2})
      for (const S::FieldAxis* a : *f.axes()) p->axes.push_back(part == 0 ? a->count() : std::bit_cast<std::uint32_t>(float(part == 1 ? a->first() : a->step())));
    for (std::uint32_t a = 0; a < f.axes()->size(); ++a) p->past |= std::uint32_t(f.axes()->Get(a)->past()) << (kFieldPast + 2 * a);
    p->flow = f.flow();
    for (const S::Column* c : *f.columns()) {
      FieldPrep::Column& to = p->columns.emplace_back(FieldPrep::Column{c->kind(), c->width(), c->rate()});
      if (c->source() != S::ColumnSource::Made) continue;
      to.maker = std::int32_t(place(c->maker()));
      for (std::uint32_t k = 0; k < c->width(); ++k) to.least[k] = float(c->least()->Get(k)), to.greatest[k] = float(c->greatest()->Get(k));
    }
    const eval::GridTexture shape = *eval::GridTexture::of(f);  // check_shaders has held it to one
    p->copied = eval::GridCopies::of(shape).levels > 0;
    p->shape.count = shape.count, p->shape.across = shape.across;
    for (const auto& r : e.container->resources) p->resources.push_back(r.hash);
    return at = std::move(p);
  };
  std::map<std::uint32_t, std::uint32_t> lamps;  // the scene's lamps, counted from 1
  for (std::uint32_t i = 0; i < comp.nodes()->size(); ++i)
    if (const S::Light* l = comp.nodes()->Get(i)->kind_as_Light(); l && ir::is_lamp(l->kind())) lamps.emplace(i, std::uint32_t(lamps.size() + 1));
  // Only lines that ask for a made column need these tables. The binding order is the
  // compiled Params order, not the order in which the script happened to give its meshes.
  std::map<std::uint32_t, const S::Table*> made_tables;
  for (const auto node : nodes)
    if (comp.nodes()->Get(node)->kind_as_Shader()->point() == S::ShaderPoint::DataRow) {
      for (const auto* n : *comp.nodes())
        if (const auto* t = n->kind_as_Table(); t && t->columns())
          for (const auto* c : *t->columns())
            if (c->source() == S::ColumnSource::Made) made_tables.emplace(c->maker(), t);
      break;
    }
  std::map<Hash, bool> reordered;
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
    const std::uint32_t reads = e.pkg->baked()->shaders()->Get(std::uint32_t(row))->reads();
    c.shader = std::uint32_t(row), c.uses_base = (reads & eval::kUsesBase) != 0;
    c.reads_depth = c.point == S::ShaderPoint::Matter && (reads & eval::kReadsDepth) != 0;
    c.without_place = c.point == S::ShaderPoint::AlongRay && (reads & eval::kWithoutPlace) != 0;
    c.program = shader_program_hash(hash_of(s.source()), text(s.type_name()), hash_of(build->module_()), text(build->compiler()), eval::key_of(s.formula_key()));
    c.seed = shader_seed(text(s.type_name()));
    c.format = s.format(), c.width = s.width(), c.height = s.height();
    c.reach_unit = s.reach_unit();
    for (const std::uint32_t l : eval::lamps_of(comp, i)) c.lamps.push_back(lamps.at(l)), out.lamps.emplace(l, lamps.at(l));
    // check_shaders has held every field to its one giver.
    const auto* fields = e.pkg->baked()->shaders()->Get(std::uint32_t(row))->fields();  // null for a Params of nothing
    if (s.point() == S::ShaderPoint::DataRow) {
      auto m = std::make_shared<Making>();
      m->name = "DataRow " + s.type_name()->str();
      m->frame = s.frame();
      const auto* outputs = e.pkg->baked()->shaders()->Get(std::uint32_t(row))->outputs();
      m->columns.resize(outputs ? outputs->size() : 0);
      for (const auto* column : *made_tables.at(i)->columns()) {
        if (column->source() != S::ColumnSource::Made) continue;
        auto& target = m->columns.at(column->output());
        target.width = column->width();
        for (std::uint32_t n = 0; n < target.width; ++n)
          target.least[n] = float(column->least()->Get(n)), target.greatest[n] = float(column->greatest()->Get(n));
      }
      for (std::uint32_t k = 0; fields && k < fields->size(); ++k) {
        const auto& f = *fields->Get(k);
        if (f.type() == S::ShaderFieldType::Eye) m->eye = true;
        if (f.type() != S::ShaderFieldType::Points) continue;
        for (const auto* link : *s.points()) {
          if (text(f.name()) != text(link->field())) continue;
          const auto& n = *comp.nodes()->Get(link->surface());
          const auto& surface = *n.kind_as_Surface();
          const auto* sampled = surface.source_as_SampledMesh();
          const auto* mesh = sampled ? sampled->mesh() : surface.source_as_SkinnedMesh()->mesh();
          const auto hash = hash_of(mesh);
          const std::string who = m->name + " takes Points " + f.name()->str() + " from " +
                                  (n.key() ? n.key()->str() : "node " + std::to_string(link->surface()));
          const auto bytes = e.container->resource(mesh->index());
          const auto& face = *flatbuffers::GetRoot<S::ShapeMesh>(bytes.data());
          c.point_counts.push_back(face.points());
          if (!reordered.contains(hash)) {
            try {
              reordered[hash] = !eval::point_order(face).empty();
            } catch (const std::invalid_argument& error) {
              diagnostics.add(ir::code("SHADER_FIELD"), who + ": " + error.what());
              return std::nullopt;
            }
          }
          m->sources.push_back({link->surface(), hash, reordered.at(hash), who});
        }
      }
      p.making = std::move(m);
    }
    for (std::uint32_t k = 0; fields && k < fields->size(); ++k) {
      const S::ShaderField* f = fields->Get(k);
      if (f->type() == S::ShaderFieldType::Points || f->type() == S::ShaderFieldType::Eye) continue;
      const std::string_view name = text(f->name());
      if (f->type() == S::ShaderFieldType::Sampler) {
        for (const S::ShaderSampler* t : *s.samplers())
          if (text(t->field()) == name) c.samplers.push_back({t->smooth(), t->wrap_u(), t->wrap_v()});
      } else if (!eval::holds_numbers(f->type())) {
        for (const S::ShaderTexture* t : *s.textures())
          if (text(t->field()) == name && eval::grid_axes(f->type())) {
            p.grids.push_back({field_of(t->node()), t->column(), std::uint32_t(c.textures.size())});
            c.textures.resize(c.textures.size() + kFieldTextures);
            p.made.resize(c.textures.size(), -1);
          } else if (text(t->field()) == name && t->column() != 0xFFFFFFFFu) {  // a table: the one sample there is of it
            c.textures.push_back({{}, nullptr, field_of(t->node())->sample(t->column(), 0)});
            p.made.push_back(-1);
          } else if (text(t->field()) == name) {
            const bool footage = !t->image() && e.nodes[t->node()].footage;
            if (footage) p.footage.push_back({std::uint32_t(c.textures.size()), t->node()});
            c.textures.push_back({t->image() ? hash_of(t->image()) : Hash{}, nullptr, nullptr, nullptr, nullptr, !f->color() || c.point == S::ShaderPoint::Paint});  // a paint works on colours as they are encoded
            p.made.push_back(t->image() || footage ? -1 : std::int32_t(place(t->node())));
          }
      } else {
        const std::size_t first = p.values.size();
        p.values.resize(first + f->elements());
        if (name == eval::kInsideWayField || name == eval::kInsideLightField) {
          p.values[first] = {i, f->type(), f->size(), false, false, 0, 0, name == eval::kInsideWayField ? ShaderPrep::Value::Way : ShaderPrep::Value::Light};
          continue;
        }
        if (name == eval::kInsideRestField) {
          for (std::uint8_t r = 0; r < f->elements(); ++r) p.values[first + r] = {i, f->type(), f->size(), false, false, 0, 0, ShaderPrep::Value::Rest, r};
          continue;
        }
        for (const std::uint32_t n : e.nodes[i].children)
          if (const S::ShaderValue* v = comp.nodes()->Get(n)->kind_as_ShaderValue(); v && text(v->field()) == name)
            for (std::uint32_t k = 0, rows = eval::is_whole_array(*f, v->size()) ? v->size() : 1; k < rows; ++k)
              p.values[first + v->element() + k] = {n, f->type(), f->size(), f->range() != nullptr, name.ends_with(eval::kGivenField), f->range() ? f->range()->x() : 0, f->range() ? f->range()->y() : 0, ShaderPrep::Value::Scene, std::uint8_t(k)};
      }
    }
  }
  for (std::uint32_t i = 0; i < e.nodes.size(); ++i)
    for (const eval::KernelInfo::Field& f : e.nodes[i].kernel.fields) out.surfaces[i].push_back({field_of(f.node), f.column});
  if (comp.effects())
    for (const std::uint32_t i : *comp.effects()) out.effects.push_back(place(i));
  return out;
}

std::int64_t ShaderPlan::place(std::uint32_t node) const {
  const auto at = std::ranges::find(shaders, node, &ShaderPrep::node);
  return at == shaders.end() ? -1 : at - shaders.begin();
}

std::array<std::uint32_t, 2> ShaderPlan::light_words(std::uint32_t node) const {
  std::uint32_t at = 0;
  for (const ShaderPrep::Value& v : shaders[std::size_t(place(node))].values) {
    if (v.whose == ShaderPrep::Value::Light) return {at, v.size};
    at += v.size;
  }
  return {at, 0};
}

std::shared_ptr<const FieldSample> FieldPrep::sample(std::uint32_t column, std::uint32_t k) const {
  if (!rows->sampled(column)) k = 0;
  {
    const std::lock_guard hold(kept->lock);
    if (const auto at = kept->samples.find({column, k}); at != kept->samples.end()) return at->second;
  }
  auto s = std::make_shared<FieldSample>(shape);
  const eval::RowTable::Part part = rows->part(column, k);
  s->resource = resources[part.resource], s->first = part.first;
  s->bits = part.width == eval::RowTable::Width::Half ? 16 : part.width == eval::RowTable::Width::Single ? 32 : 64;
  s->width = columns[column].width;
  s->hash = field_sample_hash(*s, part.hash);
  const std::lock_guard hold(kept->lock);
  return kept->samples.emplace(std::pair(column, k), std::move(s)).first->second;
}

namespace {

std::uint32_t encoded(const ShaderPrep::Value& v, double given, bool& finite) {
  if (v.bare) return eval::bare_bits(given);  // the formula may not come to it at this instant: what the shader makes of it is the trial's to tell
  finite = finite && std::isfinite(given) && (v.type != S::ShaderFieldType::Float || std::isfinite(float(given)));
  if (v.held) given = std::isnan(given) ? v.low : std::clamp(given, v.low, v.high);  // the checker counted loops by it
  return std::isfinite(given) ? eval::field_bits(v.type, given) : 0;
}

/// The calls of one instant, each made once.
struct Calls {
  const ShaderPlan& plan;
  const PropertyAt& value;
  const ViewAt& view;
  const Stated stated = {};
  Shading* shading = nullptr;
  std::vector<std::shared_ptr<const ShaderCall>> made = std::vector<std::shared_ptr<const ShaderCall>>(plan.shaders.size());

  const std::shared_ptr<const ShaderCall>& operator()(std::uint32_t k) {
    if (made[k]) return made[k];
    const ShaderPrep& p = plan.shaders[k];
    auto c = std::make_shared<ShaderCall>(p.fixed);
    const bool later = shading && shading->prep == &p;
    bool finite = true;
    for (const ShaderPrep::Value& v : p.values)
      for (std::uint32_t x = 0; x < v.size; ++x) {
        if (later && v.whose == ShaderPrep::Value::Scene) {
          c->values.push_back(0);  // taken at the hit, not the opening
          continue;
        }
        const double given = v.whose == ShaderPrep::Value::Way ? stated.way[x] : v.whose == ShaderPrep::Value::Light ? stated.light[x] : v.whose == ShaderPrep::Value::Rest ? stated.rest[4 * v.row + x] : value(v.node, S::PropertyId::ShaderElement, v.row + x);
        c->values.push_back(encoded(v, given, finite));
      }
    for (std::size_t t = 0; t < p.made.size(); ++t)
      if (p.made[t] >= 0) c->textures[t].made = (*this)(std::uint32_t(p.made[t])), finite = finite && c->textures[t].made->finite;
    for (const ShaderPrep::Grid& g : p.grids) finite = grid(*c, g) && finite;
    for (const auto& [t, node] : p.footage) {
      if (plan.nodes[node].footage->view) {
        if (view) c->textures[t].view = view(node);
        c->textures[t].image = c->textures[t].view ? c->textures[t].view->frame->digest : eval::view_name(node, value(node, S::PropertyId::SampleTime, 0));
        continue;
      }
      const ir::FootageClip& clip = plan.nodes[node].footage->clip;
      c->textures[t].image = clip.picture(clip.frame_at(value(node, S::PropertyId::SampleTime, 0)));
    }
    if (c->point == S::ShaderPoint::FrameFilter) {
      c->reach = float(value(p.node, S::PropertyId::ShaderReach, 0));
      finite = finite && std::isfinite(c->reach);
      if (!(c->reach > 0)) c->reach = 0;  // one zero
    }
    c->finite = finite;
    if (later) shading->call = c;
    else seal(*c);
    return made[k] = std::move(c);
  }

  std::shared_ptr<const MadeField> made_field(const FieldPrep::Column& column) {
    auto out = std::make_shared<MadeField>();
    out->maker = (*this)(std::uint32_t(column.maker));
    out->kind = column.kind, out->least = column.least, out->greatest = column.greatest;
    out->hash = made_field_hash(*out);
    return out;
  }

  /// The words and the textures of numbers on a grid at the instant; false where the field's moment is no finite number.
  bool grid(ShaderCall& c, const ShaderPrep::Grid& g) {
    const FieldPrep& f = *g.field;
    const FieldPrep::Column& column = f.columns[g.column];
    const double seconds = value(f.node, S::PropertyId::SampleTime, 0);
    const eval::RowTable::Moment m = f.rows->after(seconds);
    std::uint32_t form = f.past;
    if (column.kind == S::ColumnKind::Whole) form |= kFieldNearest;
    if (column.kind == S::ColumnKind::Light && column.width == 4) form |= kFieldLight;
    if (column.kind == S::ColumnKind::Color) form |= kFieldEncoded;
    const auto word = [](double v) { return std::bit_cast<std::uint32_t>(float(v)); };
    const auto put = [&](double share, double apart) {
      c.values.insert(c.values.end(), f.axes.begin(), f.axes.end());
      for (const std::uint32_t w : {form, word(share), word(apart), f.shape.across}) c.values.push_back(w);
    };
    if (column.maker >= 0) {
      const auto made = made_field(column);
      if (f.copied) form |= kFieldCopied;
      put(0, 0);
      const bool finite = made->maker->finite;
      for (std::uint32_t k = 0; k < kFieldTextures; ++k) c.textures[g.first + k].field = made;
      return finite;
    }
    const auto now = f.sample(g.column, m.k);
    std::array<std::shared_ptr<const FieldSample>, kFieldTextures> all{now, now, now, now};
    if (f.rows->sampled(g.column) && m.share > 0 && column.kind != S::ColumnKind::Whole) {
      const auto next = f.sample(g.column, m.k + 1);
      const std::uint32_t beside = f.flow != 0xFFFFFFFFu ? f.flow : column.rate;
      if (beside != 0xFFFFFFFFu) {
        const auto from = f.sample(beside, m.k), to = f.sample(beside, m.k + 1);
        // What neither moves nor changes is one still field, whatever the share.
        const bool rest = f.rows->zero(beside, m.k) && f.rows->zero(beside, m.k + 1);
        if (!rest || next->hash != now->hash) form |= beside != f.flow ? kFieldCubic : rest ? kFieldMixed : kFieldFollowed;
        if ((form & 3) >= kFieldCubic) all[2] = from, all[3] = to;
      } else if (next->hash != now->hash) {
        form |= kFieldMixed;
      }
      if (form & 3) all[1] = next;
    }
    put(form & 3 ? m.share : 0, (form & 3) >= kFieldCubic ? f.rows->seconds() : 0);
    for (std::uint32_t k = 0; k < kFieldTextures; ++k) c.textures[g.first + k].sample = all[k];
    return std::isfinite(seconds);
  }
};

}  // namespace

std::vector<std::shared_ptr<const ShaderCall>> effects_at(const ShaderPlan& plan, const PropertyAt& value, bool& finite, const ViewAt& view) {
  std::vector<std::shared_ptr<const ShaderCall>> out;
  Calls call{plan, value, view};
  for (const std::uint32_t k : plan.effects)
    if (value(plan.shaders[k].node, S::PropertyId::Visible, 0) != 0) out.push_back(call(k)), finite = finite && out.back()->finite;
  return out;
}

void Shading::take(std::size_t moment, const PropertyAt& value) {
  auto& first = call->values;
  auto& later = call->later;
  if (!moment) later.clear();  // the writer can revisit the steps
  else if (!later.empty()) later.push_back(first);
  std::size_t word = 0;
  for (const ShaderPrep::Value& v : prep->values)
    for (std::uint32_t x = 0; x < v.size; ++x, ++word) {
      if (v.whose != ShaderPrep::Value::Scene) continue;
      const auto bits = encoded(v, value(v.node, S::PropertyId::ShaderElement, v.row + x), call->finite);
      if (!moment) first[word] = bits;
      else {
        if (later.empty() && first[word] != bits) later.resize(moment, first);
        if (!later.empty()) later.back()[word] = bits;
      }
    }
}

std::shared_ptr<const ShaderCall> material_at(const ShaderPlan& plan, std::uint32_t node, const PropertyAt& value, const ViewAt& view, const Stated& stated, Shading* shading) {
  return Calls{plan, value, view, stated, shading}(std::uint32_t(plan.place(node)));
}

void surface_fields_at(const ShaderPlan& plan, std::uint32_t node, const eval::KernelInfo& kernel, std::span<const double> tables, const PropertyAt& value,
                       std::vector<FrameTexture>& out, const ViewAt& view) {
  Calls call{plan, value, view};
  const std::vector<KernelField>& reads = plan.surfaces.at(node);
  for (std::size_t k = 0; k < reads.size(); ++k) {
    const eval::KernelInfo::Field& f = kernel.fields[k];
    const FieldPrep& p = *reads[k].field;
    const FieldPrep::Column& column = p.columns[f.column];
    if (column.maker >= 0) {
      out.push_back({.field = call.made_field(column)});
      continue;
    }
    const eval::RowTable::Moment m = f.moment == eval::kNone ? eval::RowTable::Moment{} : p.rows->after(tables[f.moment]);
    // At a sample's own moment its share is 0, and what the kernel mixes in with it is that sample again.
    const std::uint32_t next = m.share > 0 ? m.k + 1 : m.k, beside = p.flow != eval::kNone ? p.flow : column.rate;
    const std::array<std::pair<std::uint32_t, std::uint32_t>, kFieldTextures> all{{{f.column, m.k}, {f.column, next}, {beside, m.k}, {beside, next}}};
    for (std::uint32_t t = 0; t < f.textures; ++t) out.push_back({.sample = p.sample(all[t].first, all[t].second)});
  }
}

}  // namespace palladion::scene::detail

namespace palladion::scene {

namespace S = schema;

namespace {

using detail::ShaderPlan;
using detail::ShaderPrep;

/// The numbers that a scene's shaders are called with at an instant, and nothing else of the scene.
class ShaderValues {
 public:
  ShaderValues(const eval::SceneEvaluator::Impl& e, const ShaderPlan& plan) : e_(e) {
    using P = S::PropertyId;
    std::set<std::pair<std::uint32_t, P>> read;  // what a call is made of (Calls)
    for (const ShaderPrep& p : plan.shaders) {
      read.insert({p.node, P::Visible}), read.insert({p.node, P::ShaderReach});
      for (const ShaderPrep::Value& v : p.values) read.insert({v.node, P::ShaderElement});
      for (const ShaderPrep::Grid& g : p.grids) read.insert({g.field->node, P::SampleTime});
      for (const auto& f : p.footage) read.insert({f.second, P::SampleTime});
    }
    const auto gives = [&](const eval::EvalStep& s) { return s.kind == eval::EvalStep::Kind::Property && read.contains({s.node, s.property}); };
    if (!e.clip_graph) {
      for (std::uint32_t s = 0; s < e.order.size(); ++s)
        if (gives(e.order[s])) steps_.push_back(s);
      return;
    }
    const eval::ReadGraph& graph = e.clip_graph->steps();
    std::vector<std::uint32_t> stack;
    std::vector<bool> had(graph.order.size());
    for (std::uint32_t s = 0; s < graph.order.size(); ++s)
      if (gives(graph.order[s])) stack.push_back(s);
    while (!stack.empty()) {
      const std::uint32_t s = stack.back();
      stack.pop_back();
      if (had[s]) continue;
      had[s] = true;
      if (e.order_of[s] >= 0) steps_.push_back(std::uint32_t(e.order_of[s]));
      stack.insert(stack.end(), graph.waits[s].begin(), graph.waits[s].end());
    }
    std::ranges::sort(steps_);
  }

  /// `take` with the numbers at `time`.
  void at(std::int64_t time, const std::function<void(const detail::PropertyAt&)>& take) const {
    eval::Lease lease(e_, time, {}, 0);
    {
      const eval::StepScene view(lease.scene());
      for (const std::uint32_t s : steps_) lease.touch(e_.order[s].node), e_.run_step(view, s, time, {});
    }
    take([&](std::uint32_t node, S::PropertyId id, std::uint32_t x) { return lease.scene().nodes[node][id][x]; });
  }

  /// The frames of the first `last` + 1 worth asking about: the ends of the scene and some between, and each clip that a
  /// number follows as it begins and ends, just before, and at seven places inside. No more than `most` of them.
  std::vector<std::int64_t> frames(std::int64_t last, std::size_t most) const {
    std::set<std::int64_t> all;
    const auto add = [&](std::int64_t frame) { all.insert(std::clamp<std::int64_t>(frame, 0, last)); };
    constexpr std::int64_t kEven = 32;
    for (std::int64_t k = 0; k <= kEven; ++k) add(last * k / kEven);
    std::set<std::pair<std::uint32_t, std::int32_t>> tracks;  // each with the domain in whose time its clips are (eval/own_time.h)
    for (const std::uint32_t s : steps_)
      if (const eval::EvalStep& step = e_.order[s]; step.kind == eval::EvalStep::Kind::Property)
        tracks.insert({e_.domains.empty() ? 0 : e_.domain_of[step.node], e_.nodes[step.node].track[std::size_t(step.property)]});
    std::map<std::uint32_t, std::set<std::int64_t>> instants;
    for (const auto& [domain, t] : tracks) {
      if (t < 0) continue;
      auto& of = instants[domain];
      const auto& [ends, moving, stepping] = e_.static_plan.tracks[std::size_t(t)];
      of.insert(ends.begin(), ends.end());
      for (const auto* spans : {&moving, &stepping})
        for (const auto& [from, to] : *spans)
          for (int k = 1; k < 8; ++k) of.insert(from + (to - from) / 8 * k);
      for (const std::int64_t b : ends)
        if (!domain) add(e_.grid.frame_at(b) - 1);
    }
    for (const auto& [domain, of] : instants)
      if (domain) passed(domain, of, last, add);
      else
        for (const std::int64_t t : of) add(e_.grid.frame_at(t));
    std::vector<std::int64_t> out(all.begin(), all.end());
    if (out.size() <= most) return out;
    std::vector<std::int64_t> some;
    for (std::size_t k = 0; k < most; ++k) some.push_back(out[k * (out.size() - 1) / (most - 1)]);
    return some;
  }

 private:
  /// The frames in which a domain's time comes to or past each of `instants` of it, forwards or back, and those just before: of
  /// a layer that is late, runs at a pace of its own or goes round.
  void passed(std::uint32_t domain, const std::set<std::int64_t>& instants, std::int64_t last, const std::function<void(std::int64_t)>& add) const {
    std::map<std::int64_t, std::int64_t> had;
    const auto time = [&](std::int64_t frame) {
      const auto [at, fresh] = had.try_emplace(frame);
      if (fresh) {
        eval::Lease lease(e_, e_.grid.frame_start(frame), {}, 0);
        at->second = e_.domain(lease.scene(), domain).time;
      }
      return at->second;
    };
    constexpr std::int64_t kLooks = 256;
    constexpr std::size_t kMost = 4096;
    for (std::int64_t k = 0; k < kLooks; ++k) {
      const std::int64_t a = last * k / kLooks, b = last * (k + 1) / kLooks;
      if (a == b) continue;
      const auto [low, high] = std::minmax({time(a), time(b)});
      for (auto t = instants.upper_bound(low); t != instants.end() && *t <= high && had.size() < kMost; ++t) {
        std::int64_t before = a, after = b;
        while (after - before > 1) {
          const std::int64_t middle = before + (after - before) / 2;
          ((time(middle) >= *t) == (time(a) >= *t) ? before : after) = middle;
        }
        add(before), add(after);
      }
    }
  }

  const eval::SceneEvaluator::Impl& e_;
  std::vector<std::uint32_t> steps_;
};

/// A shader that nothing else in the scene reads, and every different call of it that was met.
struct Root {
  struct Met {
    std::int64_t frame;
    std::shared_ptr<const ShaderCall> call;
    std::vector<MetCall::From> from;
  };
  std::vector<Met> met;
  std::map<Hash, std::size_t> had;  // in `met`
};

void numbers_of(const ShaderPlan& plan, std::uint32_t k, const ShaderCall& c, std::vector<float>& out) {
  std::size_t at = 0;
  for (const ShaderPrep::Value& v : plan.shaders[k].values)
    for (std::uint32_t x = 0; x < v.size; ++x, ++at) {
      const std::uint32_t w = c.values[at];
      const float is = v.type == schema::ShaderFieldType::Float ? std::bit_cast<float>(w) : v.type == schema::ShaderFieldType::Int ? float(std::int32_t(w)) : float(w);
      out.push_back(std::isfinite(is) ? is : 0);
      if (v.bare) out.push_back(std::isnan(is) ? 2.f : std::isinf(is) ? std::copysign(1.f, is) : 0.f);  // which moments are odd ones
    }
  out.push_back(c.reach);
  for (std::size_t t = 0; t < plan.shaders[k].made.size(); ++t)
    if (plan.shaders[k].made[t] >= 0) numbers_of(plan, std::uint32_t(plan.shaders[k].made[t]), *c.textures[t].made, out);
}

/// Up to `most` of a root's calls, each the one least like those before it: the first is the first met, and any number of
/// them from there is spread over what the scene does with the shader. Two are as far apart as the number that differs most
/// between them, as a part of all it goes through; and a little apart by their time, which tells those that differ in what
/// is no number here.
std::vector<Root::Met> spread(const ShaderPlan& plan, std::uint32_t k, const Root& root, std::size_t most) {
  const std::size_t n = root.met.size();
  std::vector<Root::Met> out;
  if (n <= 1 || most <= 1) {
    if (n) out.push_back(root.met[0]);
    return out;
  }
  std::vector<std::vector<float>> all(n);
  for (std::size_t i = 0; i < n; ++i) numbers_of(plan, k, *root.met[i].call, all[i]);
  constexpr std::size_t kMostNumbers = 256;  // of those that move: of a long table of them, some
  std::vector<std::array<float, 2>> moves;   // the least of each and its whole way
  std::vector<std::size_t> which;
  for (std::size_t x = 0; x < all[0].size(); ++x) {
    float low = all[0][x], high = low;
    for (const auto& v : all) low = std::min(low, v[x]), high = std::max(high, v[x]);
    if (high > low) which.push_back(x), moves.push_back({low, high - low});
  }
  const std::size_t step = which.size() / kMostNumbers + 1;
  const double life = double(std::max<std::int64_t>(root.met[n - 1].frame - root.met[0].frame, 1));
  const auto apart = [&](std::size_t a, std::size_t b) {
    double d = 0.1 * std::fabs(double(root.met[a].frame - root.met[b].frame)) / life;
    for (std::size_t w = 0; w < which.size(); w += step) d = std::max(d, std::fabs(double(all[a][which[w]] - all[b][which[w]])) / double(moves[w][1]));
    return d;
  };
  std::vector<double> near(n, std::numeric_limits<double>::infinity());
  for (std::size_t next = 0; out.size() < most;) {
    out.push_back(root.met[next]);
    near[next] = -1;
    for (std::size_t i = 0; i < n; ++i)
      if (near[i] >= 0) near[i] = std::min(near[i], apart(next, i));
    next = std::size_t(std::ranges::max_element(near) - near.begin());
    if (near[next] < 0) break;
  }
  return out;
}

/// The numbers that the copies of a surface give its shader by their rows (Copied::params), as some of the rows have them.
class RowValues {
 public:
  RowValues(const eval::SceneEvaluator::Impl& e, const ShaderPlan& plan) : e_(e), plan_(plan) {
    for (const eval::NodePrep& p : e.nodes) {
      if (!p.row_numbers) continue;
      const std::uint32_t shader = std::uint32_t(p.shader), user = std::uint32_t(&p - e.nodes.data());
      Worn w{user, std::uint32_t(p.copied), p.child, {}};
      for (const std::uint32_t v : p.row_numbers->of)
        plan.each_word(shader, v, [&](std::uint32_t word, std::uint32_t x, const ShaderPrep::Value& to) { w.values.push_back({to, word, x, e.rows->own(v, S::PropertyId::ShaderElement)}); });
      const auto time = [&](std::uint32_t node) { return e.domains.empty() ? 0 : e.domain_of[node]; };
      auto& all = worn_[shader];
      if (std::ranges::none_of(all, [&](const Worn& o) { return o.copies == w.copies && o.child == w.child && time(o.user) == time(user); })) all.push_back(std::move(w));
    }
    std::erase_if(worn_, [](const auto& w) { return w.second.empty(); });
  }
  bool of(std::uint32_t shader) const { return worn_.contains(shader); }

  /// `take` with what `call` of the shader is for the first and the last of the rows that show it in `scene`,
  /// and for some between, others for each `turn`.
  void at(std::uint32_t shader, const ShaderCall& call, const eval::EvaluatedScene& scene, std::uint32_t turn, const std::function<void(std::shared_ptr<const ShaderCall>, std::uint32_t copies, std::uint32_t child)>& take) const {
    constexpr std::uint32_t kRows = 8, kLooks = 64;
    for (const Worn& w : worn_.at(shader)) {
      const S::Copies& c = *e_.pkg->composition()->nodes()->Get(w.copies)->kind_as_Copies();
      const std::uint32_t rows = e_.rows->table(c.table())->rows();
      const auto at = [&](std::uint32_t node, const std::shared_ptr<const std::vector<double>>& along) {
        const auto [time, reads] = e_.taken_by(node, scene);
        return eval::rows_at(time, reads, along);
      };
      // Which row shows the thing is said at the time of its Copies, and what its shader is told at its own.
      const auto& paints = scene.nodes[w.user].paints;
      const eval::RowTables::Instant now = at(w.copies, scene.nodes[w.copies].along), its = at(w.user, paints ? paints->along : nullptr);
      const auto number = [&](std::uint32_t column, std::uint32_t row, std::span<double> out) { return e_.rows->value(c.table(), column, row, now, out); };
      std::set<std::uint32_t> had;
      const auto tried = [&](std::uint32_t row) {
        double one = 0;
        std::array<double, 4> v{};
        if (!had.insert(row).second || (c.shown() != eval::kNone && !(number(c.shown(), row, {&one, 1}) && one != 0))) return false;
        if (c.which() != eval::kNone ? !(number(c.which(), row, {&one, 1}) && std::floor(one + 0.5) == w.child) : w.child != 0) return false;
        auto o = std::make_shared<ShaderCall>(call);
        for (const auto& [to, word, x, column] : w.values) {
          if (!e_.rows->value(c.table(), column, row, its, std::span(v).first(e_.rows->width(c.table(), column)))) return false;
          if (!to.bare && !std::isfinite(v[x])) return false;  // as a row does that has no such number
          o->values[word] = to.bare ? eval::bare_bits(v[x]) : eval::field_bits(to.type, to.held ? std::clamp(v[x], to.low, to.high) : v[x]);
        }
        seal(*o);
        take(std::move(o), w.copies, w.child);
        return true;
      };
      if (!rows) continue;
      std::uint32_t met = tried(0);
      met += tried(rows - 1);
      for (std::uint32_t k = 0; k < kLooks && met < kRows && had.size() < rows; ++k) {
        const double part = 0.6180339887498949 * (double(turn) * kLooks + k + 1);
        met += tried(std::min(rows - 1, std::uint32_t((part - std::floor(part)) * rows)));
      }
    }
  }

 private:
  struct Worn {
    std::uint32_t user, copies, child;
    struct Value {
      ShaderPrep::Value to;
      std::uint32_t word, component, column;
    };
    std::vector<Value> values;
  };
  const eval::SceneEvaluator::Impl& e_;
  const ShaderPlan& plan_;
  std::map<std::uint32_t, std::vector<Worn>> worn_;  // by the Shader node
};

}  // namespace

std::optional<std::vector<MetCall>> shader_calls(const eval::SceneEvaluator& scene, ir::Diagnostics& diagnostics) {
  std::vector<MetCall> out;
  const eval::SceneEvaluator::Impl& e = eval::impl_of(scene);
  const auto plan = detail::shader_plan(e, diagnostics);
  if (!plan) return std::nullopt;
  std::set<std::uint32_t> materials;  // the Shader nodes of surfaces, and those that paths paint with
  const S::Composition& comp = *e.pkg->composition();
  for (std::uint32_t i = 0; i < comp.nodes()->size(); ++i)
    for (const std::uint32_t s : eval::shaders_worn(comp, i)) materials.insert(s);
  std::set<std::uint32_t> makers;  // of the fields that surfaces' formulas read, by their places in the plan
  for (const auto& [node, reads] : plan->surfaces)
    for (const detail::KernelField& f : reads)
      if (const std::int32_t maker = f.field->columns[f.column].maker; maker >= 0) makers.insert(std::uint32_t(maker));
  for (std::uint32_t k = 0; k < plan->shaders.size(); ++k)
    if (plan->shaders[k].making) makers.insert(k);
  if (plan->effects.empty() && materials.empty() && makers.empty()) return out;
  std::map<std::uint32_t, Root> roots;  // by their place in the plan
  // What a Matter's node is asked for: the skins that are carved out of it, and what lies inside of the bodies that name it or whose
  // cut faces go on in it (render/cuts); of a call that a row makes those of the row's child of its Copies.
  using Bodies = std::vector<MetCall::Body>;
  std::map<std::array<std::uint32_t, 3>, std::shared_ptr<const Bodies>> asked;
  const auto bodies = [&](const ShaderCall& c, std::uint32_t node, std::uint32_t copies, std::uint32_t child) -> const std::shared_ptr<const Bodies>& {
    auto& at = asked[{node, copies, child}];
    if (at) return at;
    auto all = std::make_shared<Bodies>();
    for (std::uint32_t i = 0; c.point == S::ShaderPoint::Matter && i < e.nodes.size(); ++i) {
      const eval::NodePrep& p = e.nodes[i];
      if (copies != eval::kNone && (p.copied != std::int32_t(copies) || p.child != child)) continue;
      const bool skin = p.shader == std::int32_t(node);
      if (skin) all->push_back({i, false});
      const bool coloured = p.base.states(std::size_t(S::PropertyId::CutColor)) || p.track[std::size_t(S::PropertyId::CutColor)] >= 0 || p.inside_values[0] != eval::kNone;
      if (p.matter == std::int32_t(node) || (skin && p.matter < 0 && p.body && !p.cut_by.empty() && (!coloured || c.uses_base))) all->push_back({i, true});
    }
    return at = std::move(all);
  };
  const auto meet = [&](std::int64_t frame, std::uint32_t k, const std::shared_ptr<const ShaderCall>& c, std::uint32_t copies = eval::kNone, std::uint32_t child = 0) {
    Root& r = roots[k];
    const auto [at, fresh] = r.had.try_emplace(c->hash, r.met.size());
    if (fresh) r.met.push_back({frame, c, {}});
    auto& from = r.met[at->second].from;
    const auto& of = bodies(*c, plan->shaders[k].node, copies, child);
    auto to = std::ranges::find(from, of, &MetCall::From::bodies);
    if (to == from.end()) to = from.insert(to, {of, {}});
    if (to->frames.empty() || to->frames.back() != frame) to->frames.push_back(frame);
  };
  const ShaderValues values(e, *plan);
  const RowValues by_row(e, *plan);
  constexpr std::size_t kMostFrames = 512, kMostWhole = 64;  // of the whole scene, whose reads the rows' formulas take
  const auto frames = values.frames(std::max<std::int64_t>(scene.duration() - 1, 0), kMostFrames);
  for (std::size_t n = 0; n < frames.size(); ++n) {
    const std::int64_t frame = frames[n];
    bool here = true;
    std::vector<std::pair<std::uint32_t, std::shared_ptr<const ShaderCall>>> of_rows;
    values.at(scene.step_times(frame, {})[0], [&](const detail::PropertyAt& value) {
      const auto call = [&](std::uint32_t k) {
        const auto c = detail::material_at(*plan, plan->shaders[k].node, value);
        here = here && c->finite;
        if (by_row.of(plan->shaders[k].node)) of_rows.push_back({k, c});  // which holds 0 for what a row gives
        else meet(frame, k, c);
      };
      for (const std::uint32_t k : plan->effects)
        if (value(plan->shaders[k].node, S::PropertyId::Visible, 0) != 0) call(k);
      for (const std::uint32_t node : materials) call(std::uint32_t(plan->place(node)));  // shown then or not
      for (const std::uint32_t k : makers) call(k);
    });
    if (!here) {
      diagnostics.add(ir::code("SHADER_FIELD"), "frame " + std::to_string(frame) + " gives a shader's field or its reach a value that is no finite number");
      return std::nullopt;
    }
    if (of_rows.empty() || (n + 1 < frames.size() && n % (frames.size() / kMostWhole + 1))) continue;
    const eval::EvaluatedScene whole = scene.evaluate(scene.step_times(frame, {})[0]);
    for (const auto& [k, c] : of_rows) by_row.at(plan->shaders[k].node, *c, whole, std::uint32_t(n), [&](const auto& o, std::uint32_t copies, std::uint32_t child) { meet(frame, k, o, copies, child); });
  }
  std::map<std::uint32_t, std::size_t> sharing;  // how many are calls of one code
  for (const auto& [k, _] : roots) ++sharing[plan->shaders[k].fixed.shader];
  std::vector<std::pair<std::uint32_t, std::vector<Root::Met>>> each;  // by their place in the plan
  for (const auto& [k, r] : roots) each.emplace_back(k, spread(*plan, k, r, std::max<std::size_t>(kMostMoments / sharing[plan->shaders[k].fixed.shader], 3)));
  std::map<Hash, std::size_t> had;  // in `out`
  const auto keep = [&](auto&& self, const std::shared_ptr<const ShaderCall>& c) -> MetCall& {
    if (const auto at = had.find(c->hash); at != had.end()) return out[at->second];
    for (const ShaderCall::Texture& t : c->textures)
      if (t.maker()) self(self, t.made ? t.made : t.field->maker);
    had.emplace(c->hash, out.size());
    return out.emplace_back(c);
  };
  for (std::size_t n = 0; n < kMostMoments; ++n)  // the first of each, then the second
    for (const auto& [k, calls] : each)
      if (n < calls.size()) {
        MetCall& met = keep(keep, calls[n].call);
        met.from.insert(met.from.end(), calls[n].from.begin(), calls[n].from.end());
        const std::uint32_t node = plan->shaders[k].node;
        if (const auto to = std::ranges::lower_bound(met.rows, node); plan->shaders[k].making && (to == met.rows.end() || *to != node)) met.rows.insert(to, node);
      }
  return out;
}

struct MaterialCalls::Held {
  const eval::SceneEvaluator::Impl& scene;
  ShaderPlan plan;
};
MaterialCalls::MaterialCalls(std::unique_ptr<Held> held) : held_(std::move(held)) {}
MaterialCalls::~MaterialCalls() = default;

std::unique_ptr<MaterialCalls> MaterialCalls::of(const eval::SceneEvaluator& scene, ir::Diagnostics& diagnostics) {
  const eval::SceneEvaluator::Impl& e = eval::impl_of(scene);
  auto plan = detail::shader_plan(e, diagnostics);
  if (!plan) return nullptr;
  return std::unique_ptr<MaterialCalls>(new MaterialCalls(std::unique_ptr<Held>(new Held{e, std::move(*plan)})));
}

std::shared_ptr<const ShaderCall> MaterialCalls::at(std::uint32_t surface, std::span<const std::array<double, 4>> numbers, std::span<const Own> own) const {
  const eval::NodePrep& p = held_->scene.nodes[surface];
  return detail::material_at(held_->plan, std::uint32_t(p.shader), [&](std::uint32_t v, S::PropertyId, std::uint32_t x) {
    if (const auto i = std::ranges::find(own, v, &Own::first); i != own.end()) return i->second[x];
    return numbers[std::size_t(std::ranges::lower_bound(p.shader_values, v) - p.shader_values.begin())][x];
  });
}

namespace {

/// Each number of a field's sample to `take`, place after place and in one component after component: `count` of them from the
/// `from`th, or as many as there are.
template <class F>
void each_number(const FieldSample& s, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource, F&& take, std::size_t from = 0, std::size_t count = SIZE_MAX) {
  const auto* data = flatbuffers::GetRoot<S::ColumnData>(resource(s.resource).data());
  const auto over = [&](const auto* v, auto&& number) {
    const std::size_t n = std::size_t(s.count[0]) * s.count[1] * s.count[2] * s.width;
    for (std::size_t k = from; k < n && k - from < count; ++k) take(number(v[s.first + k]));
  };
  if (s.bits == 16) over(data->halves()->data(), [](std::uint16_t h) { return double(eval::half_value(h)); });
  else if (s.bits == 32) over(data->singles()->data(), [](float f) { return double(f); });
  else over(data->doubles()->data(), [](double d) { return d; });
}

}  // namespace

std::vector<std::array<double, 2>> bounds(const FieldSample& s, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource) {
  std::vector<std::array<double, 2>> out(s.width, {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()});
  std::size_t k = 0;
  each_number(s, resource, [&](double x) {
    auto& [low, high] = out[k];
    low = std::min(low, x), high = std::max(high, x);
    k = k + 1 == out.size() ? 0 : k + 1;
  });
  return out;
}

std::vector<float> numbers(const FieldSample& s, const std::function<std::span<const std::uint8_t>(const Hash&)>& resource, std::size_t from, std::size_t count) {
  std::vector<float> out;
  out.reserve(count);
  each_number(s, resource, [&](double x) { out.push_back(float(x)); }, from, count);
  return out;
}

std::uint32_t reach_pixels(const ShaderCall& call, std::uint32_t height, double frame_height) {
  if (call.point != S::ShaderPoint::FrameFilter) return 0;
  const double pixels = call.reach_unit == S::ReachUnit::Pixel ? double(call.reach) : double(call.reach) * height / frame_height;
  return std::uint32_t(std::clamp(std::ceil(pixels - 1e-4), 0.0, 16384.0));  // the reach is a float: 3 pixels are 3 again
}

std::vector<std::uint32_t> params_words(const S::BakedShader& shader, const ShaderCall& call, std::size_t moment) {
  std::vector<std::uint32_t> out = call.values_at(moment);
  std::size_t at = 0;
  if (!shader.fields()) return out;
  if (call.point == S::ShaderPoint::Paint) {  // works on sRGB-encoded colours: those of its fields stay as they are, and so do a column's
    std::size_t grids = 0;
    for (const S::ShaderField* f : *shader.fields())
      if (eval::holds_numbers(f->type())) grids += std::size_t(f->size()) * f->elements();
    for (const S::ShaderField* f : *shader.fields())
      if (const std::uint32_t axes = eval::grid_axes(f->type())) out.at(grids + 3 * axes) &= ~std::uint32_t(kFieldEncoded), grids += field_words(axes);
    return out;
  }
  for (const S::ShaderField* f : *shader.fields()) {
    if (!eval::holds_numbers(f->type())) continue;
    const std::size_t n = std::size_t(f->size()) * f->elements();
    for (std::size_t k = 0; f->color() && k < n && at + k < out.size(); ++k) {
      if (k % f->size() == 3) continue;  // alpha
      const double c = std::bit_cast<float>(out[at + k]), a = std::fabs(c);
      out[at + k] = std::bit_cast<std::uint32_t>(float(std::copysign(a <= 0.04045 ? a / 12.92 : std::pow((a + 0.055) / 1.055, 2.4), c)));
    }
    at += n;
  }
  return out;
}

}  // namespace palladion::scene
