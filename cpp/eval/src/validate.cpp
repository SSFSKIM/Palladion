#include "palladion/eval/validate.h"

#include <algorithm>
#include <atomic>
#include <bit>
#include <cmath>
#include <charconv>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string_view>
#include <vector>

#include "palladion/eval/bakes.h"
#include "palladion/eval/copies.h"
#include "palladion/eval/expr_program.h"
#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/lights.h"
#include "palladion/eval/outline_capture.h"
#include "palladion/eval/finish.h"
#include "palladion/eval/lines.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/eval/paint_order.h"
#include "palladion/eval/view_scene.h"
#include "palladion/eval/wide_selection.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scales.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/time.h"
#include "palladion/eval/trail.h"
#include "palladion/ir/named.h"
#include "palladion/ir/schema.h"
#include "own_time.h"
#include "rigs.h"

namespace palladion::eval {

namespace {

template <class Named>  // a reflection::Object or Enum
std::string_view short_name(const Named& o) {
  const std::string_view n = o.name()->string_view();
  const auto dot = n.rfind('.');
  return dot == std::string_view::npos ? n : n.substr(dot + 1);
}

const reflection::Field* field_named(const reflection::Object& o, std::string_view name) {
  return o.fields()->LookupByKey(name.data());
}

/// The tables whose fields name ExprGraph nodes directly, with their domains.
struct DirectRef {
  std::string_view table;
  std::vector<const char*> fields;
  std::uint32_t params;
  bool last_optional;  // a 2D curve's z, a linear tween's rate: `none` when absent
};
const std::vector<DirectRef>& direct_refs() {
  // Never destroyed, as the set below: a daemon may be opening a package on a thread at its process's end.
  static const auto& refs = *new std::vector<DirectRef>{
      {"ParametricCurve", {"x", "y", "z"}, 1, true},
      {"ParametricSurface", {"x", "y", "z"}, 2, false},
      {"ColorBy", {"formula"}, 2, true},
      {"Tween", {"rate"}, 1, true},
      {"LayoutPose", {"rate"}, 1, true},
      {"LayoutTravel", {"rate"}, 1, true},
  };
  return refs;
}

/// Where a value sits: for diagnostics and for its consumer's rules.
struct Context {
  /// One step from the package down to the value: a field, and the item or the union's member it holds.
  struct Step {
    const Step* up = nullptr;
    std::string_view field;
    std::int64_t item = -1;
    std::string_view member;
  };
  const Step* at = nullptr;  // steps on the walk's stack: a path is written out only where a diagnostic says it
  std::int64_t node = -1;
  const flatbuffers::Table* provenance = nullptr;
  const std::string* sink = nullptr;  // "Table.field" of the enclosing baked sink, if any
  std::uint32_t params = 0;  // the domain parameters an ExprRef here may read
  std::uint32_t components = 0;  // inside a Track: its property's component count
  bool of_row = false;    // a Column's formula: a Column leaf may stand here
  bool of_property = false;  // the value a node states of a property, or what a rig is told
  bool of_bend = false;  // where a surface's points go
  bool captures = false;  // a ProgressClip's value, a WarpClip's map or a StepClip's step: a captured read may stand here

  /// "field.field[item].field<Member>"
  std::string path() const {
    std::vector<const Step*> steps;
    for (const Step* s = at; s; s = s->up) steps.push_back(s);
    std::string out;
    for (auto s = steps.rbegin(); s != steps.rend(); ++s) {
      if (!out.empty()) out += '.';
      out += (*s)->field;
      if ((*s)->item >= 0) out += "[" + std::to_string((*s)->item) + "]";
      if (!(*s)->member.empty()) out += "<" + std::string((*s)->member) + ">";
    }
    return out;
  }
};

/// What the walk below needs of the binary schema, read from it once: of each table the fields that name an
/// expression, and those under which a table that names one can lie. Every other field is never looked at.
class WalkPlan {
 public:
  struct Table;
  struct Index {  // a field that names an ExprGraph node itself (DirectRef)
    const reflection::Field* field;
    std::uint32_t params;
    bool optional;
    std::string sink;  // "Table.field" when the field is a baked sink
  };
  struct Field {
    enum class Kind : std::uint8_t { Table, Tables, Union } kind = Kind::Table;
    const reflection::Field* field = nullptr;
    const Table* table = nullptr;                // Table and Tables
    std::uint16_t type_offset = 0;               // Union: its hidden type field's
    std::vector<const Table*> members;           // Union: by type; null for one that leads to no expression
    std::optional<std::uint32_t> params;         // the parameters this field defines
    bool with_components = false;                // and the property's components
    bool of_row = false, of_property = false, of_bend = false, captures = false;
    std::string sink;
  };
  struct Table {
    const reflection::Object* object;
    std::string_view name;
    bool is_ref = false, is_node = false, is_track = false;
    bool leads = false;  // to an expression
    const reflection::Field* provenance = nullptr;
    const reflection::Field* node = nullptr;     // the node a table that is not one is about
    const reflection::Field* outputs = nullptr;  // an ExprRef's
    std::string outputs_sink;
    std::vector<Index> indices;
    std::vector<Field> fields;
  };

  explicit WalkPlan(const SinkRule& is_sink) {
    const auto* objects = ir::schema().objects();
    tables_.resize(objects->size());
    for (std::uint32_t i = 0; i < objects->size(); ++i) add(*objects->Get(i), tables_[i], is_sink);
    for (bool more = true; more;) {  // tables hold one another, in circles too
      more = false;
      for (Table& t : tables_) {
        if (t.leads) continue;
        t.leads = std::any_of(t.fields.begin(), t.fields.end(), [](const Field& f) {
          return (f.table && f.table->leads) ||
                 std::any_of(f.members.begin(), f.members.end(), [](const Table* m) { return m && m->leads; });
        });
        more = more || t.leads;
      }
    }
    for (Table& t : tables_) {
      for (Field& f : t.fields)
        for (const Table*& m : f.members)
          if (m && !m->leads) m = nullptr;
      std::erase_if(t.fields, [](const Field& f) {
        return !(f.table && f.table->leads) &&
               std::none_of(f.members.begin(), f.members.end(), [](const Table* m) { return m != nullptr; });
      });
    }
  }
  WalkPlan(const WalkPlan&) = delete;  // its tables point at one another
  WalkPlan& operator=(const WalkPlan&) = delete;
  const Table& of(const reflection::Object& o) const {
    return *std::find_if(tables_.begin(), tables_.end(), [&](const Table& t) { return t.object == &o; });
  }

 private:
  void add(const reflection::Object& o, Table& t, const SinkRule& is_sink) {
    const reflection::Schema& s = ir::schema();
    t.object = &o;
    t.name = short_name(o);
    if (o.is_struct()) return;
    const auto sink = [&](const reflection::Field& f) {
      return is_sink(o, f) ? std::string(t.name) + "." + f.name()->str() : std::string();
    };
    t.is_node = &o == &ir::object("palladion.schema.Node");
    t.is_track = &o == &ir::object("palladion.schema.Track");
    if (&o == &ir::object("palladion.schema.ExprRef")) {
      t.is_ref = t.leads = true;
      t.outputs = field_named(o, "outputs");
      t.outputs_sink = sink(*t.outputs);
      return;
    }
    if (const reflection::Field* f = field_named(o, "provenance"); f && f->type()->base_type() == reflection::Obj)
      t.provenance = f;
    if (!t.is_node)
      if (const reflection::Field* f = field_named(o, "node"); f && flatbuffers::IsInteger(f->type()->base_type()))
        t.node = f;
    for (const DirectRef& r : direct_refs()) {
      if (r.table != t.name) continue;
      for (const char* name : r.fields) {
        const reflection::Field* f = field_named(o, name);
        t.indices.push_back({f, r.params, r.last_optional && name == r.fields.back(), sink(*f)});
      }
      t.leads = true;
    }
    for (const reflection::Field* f : ir::fields_by_id(o)) {
      const reflection::Type& type = *f->type();
      Field out;
      out.field = f;
      if (type.base_type() == reflection::Union) {
        out.kind = Field::Kind::Union;
        for (const reflection::Field* tf : *o.fields())
          if (tf->id() + 1 == f->id() && tf->type()->base_type() == reflection::UType) out.type_offset = tf->offset();
        if (out.type_offset == 0) continue;
        for (const reflection::EnumVal* v : *s.enums()->Get(type.index())->values()) {
          if (v->value() == 0 || v->union_type()->base_type() != reflection::Obj) continue;
          out.members.resize(std::max(out.members.size(), std::size_t(v->value()) + 1));
          out.members[std::size_t(v->value())] = &tables_[std::size_t(v->union_type()->index())];
        }
      } else if (type.base_type() == reflection::Obj ||
                 (type.base_type() == reflection::Vector && type.element() == reflection::Obj)) {
        if (s.objects()->Get(type.index())->is_struct()) continue;
        if (type.base_type() == reflection::Vector) out.kind = Field::Kind::Tables;
        out.table = &tables_[std::size_t(type.index())];
      } else {
        continue;
      }
      out.sink = sink(*f);
      const std::string_view field = f->name()->string_view();
      if (t.name == "ExprClip" && field == "value") out.params = 1;  // clip-local time
      if (t.is_node && field == "shown_frame") out.params = 1;       // the frame's number
      // Progress, then the current value's components (C3 AD7), and elapsed seconds (C3 AD13).
      if (t.name == "ProgressClip" && field == "value") out.params = 2, out.with_components = out.captures = true;
      if (t.name == "MappedPath" && (field == "map" || field == "keep")) 
        out.params = 1u << 16;  // the columns of its data, which counts them
      if (t.name == "WarpClip" && field == "map") out.params = 3, out.captures = true;  // progress, x, y
      if (t.name == "Column" && field == "formula") out.params = 2, out.of_row = true;  // the row, its author's number
      if ((t.name == "Property" && field == "value") || (t.name == "Rig" && field == "values")) out.of_property = true;
      if (t.name == "Surface" && field == "bend") out.params = 3, out.of_bend = true;  // the place that its source gives
      // Progress, the previous sample's components, elapsed seconds, the frame period (C3 AD13).
      if (t.name == "ShaderFormula" && field == "formula") out.params = 4 + 1024;  // what it takes, then what it is given (shaders.cpp)
      if (t.name == "StepClip" && field == "step") out.params = 3, out.with_components = out.captures = true;
      t.fields.push_back(std::move(out));
    }
  }

  std::vector<Table> tables_;  // as the schema's objects, which hold one another by index
};

/// Walks a package by the plan, calling `visit` on every expression it names: each ExprRef table
/// (with the parameters its consumer defines) and the raw node indices of ParametricCurve,
/// ParametricSurface and the rates (Tween, LayoutPose, LayoutTravel).
template <class Visit>
void walk(const WalkPlan::Table& o, const flatbuffers::Table& t, Context ctx, const Visit& visit) {
  if (o.is_ref) {
    const auto* outputs = t.GetPointer<const flatbuffers::Vector<std::uint32_t>*>(o.outputs->offset());
    if (!ctx.sink && !o.outputs_sink.empty()) ctx.sink = &o.outputs_sink;
    visit(outputs ? std::span<const std::uint32_t>(outputs->data(), outputs->size()) : std::span<const std::uint32_t>(), ctx);
    return;
  }
  if (o.provenance)
    if (const auto* p = t.GetPointer<const flatbuffers::Table*>(o.provenance->offset())) ctx.provenance = p;
  if (o.node)
    if (const std::int64_t v = flatbuffers::GetAnyFieldI(t, *o.node); v >= 0) ctx.node = v;
  for (const WalkPlan::Index& x : o.indices) {
    const std::uint32_t one[1] = {static_cast<std::uint32_t>(flatbuffers::GetAnyFieldI(t, *x.field))};
    if (one[0] == kNone && x.optional) continue;
    const Context::Step step{ctx.at, x.field->name()->string_view(), -1, {}};
    Context c = ctx;
    c.at = &step;
    c.params = x.params;
    if (!c.sink && !x.sink.empty()) c.sink = &x.sink;
    visit(one, c);
  }
  if (o.is_track) {
    const PropertyInfo* info = property_info(reinterpret_cast<const schema::Track&>(t).property());
    ctx.components = info ? info->components : 0;
  }
  for (const WalkPlan::Field& f : o.fields) {
    const auto* held = t.GetPointer<const flatbuffers::Table*>(f.field->offset());
    if (held == nullptr) continue;
    Context::Step step{ctx.at, f.field->name()->string_view(), -1, {}};
    Context c = ctx;
    c.at = &step;
    if (!c.sink && !f.sink.empty()) c.sink = &f.sink;
    if (f.params) c.params = *f.params + (f.with_components ? ctx.components : 0);
    c.captures = c.captures || f.captures;
    c.of_row = f.of_row, c.of_property = f.of_property, c.of_bend = f.of_bend;
    switch (f.kind) {
      case WalkPlan::Field::Kind::Table: walk(*f.table, *held, c, visit); break;
      case WalkPlan::Field::Kind::Tables: {
        const auto& v = *reinterpret_cast<const flatbuffers::Vector<flatbuffers::Offset<flatbuffers::Table>>*>(held);
        for (std::uint32_t i = 0; i < v.size(); ++i) {
          step.item = i;
          if (f.table->is_node) c.node = i;
          walk(*f.table, *v.Get(i), c, visit);
        }
        break;
      }
      case WalkPlan::Field::Kind::Union: {
        const std::uint8_t type = t.GetField<std::uint8_t>(f.type_offset, 0);
        const WalkPlan::Table* member = type < f.members.size() ? f.members[type] : nullptr;
        if (member == nullptr) break;
        step.member = member->name;
        walk(*member, *held, c, visit);
        break;
      }
    }
  }
}

bool baked_sink_attribute(const reflection::Object&, const reflection::Field& f) {
  return ir::has_attribute(f, "baked_sink");
}

void locate(ir::Diagnostic& d, const schema::ScenePackage& pkg, const Context& ctx) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  const flatbuffers::Table* prov = ctx.provenance;
  if (nodes && ctx.node >= 0 && ctx.node < std::int64_t(nodes->size())) {
    const schema::Node* n = nodes->Get(static_cast<std::uint32_t>(ctx.node));
    d.node_id = n->id();
    if (prov == nullptr) prov = reinterpret_cast<const flatbuffers::Table*>(n->provenance());
  }
  if (prov) {
    const auto* p = reinterpret_cast<const schema::Provenance*>(prov);
    if (p->file()) d.file = p->file()->str();
    d.line = p->line();
  }
}

// ------------------------------------------------------------------ C3's members

std::string shortest(double v);

/// A spring's bake evaluates its track's values without the scene: a read on a
/// track that holds a spring, live or captured, waits for the bake order (C3 V1,
/// M4). After the expression checks, so that a misplaced capture is invalid first.
bool refuse_spring_reads(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return true;
  if (const auto* tracks = comp->tracks(); tracks && comp->reads() && comp->reads()->size()) {
    const Graph graph = from_schema(comp->expr());
    for (std::uint32_t t = 0; t < tracks->size(); ++t) {
      const schema::Track& tr = *tracks->Get(t);
      bool spring = false;
      for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c)
        spring = spring || tr.clips()->Get(c)->content_type() == schema::ClipContent::Spring;
      if (!spring) continue;  // only a spring's track is scanned
      std::vector<std::uint32_t> roots;
      auto add = [&](schema::Value type, const void* v) {
        if (type == schema::Value::ExprRef && static_cast<const schema::ExprRef*>(v)->outputs())
          for (std::uint32_t o : *static_cast<const schema::ExprRef*>(v)->outputs()) roots.push_back(o);
      };
      for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
        const schema::Clip& clip = *tr.clips()->Get(c);
        if (const auto* sp = clip.content_as_Spring()) {
          add(sp->target_type(), sp->target());
        } else if (const auto* tw = clip.content_as_Tween()) {
          add(tw->from_type(), tw->from());
          add(tw->to_type(), tw->to());
          if (tw->rate() != kNone) roots.push_back(tw->rate());
        } else if (const auto* ec = clip.content_as_ExprClip(); ec && ec->value() && ec->value()->outputs()) {
          for (std::uint32_t o : *ec->value()->outputs()) roots.push_back(o);
        } else if (const auto* pc = clip.content_as_ProgressClip(); pc && pc->value() && pc->value()->outputs()) {
          for (std::uint32_t o : *pc->value()->outputs()) roots.push_back(o);
        }
      }
      if (const auto* nodes = comp->nodes(); nodes && tr.node() < nodes->size())
        if (const auto* props = nodes->Get(tr.node())->properties())
          for (const schema::Property* p : *props)
            if (p->id() == tr.property()) add(p->value_type(), p->value());
      roots.erase(std::remove_if(roots.begin(), roots.end(), [&](std::uint32_t o) { return o >= graph.nodes.size(); }),
                  roots.end());
      if (!reads_of(graph, roots).empty())
        ok = unimplemented(d, "track " + std::to_string(t) +
                                  ": a spring on a track whose values read another node is not baked yet (C3 V1, M4)") &&
             ok;
    }
  }
  return ok;
}

/// Each pair removes an open interval. The domain can descend, but the
/// endpoints in the vector are always in strictly increasing parameter order.
bool valid_cuts(const schema::ParametricCurve& c) {
  const auto* cuts = c.cuts();
  if (!cuts || cuts->size() == 0) return true;
  if (cuts->size() % 2 || !std::isfinite(c.t_min()) || !std::isfinite(c.t_max())) return false;
  double previous = std::min(c.t_min(), c.t_max());
  for (const double t : *cuts) {
    if (!std::isfinite(t) || t <= previous) return false;
    previous = t;
  }
  return previous < std::max(c.t_min(), c.t_max());
}

/// A miter limit, a Path2D's or a look's, is finite and at least 1, Cairo's and SVG's range (below 1
/// means nothing there). A join and a cap are enums, walked at load (reflect.cpp).
bool check_path_attributes(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& message) {
    auto& x = d.add(ir::code("PACKAGE_INVALID"), "node " + std::to_string(i) + ": " + message);
    Context ctx;
    ctx.node = i;
    locate(x, pkg, ctx);
    ok = false;
  };
  const auto source = [&](std::uint32_t i, const auto& p) {
    if (const auto* curve = p.source_as_ParametricCurve(); curve && !valid_cuts(*curve))
      refuse(i, "ParametricCurve.cuts: supply disjoint (left, right) pairs of finite endpoints, strictly increasing "
                "and strictly inside the parameter range, or omit the cuts");
  };
  const auto limit = [&](std::uint32_t i, const char* whose, double v) {
    if (!std::isfinite(v) || v < 1)
      refuse(i, std::string(whose) + "'s miter_limit is " + shortest(v) + "; it must be finite and >= 1");
  };
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    if (const schema::Path2D* p = nodes->Get(i)->kind_as_Path2D()) {
      source(i, *p);
      limit(i, "a Path2D", p->miter_limit());
    }
    if (const auto* alternates = alternates_of(*nodes->Get(i)))
      for (const schema::PathAlternate* a : *alternates) {
        source(i, *a);
        if (a->look()) limit(i, "an alternate's look", a->look()->miter_limit());
      }
  }
  return ok;
}

/// Whether `n` is a redraw slot (C3's redraw floor; package.fbs PathChoice): a Path2D whose source is a PathChoice.
bool is_slot(const schema::Node& n) {
  const schema::Path2D* p = n.kind_as_Path2D();
  return p && p->source_type() == schema::PathSource::PathChoice;
}

/// Whether `n` is a switch (package.fbs PathSwitch).
bool is_switch(const schema::Node& n) {
  const schema::Path2D* p = n.kind_as_Path2D();
  return p && p->source_type() == schema::PathSource::PathSwitch;
}

/// Whether a node of this kind draws in 2D, or holds or copies nodes that may: what can show as one (package.fbs Node.blend).
bool shows_in_2d(schema::NodeKind kind) {
  using K = schema::NodeKind;
  return kind == K::Group || kind == K::Copies || kind == K::FlexContainer || kind == K::GridContainer || kind == K::Path2D ||
         kind == K::Text || kind == K::Equation || kind == K::Glyph;
}

/// Whether a node of this kind is content of the 3D scene by itself, on no card: what no 2D picture can hold.
bool shows_in_3d(schema::NodeKind kind) { return kind == schema::NodeKind::Surface || kind == schema::NodeKind::Lines; }

/// Whether property `id` is one valid on some node kinds only, and `n` is of none of them.
bool property_on_wrong_kind(const schema::Node& n, schema::PropertyId id) {
  const schema::NodeKind kind = n.kind_type();
  switch (id) {
    case schema::PropertyId::TrimStart:
    case schema::PropertyId::TrimEnd: {
      const schema::Surface* s = n.kind_as_Surface();
      return kind != schema::NodeKind::Path2D && kind != schema::NodeKind::Glyph && kind != schema::NodeKind::Lines && !(s && s->lines());
    }
    case schema::PropertyId::Choice: return kind != schema::NodeKind::Glyph && !is_slot(n) && !is_switch(n);
    case schema::PropertyId::StopOffset: return kind != schema::NodeKind::GradientStop;
    case schema::PropertyId::GradientFrom:
    case schema::PropertyId::GradientTo:
      return kind != schema::NodeKind::LinearGradient && kind != schema::NodeKind::RadialGradient;
    case schema::PropertyId::ColorByShare: {
      const schema::Surface* s = n.kind_as_Surface();
      return !s || !s->color_by();
    }
    case schema::PropertyId::Power: {
      const schema::Light* l = n.kind_as_Light();
      return !l || (l->kind() != schema::LightKind::Rectangle && l->kind() != schema::LightKind::Ball);
    }
    case schema::PropertyId::Illuminance: {
      const schema::Light* l = n.kind_as_Light();
      return l && (l->kind() == schema::LightKind::Rectangle || l->kind() == schema::LightKind::Ball);
    }
    case schema::PropertyId::LampRadius:
    case schema::PropertyId::ConeAngle:
    case schema::PropertyId::ConeSoftness: {
      const schema::Light* l = n.kind_as_Light();
      return !l || l->kind() != schema::LightKind::Ball;
    }
    case schema::PropertyId::LightSpecular:
    case schema::PropertyId::LightDiffuse: return kind != schema::NodeKind::Light;
    case schema::PropertyId::Coat:
    case schema::PropertyId::CoatRoughness: return kind != schema::NodeKind::Surface && kind != schema::NodeKind::SurfaceMark;
    case schema::PropertyId::Specular:
    case schema::PropertyId::Anisotropy:
    case schema::PropertyId::AnisotropyTurn:
    case schema::PropertyId::Sheen:
    case schema::PropertyId::SheenRoughness: return kind != schema::NodeKind::Surface;
    case schema::PropertyId::HorizonColor:
    case schema::PropertyId::GroundColor: {
      const schema::Light* l = n.kind_as_Light();
      return !l || l->kind() != schema::LightKind::Sky;
    }
    case schema::PropertyId::LayerOpacity:
    case schema::PropertyId::Brightness: return !shows_in_2d(kind);
    case schema::PropertyId::BlurSigma:
    case schema::PropertyId::BlurGrowth:
    case schema::PropertyId::BlurHorizon: return kind != schema::NodeKind::SoftPicture;
    case schema::PropertyId::ShaderElement: return kind != schema::NodeKind::ShaderValue;
    case schema::PropertyId::ShaderReach: return kind != schema::NodeKind::Shader;
    case schema::PropertyId::SampleTime: {
      const schema::Surface* s = n.kind_as_Surface();
      return kind != schema::NodeKind::SampledField && kind != schema::NodeKind::Table && kind != schema::NodeKind::Footage && !(s && s->source_as_SampledMesh());
    }
    case schema::PropertyId::FieldOffset:
    case schema::PropertyId::FieldSoftness: return kind != schema::NodeKind::FieldPaint;
    case schema::PropertyId::FieldWeight: return kind != schema::NodeKind::FieldSet;
    case schema::PropertyId::FormMelt: return kind != schema::NodeKind::Form;
    case schema::PropertyId::LampReach: return kind != schema::NodeKind::FormLamp;
    case schema::PropertyId::LightGain:
      return kind != schema::NodeKind::FormLamp && kind != schema::NodeKind::FormLight && !(n.kind_as_FormPaint() && n.kind_as_FormPaint()->wide() != 0xFFFFFFFFu);
    case schema::PropertyId::LightAt:
    case schema::PropertyId::LightSoftness:
    case schema::PropertyId::LightShadowed: return kind != schema::NodeKind::FormLight;
    case schema::PropertyId::Strength: return kind != schema::NodeKind::Density && kind != schema::NodeKind::Pin && kind != schema::NodeKind::Vent;
    case schema::PropertyId::Velocity: return kind != schema::NodeKind::Wind && kind != schema::NodeKind::Vent;
    case schema::PropertyId::Heat:
    case schema::PropertyId::Outward: return kind != schema::NodeKind::Vent;
    case schema::PropertyId::Gusts: return kind != schema::NodeKind::Wind;
    case schema::PropertyId::Slack: return kind != schema::NodeKind::Pin;
    case schema::PropertyId::ScaleRange: return kind != schema::NodeKind::ColorScale;
    case schema::PropertyId::MotionBlur:
    case schema::PropertyId::GlowColor:
    case schema::PropertyId::GlowSize:
    case schema::PropertyId::GlowStrength: return kind != schema::NodeKind::Lines;
    case schema::PropertyId::Age: return kind != schema::NodeKind::Density || n.kind_as_Density()->kind() != schema::DensityKind::Cloud;
    case schema::PropertyId::WorldChoice:
    case schema::PropertyId::PlaneTurn:
    case schema::PropertyId::Distance: return !n.world() || n.world()->size() == 0;
    case schema::PropertyId::FocusDistance:
    case schema::PropertyId::Aperture:
    case schema::PropertyId::LensShift: return kind != schema::NodeKind::Camera;
    case schema::PropertyId::EdgeSoftness: return kind != schema::NodeKind::Edge && kind != schema::NodeKind::EdgePlace;
    case schema::PropertyId::Grain:
      return kind != schema::NodeKind::Edge && kind != schema::NodeKind::LinearGradient && kind != schema::NodeKind::RadialGradient;
    case schema::PropertyId::Shade: return kind != schema::NodeKind::FormPaint;
    case schema::PropertyId::Bloom:
    case schema::PropertyId::BloomFrom:
    case schema::PropertyId::Halation:
    case schema::PropertyId::Contrast:
    case schema::PropertyId::ContrastAround:
    case schema::PropertyId::Saturation:
    case schema::PropertyId::TintDarks:
    case schema::PropertyId::TintLights:
    case schema::PropertyId::FilmGrain:
    case schema::PropertyId::Exposure:
    case schema::PropertyId::Glare:
    case schema::PropertyId::ContrastColor:
    case schema::PropertyId::Vignette: return kind != schema::NodeKind::FrameFinish;
    case schema::PropertyId::CutColor: {
      const schema::Surface* s = n.kind_as_Surface();
      return !s || !s->body();
    }
    case schema::PropertyId::RestSize:
    case schema::PropertyId::InsideShare: return kind != schema::NodeKind::Surface;
    default: return false;
  }
}

/// The properties valid on some node kinds only, set or animated (a track holding a clip) on any
/// other, where they would do nothing: refused, a typeset node pointed at its glyphs. TrimStart and
/// TrimEnd are a path's visible range (C3 AD8), a Path2D's or a Glyph's outline, the shares of its u range a
/// surface's lines were counted over, or the share of each line of a Lines; Choice selects the
/// item a Glyph draws (C3 AD9), and a read of it names a Glyph too. Each property a node states is
/// checked; one diagnostic per node, for the first it states on the wrong kind.
bool check_property_kinds(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (nodes == nullptr) return true;
  using P = schema::PropertyId;
  auto wrong_kind = [&](std::uint32_t i, P id) { return property_on_wrong_kind(*nodes->Get(i), id); };
  std::map<std::uint32_t, P> wrong;  // node -> the first property it states on the wrong kind
  for (std::uint32_t i = 0; i < nodes->size(); ++i)
    if (const auto* props = nodes->Get(i)->properties())
      for (const schema::Property* p : *props)
        if (wrong_kind(i, p->id())) wrong.try_emplace(i, p->id());
  if (const auto* tracks = comp->tracks())
    for (const schema::Track* tr : *tracks)
      if (tr->clips() && tr->clips()->size() && tr->node() < nodes->size() && wrong_kind(tr->node(), tr->property()))
        wrong.try_emplace(tr->node(), tr->property());
  bool ok = true;
  auto refuse = [&](std::uint32_t i, const std::string& what, const char* hint, const char* where) {
    ir::Diagnostic& x = d.add(ir::code("PACKAGE_INVALID"), what + hint + where);
    Context ctx;
    ctx.node = i;
    locate(x, pkg, ctx);
    ok = false;
  };
  auto kind_name = [&](std::uint32_t i) { return std::string(schema::EnumNameNodeKind(nodes->Get(i)->kind_type())); };
  for (const auto& [i, id] : wrong) {
    const schema::NodeKind kind = nodes->Get(i)->kind_type();
    if (id == P::ColorByShare) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): color_by_share", " is a surface's that is coloured by value", "");
      continue;
    }
    if (id == P::Power || id == P::Illuminance || id == P::HorizonColor || id == P::GroundColor || id == P::LampRadius || id == P::ConeAngle || id == P::ConeSoftness) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::Power         ? " is a Rectangle or a Ball light's strength, in lumens"
             : id == P::Illuminance ? " is not a Rectangle or a Ball light's strength; its Power is, in lumens"
             : id == P::HorizonColor || id == P::GroundColor ? " is a Sky's"
                                                             : " is a Ball light's",
             "");
      continue;
    }
    if (id >= P::LightSpecular && id <= P::SheenRoughness) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name), id >= P::Specular ? " is a Surface's" : " is a Light's", "");
      continue;
    }
    if (id == P::CutColor) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): cut_color", " is of a surface that bounds a body", "");
      continue;
    }
    if (id == P::CutColor) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): cut_color", " is of a surface that bounds a body", "");
      continue;
    }
    if (id == P::RestSize) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): rest_size", " is of a surface, whose body's sizes it holds", "");
      continue;
    }
    if (id == P::InsideShare) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): inside_share", " is of a surface, whose skin it tells from the rest", "");
      continue;
    }
    if (id == P::BlurSigma || id == P::BlurGrowth || id == P::BlurHorizon) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name), " is a SoftPicture's", "");
      continue;
    }
    if (id == P::Age) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): age", " is a Density's that is a Cloud", "");
      continue;
    }
    if (id == P::Strength || id == P::ScaleRange) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::Strength ? " is a Density's, a Pin's or a Vent's" : " is a ColorScale's", "");
      continue;
    }
    if (id == P::Velocity || id == P::Gusts || id == P::Slack || id == P::Heat || id == P::Outward) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name), id == P::Slack ? " is a Pin's" : id == P::Gusts ? " is a Wind's" : id == P::Velocity ? " is a Wind's or a Vent's" : " is a Vent's", "");
      continue;
    }
    if (id == P::MotionBlur) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): motion_blur", " is of lines in space alone yet; what else moves is blurred as filmed", "");
      continue;
    }
    if (id == P::GlowColor || id == P::GlowSize || id == P::GlowStrength) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name), " is of the glow of lines in space; what else glows has a picture or a light of its own that does", "");
      continue;
    }
    if (id == P::FieldOffset || id == P::FieldSoftness || id == P::FieldWeight) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::FieldWeight ? " is a FieldSet's" : " is a FieldPaint's", "");
      continue;
    }
    if (id == P::FormMelt || id == P::LampReach || id == P::LightGain || id == P::LightAt || id == P::LightSoftness || id == P::LightShadowed || id == P::Shade) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::FormMelt    ? " is a Form's"
             : id == P::LampReach ? " is a FormLamp's"
             : id == P::LightGain ? " is a FormLamp's or a FormLight's or a FormPaint's with wide light"
             : id == P::Shade     ? " is a FormPaint's"
                                  : " is a FormLight's",
             "");
      continue;
    }
    if ((id >= P::Bloom && id <= P::Exposure) || id == P::Glare || id == P::Vignette || id == P::ContrastColor) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name), " is a FrameFinish's", "");
      continue;
    }
    if (id == P::EdgeSoftness || id == P::Grain) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::EdgeSoftness ? " is an Edge's or an EdgePlace's" : " is an Edge's, a LinearGradient's or a RadialGradient's", "");
      continue;
    }
    if (id == P::ShaderElement || id == P::ShaderReach || id == P::SampleTime) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::ShaderElement ? " is what a ShaderValue gives a shader's field" : id == P::ShaderReach ? " is a Shader's" : " is a Table's, a SampledField's, a Footage's, or a Surface's whose points are given over time", "");
      continue;
    }
    if (id == P::StopOffset || id == P::GradientFrom || id == P::GradientTo) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::StopOffset ? " is a GradientStop's place" : " is an end of a LinearGradient or a RadialGradient", "");
      continue;
    }
    if (id == P::LayerOpacity) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): layer_opacity",
             " fades the picture of what a node draws in 2D; this one draws nothing there", "");
      continue;
    }
    if (id == P::WorldChoice || id == P::Distance || id == P::Brightness || id == P::FocusDistance || id == P::Aperture ||
        id == P::LensShift || id == P::PlaneTurn) {
      refuse(i, "node " + std::to_string(i) + " (" + kind_name(i) + "): " + std::string(property_info(id)->name),
             id == P::Brightness ? " is the light of what a node draws in 2D; this one draws nothing there"
             : id == P::WorldChoice || id == P::Distance || id == P::PlaneTurn ? " is a layer's, a node with entries in Node.world"
                                                         : " is a Camera's",
             "");
      continue;
    }
    const bool choice = id == P::Choice;
    const std::string what = "node " + std::to_string(i) + " (" + kind_name(i) + "): " +
                             std::string(property_info(id)->name) +
                             (choice ? " selects the item a Glyph draws" : " is a path's visible range, a Path2D's or a Glyph's");
    const bool typeset = kind == schema::NodeKind::Text || kind == schema::NodeKind::Equation;
    const char* hint = typeset ? (choice ? "; set it on its Glyph nodes" : "; trim the glyphs (its Glyph nodes)")
                               : (choice ? "; this node is not a Glyph or a redraw slot (a PathChoice Path2D)"
                                         : "; this node has no path");
    refuse(i, what, hint, choice ? " (C3 AD9)" : " (C3 AD8)");
  }
  // A read of a Choice: the node read is a Glyph (read entries are in range: checked before).
  if (const auto* reads = comp->reads())
    for (std::uint32_t r = 0; r < reads->size(); ++r) {
      const schema::Read& e = *reads->Get(r);
      if (read_rule(*comp, e.node(), e.channel(), e.property(), e.frame()) != ReadRule::ChoiceNotGlyph) continue;
      refuse(e.node(),
             "Composition.reads[" + std::to_string(r) + "] reads choice of node " + std::to_string(e.node()) + " (" +
                 kind_name(e.node()) + "), which selects the item a Glyph draws",
             "; this node is not a Glyph or a redraw slot (a PathChoice Path2D)", " (C3 AD9)");
    }
  return ok;
}

/// Per node, whether it has a Skew other than a constant 0, of its own or from a track.
std::vector<char> skewed_nodes(const schema::Composition& comp) {
  constexpr auto kSkew = schema::PropertyId::Skew;
  std::vector<char> out(comp.nodes()->size(), 0);
  if (comp.tracks())
    for (const schema::Track* t : *comp.tracks())
      if (t->node() < out.size() && t->property() == kSkew && t->clips() && t->clips()->size()) out[t->node()] = 1;
  for (std::uint32_t i = 0; i < out.size(); ++i)
    if (const auto* props = comp.nodes()->Get(i)->properties())
      for (const schema::Property* p : *props) {
        if (p->id() != kSkew) continue;
        const schema::Constant* c = p->value_as_Constant();
        if (!c || !c->values() || std::any_of(c->values()->begin(), c->values()->end(), [](double v) { return !(v == 0); })) out[i] = 1;
      }
  return out;
}

// ------------------------------------------------------------------ paints, blend modes, clips and masks (C2)

/// What a use, a definition and a stop may name and lie under (package.fbs), where a clip and a mask may be, and where a
/// definition, a blend mode or a group that shows as one can be drawn. Of all these only a SoftPicture can lead back to
/// what uses it.
bool check_paints(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using K = schema::NodeKind;
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (nodes == nullptr) return true;
  const std::uint32_t count = nodes->size();
  bool ok = true;
  const auto refuse = [&](const ir::DiagnosticCode& code, std::uint32_t i, const std::string& what) {
    ir::Diagnostic& x = d.add(code, what);
    Context ctx;
    ctx.node = i;
    locate(x, pkg, ctx);
    ok = false;
  };
  const auto kind = [&](std::uint32_t i) { return nodes->Get(i)->kind_type(); };
  const auto name = [&](std::uint32_t i) {
    return "node " + std::to_string(i) + " (" + schema::EnumNameNodeKind(kind(i)) + ")";
  };
  const auto named = [&](std::uint32_t i) {
    return i < count ? name(i) : "node " + std::to_string(i) + ", which the composition does not have";
  };
  const auto parent = [&](std::uint32_t i) {  // -1 for a root, and where it does not precede its child (refused later)
    const std::int32_t up = nodes->Get(i)->parent();
    return up < std::int32_t(i) ? up : -1;
  };
  std::vector<char> card(count, 0), in_copies(count, 0);
  const std::vector<std::uint32_t> space = spaces_of(*comp);
  std::map<std::uint32_t, std::uint32_t> solid;  // by Space, or the scene itself: its first node with 3D content
  std::set<std::uint32_t> warped;
  if (const auto* tracks = comp->tracks())
    for (const schema::Track* tr : *tracks)
      if (tr->property() == schema::PropertyId::Geometry && tr->clips() && tr->clips()->size()) warped.insert(tr->node());
  const auto draws = [&](std::uint32_t i) {
    return kind(i) == K::Path2D || kind(i) == K::Text || kind(i) == K::Equation || kind(i) == K::Glyph;
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    const std::int32_t up = parent(i);
    in_copies[i] = up >= 0 && (kind(std::uint32_t(up)) == K::Copies || in_copies[std::size_t(up)]);
    card[i] = n.embedding() == schema::Embedding::Inherit ? up >= 0 && card[std::size_t(up)]
                                                          : n.embedding() == schema::Embedding::PlanarInWorld;
    if (shows_in_3d(kind(i)) || (card[i] && draws(i))) solid.emplace(space[i], i);
  }
  // Per node: a node with 3D content at or below it, or -1; one at or below it that draws; of one on a card, one below it
  // that is drawn and not on that card: a surface, a card of its own or what goes to the screen, but nothing that only
  // pictures show; its clip and its mask; whether it shows as one with its draws blending among themselves alone, whatever
  // blend mode it has itself, and whether it lies inside one that does.
  std::vector<std::int64_t> solid_in(count, -1), drawn_in(count, -1), apart_in(count, -1), clip(count, -1), mask(count, -1);
  std::vector<char> alone(count, 0), inside(count, 0), layered(count, 0);
  const std::vector<char> skewed = skewed_nodes(*comp);
  std::vector<char> grows(count, 0);  // a blur that may grow (BlurGrowth, BlurHorizon)
  const auto growing = [](schema::PropertyId p) { return p == schema::PropertyId::BlurGrowth || p == schema::PropertyId::BlurHorizon; };
  if (comp->tracks())
    for (const schema::Track* t : *comp->tracks())
      if (t->node() < count && growing(t->property())) grows[t->node()] = 1;
  for (std::uint32_t i = 0; i < count; ++i)
    if (const auto* own = nodes->Get(i)->properties()) grows[i] |= std::any_of(own->begin(), own->end(), [&](const schema::Property* q) { return growing(q->id()); });
  for (std::uint32_t i = count; i-- > 0;) {
    const std::int32_t up = parent(i);
    if (shows_in_3d(kind(i)) || (card[i] && draws(i))) solid_in[i] = i;
    if (shows_in_3d(kind(i)) || draws(i)) drawn_in[i] = i;
    if (up < 0) continue;
    if (solid_in[i] >= 0) solid_in[std::size_t(up)] = solid_in[i];
    if (drawn_in[i] < 0 || nodes->Get(i)->part() == schema::Part::Source) continue;
    drawn_in[std::size_t(up)] = drawn_in[i];
    const schema::Embedding own = nodes->Get(i)->embedding();
    if (shows_in_3d(kind(i)) || own == schema::Embedding::PlanarInWorld) apart_in[std::size_t(up)] = i;
    else if (own != schema::Embedding::Inherit) apart_in[std::size_t(up)] = drawn_in[i];
    else if (apart_in[i] >= 0) apart_in[std::size_t(up)] = apart_in[i];
  }
  // What no 2D picture of a node and what is below it can hold, or -1: on a card what is not drawn on that card.
  const auto unheld = [&](std::uint32_t i) { return card[i] ? apart_in[i] : solid_in[i]; };
  const auto holds_it = [&](std::uint32_t i) {
    const std::uint32_t n = std::uint32_t(unheld(i));
    return shows_in_3d(kind(n)) || card[n] ? "holds 3D content, " + name(n) + ", which no 2D picture can hold"
                                           : "holds " + name(n) + ", which is drawn on the screen and not on its card, whose picture can't hold it";
  };
  for (std::uint32_t i = 0; i < count; ++i)
    if (const auto* props = nodes->Get(i)->properties())
      for (const schema::Property* p : *props)
        if (p->id() == schema::PropertyId::LayerOpacity) {
          const schema::Constant* c = p->value_as_Constant();
          layered[i] = !(c && c->values() && c->values()->size() == 1 && c->values()->Get(0) == 1);
        }
  if (const auto* tracks = comp->tracks())
    for (const schema::Track* tr : *tracks)
      if (tr->property() == schema::PropertyId::LayerOpacity && tr->node() < count && tr->clips() && tr->clips()->size())
        layered[tr->node()] = 1;
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (n.mask_kind() == schema::MaskKind::None)
      refuse(ir::code("GROUP_INVALID"), i, name(i) + " has a mask_kind of None; a group without a mask has no Mask child");
    if (n.part() == schema::Part::Content) continue;
    const std::int32_t up = parent(i);
    if (n.part() == schema::Part::Source) {
      if (!shows_in_2d(kind(i)))
        refuse(ir::code("GROUP_INVALID"), i, name(i) + ", a source for pictures, draws nothing in 2D");
      else if (up >= 0 && kind(std::uint32_t(up)) != K::Group && kind(std::uint32_t(up)) != K::FlexContainer &&
               kind(std::uint32_t(up)) != K::GridContainer)
        refuse(ir::code("GROUP_INVALID"), i, name(i) + ", a source for pictures, lies under " + name(std::uint32_t(up)) +
                                                 "; it is a root, or a child of a Group, FlexContainer or GridContainer");
      else if (unheld(i) >= 0)
        refuse(ir::code("GROUP_UNSUPPORTED"), i, name(i) + ", a source for pictures, " + holds_it(i));
      continue;
    }
    const bool clips = n.part() == schema::Part::Clip;
    const std::string what = name(i) + (clips ? ", a clip," : ", a mask,");
    if (up < 0 || (kind(std::uint32_t(up)) != K::Group && kind(std::uint32_t(up)) != K::FlexContainer &&
                   kind(std::uint32_t(up)) != K::GridContainer)) {
      refuse(ir::code("GROUP_INVALID"), i,
             what + (up < 0 ? " has no parent" : " lies under " + name(std::uint32_t(up))) +
                 "; it acts on the Group, FlexContainer or GridContainer it is a child of");
      continue;
    }
    std::int64_t& held = (clips ? clip : mask)[std::size_t(up)];
    if (held >= 0)
      refuse(ir::code("GROUP_INVALID"), i, what + " is the second one of " + name(std::uint32_t(up)) + ", after " +
                                               name(std::uint32_t(held)) + "; a group has one of each. " +
                                               (clips ? "Put a group inside the group, or combine the two shapes"
                                                      : "Put both under one Group and make that the mask"));
    held = i;
    if (!shows_in_2d(kind(i)))
      refuse(ir::code("GROUP_INVALID"), i, what + " draws nothing in 2D");
    else if (clips && (kind(i) != K::Path2D || n.kind_as_Path2D()->source_type() == schema::PathSource::LatticeLines ||
                       n.kind_as_Path2D()->source_type() == schema::PathSource::NONE))
      refuse(ir::code("GROUP_INVALID"), i, what + " is no one path; make several shapes, or a text, the group's mask");
    if (n.blend() != schema::BlendMode::Normal || (clips && (n.isolate() || layered[i])))
      refuse(ir::code("GROUP_INVALID"), i,
             what + (clips ? " has a blend mode, an isolate or a layer_opacity of its own, and shows nowhere"
                           : " has a blend mode, and lies on nothing it could blend with"));
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    const std::int32_t up = parent(i);
    if (up >= 0 && nodes->Get(std::uint32_t(up))->part() == schema::Part::Clip && !is_definition(kind(i)))
      refuse(ir::code("GROUP_INVALID"), i, name(i) + " lies under a clip, which holds nothing");
    alone[i] = n.isolate() || layered[i] || mask[i] >= 0;
    // What only pictures show lies on nothing of the frame's.
    inside[i] = n.part() == schema::Part::Source || (up >= 0 && (alone[std::size_t(up)] || inside[std::size_t(up)] ||
                            nodes->Get(std::uint32_t(up))->blend() != schema::BlendMode::Normal));
    if (!alone[i] && clip[i] < 0) continue;
    const std::string what = name(i) + " shows as one (" +
                             (clip[i] >= 0   ? "it has a clip"
                              : mask[i] >= 0 ? "it has a mask"
                              : layered[i]   ? "it has a layer_opacity"
                                             : "it is isolated") + "), ";
    if (!shows_in_2d(kind(i)))
      refuse(ir::code("GROUP_INVALID"), i, what + "and draws nothing in 2D");
    else if (unheld(i) >= 0)
      refuse(ir::code("GROUP_UNSUPPORTED"), i, what + "and " + holds_it(i));
  }
  const std::vector<Ordered> ordered = ordered_nodes(*comp);
  // One that may stand beside another is inside no more than that one's place is, and what lies in it by itself or it.
  for (bool again = !solid.empty() && !ordered.empty(); again;) {
    again = false;
    for (const Ordered& o : ordered)
      for (const Ordered::Entry& e : o.by)
        if (e.node < count && !inside[e.node] && inside[o.node]) inside[o.node] = 0, again = true;
    for (std::uint32_t i = 0; i < count; ++i)
      if (const std::int32_t up = parent(i);
          inside[i] && nodes->Get(i)->part() != schema::Part::Source && up >= 0 && !inside[std::size_t(up)] &&
          !alone[std::size_t(up)] && nodes->Get(std::uint32_t(up))->blend() == schema::BlendMode::Normal)
        inside[i] = 0, again = true;
  }
  // What the picture of a source shows: per source in use, the sources its nodes paint with, its first lattice, and the first
  // that a shader paints, by itself or under a form's lights. One that shades a form has the forms in it without what shades them
  // (package.fbs FormCaster), and is another: `covers`.
  struct Pictured {
    std::uint32_t source = 0;
    bool covers = false;
    auto operator<=>(const Pictured&) const = default;
  };
  std::map<Pictured, std::vector<Pictured>> leads;
  std::map<std::uint32_t, std::int64_t> lattice, shaded;
  const auto source_of = [&](const schema::PaintUse* use) -> std::int64_t {  // of a SoftPicture with a source; else -1
    if (!use || use->node() >= count) return -1;
    const schema::SoftPicture* soft = nodes->Get(use->node())->kind_as_SoftPicture();
    return soft && soft->source() < count ? std::int64_t(soft->source()) : -1;
  };
  std::vector<std::vector<std::uint32_t>> below;  // what is painted there: no Source
  const std::function<void(Pictured)> look_into = [&](Pictured of) {
    const auto [source, covers] = of;
    if (leads.count(of)) return;
    if (below.empty()) {
      below.resize(count);
      for (std::uint32_t i = 0; i < count; ++i)
        if (const std::int32_t up = parent(i); up >= 0 && nodes->Get(i)->part() != schema::Part::Source)
          below[std::size_t(up)].push_back(i);
    }
    auto& out = leads[of];
    std::int64_t& lines = lattice[source] = -1;
    std::int64_t& shader = shaded[source] = -1;
    for (const std::uint32_t m : may_hold(source, below, ordered))
      if (const schema::Path2D* path = nodes->Get(m)->kind_as_Path2D()) {
        for (const schema::PaintUse* use : paint_uses(*nodes->Get(m))) {
          if (const std::int64_t s = source_of(use); s >= 0) out.push_back({std::uint32_t(s)});
          const schema::FormPaint* lit = !covers && use && use->node() < count ? nodes->Get(use->node())->kind_as_FormPaint() : nullptr;
          for (std::uint32_t k = 0; lit && lit->casters() && k < lit->casters()->size(); ++k)
            if (const schema::FormCaster& c = *lit->casters()->Get(k); c.picture() < count && c.node() < count) out.push_back({c.node(), true});
        }
        if (lines < 0 && path->source_type() == schema::PathSource::LatticeLines) lines = m;
        if (shader < 0 && !shaders_worn(*comp, m).empty()) shader = m;
      }
    for (std::size_t k = 0; k < out.size(); ++k) look_into(out[k]);  // by index: `out` stays, a map moves nothing
  };
  // Whether the picture `of` one leads back to it.
  const auto circular = [&](Pictured of) {
    look_into(of);
    std::vector<Pictured> stack = leads[of];
    std::set<Pictured> seen;
    while (!stack.empty()) {
      const Pictured s = stack.back();
      stack.pop_back();
      if (s == of) return true;
      if (seen.insert(s).second) stack.insert(stack.end(), leads[s].begin(), leads[s].end());
    }
    return false;
  };
  // A place a use of an image has within another paint, and its image.
  const auto check_image = [&](std::uint32_t i, const schema::PaintUse* use, const std::string& what) {
    if (use->node() >= count || kind(use->node()) != K::ImagePaint)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + what + " is " + named(use->node()) + ", which is no ImagePaint");
    else if (nodes->Get(use->node())->kind_as_ImagePaint()->footage() != kNone)
      refuse(ir::code("PAINT_UNSUPPORTED"), i, name(i) + what + " is a video, and it stands still: give it a picture");
    if (use->unit() != schema::PaintUnit::User)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + what + " lies in a box; its unit is User");
    const auto* m = use->place() ? use->place()->m() : nullptr;
    if (m && !std::all_of(m->begin(), m->end(), [](double v) { return std::isfinite(v); }))
      refuse(ir::code("PAINT_INVALID"), i, name(i) + what + " has a place that holds a number that is not finite");
  };
  // Light from a form (package.fbs Form, FormLamp, FormPaint, FormLight).
  const auto form_values = [](const schema::Form& f) { return f.values() && f.values()->outputs() ? f.values()->outputs()->size() : 0u; };
  const auto plane = [&](std::uint32_t node) -> const schema::FormPiece* {
    const schema::Form* f = node < count ? nodes->Get(node)->kind_as_Form() : nullptr;
    if (!f || !f->pieces() || f->pieces()->size() != 1) return nullptr;
    const auto* piece = f->pieces()->Get(0);
    return piece->shape() == schema::FormShape::Plane ? piece : nullptr;
  };
  const auto check_form = [&](std::uint32_t i, std::int32_t up) {
    const schema::Node& n = *nodes->Get(i);
    const auto bad = [&](const std::string& what) { refuse(ir::code("PAINT_INVALID"), i, name(i) + " " + what); };
    const auto finite = [](std::initializer_list<double> v) { return std::all_of(v.begin(), v.end(), [](double x) { return std::isfinite(x); }); };
    const K over = up >= 0 ? kind(std::uint32_t(up)) : K::NONE;
    if (kind(i) == K::FormLight && over != K::FormPaint) bad("lies under no FormPaint");
    if (over == K::FormPaint && kind(i) != K::FormLight && kind(i) != K::StopList)
      bad("lies under a FormPaint, which holds its FormLights and StopLists alone");
    if (over == K::FormLight && kind(i) != K::StopList) bad("lies under a FormLight, which holds a StopList alone");
    if (over == K::Form) bad("lies under a Form, which holds nothing");
    if (const schema::Form* f = n.kind_as_Form()) {
      const std::size_t outputs = form_values(*f);
      if (outputs % 4 != 0) bad("has " + std::to_string(outputs) + " values, not four a mark");
      if (!f->pieces() || f->pieces()->size() == 0) bad("has no pieces");
      for (std::uint32_t k = 0; f->pieces() && k < f->pieces()->size(); ++k) {
        const schema::FormPiece& p = *f->pieces()->Get(k);
        const std::string piece = "has a piece, its " + std::to_string(k) + "th, ";
        if (p.shape() > schema::FormShape::MAX) bad(piece + "of an unknown shape");
        else if (p.from() >= outputs / 4 || ((p.shape() == schema::FormShape::Capsule || p.shape() == schema::FormShape::Plane) && p.to() >= outputs / 4))
          bad(piece + "that names a mark its values do not give; they give " + std::to_string(outputs / 4));
        if (p.shape() == schema::FormShape::Plane && f->pieces()->size() != 1) bad("has several pieces; a Plane must be alone in its Form");
        if (!(p.flat() > 0) || !std::isfinite(p.flat())) bad(piece + "whose `flat` is not above 0");
        const auto* m = p.place() ? p.place()->m() : nullptr;
        if ((p.shape() == schema::FormShape::Picture) != (p.picture() != nullptr))
          bad(piece + (p.picture() ? "with a picture that it does not show" : "without the picture it is"));
        else if (p.picture() && (!(p.width() > 0 && p.height() > 0) || !finite({p.width(), p.height(), p.low(), p.high()}) ||
                                 (m && !(std::all_of(m->begin(), m->end(), [](double v) { return std::isfinite(v); }) &&
                                         m->Get(0) * m->Get(3) != m->Get(1) * m->Get(2)))))
          bad(piece + "whose picture has no area, or a number that is not finite");
      }
    }
    if (const schema::WideLight* w = n.kind_as_WideLight()) {
      const auto unsupported = [&](const char* what) { refuse(ir::code("PAINT_UNSUPPORTED"), i, name(i) + " " + what + " is not drawn yet"); };
      const auto count_of = [](const auto* v) { return v ? v->size() : 0u; };
      const auto values = w->values() ? count_of(w->values()->outputs()) : 0;
      if (!(w->closed() >= 0 && w->closed() <= 1)) bad("has closed outside 0 to 1");
      if (!count_of(w->gives())) bad("has no givers");
      if (w->factor() >= values) bad("has a factor missing from its values");
      const auto drawing = [&](const auto* list) {
        if (!count_of(list)) bad("has a drawing with no nodes");
        if (!list) return;
        for (auto at : *list)
          if (at >= count || !shows_in_2d(kind(at)) || nodes->Get(at)->part() == schema::Part::Clip)
            bad("names " + named(at) + ", which draws nothing in 2D or is a clip");
          else if (in_copies[at])
            refuse(ir::code("PAINT_UNSUPPORTED"), at, name(at) + " is a child of Copies in a WideLight; name the Copies itself to use all rows with one share");
        const WideSelection selected(*comp, *list);
        for (std::uint32_t m = 0; m < count; ++m) {
          if (selected.of[m] < WideSelection::mask) continue;
          const auto* path = nodes->Get(m)->kind_as_Path2D();
          if (path && path->source_type() == schema::PathSource::LatticeLines)
            refuse(ir::code("PAINT_UNSUPPORTED"), m, name(i) + " holds LatticeLines, " + name(m) + ", drawn for the frame's view");
          if (path) for (const auto* use : paint_uses_under(*comp, m)) {
            const auto* image = use->node() < count ? nodes->Get(use->node())->kind_as_ImagePaint() : nullptr;
            if (image && view_of(*comp, image->footage()))
              refuse(ir::code("PAINT_UNSUPPORTED"), m, name(m) + " shows a View in a WideLight picture; use an image or a film");
          }
          if (path && !shaders_worn(*comp, m).empty())
            refuse(ir::code("PAINT_UNSUPPORTED"), m, name(m) + " is painted by a shader, not drawn in a WideLight picture yet");
        }
      };
      const auto sheet = [&](std::uint32_t at) {
        const auto* p = plane(at);
        if (!p) bad("stands in " + named(at) + ", which is no Plane");
        else if (const auto marks = form_values(*nodes->Get(at)->kind_as_Form()) / 4; p->to() > marks || marks - p->to() < 4)
          bad("stands in " + named(at) + ", which needs four marks starting at `to`");
      };
      if (w->gives()) for (const auto* g : *w->gives()) {
        if (g->on_layer() != kNone) unsupported("WideGiver.on_layer");
        if (const auto* sky = g->kind_as_WideSky()) {
          if (sky->light() != kNone) unsupported("WideSky.light");
          if (g->stands() != kNone) bad("has a sky standing in a sheet");
          if (!count_of(sky->ways())) bad("has a sky without a way");
          else for (auto first : *sky->ways())
            if (first > values || values - first < 6) bad("has a sky way without six values");
        } else if (const auto* p = g->kind_as_WidePicture()) {
          sheet(g->stands()), drawing(p->nodes());
          if (p->strength() >= values) bad("has a strength missing from its values");
        } else if (const auto* s = g->kind_as_WideSurface()) {
          sheet(g->stands()), drawing(s->nodes());
          if (count_of(s->within())) drawing(s->within());
          if (count_of(s->nodes()) != count_of(s->gives()) || count_of(s->within()) != count_of(s->within_gives())) bad("needs one gives value per node");
          for (const auto* shares : {s->gives(), s->within_gives()})
            if (shares) for (auto value : *shares)
              if (value >= values) bad("has a gives index missing from its values");
        } else bad("has a giver without a kind");
      }
      if (w->stoppers()) for (const auto* s : *w->stoppers()) {
        if (s->on_layer() != kNone) unsupported("WideStopper.on_layer");
        sheet(s->stands()), drawing(s->nodes());
      }
    }
    if (const schema::FormPaint* p = n.kind_as_FormPaint()) {
      if (p->wide() != kNone && (p->wide() >= count || kind(p->wide()) != K::WideLight)) bad("names " + named(p->wide()) + ", which is no WideLight");
      if (p->form() >= count || kind(p->form()) != K::Form) bad("lights " + named(p->form()) + ", which is no Form");
      if (p->stands() != kNone) {
        if (!plane(p->stands())) bad("stands in " + named(p->stands()) + ", which is no Plane");
        if (plane(p->form())) bad("lights " + named(p->form()) + ", already a Plane, and stands in another");
      }
      if (!finite({p->stroke_reach(), p->stroke_share()}) || (p->stroke_reach() > 0) != (p->strokes() != nullptr) || p->stroke_reach() < 0 ||
          !(p->stroke_share() >= 0 && p->stroke_share() <= 1))
        bad("has strokes without a reach, a reach without strokes, or a share of them outside 0 to 1");
      if (!(p->torn() >= 0 && p->torn() <= 1) || (p->torn() != 0 && !p->strokes())) bad("has borders torn by a number outside 0 to 1, or without strokes");
      if (p->strokes()) check_image(i, p->strokes(), "'s strokes' image");
      if (!(p->shade_sheen() >= 0 && std::isfinite(p->shade_sheen()))) bad("has a sheen that is below 0 or not finite");
      if (const schema::PaintUse* base = p->base()) {
        const K of = base->node() < count ? kind(base->node()) : K::NONE;
        if (of == K::SoftPicture) refuse(ir::code("PAINT_UNSUPPORTED"), i, name(i) + " lights a blurred picture, which is not drawn yet");
        else if (of == K::Shader && nodes->Get(base->node())->kind_as_Shader()->point() != schema::ShaderPoint::Paint)
          bad("lights " + named(base->node()) + ", which is no IPaint but a " + schema::EnumNameShaderPoint(nodes->Get(base->node())->kind_as_Shader()->point()));
        else if (of == K::Shader && base->unit() != schema::PaintUnit::User)
          bad("lights a shader's paint, which is told where a point lies in the shape and in its box; its unit is User");
        else if (of != K::LinearGradient && of != K::RadialGradient && of != K::ImagePaint && of != K::FieldPaint && of != K::Shader)
          bad("lights " + named(base->node()) + ", which is no gradient, ImagePaint, FieldPaint or Shader");
        const auto* m = base->place() ? base->place()->m() : nullptr;
        if (m && !std::all_of(m->begin(), m->end(), [](double v) { return std::isfinite(v); })) bad("has a base whose place holds a number that is not finite");
      }
      if (!finite({p->shadow_reach(), p->shadow_softness(), p->shadow_lift(), p->shadow_spread()}) || p->shadow_reach() < 0 || p->shadow_softness() < 0 || p->shadow_spread() < 0)
        bad("has a shadow whose reach, softness or spread is below 0, or a number that is not finite");
      for (std::uint32_t k = 0; p->casters() && k < p->casters()->size(); ++k) {
        const schema::FormCaster& c = *p->casters()->Get(k);
        const std::string by = "is shadowed by " + named(c.node());
        if (c.stands() != kNone) {
          const auto* sheet = plane(c.stands());
          if (!sheet) bad(by + " standing in " + named(c.stands()) + ", which is no Plane");
          else if (const auto marks = form_values(*nodes->Get(c.stands())->kind_as_Form()) / 4; sheet->to() > marks || marks - sheet->to() < 4)
            bad(by + " standing in " + named(c.stands()) + ", which needs four marks starting at `to` for its map and edge");
        }
        const schema::SoftPicture* soft = c.picture() < count ? nodes->Get(c.picture())->kind_as_SoftPicture() : nullptr;
        if (c.lies() && (c.stands() != kNone || (c.picture() == kNone && plane(p->ground() == kNone ? p->form() : p->ground()))))
          bad(by + " lying on and standing in a plane; use a sheet (`stands`) instead of `lies`");
        if (c.shadow() && (!soft || !soft->tinted() || c.inverse() || c.lamp() == kNone || c.stands() == kNone))
          bad(by + " as a shadow of one lamp, which needs a tinted picture on a sheet, that lamp and no inverse");
        if (c.softer() && c.softer()->size()) {
          if (!soft || c.stands() == kNone) bad(by + " with softer pictures but no picture on a sheet");
          else
            for (const std::uint32_t at : *c.softer()) {
              const auto* level = at < count ? nodes->Get(at)->kind_as_SoftPicture() : nullptr;
              if (!level || level->source() != c.node() || level->inverse() || level->tinted() != soft->tinted())
                bad(by + " with " + named(at) + " as a softer picture, which must be a SoftPicture of it with the same tint and no inverse");
            }
        }
        if (c.node() >= count || !shows_in_2d(kind(c.node()))) bad(by + ", which draws nothing in 2D");
        else if (c.picture() != kNone) {
          if (!soft || soft->source() != c.node() || soft->inverse()) bad(by + " with " + named(c.picture()) + ", which is no SoftPicture of it");
          else if (!soft->tinted() && !(c.lamp() != kNone && (c.inverse() || c.stands() != kNone)))
            bad(by + " with " + named(c.picture()) + ", whose colours are not tinted, and that no one lamp shines through as an inverse or on a sheet");
          else if (c.form() != kNone) bad(by + " with a form and with a picture");
          else if (grows[c.picture()])
            refuse(ir::code("PAINT_UNSUPPORTED"), i, name(i) + " is shadowed by " + named(c.node()) + " with " + named(c.picture()) + ", whose blur grows, which no form is shaded by yet");
          else if (c.filled()) bad(by + " by a picture as far as its fill is there, and that is in the picture");
          else if (!(c.far() >= 0)) bad(by + " no farther than a length below 0");
          else if (c.lamp() != kNone && (c.lamp() >= count || kind(c.lamp()) != K::FormLamp)) bad(by + " from " + named(c.lamp()) + ", which is no FormLamp");
          else if (circular({c.node(), true})) bad(by + ", whose picture holds a path painted with a picture that the shadow is in");
        } else if (c.height() != 0 || c.far() != 0 || c.inverse() || c.lamp() != kNone) bad(by + " at a height, no farther than a length, as an inverse or from one lamp, and with no picture");
        else if (c.form() != kNone && (c.form() >= count || kind(c.form()) != K::Form)) bad(by + " with " + named(c.form()) + ", which is no Form");
        else if (c.form() == kNone && fill_forms(*comp, *nodes->Get(c.node())).empty()) bad(by + ", which no form paints, and with no form of its own");
        if (c.filled() && c.node() < count && kind(c.node()) != K::Path2D) bad(by + " as far as its fill is there, and that is no path");
        if (!std::isfinite(c.raise()) || !std::isfinite(c.height()) || std::isinf(c.far())) bad(by + ", raised by a number that is not finite");
      }
      if (p->ground() != kNone && (p->ground() >= count || kind(p->ground()) != K::Form)) bad("has " + named(p->ground()) + " for its ground, which is no Form");
    }
    if (const schema::FormLight* l = n.kind_as_FormLight()) {
      if (l->lamp() >= count || kind(l->lamp()) != K::FormLamp) bad("comes from " + named(l->lamp()) + ", which is no FormLamp");
      if (l->stops() >= count) bad("has no StopList");
      if (!finite({l->from(), l->to(), l->cut(), l->rim_from(), l->rim_to(), l->grain()}) || !(l->from() < l->to()))
        bad("has `from` not below `to`, or a number that is not finite");
      if (l->grain() != 0 && over == K::FormPaint && !nodes->Get(std::uint32_t(up))->kind_as_FormPaint()->strokes())
        bad("has a grain, which is its FormPaint's strokes', and that has none");
      if (!finite({l->strength(), l->power(), l->sheen()}) || l->strength() < 0 || l->power() < 0 || l->sheen() < 0) bad("has a strength, a power or a sheen that is below 0 or not finite");
      if (!(l->rim_from() < l->rim_to()) && !(l->rim_from() == 0 && l->rim_to() == 0)) bad("has `rim_from` not below `rim_to`");
    }
  };
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    const std::int32_t up = parent(i);
    if (const schema::SoftPicture* soft = n.kind_as_SoftPicture()) {
      const std::uint32_t source = soft->source();
      if (source >= count || !shows_in_2d(kind(source)) || nodes->Get(source)->part() == schema::Part::Clip) {
        refuse(ir::code("PAINT_INVALID"), i,
               name(i) + " is the picture of " + named(source) +
                   (source < count && nodes->Get(source)->part() == schema::Part::Clip ? ", a clip, which shows nowhere"
                                                                                       : ", which draws nothing in 2D"));
      } else {
        look_into({source});
        if (unheld(source) >= 0)
          refuse(ir::code("PAINT_UNSUPPORTED"), i, name(i) + " is the picture of " + name(source) + ", which " + holds_it(source));
        else if (lattice[source] >= 0)
          refuse(ir::code("PAINT_UNSUPPORTED"), i,
                 name(i) + " is the picture of " + name(source) + ", which holds LatticeLines, " +
                     name(std::uint32_t(lattice[source])) + ", whose lines are drawn for the frame's view");
        else if (shaded[source] >= 0)
          refuse(ir::code("PAINT_UNSUPPORTED"), std::uint32_t(shaded[source]), name(std::uint32_t(shaded[source])) + " is painted by a shader, and " + name(source) +
                                                       " is shown as a picture by a SoftPicture, which a shader's paint is not drawn in yet");
        else if (circular({source}))
          refuse(ir::code("PAINT_INVALID"), i, name(i) + " is the picture of " + name(source) +
                                                   ", which holds a path painted with it, directly or through other pictures");
      }
      if (soft->inverse() && !soft->tinted())
        refuse(ir::code("PAINT_INVALID"), i, name(i) + " is an inverse that is not tinted; the inverse of a picture has no colours of its own");
      if (soft->interpolation() != schema::Interpolation::Encoded && soft->interpolation() != schema::Interpolation::Linear)
        refuse(ir::code("PAINT_UNSUPPORTED"), i, name(i) + " is blurred in OkLab; a blur takes its means in Encoded or Linear");
      if (const auto* props = n.properties())
        for (const schema::Property* p : *props)
          if (const schema::Constant* c = p->id() == schema::PropertyId::BlurSigma ? p->value_as_Constant() : nullptr; c && c->values())
            for (const double v : *c->values())
              if (!(v >= 0)) {
                refuse(ir::code("PAINT_INVALID"), i, name(i) + " has a blur_sigma below 0");
                break;
              }
    }
    if (skewed[i] && (kind(i) == K::ImagePaint || kind(i) == K::SoftPicture))
      refuse(ir::code("PAINT_UNSUPPORTED"), i,
             name(i) + " has a Skew other than a constant 0; of its own place it takes the Translation, Angle and Scale. Skew "
                       "what it paints, or the place of its use");
    const bool stop = kind(i) == K::GradientStop, in_list = up >= 0 && kind(std::uint32_t(up)) == K::StopList;
    if (stop != in_list)
      refuse(ir::code("PAINT_INVALID"), i,
             name(i) + (stop ? " lies under no StopList" : " lies under a StopList, which holds GradientStops alone"));
    if (up >= 0 && kind(std::uint32_t(up)) == K::GradientStop)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under a GradientStop, which holds nothing");
    if (const std::uint32_t list = stops_of(n); list != 0xFFFFFFFFu && (list >= count || kind(list) != K::StopList))
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " takes its stops from " + named(list) + "; a gradient's stops are a StopList");
    const bool set = kind(i) == K::FieldSet, in_field = up >= 0 && kind(std::uint32_t(up)) == K::FieldPaint;
    if (set && !in_field) refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under no FieldPaint");
    if (in_field && !set && kind(i) != K::StopList)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under a FieldPaint, which holds its FieldSets and a StopList alone");
    if (up >= 0 && kind(std::uint32_t(up)) == K::FieldSet)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under a FieldSet, which holds nothing");
    if (const schema::FieldSet* s = n.kind_as_FieldSet())
      if (!std::isfinite(s->distance_low()) || !std::isfinite(s->distance_high()) || !std::isfinite(s->softness_high()) || !(s->softness_high() >= 0))
        refuse(ir::code("PAINT_INVALID"), i, name(i) + " has an end that is not finite, or a softness below 0");
    if (const schema::FieldPaint* f = n.kind_as_FieldPaint()) {
      if (!(f->from() < f->to()) || !std::isfinite(f->to() - f->from()) || !(f->width() > 0 && f->height() > 0) || !std::isfinite(f->width()) ||
          !std::isfinite(f->height()))
        refuse(ir::code("PAINT_INVALID"), i, name(i) + " has `from` not below `to`, or a space without an area");
      if (!std::isfinite(f->grain_strength()) || (f->grain_strength() != 0) != (f->grain() != nullptr))
        refuse(ir::code("PAINT_INVALID"), i, name(i) + " has a grain without a strength, or a strength without a grain");
      if (f->grain()) check_image(i, f->grain(), "'s grain");
    }
    check_form(i, up);
    const bool place = kind(i) == K::EdgePlace, in_edge = up >= 0 && kind(std::uint32_t(up)) == K::Edge;
    if (place && !in_edge) refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under no Edge");
    if (in_edge && !place && kind(i) != K::StopList)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under an Edge, which holds its EdgePlaces and a StopList alone");
    if (up >= 0 && kind(std::uint32_t(up)) == K::EdgePlace)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under an EdgePlace, which holds nothing");
    if (const schema::Edge* e = n.kind_as_Edge()) {
      if (!(e->from() < e->to()) || !std::isfinite(e->to() - e->from()))
        refuse(ir::code("PAINT_INVALID"), i, name(i) + " has `from` not below `to`, or an end that is not finite");
      if (e->grain()) check_image(i, e->grain(), "'s grain");
    }
    const schema::LinearGradient* linear = n.kind_as_LinearGradient();
    const schema::RadialGradient* radial = n.kind_as_RadialGradient();
    if (const schema::PaintUse* grain = linear ? linear->grain() : radial ? radial->grain() : nullptr) check_image(i, grain, "'s grain");
    const schema::Path2D* path = n.kind_as_Path2D();
    if (path && path->source_type() == schema::PathSource::NONE) {
      const schema::PaintUse* use = path->fill_paint();
      const schema::SoftPicture* soft = use && use->node() < count ? nodes->Get(use->node())->kind_as_SoftPicture() : nullptr;
      if (!soft || soft->inverse())
        refuse(ir::code("PACKAGE_INVALID"), i,
               name(i) + " is a Path2D with no source; only one whose fill is a SoftPicture that is not inverse has none");
      else if (path->stroke_paint())
        refuse(ir::code("PAINT_INVALID"), i, name(i) + "'s stroke paint has no path to paint: the node has no source");
    }
    if (path && path->edge() != kNone) {
      const std::string what = name(i) + "'s edge";
      if (path->edge() >= count || kind(path->edge()) != K::Edge)
        refuse(ir::code("PAINT_INVALID"), i, what + " is " + named(path->edge()) + ", which is no Edge");
      if (path->source_type() == schema::PathSource::NONE)
        refuse(ir::code("PAINT_INVALID"), i, what + " has no outline to lie on: the node has no source");
      if (n.part() == schema::Part::Clip)
        refuse(ir::code("PAINT_UNSUPPORTED"), i, what + " is a clip's, which shows what is inside it or not; a mask can be soft");
      if (path->source_type() == schema::PathSource::LatticeLines)
        refuse(ir::code("PAINT_UNSUPPORTED"), i, what + " on LatticeLines, whose lines have no fill");
    }
    if (up >= 0 && kind(std::uint32_t(up)) == K::RestMesh)
      refuse(ir::code("PAINT_INVALID"), i, name(i) + " lies under a RestMesh, which holds nothing");
    // What it paints with: its own, and what an alternate brings in place of it.
    std::vector<std::pair<const schema::PaintUse*, std::string>> uses;
    std::uint32_t drawing = 0;
    if (path)
      each_drawing(*path, [&](const auto& d) {
        const std::uint32_t alternate = drawing++, net = d.rest() != kNone ? d.rest() : path->rest();
        const auto whose = [&] { return name(i) + (alternate ? "'s alternate " + std::to_string(alternate) : "") + "'s "; };
        if (d.fill_paint()) uses.push_back({d.fill_paint(), whose() + "fill paint"});
        if (d.stroke_paint()) uses.push_back({d.stroke_paint(), whose() + "stroke paint"});
        if (d.rest() != kNone && (net >= count || kind(net) != K::RestMesh))
          refuse(ir::code("PAINT_INVALID"), i, whose() + "drawing at rest is " + named(net) + ", which is no RestMesh");
        if (path->source_type() == schema::PathSource::PathSwitch && alternate == 0) return;  // it is drawn as its alternates are
        const auto at_rest = [](const schema::PaintUse* own, const schema::PaintUse* paths) {
          const schema::PaintUse* use = own ? own : paths;
          return use && use->unit() == schema::PaintUnit::Rest;
        };
        if (!at_rest(d.fill_paint(), path->fill_paint()) && !at_rest(d.stroke_paint(), path->stroke_paint())) return;
        if (net == kNone) refuse(ir::code("PAINT_INVALID"), i, whose() + "paint lies at rest, and it names no RestMesh");
        if (warped.count(i))
          refuse(ir::code("PAINT_UNSUPPORTED"), i, whose() + "paint lies at rest, and a WarpClip moves its points and not its net's");
        if (const auto* sum = d.source_as_LinearPath(); sum && sum->captured())
          refuse(ir::code("PAINT_UNSUPPORTED"), i, whose() + "paint lies at rest, and a change of shape moves its points and not its net's");
      });
    for (const auto& [use, what] : uses) {
      const std::uint32_t of = use->node();
      const bool soft = of < count && kind(of) == K::SoftPicture, image = of < count && kind(of) == K::ImagePaint,
                 field = of < count && kind(of) == K::FieldPaint, form = of < count && kind(of) == K::FormPaint, shader = of < count && kind(of) == K::Shader;
      if (of >= count || (kind(of) != K::LinearGradient && kind(of) != K::RadialGradient && !soft && !image && !field && !form && !shader)) {
        refuse(ir::code("PAINT_INVALID"), i, what + " uses " + named(of) + ", which is no gradient, SoftPicture, ImagePaint, FieldPaint, FormPaint or Shader");
        continue;
      }
      if (use->place())
        for (const double v : *use->place()->m())
          if (!std::isfinite(v)) {
            refuse(ir::code("PAINT_INVALID"), i, what + "'s place holds a number that is not finite");
            break;
          }
      const std::string a = soft ? " is a picture" : image ? " is an image" : field ? " is a field" : form ? " is a form's light" : shader ? " is a shader's" : " is a gradient";
      if (shader && nodes->Get(of)->kind_as_Shader()->point() != schema::ShaderPoint::Paint) {
        refuse(ir::code("PAINT_INVALID"), i, what + " uses " + named(of) + ", which is no IPaint but a " + schema::EnumNameShaderPoint(nodes->Get(of)->kind_as_Shader()->point()));
        continue;
      }
      if (shader && use->unit() != schema::PaintUnit::User)
        refuse(ir::code("PAINT_INVALID"), i, what + a + ", which is told where a point lies in the shape and in its box; its unit is User");
      if (soft && use->unit() == schema::PaintUnit::Box)
        refuse(ir::code("PAINT_INVALID"), i, what + a + ", which lies in no box; its unit is User or Rest");
      // Copies place one prepared paint in every row. A room's receiver
      // needs a different room-to-drawing transform for each placement.
      if (form && in_copies[i] && nodes->Get(of)->kind_as_FormPaint()->wide() != kNone)
        refuse(ir::code("PAINT_UNSUPPORTED"), i, what + " uses WideLight on a child of Copies; light the drawings as separate objects");
      if (form && use->unit() == schema::PaintUnit::Box)
        refuse(ir::code("PAINT_INVALID"), i, what + a + ", whose form has a place of its own, in no box; its unit is User or Rest");
      if (form && use->unit() != schema::PaintUnit::Rest)
        if (const auto* base = nodes->Get(of)->kind_as_FormPaint()->base(); base && base->unit() == schema::PaintUnit::Rest)
          refuse(ir::code("PAINT_INVALID"), i, what + a + " over a paint at rest, and it is not at rest itself; its unit is Rest too");
      const schema::PaintUse* const base = form ? nodes->Get(of)->kind_as_FormPaint()->base() : nullptr;
      if (card[i] && (shader || (base && base->node() < count && kind(base->node()) == K::Shader)))  // it is made at the frame's own pixels
        refuse(ir::code("PAINT_UNSUPPORTED"), i, what + a + (shader ? "" : " over a shader's paint") + " on an in-world card, which is not drawn yet");
      if (path->source_type() == schema::PathSource::LatticeLines)
        refuse(ir::code("PAINT_UNSUPPORTED"), i, what + a + " on LatticeLines, whose lines have a colour alone");
    }
    if (n.blend() == schema::BlendMode::Normal || kind(i) == schema::NodeKind::SurfaceMark) continue;  // (check_marks)
    const std::string what = name(i) + " blends by " + schema::EnumNameBlendMode(n.blend()) + ", ";
    if (!shows_in_2d(kind(i)))
      refuse(ir::code("BLEND_UNSUPPORTED"), i, what + "and draws nothing in 2D");
    else if (n.embedding() == schema::Embedding::PlanarInWorld)
      refuse(ir::code("BLEND_UNSUPPORTED"), i, what + "and is a card in the world, which lies on nothing that it could blend with; what is on it may");
    else if (unheld(i) >= 0)
      refuse(ir::code("BLEND_UNSUPPORTED"), i, what + "and " + holds_it(i));
    else if (!card[i] && solid.contains(space[i]) && n.blend() != schema::BlendMode::Plus && !inside[i])
      refuse(ir::code("BLEND_UNSUPPORTED"), i,
             what + "in a scene with 3D content, " + name(solid.at(space[i])) +
                 ", over which only Normal and Plus can be drawn yet. Isolate a group around it and what it is to blend with");
  }
  return ok;
}

// ------------------------------------------------------------------ layers in the world (C4)

/// Node.world and what goes with it, as far as the package alone shows it (package.fbs WorldLayer): where entries may be
/// and what each holds. What depends on an instant (a distance, the view group's scale, which entry holds) is refused
/// there, with the frame named.
bool check_layers(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using K = schema::NodeKind;
  using P = schema::PropertyId;
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (nodes == nullptr) return true;
  const std::uint32_t count = nodes->size();
  const auto has = [&](std::uint32_t i) { return nodes->Get(i)->world() && nodes->Get(i)->world()->size(); };
  // Per node: whether it states a property, or a track animates it.
  std::vector<char> distance(count, 0), brightness(count, 0), fades(count, 0);
  const auto states = [&](std::uint32_t i, P id) {
    if (id == P::Distance) distance[i] = 1;
    if (id == P::Brightness) brightness[i] = 1;
    if (id == P::LayerOpacity) fades[i] = 1;
  };
  for (std::uint32_t i = 0; i < count; ++i)
    if (const auto* props = nodes->Get(i)->properties())
      for (const schema::Property* p : *props) {
        const schema::Constant* c = p->value_as_Constant();
        if (!(c && c->values() && c->values()->size() == 1 && c->values()->Get(0) == 1 && p->id() != P::Distance)) states(i, p->id());
      }
  if (const auto* tracks = comp->tracks())
    for (const schema::Track* tr : *tracks)
      if (tr->node() < count && tr->clips() && tr->clips()->size()) states(tr->node(), tr->property());
  bool any = false;
  for (std::uint32_t i = 0; i < count && !any; ++i) any = has(i) || brightness[i];
  if (!any) return true;

  bool ok = true;
  const auto refuse = [&](const ir::DiagnosticCode& code, std::uint32_t i, const std::string& what) {
    ir::Diagnostic& x = d.add(code, what);
    Context ctx;
    ctx.node = i;
    locate(x, pkg, ctx);
    ok = false;
  };
  const auto kind = [&](std::uint32_t i) { return nodes->Get(i)->kind_type(); };
  const auto name = [&](std::uint32_t i) {
    return "node " + std::to_string(i) + " (" + schema::EnumNameNodeKind(kind(i)) + ")";
  };
  const auto parent = [&](std::uint32_t i) -> std::int64_t {
    const std::int32_t up = nodes->Get(i)->parent();
    return up < std::int32_t(i) ? up : -1;
  };
  const std::uint32_t view = comp->view_group();
  // Per node: on an in-world card; whether it shows as one with what is under it; the nearest node with entries at or
  // above it, and whether one of its entries stands in the world; whether it is in the view group.
  // Up from the leaves: a node with 3D content, one with entries and one of lattice lines at or below it.
  std::vector<char> card(count, 0), one(count, 0), viewed(count, 0), world(count, 0);
  std::vector<std::int64_t> layer(count, -1), solid_in(count, -1), layer_in(count, -1), lines_in(count, -1);
  std::vector<char> clipped(count, 0);
  std::optional<std::uint32_t> solid, camera;
  const std::vector<std::uint32_t> space = spaces_of(*comp);
  if (const std::int32_t c = scene_camera(*comp); c >= 0) camera = std::uint32_t(c);
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    const std::int64_t up = parent(i);
    card[i] = n.embedding() == schema::Embedding::Inherit ? up >= 0 && card[std::size_t(up)]
                                                          : n.embedding() == schema::Embedding::PlanarInWorld;
    if (shows_in_3d(kind(i)) || (card[i] && kind(i) != K::Group && kind(i) != K::Copies && shows_in_2d(kind(i)))) {
      solid_in[i] = i;
      if (!solid && space[i] == kWorldFrame) solid = i;
    }
    if (const schema::Path2D* path = n.kind_as_Path2D(); path && path->source_type() == schema::PathSource::LatticeLines) lines_in[i] = i;
    if (up >= 0 && (n.part() == schema::Part::Clip || n.part() == schema::Part::Mask)) clipped[std::size_t(up)] = 1;
    viewed[i] = i == view || (up >= 0 && viewed[std::size_t(up)]);
    world[i] = up >= 0 && world[std::size_t(up)];
    layer[i] = up >= 0 ? layer[std::size_t(up)] : -1;
    if (has(i)) {
      layer[i] = i;
      for (const schema::WorldLayer* e : *n.world()) world[i] = world[i] || e->stands() == schema::Stands::World;
    }
  }
  for (std::uint32_t i = count; i-- > 0;) {
    one[i] = nodes->Get(i)->isolate() || fades[i] || clipped[i] || nodes->Get(i)->blend() != schema::BlendMode::Normal;
    if (has(i)) layer_in[i] = i;
    if (const std::int64_t up = parent(i); up >= 0)
      for (auto* in : {&solid_in, &layer_in, &lines_in})
        if ((*in)[i] >= 0) (*in)[std::size_t(up)] = (*in)[i];
  }
  const auto* timing = comp->timing();
  const std::uint32_t intervals = timing && timing->intervals() ? timing->intervals()->size() : 0;
  const std::uint32_t cues = comp->cues() ? comp->cues()->size() : 0;
  // The planes in the world (WorldLayer.plane): which layers have one, their own or by lying on another; and that no layer
  // comes back to itself by its grounds.
  const auto on_plane = [&](std::uint32_t i) {
    return has(i) && std::any_of(nodes->Get(i)->world()->begin(), nodes->Get(i)->world()->end(), [](const schema::WorldLayer* e) { return e->plane() != schema::LayerPlane::Upright; });
  };
  std::vector<char> ground_state(count, 0);  // 1 on the way, 2 done
  const auto circle = [&](auto&& self, std::uint32_t i) -> bool {
    if (ground_state[i]) return ground_state[i] == 1;
    ground_state[i] = 1;
    bool found = false;
    if (has(i))
      for (const schema::WorldLayer* e : *nodes->Get(i)->world()) found = found || (e->on() < count && self(self, e->on()));
    ground_state[i] = 2;
    return found;
  };
  for (std::uint32_t i = 0; i < count; ++i)
    if (has(i) && !ground_state[i] && circle(circle, i)) refuse(ir::code("LAYER_INVALID"), i, name(i) + ", a layer, is on a ground that is on it in turn");

  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (brightness[i] && (solid_in[i] >= 0 || card[i]))
      refuse(ir::code("LAYER_UNSUPPORTED"), i,
             name(i) + " has a brightness and " + (card[i] ? "lies on an in-world card" : "holds 3D content, " + name(std::uint32_t(solid_in[i]))) +
                 "; a brightness acts on what is drawn in 2D on the screen. Light 3D content, or change its emission");
    if (brightness[i] && !world[i] && comp->finish() == schema::CompositionT{}.finish && !comp->laid_for())  // a view's scene has none, and shows it as white
      if (const auto* props = n.properties())
        for (const schema::Property* p : *props)
          if (const schema::Constant* c = p->id() == P::Brightness ? p->value_as_Constant() : nullptr;
              c && c->values() && c->values()->size() == 1 && c->values()->Get(0) > 1)
            refuse(ir::code("LAYER_INVALID"), i, name(i) + " has a brightness above 1 in a scene without a finish, and stands in no world; there what is flat has no light above white");
    // What a layer holds is painted by itself. How two layers stand to one another each frame says (frame_layers.cpp).
    if (const auto* by = n.order_by())
      for (const schema::OrderBy* e : *by) {
        if (e->node() >= count) continue;  // check_orders'
        const auto holder = [&](std::uint32_t at) { return parent(at) >= 0 ? layer[std::size_t(parent(at))] : -1; };
        if (holder(i) == holder(e->node())) continue;
        refuse(ir::code("LAYER_UNSUPPORTED"), i,
               name(i) + " is ordered by " + name(e->node()) + ", and the two do not lie in one layer; what a layer holds is painted by itself. "
                                                               "Order nodes that lie in the same one");
        break;
      }
    if (const schema::SoftPicture* soft = n.kind_as_SoftPicture(); soft && soft->source() < count && layer_in[soft->source()] >= 0)
      refuse(ir::code("LAYER_INVALID"), i, name(i) + " is the picture of " + name(soft->source()) + ", which holds " +
                                               name(std::uint32_t(layer_in[soft->source()])) +
                                               ", a layer with a place of its own before the camera; one picture cannot hold it");
    if (!has(i)) continue;
    const std::string what = name(i) + ", a layer (it has entries in Node.world),";
    if (!shows_in_2d(kind(i))) {
      refuse(ir::code("LAYER_INVALID"), i, what + " draws nothing in 2D");
      continue;
    }
    if (n.part() != schema::Part::Content)
      refuse(ir::code("LAYER_INVALID"), i, what + " is a " + schema::EnumNamePart(n.part()) + ", which shows only through what uses it");
    if (card[i])
      refuse(ir::code("LAYER_UNSUPPORTED"), i, what + " lies on an in-world card; a card's place in the world is its transform");
    else if (solid_in[i] >= 0)
      refuse(ir::code("LAYER_UNSUPPORTED"), i, what + " holds 3D content, " + name(std::uint32_t(solid_in[i])) +
                                                   "; 3D content stands in the world by its transform");
    else if (world[i] && solid)
      refuse(ir::code("LAYER_UNSUPPORTED"), i, what + " stands in the world of a scene with 3D content, " + name(*solid) +
                                                   ", which is not drawn yet");
    if (lines_in[i] >= 0)
      refuse(ir::code("LAYER_UNSUPPORTED"), i, what + " holds LatticeLines, " + name(std::uint32_t(lines_in[i])) +
                                                   ", whose lines are drawn for the frame's view");
    if (view < count && (!viewed[i] || i == view))
      refuse(ir::code("LAYER_INVALID"), i, what + " does not lie below the view group, node " + std::to_string(view));
    for (std::int64_t up = parent(i); up >= 0; up = parent(std::uint32_t(up))) {
      const std::uint32_t a = std::uint32_t(up);
      if (has(a)) {
        refuse(ir::code("LAYER_INVALID"), i, what + " lies inside another, " + name(a) + "; what is in a layer stands where the layer stands");
        break;
      }
      if (one[a] || nodes->Get(a)->part() != schema::Part::Content) {
        refuse(ir::code("LAYER_INVALID"), i, what + " lies under " + name(a) +
                                                 ", which makes one picture of what it holds (a clip, a mask, a blend, a "
                                                 "layer_opacity, an isolate). Put that on the layer, or give the entries to what holds it");
        break;
      }
    }
    if (world[i] && n.blend() != schema::BlendMode::Normal && n.blend() != schema::BlendMode::Plus && n.blend() != schema::BlendMode::Multiply)
      refuse(ir::code("LAYER_UNSUPPORTED"), i, what + " blends by " + schema::EnumNameBlendMode(n.blend()) +
                                                   "; a layer in the world blends by Normal, Plus or Multiply. Isolate a group "
                                                   "inside it around what is to blend by another");
    const auto& ways = *nodes->Get(i)->world();
    const bool own_place = std::ranges::any_of(ways, [](const schema::WorldLayer* e) {
      return e->stands() == schema::Stands::World && !(e->on() != kWorldFrame && e->on_as() == schema::OnLayer::Lies);
    });
    if (world[i] && own_place && !distance[i]) refuse(ir::code("LAYER_INVALID"), i, what + " stands in the world and states no distance");
    if (world[i]) {
      const schema::Camera* seen = camera ? nodes->Get(*camera)->kind_as_Camera() : nullptr;
      if (!seen)
        refuse(ir::code("LAYER_INVALID"), i, what + " stands in the world of a scene without a camera");
      else if (seen->projection() != schema::Projection::Perspective)
        refuse(ir::code("LAYER_INVALID"), i, what + " stands in the world before an orthographic camera, " + name(*camera) +
                                                 ", to which every distance looks alike; it needs a perspective one");
      else if (!(seen->frame_distance() > 0) || !std::isfinite(seen->frame_distance()))
        refuse(ir::code("LAYER_INVALID"), *camera, name(*camera) + " has a frame_distance that is not a number above 0");
    }
    if (const auto* props = n.properties())
      for (const schema::Property* p : *props)
        if (const schema::Constant* c = p->id() == P::WorldChoice ? p->value_as_Constant() : nullptr; c && c->values() && c->values()->size() == 1)
          if (const double v = c->values()->Get(0); !(v >= 0 && v <= n.world()->size() && v == std::floor(v)))
            refuse(ir::code("LAYER_INVALID"), i, what + " has a world_choice of " + std::to_string(v) + "; it is an integer from 0, plain flat, to " +
                                                     std::to_string(n.world()->size()) + ", the number of its entries");
    for (std::uint32_t k = 0; k < n.world()->size(); ++k) {
      const schema::WorldLayer& e = *n.world()->Get(k);
      const std::string entry = "entry " + std::to_string(k + 1) + " of " + name(i);
      const schema::TimeAnchor* at = e.laid_out_at();
      if (e.stands() > schema::Stands::MAX || e.shutter() > schema::LayerShutter::MAX)
        refuse(ir::code("LAYER_INVALID"), i, entry + " stands, or meets the shutter, in no way there is");
      if (!at)
        refuse(ir::code("LAYER_INVALID"), i, entry + " has no moment (laid_out_at) whose camera it is laid out for");
      else if (at->kind() > schema::TimeAnchorKind::MAX ||
               ((at->kind() == schema::TimeAnchorKind::IntervalStart || at->kind() == schema::TimeAnchorKind::IntervalEnd) && at->index() >= intervals) ||
               (at->kind() == schema::TimeAnchorKind::Cue && at->index() >= cues))
        refuse(ir::code("LAYER_INVALID"), i, entry + " is laid out at an interval or a cue the timing does not have");
      if (e.plane() > schema::LayerPlane::MAX || e.on_as() > schema::OnLayer::MAX) {
        refuse(ir::code("LAYER_INVALID"), i, entry + " is on a plane, or on another layer, in no way there is");
        continue;
      }
      const bool plane = e.plane() != schema::LayerPlane::Upright, grounded = e.on() != kWorldFrame, lies = e.on_as() == schema::OnLayer::Lies;
      if ((plane || grounded) && e.stands() != schema::Stands::World)
        refuse(ir::code("LAYER_INVALID"), i, entry + " is on a plane or on another layer and doesn't stand in the world, where these are");
      if (lies && !grounded) refuse(ir::code("LAYER_INVALID"), i, entry + " lies on another layer and names none");
      if (grounded && lies && !plane)
        refuse(ir::code("LAYER_INVALID"), i, entry + " lies on another layer's plane and is upright; its drawing gets there as seen or in plan");
      if (grounded && !lies && plane)
        refuse(ir::code("LAYER_INVALID"), i, entry + " stands on another layer and has a plane of its own; what stands is upright");
      if (grounded && (e.on() >= count || e.on() == i || !on_plane(e.on())))
        refuse(ir::code("LAYER_INVALID"), i, entry + " is on " + (e.on() < count ? name(e.on()) : "node " + std::to_string(e.on())) +
                                                 ", which is no other layer on a plane");
      if (grounded && !lies && n.blend() != schema::BlendMode::Normal && n.blend() != schema::BlendMode::Plus)
        refuse(ir::code("LAYER_UNSUPPORTED"), i, entry + " stands on a ground and blends by " + schema::EnumNameBlendMode(n.blend()) +
                                                     "; what stands on one blends by Normal or Plus");
      if (!plane && e.as_seen()) {
        // Back through those that each began as the one before was seen.
        std::uint32_t from = k;
        while (from > 0 && ways.Get(from)->as_seen() && ways.Get(from)->plane() == schema::LayerPlane::Upright) --from;
        if (ways.Get(from)->plane() != schema::LayerPlane::Upright && e.stands() != schema::Stands::World)
          refuse(ir::code("LAYER_UNSUPPORTED"), i, entry + " begins as " + (from + 1 == k ? "the entry before it" : "entry " + std::to_string(from + 1)) +
                                                       " is seen, on a plane, and leaves the world; a drawing in perspective can't be flat "
                                                       "or fixed yet. Lay it out anew there, or keep it in the world");
      }
      if (e.anchor() && !(std::isfinite(e.anchor()->x()) && std::isfinite(e.anchor()->y())))
        refuse(ir::code("LAYER_INVALID"), i, entry + " has an anchor that is not finite");
    }
  }
  return ok;
}

/// An orthographic camera's rays are parallel, so it has no lens to open: of Aperture it may state a constant 0.
bool check_lens(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using P = schema::PropertyId;
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes) return true;
  const auto parallel = [&](std::uint32_t i) {
    const schema::Camera* c = i < nodes->size() ? nodes->Get(i)->kind_as_Camera() : nullptr;
    return c && c->projection() == schema::Projection::Orthographic;
  };
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& what) {
    ir::Diagnostic& x = d.add(ir::code("LAYER_INVALID"), "node " + std::to_string(i) + " (Camera) is orthographic and " + what +
                                                             "; its rays are parallel, so nothing it sees is out of focus. An aperture "
                                                             "needs a perspective camera");
    Context ctx;
    ctx.node = i;
    locate(x, pkg, ctx);
    ok = false;
  };
  for (std::uint32_t i = 0; i < nodes->size(); ++i)
    if (const auto* props = parallel(i) ? nodes->Get(i)->properties() : nullptr)
      for (const schema::Property* p : *props) {
        if (p->id() != P::Aperture) continue;
        const schema::Constant* c = p->value_as_Constant();
        const bool one = c && c->values() && c->values()->size() == 1;
        if (!one || c->values()->Get(0) != 0) refuse(i, one ? "has an aperture of " + std::to_string(c->values()->Get(0)) : "computes an aperture");
      }
  if (const auto* tracks = comp->tracks())
    for (const schema::Track* tr : *tracks)
      if (tr->property() == P::Aperture && tr->clips() && tr->clips()->size() && parallel(tr->node())) refuse(tr->node(), "has its aperture animated");
  return ok;
}

/// A camera's Upright: Trackers, `lean` none of the others, and a table of three components.
bool check_uprights(const schema::ScenePackage& pkg, const PackageResources* resources, ir::Diagnostics& d) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Camera* c = nodes->Get(i)->kind_as_Camera();
    const schema::Upright* u = c ? c->upright() : nullptr;
    if (!u) continue;
    std::vector<std::uint32_t> of{u->azimuth(), u->elevation(), u->home(), u->said(), u->lean()};
    if (u->roll() != 0xFFFFFFFFu) of.push_back(u->roll());
    bool good = std::ranges::all_of(of, [&](std::uint32_t n) { return n < nodes->size() && nodes->Get(n)->kind_type() == schema::NodeKind::Tracker; });
    good = good && std::ranges::count(of, u->lean()) == 1 && u->table() && (!resources || u->table()->index() < resources->count);
    if (good && resources) {
      const auto table = sampled_table(resources->bytes(u->table()->index()));
      good = table && table->dims == 3;
    }
    if (good) continue;
    Context ctx;
    ctx.node = i;
    locate(d.add(ir::code("PACKAGE_INVALID"), "node " + std::to_string(i) + " (Camera): its Upright names Trackers, `lean` none of the others, "
                                                                            "and a SampledFunction of three components"),
           pkg, ctx);
    ok = false;
  }
  return ok;
}

/// The PlaceIn reads: of two 2D nodes.
bool check_places(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (!nodes || !comp->reads()) return true;
  for (std::uint32_t i = 0; i < nodes->size(); ++i)
    if (nodes->Get(i)->parent() >= std::int32_t(i)) return true;  // refused by another check
  bool ok = true;
  const auto solid = [&](std::uint32_t i) {
    if (nodes->Get(i)->kind_type() != schema::NodeKind::Group && !shows_in_2d(nodes->Get(i)->kind_type())) return true;
    std::int32_t m = std::int32_t(i);
    while (m >= 0 && nodes->Get(std::uint32_t(m))->embedding() == schema::Embedding::Inherit) m = nodes->Get(std::uint32_t(m))->parent();
    return m >= 0 && nodes->Get(std::uint32_t(m))->embedding() != schema::Embedding::Screen;
  };
  for (std::uint32_t r = 0; r < comp->reads()->size(); ++r) {
    const schema::Read& e = *comp->reads()->Get(r);
    if (e.channel() != schema::ReadChannel::PlaceIn || e.node() >= nodes->size() || e.frame() >= nodes->size()) continue;  // the shape's (read_entry_invalid)
    const auto refuse = [&](const std::string& what) {
      ir::Diagnostic& x = d.add(ir::code("LAYER_INVALID"), "Composition.reads[" + std::to_string(r) + "] asks for the place of node " + std::to_string(e.node()) +
                                                               " in node " + std::to_string(e.frame()) + ", " + what);
      Context ctx;
      ctx.node = e.node();
      locate(x, pkg, ctx);
      ok = false;
    };
    if (const bool lamp = solid(e.node()); lamp || solid(e.frame()))
      refuse("and node " + std::to_string(lamp ? e.node() : e.frame()) + " is not drawn in 2D on the screen; in 3D, World reads give places");
  }
  return ok;
}

// ------------------------------------------------------------------ surfaces coloured by value (C5)

/// What a ColorBy holds (package.fbs). Its formula, an expression, is checked with the others.
std::string shortest(double v);

bool check_colors(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using V = schema::SurfaceValue;
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Surface* s = nodes->Get(i)->kind_as_Surface();
    const schema::ColorBy* c = s ? s->color_by() : nullptr;
    if (!c) continue;
    const auto refuse = [&](const std::string& what) {
      Context ctx;
      ctx.node = i;
      locate(d.add(ir::code("SURFACE_COLOR_INVALID"), "node " + std::to_string(i) + "'s colour by value " + what), pkg, ctx);
      ok = false;
    };
    const bool formula = c->value() == V::Formula, vertex = c->value() == V::Vertex;
    if (c->value() > V::MAX || c->interpolation() > schema::Interpolation::MAX) refuse("names no value or no way to mix");
    if (formula != (c->formula() != 0xFFFFFFFFu)) refuse(formula ? "has no formula" : "has a formula that nothing reads");
    if ((formula && !s->source_as_ParametricSurface()) || (vertex && !s->source_as_MeshResource() && !s->source_as_SampledMesh()))
      refuse("reads " + std::string(schema::EnumNameSurfaceValue(c->value())) + ", which a surface of this kind has not");
    const schema::SampledMesh* sampled = s->source_as_SampledMesh();
    if (sampled && vertex ? !sampled->values() || c->of() >= sampled->values()->size() : c->of() != 0) refuse("names none of its mesh's values");
    if (sampled && c->automatic()) refuse("leaves its range to the build, which reads no samples: whoever writes them knows it");
    if (!std::isfinite(c->low()) || !std::isfinite(c->high()) || (c->automatic() && (c->low() != 0 || c->high() != 0)))
      refuse("has a range that is not finite, or one beside the build's");
    const auto* palette = c->palette();
    if (c->scale() != 0xFFFFFFFFu) {
      if (c->scale() >= nodes->size() || !nodes->Get(c->scale())->kind_as_ColorScale()) refuse("comes from node " + std::to_string(c->scale()) + ", which is no ColorScale");
      if ((palette && palette->size()) || c->interpolation() != schema::Interpolation::OkLab || c->automatic() || c->low() != 0 || c->high() != 0)
        refuse("comes from a scale, and has colours, a mix or a range of its own beside it");
      continue;
    }
    if (!palette || palette->size() == 0) refuse("has no colours");
    double last = 0;
    for (std::uint32_t k = 0; palette && k < palette->size(); ++k) {
      const schema::PaletteStop& p = *palette->Get(k);
      const auto unit = [](double v) { return v >= 0 && v <= 1; };
      if (!(p.place() >= last && p.place() <= 1) || !unit(p.color().x()) || !unit(p.color().y()) || !unit(p.color().z())) {
        refuse("has a place or a colour outside [0, 1], or a place before the one it follows (colour " + std::to_string(k) + ")");
        break;
      }
      last = p.place();
    }
  }
  return ok;
}

/// Of a mesh whose points are given over time (package.fbs SampledMesh), all but its mesh, which is a resource's to check.
bool check_shapes(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Surface* f = nodes->Get(i)->kind_as_Surface();
    const schema::SampledMesh* s = f ? f->source_as_SampledMesh() : nullptr;
    if (!s) continue;
    const auto refuse = [&](const std::string& what) {
      Context ctx;
      ctx.node = i;
      locate(d.add(ir::code("SURFACE_MESH_INVALID"), "node " + std::to_string(i) + ", a mesh whose points are given over time, " + what), pkg, ctx);
      ok = false;
    };
    if (!s->samples() || !s->samples()->size()) refuse("has no sample");
    if (s->sample_step() <= 0) refuse("has samples " + std::to_string(s->sample_step()) + " flicks apart");
    if (s->between() > schema::ShapeBetween::MAX) refuse("goes from one sample to the next in no way there is");
    if (!(s->uv_area() >= 0) || !std::isfinite(s->uv_area())) refuse("has no such area of u and v as it says");
    const auto* props = nodes->Get(i)->properties();
    if (!props || std::ranges::none_of(*props, [](const schema::Property* p) { return p->id() == schema::PropertyId::SampleTime; }))
      refuse("does not say where along its samples it stands (SampleTime)");
    std::set<std::string_view> named;
    for (std::uint32_t k = 0; s->values() && k < s->values()->size(); ++k)
      if (const auto* v = s->values()->Get(k); v->size() == 0 || !named.insert(v->string_view()).second) refuse("has two values of one name, or one without a name");
    if (named.size() > 4) refuse("has more than 4 values at each point");
    for (std::uint32_t k = 0; s->samples() && k < s->samples()->size(); ++k) {
      const schema::ShapeSample& at = *s->samples()->Get(k);
      const std::string which = "sample " + std::to_string(k) + " ";
      if (s->mesh() ? at.mesh() != kNone || at.count() || at.triangles() : !at.count() || !at.triangles()) refuse(which + (s->mesh() ? "has faces of its own beside those of all" : "has no points or no faces"));
      if (!s->mesh()) {
        if (!pkg.blobs() || at.mesh() >= pkg.blobs()->size()) refuse(which + "has faces that are not in the package's blob table");
        else if (const auto* role = pkg.blobs()->Get(at.mesh())->role(); !role || role->string_view() != "faces") refuse(which + "has faces in a blob of another role than \"faces\"");
      }
      if (!pkg.blobs() || at.points() >= pkg.blobs()->size()) refuse(which + "is not in the package's blob table");
      else if (const auto* role = pkg.blobs()->Get(at.points())->role(); !role || role->string_view() != "shape") refuse(which + "is a blob of another role than \"shape\"");
      const auto below = [](double low, double high) { return std::isfinite(low) && std::isfinite(high) && low <= high; };
      if (!at.low() || !at.high() || !below(at.low()->x(), at.high()->x()) || !below(at.low()->y(), at.high()->y()) || !below(at.low()->z(), at.high()->z()))
        refuse(which + "has no box round it");
      if (const schema::Vec3* v = at.fastest(); v && !(below(0, v->x()) && below(0, v->y()) && below(0, v->z()))) refuse(which + "goes at a speed that is none");
      if (!ok) break;
    }
  }
  return ok;
}

/// Where a surface's points go from its source's (package.fbs Surface.bend).
bool check_bends(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Surface* s = nodes->Get(i)->kind_as_Surface();
    if (!s || !s->bend()) continue;
    const auto refuse = [&](const ir::DiagnosticCode& code, const std::string& what) {
      Context ctx;
      ctx.node = i;
      locate(d.add(code, "node " + std::to_string(i) + what), pkg, ctx);
      ok = false;
    };
    if (!s->bend()->outputs() || s->bend()->outputs()->size() != 3) refuse(ir::code("PACKAGE_INVALID"), ": a surface's bend gives an x, a y and a z");
    if (s->source_as_SkinnedMesh()) refuse(ir::code("NOT_DRAWN_YET"), " is bent by a rig, and nothing bends that further yet");
    if (s->source_as_MeshResource())
      refuse(ir::code("NOT_DRAWN_YET"), " is a mesh that is bent, which is drawn from a SampledMesh of one sample, the same points in a block: write it as one");
  }
  return ok;
}

/// What a surface's images are (package.fbs SurfaceMap). What a mesh must bring for them is its resource's (scene.cpp).
bool check_maps(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using M = schema::SurfaceMapKind;
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  bool ok = true;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const auto refuse = [&](const std::string& what, const ir::DiagnosticCode& code) {
      Context ctx;
      ctx.node = i;
      locate(d.add(code, "node " + std::to_string(i) + what), pkg, ctx);
      ok = false;
    };
    const auto invalid = [&](const std::string& what) { refuse(what, ir::code("SURFACE_MAP_INVALID")); };
    const schema::Surface* s = nodes->Get(i)->kind_as_Surface();
    if (!s) continue;
    std::int32_t last = -1;
    for (std::uint32_t k = 0; s->maps() && k < s->maps()->size(); ++k) {
      const schema::SurfaceMap& m = *s->maps()->Get(k);
      if (m.kind() > M::MAX || std::int32_t(m.kind()) <= last) {
        invalid(" has an image of no kind there is, two of a kind, or images out of the order of their kinds");
        break;
      }
      last = std::int32_t(m.kind());
      const std::string what = "'s " + std::string(schema::EnumNameSurfaceMapKind(m.kind())) + " image ";
      const schema::PaintUse* use = m.paint();
      if (!use || use->node() >= nodes->size()) {
        invalid(what + "names no definition");
        continue;
      }
      const schema::ImagePaint* image = nodes->Get(use->node())->kind_as_ImagePaint();
      if (!image) {
        refuse(what + "is a " + schema::EnumNameNodeKind(nodes->Get(use->node())->kind_type()) +
                   "; of the paints only an ImagePaint can lie on a surface yet", ir::code("PAINT_UNSUPPORTED"));
        continue;
      }
      if (image->tinted() || use->unit() != schema::PaintUnit::User) invalid(what + "is tinted, or lies in a box: a surface has neither");
      if (use->place())
        for (const double v : *use->place()->m())
          if (!std::isfinite(v)) {
            invalid(what + "has a place that is not finite");
            break;
          }
      const bool leans = m.kind() == M::Normal, shades = m.kind() == M::Occlusion;
      if (!(m.strength() >= 0) || !std::isfinite(m.strength()) || (shades && m.strength() > 1) || (!leans && !shades && m.strength() != 1))
        invalid(what + "has a strength of " + shortest(m.strength()) + (leans ? "; one is 0 or more" : shades ? "; one is from 0 to 1" : ", which only a normal and an occlusion have"));
      if (m.alpha() && m.kind() != M::Color) invalid(what + "gives an alpha, which only a Color does");
      if (m.uv_set() > (s->source_as_MeshResource() ? 1 : 0)) invalid(what + "lies by a set of coordinates the surface does not have");
      if (m.kind() == M::Color && s->color_by()) invalid(what + "stands beside a colour by value, which is the surface's colour");
    }
    if (!(s->lights_others() >= 0 && std::isfinite(s->lights_others()))) invalid(" throws " + shortest(double(s->lights_others())) + " times what is seen of its glow, which is not 0 or more");
    if (s->source_as_SampledMesh() && s->maps() && std::ranges::any_of(*s->maps(), [](const auto* m) { return m->kind() == M::CoatNormal || m->kind() == M::Anisotropy; }))
      refuse(" is a mesh whose points are given over time and has an image of its coat's or its grain's directions on it (CoatNormal, Anisotropy), which no renderer works out there yet", ir::code("NOT_DRAWN_YET"));
    const bool cuts = s->maps() && std::any_of(s->maps()->begin(), s->maps()->end(), [](const schema::SurfaceMap* m) { return m->kind() == M::Cut; });
    if (cuts ? !(s->cut() > 0 && s->cut() <= 1) : s->cut() != 0)
      invalid(cuts ? " is cut out where an opacity is below " + shortest(s->cut()) + ", which is not over 0 and at most 1"
                  : std::string(" has a cut and no Cut image"));
  }
  return ok;
}

/// Who is cut by what (package.fbs Cutter, Node.cut_by).
bool check_cuts(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using K = schema::NodeKind;
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (!nodes) return true;
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& what, const ir::DiagnosticCode& code) {
    Context ctx;
    ctx.node = i;
    locate(d.add(code, "node " + std::to_string(i) + " (" + schema::EnumNameNodeKind(nodes->Get(i)->kind_type()) + ")" + what), pkg, ctx);
    ok = false;
  };
  std::vector<std::vector<std::uint32_t>> cuts(nodes->size());  // that act on each, ascending
  std::vector<char> copied(nodes->size(), 0);  // it lies below a Copies
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (const schema::Cutter* c = n.kind_as_Cutter(); c && c->shape() > schema::CutterShape::MAX)
      refuse(i, " has a shape that is none of the four", ir::code("CUT_INVALID"));
    if (const schema::Surface* s = n.kind_as_Surface(); s && s->body_with() != kNone) {
      const std::uint32_t first = s->body_with();
      const schema::Surface* f = first < i ? nodes->Get(first)->kind_as_Surface() : nullptr;
      if (!f || !f->body() || f->body_with() != kNone || s->body())
        refuse(i, " bounds a body with node " + std::to_string(first) + ", which is no earlier Surface with a body of its own", ir::code("CUT_INVALID"));
    }
    std::vector<std::uint32_t>& by = cuts[i];
    if (n.parent() >= 0 && std::uint32_t(n.parent()) < i) by = cuts[std::uint32_t(n.parent())];
    for (std::uint32_t k = 0; n.cut_by() && k < n.cut_by()->size(); ++k) {
      const std::uint32_t c = n.cut_by()->Get(k);
      if (c >= nodes->size() || nodes->Get(c)->kind_type() != K::Cutter)
        refuse(i, " is cut by node " + std::to_string(c) + ", which is no Cutter", ir::code("CUT_INVALID"));
      else if (std::ranges::find(*n.cut_by(), c) != n.cut_by()->begin() + k)
        refuse(i, " names the Cutter " + std::to_string(c) + " twice", ir::code("CUT_INVALID"));
      else if (!std::ranges::binary_search(by, c))
        by.insert(std::ranges::upper_bound(by, c), c);
    }
    copied[i] = n.kind_as_Copies() || (n.parent() >= 0 && std::uint32_t(n.parent()) < i && copied[std::uint32_t(n.parent())]);
    if (const schema::Surface* s = n.kind_as_Surface(); s && s->body_with() != kNone && s->body_with() < i && cuts[s->body_with()] != by)
      refuse(i, " bounds a body with node " + std::to_string(s->body_with()) + ", which other Cutters act on", ir::code("CUT_INVALID"));
    if (by.empty()) continue;
    const K kind = n.kind_type();
    if (kind == K::Surface && by.size() > 4)
      refuse(i, " is cut by " + std::to_string(by.size()) + " Cutters; four can act on one surface", ir::code("CUT_UNSUPPORTED"));
    if (const schema::Surface* s = n.kind_as_Surface(); s && s->source_as_SampledMesh() && (s->body() || s->body_with() != kNone))
      refuse(i, " bounds a body and its points are given over time, and such a one can't be cut yet; one that is a sheet can", ir::code("CUT_UNSUPPORTED"));
    if (kind == K::Surface && copied[i]) refuse(i, " is copied for the rows of a table below a node that is cut, and copies can't be cut yet", ir::code("CUT_UNSUPPORTED"));
    if (const schema::Surface* s = n.kind_as_Surface(); s && s->bend())
      refuse(i, " is bent below a node that is cut, and what is cut can't be bent yet", ir::code("CUT_UNSUPPORTED"));
    else if (s && s->source_as_SampledMesh())
      refuse(i, " is a mesh whose points are given over time below a node that is cut, and such a mesh can't be cut yet", ir::code("CUT_UNSUPPORTED"));
    if (kind == K::Path2D || kind == K::Text || kind == K::Equation || kind == K::Glyph || kind == K::VolumeField || kind == K::Lines)
      refuse(i, std::string(" is ") + (kind == K::VolumeField ? "a density" : kind == K::Lines ? "of lines in space" : "drawn in 2D") + " below a node that is cut, and only solids can be cut yet",
             ir::code("CUT_UNSUPPORTED"));
  }
  return ok;
}

/// What lies painted on surfaces (package.fbs SurfaceMark). What it lies on, and whether that can be drawn, is the evaluator's (Preparer::marks).
bool check_marks(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  bool ok = true;
  const auto* timing = comp ? comp->timing() : nullptr;
  const std::uint32_t intervals = timing && timing->intervals() ? timing->intervals()->size() : 0, cues = comp && comp->cues() ? comp->cues()->size() : 0;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    const schema::SurfaceMark* m = n.kind_as_SurfaceMark();
    if (!m) continue;
    const auto refuse = [&](const std::string& what, const ir::DiagnosticCode& code) {
      Context ctx;
      ctx.node = i;
      locate(d.add(code, "node " + std::to_string(i) + " (" + schema::EnumNameNodeKind(n.kind_type()) + ")" + what), pkg, ctx);
      ok = false;
    };
    const auto invalid = [&](const std::string& what) { refuse(what, ir::code("MARK_INVALID")); };
    const auto later = [&](const std::string& what) { refuse(what, ir::code("NOT_DRAWN_YET")); };
    const auto named = [&](const flatbuffers::Vector<std::uint32_t>* of) {
      if (!of) return;
      if (!of->size()) invalid(" names none of the things that it lies on");
      for (const std::uint32_t t : *of)
        if (t >= nodes->size()) invalid(" lies on node " + std::to_string(t) + ", which there is not");
    };
    if (m->on()) named(m->on()->only()), named(m->on()->but());
    const auto unknown = [&](const schema::TimeAnchor* at) {
      return at && (at->kind() > schema::TimeAnchorKind::MAX ||
                    ((at->kind() == schema::TimeAnchorKind::IntervalStart || at->kind() == schema::TimeAnchorKind::IntervalEnd) && at->index() >= intervals) ||
                    (at->kind() == schema::TimeAnchorKind::Cue && at->index() >= cues));
    };
    if (unknown(m->laid_at())) invalid(" is laid at an interval or a cue that the timing does not have");
    const auto surface = [&](std::uint32_t t) { return t < nodes->size() && nodes->Get(t)->kind_type() == schema::NodeKind::Surface; };
    const auto way = [](const flatbuffers::Vector<double>* v) { return v && v->size() == 12 && std::ranges::all_of(*v, [](double x) { return std::isfinite(x); }); };
    if (m->laid())
      for (const schema::LaidOn* l : *m->laid())
        if (!surface(l->on()) || !way(l->way())) invalid(" says how node " + std::to_string(l->on()) + " stood, which is no Surface, or not by twelve numbers");
    if (m->taken())
      for (const schema::TakenAlong* t : *m->taken())
        if (!t->on() || !t->on()->size() || !std::ranges::all_of(*t->on(), surface) || unknown(t->since()) || unknown(t->until()) ||
            (t->way() ? !way(t->way()) : t->by() >= nodes->size() || nodes->Get(t->by())->kind_type() != schema::NodeKind::SurfaceMark))
          invalid(" is taken along by what is no SurfaceMark and no twelve numbers, with what is no Surface, or at a moment that the timing does not have");
    if (n.blend() != schema::BlendMode::Normal && n.blend() != schema::BlendMode::Multiply)
      invalid(std::string(" blends by ") + schema::EnumNameBlendMode(n.blend()) + "; a mark lies over what is below it or multiplies it");
    if (m->sides() > schema::MarkSides::MAX) invalid(" lies on no side there is");
    if (!(m->soft() >= 0 && std::isfinite(m->soft()))) invalid(" has an edge that fades over " + shortest(m->soft()) + ", which is not 0 or more");
    if (m->shader() != kNone) later(" wears a shader, which nothing draws on a mark yet");
    const schema::Thrown* t = m->source_as_Thrown();
    if (m->source_type() == schema::MarkSource::NONE || (m->source_type() == schema::MarkSource::Thrown && !t)) invalid(" says nothing of where it lies");
    else if (!t) later(m->source_type() == schema::MarkSource::Along ? " lies along a curve, which nothing draws yet" : " lies by a formula of the place, which nothing draws yet");
    if (t) {
      if (t->lay() > schema::MarkLay::MAX) invalid(" is thrown in no way there is");
      else if (t->lay() != schema::MarkLay::Flat) later(t->lay() == schema::MarkLay::Round ? " lies round an axis, which nothing draws yet" : " is thrown from a point, which nothing draws yet");
      if (const schema::Vec2* s = t->size(); s && !(s->x() > 0 && s->y() > 0 && std::isfinite(s->x()) && std::isfinite(s->y())))
        invalid(" is " + shortest(s->x()) + " by " + shortest(s->y()) + " units large, which are not two lengths above 0");
      if (!(t->near() < t->far())) invalid(" counts from " + shortest(t->near()) + " to " + shortest(t->far()) + " along its throw, which is nowhere");
      if (!(t->full() >= 0 && t->full() <= t->none() && t->none() <= 3.1415926536)) invalid(" fades from an angle of " + shortest(t->full()) + " to " + shortest(t->none()) + ", which do not follow one another from 0 to pi");
    }
    for (std::uint32_t k = 0; m->maps() && k < m->maps()->size(); ++k) {
      const schema::SurfaceMap& map = *m->maps()->Get(k);
      if (map.kind() != schema::SurfaceMapKind::Color) {
        map.kind() > schema::SurfaceMapKind::MAX ? invalid(" has an image of no kind there is") : later("'s " + std::string(schema::EnumNameSurfaceMapKind(map.kind())) + " image is drawn by nothing yet; its Color image is");
        continue;
      }
      if (k) invalid(" has two images of its colour");
      if (t && !t->size()) invalid(" has an image and no size for it");
      const schema::PaintUse* use = map.paint();
      const schema::ImagePaint* image = use && use->node() < nodes->size() ? nodes->Get(use->node())->kind_as_ImagePaint() : nullptr;
      if (!use || use->node() >= nodes->size()) {
        invalid("'s image names no definition");
      } else if (!image) {
        refuse(std::string("'s image is a ") + schema::EnumNameNodeKind(nodes->Get(use->node())->kind_type()) + "; of the paints only an ImagePaint can lie on a surface yet", ir::code("PAINT_UNSUPPORTED"));
      } else {
        if (image->tinted() || use->unit() != schema::PaintUnit::User) invalid("'s image is tinted, or lies in a box: a surface has neither");
        if (use->place() && !std::ranges::all_of(*use->place()->m(), [](double v) { return std::isfinite(v); })) invalid("'s image has a place that is not finite");
      }
      if (map.strength() != 1 || map.uv_set() != 0) invalid("'s image has a strength, or a set of coordinates, which it has not");
    }
  }
  return ok;
}

/// What a clear solid is (package.fbs ClearBody). What its mesh must not bring is its resource's (scene.cpp).
bool check_clear(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  bool ok = true;
  std::vector<std::uint8_t> below(nodes ? nodes->size() : 0);  // 1: a Copies stands above it, 2: something that is cut
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    if (n.parent() >= 0 && std::uint32_t(n.parent()) < i) below[i] = below[std::uint32_t(n.parent())];
    below[i] |= (n.kind_as_Copies() ? 1 : 0) | (n.cut_by() && n.cut_by()->size() ? 2 : 0);
    const schema::Surface* s = n.kind_as_Surface();
    const schema::ClearBody* c = s ? s->clear() : nullptr;
    if (!c) continue;
    const auto refuse = [&](const std::string& what) {
      Context ctx;
      ctx.node = i;
      locate(d.add(ir::code("SURFACE_CLEAR_INVALID"), "node " + std::to_string(i) + " is a clear solid " + what), pkg, ctx);
      ok = false;
    };
    if (!(c->ior() >= 1 && c->ior() <= 4)) refuse("that bends light by " + shortest(c->ior()) + "; an index is from 1, air's, to 4");
    if (!(c->depth() >= 0) || !std::isfinite(c->depth())) refuse("with a depth of " + shortest(c->depth()) + "; one is over 0, or 0 for the body's own");
    if (c->depth() == 0 && !c->thin() && (s->source_as_ParametricSurface() || s->source_as_SampledMesh()))
      refuse(std::string(s->source_as_SampledMesh() ? "whose points are given over time" : "given by a formula") + " and without a depth: only a mesh has a mean thickness of its own");
    const char* beside = s->color_by() ? "a colour by value" : s->lines() ? "lines" : s->maps() && s->maps()->size() ? "images" :
                         s->shader() != 0xFFFFFFFFu ? "a shader's material" : nullptr;
    // What follows light through a body knows where each stands and that its skin is whole.
    if (!c->thin() && (below[i] & 1)) refuse("below a Copies, and one of those can't be copied yet");
    if (!c->thin() && (below[i] & 2)) refuse("below a node that is cut, and one of those can't be cut yet");
    if (!c->thin() && s->bend()) refuse("that is bent, which it can't be yet");
    if (beside) refuse(std::string("with ") + beside + " on it: it has one colour all through, and nothing on it");
  }
  return ok;
}

/// What a package of this schema can state of its 3D light and nothing draws or measures yet. Whoever draws one takes it out of here.
bool check_not_drawn_yet(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  using P = schema::PropertyId;
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& what) {
    Context ctx;
    ctx.node = i;
    locate(d.add(ir::code("NOT_DRAWN_YET"), "node " + std::to_string(i) + what), pkg, ctx);
    ok = false;
  };
  const auto later = [](P id) { return id == P::InsideShare; };
  const auto states = [&](std::uint32_t i, P id) { refuse(i, " states " + std::string(property_info(id)->name) + ", which nothing draws yet"); };
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    if (const auto* props = nodes->Get(i)->properties())
      for (const schema::Property* p : *props)
        if (later(p->id())) states(i, p->id());
    const schema::Surface* s = nodes->Get(i)->kind_as_Surface();
    if (!s) continue;
    for (std::uint32_t k = 0; s->maps() && k < s->maps()->size(); ++k)
      if (s->maps()->Get(k)->kind() == schema::SurfaceMapKind::Inside) refuse(i, " has an Inside image, which nothing draws yet");
    if (s->strand() || s->scale_tilt() != 0.035) refuse(i, " is a strand of hair, which nothing draws yet");
  }
  if (const auto* tracks = comp ? comp->tracks() : nullptr)
    for (const schema::Track* t : *tracks)
      if (nodes && t->node() < nodes->size() && t->clips() && t->clips()->size() && later(t->property())) states(t->node(), t->property());
  return ok;
}

// ------------------------------------------------------------------ V8's members (C3 Z6)

/// Whether a table's field holds anything but its default: a scalar unequal to the schema's default, or an
/// offset (a union's value, a vector, a string) present. A default stated explicitly reads as absent.
bool member_used(const reflection::Field& f, const flatbuffers::Table& t) {
  const reflection::BaseType bt = f.type()->base_type();
  if (flatbuffers::IsInteger(bt)) return flatbuffers::GetAnyFieldI(t, f) != f.default_integer();
  if (flatbuffers::IsFloat(bt)) return !(flatbuffers::GetAnyFieldF(t, f) == f.default_real());
  return t.GetOptionalFieldOffset(f.offset()) != 0;
}

/// The Value union's type in table `t` when field `f` is a Value union (its type field is id - 1), else NONE.
schema::Value value_type(const reflection::Object& o, const reflection::Field& f, const flatbuffers::Table& t) {
  if (f.type()->base_type() != reflection::Union ||
      ir::schema().enums()->Get(f.type()->index())->name()->string_view() != "palladion.schema.Value")
    return schema::Value::NONE;
  for (const reflection::Field* tf : *o.fields())
    if (tf->id() + 1 == f.id()) return schema::Value(t.GetField<std::uint8_t>(tf->offset(), 0));
  return schema::Value::NONE;
}

/// Whether a table holds member `f`: a union with a type or a value, else as member_used.
bool holds(const reflection::Object& o, const reflection::Field& f, const flatbuffers::Table& t) {
  if (f.type()->base_type() == reflection::Union && value_type(o, f, t) != schema::Value::NONE) return true;
  return member_used(f, t);
}

bool is_container(const schema::Node& n) {
  return n.kind_type() == schema::NodeKind::FlexContainer || n.kind_type() == schema::NodeKind::GridContainer;
}

/// A node as a message names it: its type name, its key, its index.
std::string node_named(const schema::Composition& comp, std::uint32_t i) {
  return ir::named(*comp.nodes()->Get(i), i);
}

/// A redraw slot's alternates' count.
std::uint32_t slot_alternates(const schema::Node& n) {
  const auto* alts = n.kind_as_Path2D()->source_as_PathChoice()->alternates();
  return alts ? alts->size() : 0;
}

/// Whether `v` is an integer k with 0 <= k <= n: a value a slot's Choice may hold (0 the empty choice).
bool slot_value(double v, std::uint32_t n) { return std::isfinite(v) && v >= 0 && v <= double(n) && v == std::floor(v); }

/// The first sample of each baked StepClip on a discrete property that picks none of the entries its node has: `of(i)`
/// is node i's number of them, or nothing for a node whose samples are not asked about. `bad` also takes its frame (-1
/// where the spans are not solved).
template <class Of, class Bad>
void each_unpicked_sample(const schema::ScenePackage& pkg, const PackageResources* resources, schema::PropertyId id,
                          Of&& of, Bad&& bad) {
  const schema::Composition& comp = *pkg.composition();
  const auto* tracks = comp.tracks();
  const auto* rows = resources && pkg.baked() ? pkg.baked()->tracks() : nullptr;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  for (std::uint32_t k = 0; rows && k < rows->size(); ++k) {
    const schema::BakedTrack& row = *rows->Get(k);
    if (!tracks || row.track() >= tracks->size() || !row.data()) continue;  // the loader names it
    const schema::Track& tr = *tracks->Get(row.track());
    if (tr.property() != id || tr.node() >= comp.nodes()->size()) continue;
    const std::optional<std::uint32_t> n = of(tr.node());
    if (!n || !tr.clips() || row.clip() >= tr.clips()->size()) continue;
    const schema::Clip& clip = *tr.clips()->Get(row.clip());
    if (clip.content_type() != schema::ClipContent::StepClip || row.data()->index() >= resources->count) continue;
    const auto bytes = resources->bytes(row.data()->index());
    flatbuffers::Verifier verifier(bytes.data(), bytes.size());
    if (!verifier.VerifyBuffer<schema::BakedTrackData>(nullptr)) continue;  // the loader names it
    const auto* values = flatbuffers::GetRoot<schema::BakedTrackData>(bytes.data())->values();
    for (std::uint32_t j = 0; values && j < values->size(); ++j)
      if (const double v = values->Get(j); !slot_value(v, *n)) {
        bad(tr.node(),
            node_named(comp, tr.node()) + ": Composition.tracks[" + std::to_string(row.track()) + "].clips[" +
                std::to_string(row.clip()) + "]'s sample " + std::to_string(j) + " is " + shortest(v),
            *n, reinterpret_cast<const flatbuffers::Table*>(clip.provenance()),
            solved && clip.interval() < solved->size() ? solved->Get(clip.interval())->start() + std::int64_t(j) : -1);
        break;
      }
  }
}

std::atomic<std::uint64_t> g_points_scans{0};  // points_scans()

/// Whether every value is finite: its exponent bits not all set, tested branch-free over the whole span
/// so the loop vectorises (a pool's points are hundreds of megabytes).
bool all_finite(std::span<const double> values) {
  constexpr std::uint64_t kExponent = 0x7FF0000000000000u;
  std::uint64_t any = 0;
  for (const double v : values) any |= std::uint64_t((std::bit_cast<std::uint64_t>(v) & kExponent) == kExponent);
  return any == 0;
}

/// check_redraw_slots (validate.h). What package.fbs PathChoice refuses (C3's redraw floor), PACKAGE_INVALID naming the slot: an alternate
/// whose PathData has no points; a value that is not finite in an alternate's place or points; on the
/// Path2D a dash, a trim_mode other than Proportion, a TrimStart or TrimEnd base off its default (0, 1),
/// or a TrimStart, TrimEnd, DashOffset or Geometry track with a clip (a path operation or a warp on a
/// slot); on a slot's Choice a clip that is not a StepClip, and
/// a StepClip sample (its BakedTrackData values, Baked.tracks) that is not an integer from 0 to the
/// number of alternates. The checks of points and samples read the package's resources, where they are
/// given (validate_expressions at build and at load); check_choices checks the Choice's base. And a
/// StepClip whose sample_mode SampleMode does not declare (the container's load refuses it first).
bool redraw_slots(const schema::ScenePackage& pkg, ir::Diagnostics& d, const PackageResources* resources) {
  bool ok = true;
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (nodes == nullptr) return true;
  const std::uint32_t count = nodes->size();
  auto refuse = [&](std::uint32_t node, const std::string& why, const flatbuffers::Table* provenance = nullptr) {
    ir::Diagnostic& x = d.add(ir::code("PACKAGE_INVALID"), why);
    Context ctx;
    ctx.node = node;
    ctx.provenance = provenance;
    locate(x, pkg, ctx);
    ok = false;
  };
  constexpr const char* kFloor = " (C3's redraw floor)";
  std::vector<char> slot(count, 0);
  bool any = false;
  for (std::uint32_t i = 0; i < count; ++i) any = (slot[i] = is_slot(*nodes->Get(i))) || any;

  // A StepClip's sample_mode, on any node.
  const auto* tracks = comp->tracks();
  for (std::uint32_t t = 0; tracks && t < tracks->size(); ++t) {
    const schema::Track& tr = *tracks->Get(t);
    for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
      const schema::Clip& clip = *tr.clips()->Get(c);
      const schema::StepClip* step = clip.content_as_StepClip();
      if (step == nullptr || step->sample_mode() == schema::SampleMode::Mix ||
          step->sample_mode() == schema::SampleMode::Hold)
        continue;
      refuse(tr.node(),
             "Composition.tracks[" + std::to_string(t) + "].clips[" + std::to_string(c) + "]: a StepClip's sample_mode is " +
                 std::to_string(unsigned(step->sample_mode())) + ", not a member of SampleMode",
             reinterpret_cast<const flatbuffers::Table*>(clip.provenance()));
    }
  }
  if (!any) return ok;

  // Each slot's own members: its alternates, its stroke's path operations.
  std::vector<char> checked_resource;  // resources whose points were checked here (a pool names one many times)
  if (resources) checked_resource.assign(resources->count, 0);
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!slot[i]) continue;
    const schema::Node& n = *nodes->Get(i);
    const schema::Path2D& path = *n.kind_as_Path2D();
    const std::string name = node_named(*comp, i) + ": a redraw slot's ";
    const auto* alts = path.source_as_PathChoice()->alternates();
    for (std::uint32_t k = 0; alts && k < alts->size(); ++k) {
      const schema::PathAlt& alt = *alts->Get(k);
      const std::string at = "alternates[" + std::to_string(k) + "]";
      for (std::uint32_t j = 0; j < 6; ++j)
        if (const double v = alt.place().m()->Get(j); !std::isfinite(v)) {
          refuse(i, name + at + ".place holds " + shortest(v) + " (term " + std::to_string(j) +
                        "), not finite: a placement is finite" + kFloor);
          break;
        }
      if (resources == nullptr) continue;
      const std::uint32_t r = alt.data().index();
      if (r >= resources->count) continue;  // check_geometry_resources and the loader name it
      const auto bytes = resources->bytes(r);
      flatbuffers::Verifier verifier(bytes.data(), bytes.size());
      if (!verifier.VerifyBuffer<schema::PathData>(nullptr)) continue;  // likewise
      const auto* pts = flatbuffers::GetRoot<schema::PathData>(bytes.data())->points();
      if (pts == nullptr || pts->size() == 0) {
        refuse(i, name + at + " has no points (resource " + std::to_string(r) +
                      "): a member with no points selects no alternate, Choice 0" + kFloor);
        continue;
      }
      if (checked_resource[r]) continue;
      checked_resource[r] = 1;
      const PathPointsMemo* memo = resources->points;
      if (memo && memo->finite(r)) continue;
      g_points_scans.fetch_add(1, std::memory_order_relaxed);
      const bool finite = all_finite(std::span<const double>(pts->data(), pts->size()));
      if (!finite)  // the first one not finite, named
        for (std::uint32_t j = 0; j < pts->size(); ++j)
          if (const double v = pts->Get(j); !std::isfinite(v)) {
            refuse(i, name + at + " holds a point that is not finite (resource " + std::to_string(r) + ", points[" +
                          std::to_string(j) + "] is " + shortest(v) + ")" + kFloor);
            break;
          }
      if (finite && memo) memo->mark(r);
    }
    const char* op = " takes no path operation or warp: ";
    if (path.dash()) refuse(i, name + "Path2D" + op + "it has a dash" + kFloor);
    if (path.trim_mode() != schema::TrimMode::Proportion)
      refuse(i, name + "Path2D" + op + "its trim_mode is " + std::string(schema::EnumNameTrimMode(path.trim_mode())) +
                    ", not Proportion" + kFloor);
    if (const auto* props = n.properties())
      for (const schema::Property* p : *props) {
        if (p->id() != schema::PropertyId::TrimStart && p->id() != schema::PropertyId::TrimEnd) continue;
        const double unset = p->id() == schema::PropertyId::TrimStart ? 0.0 : 1.0;
        const schema::Constant* c = p->value_as_Constant();
        if (c && c->values() && c->values()->size() == 1 && c->values()->Get(0) == unset) continue;
        refuse(i, name + "Path2D" + op + "it sets " + std::string(property_info(p->id())->name) + " (its base is not " +
                      shortest(unset) + ")" + kFloor);
      }
    // Its Choice base: a Constant, an integer from 0 (none) to the number of its alternates (an
    // expression is refused: failing closed, as nothing at every boundary evaluates one).
    if (const auto* props = n.properties())
      for (const schema::Property* p : *props) {
        if (p->id() != schema::PropertyId::Choice) continue;
        const std::uint32_t alternates = alts ? alts->size() : 0;
        const schema::Constant* c = p->value_as_Constant();
        const bool one = c && c->values() && c->values()->size() == 1;
        if (one && slot_value(c->values()->Get(0), alternates)) continue;
        const std::string what =
            one ? "is " + shortest(c->values()->Get(0)) + ", which selects no alternate" : std::string("is not a constant");
        refuse(i, name + "Choice base " + what + ": it is an integer from 0 (none) to " + std::to_string(alternates) +
                      ", the number of its alternates; a StepClip selects one per frame" + kFloor);
      }
  }
  // Their tracks: no path operation or warp; on Choice, StepClips only.
  for (std::uint32_t t = 0; tracks && t < tracks->size(); ++t) {
    const schema::Track& tr = *tracks->Get(t);
    if (tr.node() >= count || !slot[tr.node()] || !tr.clips() || tr.clips()->size() == 0) continue;
    const std::string name = node_named(*comp, tr.node()) + ": a redraw slot's ";
    const std::string at = "Composition.tracks[" + std::to_string(t) + "]";
    switch (tr.property()) {
      case schema::PropertyId::TrimStart:
      case schema::PropertyId::TrimEnd:
      case schema::PropertyId::DashOffset:
      case schema::PropertyId::Geometry:
        refuse(tr.node(), name + "Path2D takes no path operation or warp: " + at + " animates its " +
                              std::string(property_info(tr.property())->name) + kFloor);
        break;
      case schema::PropertyId::Choice:
        for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
          const schema::Clip& clip = *tr.clips()->Get(c);
          if (clip.content_type() == schema::ClipContent::StepClip) continue;
          refuse(tr.node(),
                 name + "Choice takes StepClips only: " + at + ".clips[" + std::to_string(c) + "] is a " +
                     std::string(schema::EnumNameClipContent(clip.content_type())) + kFloor,
                 reinterpret_cast<const flatbuffers::Table*>(clip.provenance()));
        }
        break;
      default: break;
    }
  }
  // A slot's Choice samples (Baked.tracks), where the package carries them.
  each_unpicked_sample(
      pkg, resources, schema::PropertyId::Choice,
      [&](std::uint32_t i) { return slot[i] ? std::optional(slot_alternates(*nodes->Get(i))) : std::nullopt; },
      [&](std::uint32_t i, const std::string& sample, std::uint32_t n, const flatbuffers::Table* provenance, std::int64_t) {
        refuse(i, sample + ", which selects no alternate: a redraw slot's Choice sample is an integer from 0 (none) to " +
                      std::to_string(n) + ", the number of its alternates" + kFloor,
               provenance);
      });
  return ok;
}

/// The shortest form of `v` that reads back as it, nan and inf included.
std::string shortest(double v) {
  char out[32];
  return std::string(out, std::to_chars(out, out + sizeof out, v).ptr);
}

/// Whether node `a` is node `b` or one of its ancestors (parents precede children; a parent out of order ends the
/// walk, as the structure check refuses it).
bool holds_node(const flatbuffers::Vector<flatbuffers::Offset<schema::Node>>& nodes, std::uint32_t a,
                std::uint32_t b) {
  for (std::int64_t i = b; i >= 0 && i < std::int64_t(nodes.size());) {
    if (std::uint32_t(i) == a) return true;
    const std::int64_t parent = nodes.Get(std::uint32_t(i))->parent();
    if (parent >= i) return false;
    i = parent;
  }
  return false;
}

/// What package.fbs PathSwitch refuses, and of a Glyph's outlines, PACKAGE_INVALID naming the node.
bool check_switches(const schema::ScenePackage& pkg, ir::Diagnostics& d, const PackageResources* resources) {
  using P = schema::PathSource;
  const schema::Composition& comp = *pkg.composition();
  const auto* nodes = comp.nodes();
  const std::uint32_t count = nodes ? nodes->size() : 0;
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& why, const flatbuffers::Table* provenance = nullptr) {
    ir::Diagnostic& x = d.add(ir::code("PACKAGE_INVALID"), node_named(comp, i) + why);
    Context ctx;
    ctx.node = i;
    ctx.provenance = provenance;
    locate(x, pkg, ctx);
    ok = false;
  };
  // The number of its alternates, of each switch.
  std::vector<std::optional<std::uint32_t>> of(count);
  bool any = false;
  for (std::uint32_t i = 0; i < count; ++i) {
    const auto* alts = alternates_of(*nodes->Get(i));
    const std::uint32_t n = alts ? alts->size() : 0;
    if (is_switch(*nodes->Get(i))) any = true, of[i] = n;
    for (std::uint32_t k = 0; k < n; ++k) {
      const schema::PathAlternate& alt = *alts->Get(k);
      if (!is_switch(*nodes->Get(i)) && (alt.rest() != kNone || alt.fill_paint() || alt.stroke_paint()))
        refuse(i, ": its outline " + std::to_string(k + 1) + " has a paint or a drawing at rest of its own, which only an alternate "
                                                             "of a Path2D has; a glyph is painted in its colours");
      switch (const P t = alt.source_type(); t) {
        case P::PathResource:
        case P::ParametricCurve:
        case P::SampledCurve:
        case P::ExprPath:
        case P::LinearPath:
        case P::MappedPath: break;
        default:
          refuse(i, ": its alternate " + std::to_string(k + 1) + " is a " + schema::EnumNamePathSource(t) +
                        ", whose geometry is made for the node it stands in; give it that shape's own points");
      }
    }
  }
  if (!any) return ok;

  const auto whole = [](std::uint32_t n) {
    return "an integer from 0 (nothing drawn) to " + std::to_string(n) + ", the number of its alternates";
  };
  const auto constant = [&](std::uint32_t i, const schema::Constant* c, const std::string& what,
                            const flatbuffers::Table* provenance) {
    const bool one = c && c->values() && c->values()->size() == 1;
    if (one && slot_value(c->values()->Get(0), *of[i])) return;
    refuse(i, what + " is " + (one ? shortest(c->values()->Get(0)) : std::string("not a constant")) + ": it is " +
                  whole(*of[i]), provenance);
  };
  for (std::uint32_t i = 0; i < count; ++i)
    if (of[i] && nodes->Get(i)->properties())
      for (const schema::Property* p : *nodes->Get(i)->properties())
        if (p->id() == schema::PropertyId::Choice) constant(i, p->value_as_Constant(), ": the choice it starts from", nullptr);
  const auto* tracks = comp.tracks();
  const auto* intervals = comp.timing() ? comp.timing()->intervals() : nullptr;
  const auto* solved = pkg.baked() ? pkg.baked()->solved() : nullptr;
  for (std::uint32_t t = 0; tracks && t < tracks->size(); ++t) {
    const schema::Track& tr = *tracks->Get(t);
    if (tr.property() != schema::PropertyId::Choice || tr.node() >= count || !of[tr.node()] || !tr.clips()) continue;
    for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
      const schema::Clip& clip = *tr.clips()->Get(c);
      const auto* provenance = reinterpret_cast<const flatbuffers::Table*>(clip.provenance());
      const std::string what = ": Composition.tracks[" + std::to_string(t) + "].clips[" + std::to_string(c) + "] on its choice";
      const char* held = "; a choice holds for whole frames: set it at an instant, or let a StepClip give it once a frame";
      const schema::Tween* tween = clip.content_as_Tween();
      if (clip.mode() != schema::ClipMode::Absolute)
        refuse(tr.node(), what + std::string(" adds to it") + held, provenance);
      else if (tween && intervals && clip.interval() < intervals->size() && intervals->Get(clip.interval())->max() != 0)
        refuse(tr.node(), what + std::string(" is a Tween with a length") + held, provenance);
      else if (!tween && clip.content_type() != schema::ClipContent::StepClip)
        refuse(tr.node(), what + " is a " + schema::EnumNameClipContent(clip.content_type()) + held, provenance);
      else if (tween && tween->to_type() != schema::Value::ExprRef)
        constant(tr.node(), tween->to_as_Constant(), what, provenance);
      else if (tween && solved && clip.interval() < solved->size() &&
               !std::any_of(tr.clips()->begin(), tr.clips()->end(), [&](const schema::Clip* x) {
                 return x->content_as_StepClip() && x->interval() < solved->size() &&
                        solved->Get(x->interval())->start() == solved->Get(clip.interval())->start();
               }))
        refuse(tr.node(), what + std::string(" sets it to an expression where no StepClip starts") + held, provenance);
    }
  }
  each_unpicked_sample(
      pkg, resources, schema::PropertyId::Choice, [&](std::uint32_t i) { return of[i]; },
      [&](std::uint32_t, const std::string& sample, std::uint32_t n, const flatbuffers::Table* provenance,
          std::int64_t frame) {
        ir::Diagnostic& x = d.add(ir::code("PACKAGE_INVALID"),
                                  sample + (frame < 0 ? std::string() : " at frame " + std::to_string(frame)) +
                                      ": a choice is " + whole(n));
        Context ctx;
        ctx.provenance = provenance;
        locate(x, pkg, ctx);
        ok = false;
      });
  return ok;
}

/// Node.order_by and Order (package.fbs says what each may be): who may stand beside whom, and what picks it. Every walk
/// is bounded by the node count, since parents are known to precede children only later (facts_through_reads).
bool check_orders(const schema::ScenePackage& pkg, ir::Diagnostics& d, const PackageResources* resources) {
  using K = schema::NodeKind;
  using C = schema::ClipContent;
  const schema::Composition& comp = *pkg.composition();
  const auto* nodes = comp.nodes();
  const std::uint32_t count = nodes ? nodes->size() : 0;
  bool ok = true;
  const auto refuse = [&](std::uint32_t i, const std::string& why, const flatbuffers::Table* provenance = nullptr) {
    ir::Diagnostic& x = d.add(ir::code("ORDER_INVALID"), node_named(comp, i) + why);
    Context ctx;
    ctx.node = i;
    ctx.provenance = provenance;
    locate(x, pkg, ctx);
    ok = false;
  };
  const auto entries = [&](std::uint32_t i) {
    const auto* by = nodes->Get(i)->order_by();
    return by ? by->size() : 0;
  };

  // What picks an entry.
  const auto one = [](const schema::Constant* c) {
    return c && c->values() && c->values()->size() == 1 ? std::optional(c->values()->Get(0)) : std::nullopt;
  };
  const auto pick = [&](std::uint32_t i, schema::Value type, const void* value, const std::string& what,
                        const flatbuffers::Table* provenance) {
    const std::uint32_t n = entries(i);
    const auto v = type == schema::Value::Constant ? one(static_cast<const schema::Constant*>(value)) : std::nullopt;
    if (type == schema::Value::ExprRef && n == 0)
      refuse(i, what + " is an expression, and it lists no node to be ordered by", provenance);
    else if (type == schema::Value::Constant && !(v && slot_value(*v, n)))
      refuse(i, what + " is " + (v ? shortest(*v) : std::string("not one value")) +
                    ": it is an integer from 0 (its own place) to " + std::to_string(n) +
                    ", the number of nodes it lists to be ordered by", provenance);
  };
  for (std::uint32_t i = 0; i < count; ++i)
    if (const auto* props = nodes->Get(i)->properties())
      for (const schema::Property* p : *props)
        if (p->id() == schema::PropertyId::Order) pick(i, p->value_type(), p->value(), ": its order", nullptr);
  const auto* tracks = comp.tracks();
  const auto* intervals = comp.timing() ? comp.timing()->intervals() : nullptr;
  for (std::uint32_t t = 0; tracks && t < tracks->size(); ++t) {
    const schema::Track& tr = *tracks->Get(t);
    if (tr.property() != schema::PropertyId::Order || tr.node() >= count || !tr.clips()) continue;
    for (std::uint32_t c = 0; c < tr.clips()->size(); ++c) {
      const schema::Clip& clip = *tr.clips()->Get(c);
      const auto* provenance = reinterpret_cast<const flatbuffers::Table*>(clip.provenance());
      const std::string what = ": Composition.tracks[" + std::to_string(t) + "].clips[" + std::to_string(c) + "] on its order";
      const char* held = "; an order is held for whole frames: change it by steps, or by a step, expression or "
                         "progress clip that gives one of them";
      if (clip.mode() != schema::ClipMode::Absolute) {
        refuse(tr.node(), what + " adds to it" + held, provenance);
      } else if (const schema::Tween* tween = clip.content_as_Tween()) {
        if (intervals && clip.interval() < intervals->size() && intervals->Get(clip.interval())->max() != 0)
          refuse(tr.node(), what + " is a tween with a length" + held, provenance);
        pick(tr.node(), tween->to_type(), tween->to(), what, provenance);
      } else if (clip.content_type() == C::Spring) {
        refuse(tr.node(), what + " is a spring" + held, provenance);
      } else if (entries(tr.node()) == 0) {
        refuse(tr.node(), what + " picks among the nodes it may be ordered by, and it lists none", provenance);
      }
    }
  }
  each_unpicked_sample(
      pkg, resources, schema::PropertyId::Order, [&](std::uint32_t i) { return std::optional(entries(i)); },
      [&](std::uint32_t, const std::string& sample, std::uint32_t n, const flatbuffers::Table* provenance, std::int64_t) {
        ir::Diagnostic& x = d.add(ir::code("ORDER_INVALID"),
                                  sample + ": an order is an integer from 0 (its own place) to " + std::to_string(n) +
                                      ", the number of nodes it lists to be ordered by");
        Context ctx;
        ctx.provenance = provenance;
        locate(x, pkg, ctx);
        ok = false;
      });

  bool any = false;
  for (std::uint32_t i = 0; i < count; ++i) any = any || entries(i) > 0;
  if (!any) return ok;

  // 2D content of the overlay: Screen content of a kind that draws or groups, with none of the 3D world in it.
  const auto parent = [&](std::uint32_t i) {  // -1 for a root, and where it does not precede its child (refused later)
    const std::int32_t up = nodes->Get(i)->parent();
    return up < std::int32_t(i) ? up : -1;
  };
  std::vector<char> screen(count, 1), solid(count, 0);
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Embedding own = nodes->Get(i)->embedding();
    const std::int32_t up = parent(i);
    screen[i] = own != schema::Embedding::Inherit ? own == schema::Embedding::Screen : up < 0 || screen[std::size_t(up)];
  }
  for (std::uint32_t i = count; i-- > 0;) {
    solid[i] = solid[i] || !screen[i] || shows_in_3d(nodes->Get(i)->kind_type());
    if (const std::int32_t up = parent(i); up >= 0 && solid[i]) solid[std::size_t(up)] = 1;
  }
  const auto why_not = [&](std::uint32_t i) -> const char* {
    if (!shows_in_2d(nodes->Get(i)->kind_type())) return "draws nothing in the picture's 2D layer";
    if (!screen[i]) return "is drawn in the 3D world, where depth decides what covers what";
    if (solid[i]) return "holds content drawn in the 3D world, where depth decides what covers what";
    if (nodes->Get(i)->part() == schema::Part::Clip) return "is its group's clip, which paints nothing";
    if (nodes->Get(i)->part() == schema::Part::Mask) return "is its group's mask, which covers nothing";
    if (nodes->Get(i)->part() == schema::Part::Source) return "is shown by the pictures of it alone";
    return nullptr;
  };
  // What a layer does to all it holds as one picture, which one of them that leaves it can't take along; its fade it can.
  std::vector<schema::Part> acts(count, schema::Part::Content);  // the part of a child of it: a clip or a mask
  for (std::uint32_t i = 0; i < count; ++i)
    if (const schema::Part part = nodes->Get(i)->part(); part == schema::Part::Clip || part == schema::Part::Mask)
      if (const std::int32_t up = parent(i); up >= 0) acts[std::size_t(up)] = part;
  const auto keeps = [&](std::uint32_t a) -> std::string {
    const schema::Node& n = *nodes->Get(a);
    if (n.part() == schema::Part::Source) return "which is shown by the pictures of it alone, blurred or not";
    if (n.part() != schema::Part::Content) return "which is a mask";
    if (acts[a] != schema::Part::Content)
      return std::string("whose ") + (acts[a] == schema::Part::Clip ? "clip" : "mask") + " can't follow it there";
    if (n.blend() != schema::BlendMode::Normal)
      return std::string("which blends by ") + schema::EnumNameBlendMode(n.blend()) + " as one picture";
    return "";
  };
  constexpr const char* k2D = ". Only 2D objects of the picture have a place in its drawing order: name such an object, "
                              "and place one in the world by where it stands";
  for (std::uint32_t i = 0; i < count; ++i) {
    if (entries(i) == 0) continue;
    if (const char* why = why_not(i)) {
      refuse(i, std::string(" is ordered by another object and ") + why + k2D);
      continue;
    }
    for (const schema::OrderBy* e : *nodes->Get(i)->order_by()) {
      const std::uint32_t by = e->node();
      if (by >= count) {
        refuse(i, " is ordered by node " + std::to_string(by) + ", which the composition does not have");
        continue;
      }
      if (by == i)
        refuse(i, " is ordered by itself; name another object");
      else if (holds_node(*nodes, i, by))
        refuse(i, " is ordered by " + node_named(comp, by) + ", which it holds; order that one among what it holds, or "
                                                             "name an object outside it");
      else if (holds_node(*nodes, by, i))
        refuse(i, " is ordered by " + node_named(comp, by) + ", which holds it; name one of the objects beside it there, "
                                                             "or take it out of that one");
      else if (const char* why = why_not(by))
        refuse(i, " is ordered by " + node_named(comp, by) + ", which " + why + k2D);
      else
        for (std::int32_t a = parent(i); a >= 0 && !holds_node(*nodes, std::uint32_t(a), by); a = parent(std::uint32_t(a)))
          if (const std::string why = keeps(std::uint32_t(a)); !why.empty()) {
            refuse(i, " is ordered by " + node_named(comp, by) + ", outside " + node_named(comp, std::uint32_t(a)) + ", " + why +
                          ": there it is in the picture the other is in. Put the two in one layer, or take that off this one");
            break;
          }
    }
  }
  if (!ok) return false;

  // Circles, each node followed to its parent and to every node it lists: depth first, from every node that lists any.
  enum class Seen : std::uint8_t { New, Open, Done };
  std::vector<Seen> seen(count, Seen::New);
  for (std::uint32_t from = 0; from < count; ++from) {
    if (entries(from) == 0 || seen[from] != Seen::New) continue;
    std::vector<std::pair<std::uint32_t, std::uint32_t>> path{{from, 0}};  // a node, and its next edge
    seen[from] = Seen::Open;
    while (!path.empty()) {
      auto& [i, next] = path.back();
      const std::int32_t up = parent(i);
      const std::uint32_t edges = entries(i) + (up >= 0);
      if (next == edges) {
        seen[i] = Seen::Done;
        path.pop_back();
        continue;
      }
      const std::uint32_t k = next++, to = k < entries(i) ? nodes->Get(i)->order_by()->Get(k)->node() : std::uint32_t(up);
      if (seen[to] == Seen::Done) continue;
      if (seen[to] == Seen::New) {
        seen[to] = Seen::Open;
        path.push_back({to, 0});
        continue;
      }
      std::vector<std::pair<std::uint32_t, std::uint32_t>> circle(
          std::find_if(path.begin(), path.end(), [&](const auto& p) { return p.first == to; }), path.end());
      const auto lists = [&](const auto& p) { return p.second <= entries(p.first); };  // else it goes to its parent
      std::rotate(circle.begin(), std::find_if(circle.begin(), circle.end(), lists), circle.end());
      std::string why;
      for (std::size_t p = 0; p < circle.size(); ++p)
        why += (p ? ", which " : " ") + std::string(lists(circle[p]) ? "is ordered by " : "lies in ") +
               node_named(comp, circle[(p + 1) % circle.size()].first);
      refuse(circle[0].first, why + ": a circle, in which none has a place. Leave one of these orders out");
      return false;
    }
  }
  return ok;
}

std::uint16_t field_id(const reflection::Object& o, std::string_view name) { return field_named(o, name)->id(); }

/// A layout table's members that `named` says, where they are present. A Value member is a length of one
/// component: a Constant of one value or an ExprRef of one output, never FromCurrent (valid only as a Tween's
/// from, package.fbs). An enum member is one of its enum's values (the verifier checks only its storage). The
/// members a container had before V8 (gap, padding, the grid's gaps, the flex enums) are checked too: a package
/// that built with a malformed one there before is refused now.
template <class Named, class Fail>
void check_members(const reflection::Object& o, const flatbuffers::Table& t, Named&& named, Fail&& fail) {
  const reflection::Schema& s = ir::schema();
  for (const reflection::Field* f : ir::fields_by_id(o)) {
    if (!named(f->id())) continue;
    const std::string what = std::string(short_name(o)) + "." + f->name()->str();
    const reflection::BaseType bt = f->type()->base_type();
    if (bt != reflection::UType && flatbuffers::IsInteger(bt) && f->type()->index() >= 0) {
      const reflection::Enum& e = *s.enums()->Get(f->type()->index());
      const std::int64_t v = flatbuffers::GetAnyFieldI(t, *f);
      if (e.values()->LookupByKey(v) == nullptr)
        fail(what + ": " + std::to_string(v) + " is not a value of " + std::string(short_name(e)));
      continue;
    }
    const schema::Value type = value_type(o, *f, t);
    if (type == schema::Value::NONE) continue;  // absent
    const void* v = t.GetPointer<const void*>(f->offset());
    if (type == schema::Value::FromCurrent) {
      fail(what + " is from_current(), valid only as an absolute Tween's from");
    } else if (type == schema::Value::Constant || type == schema::Value::ExprRef) {
      const auto* values = v && type == schema::Value::Constant ? static_cast<const schema::Constant*>(v)->values()
                                                                 : nullptr;
      const auto* outputs = v && type == schema::Value::ExprRef ? static_cast<const schema::ExprRef*>(v)->outputs()
                                                                 : nullptr;
      const std::uint32_t n = values ? values->size() : outputs ? outputs->size() : 0;
      if (n != 1)
        fail(what + " is a length of one component, not " + std::to_string(n) +
             (type == schema::Value::Constant ? " (a Constant's values)" : " (an ExprRef's outputs)"));
    } else {
      fail(what + ": Value type " + std::to_string(int(type)) + " is not a Constant or an ExprRef");
    }
  }
}

/// A grid's tracks, those of each vector `named` says: a sizing of TrackSizing, and the value a mode reads
/// bounded (Fixed: finite, >= 0; Fraction: finite, > 0); the other modes read none, so any value is theirs.
template <class Named, class Fail>
void check_grid(const schema::GridContainer& g, Named&& named, Fail&& fail) {
  const reflection::Object& o = ir::object_of<schema::GridContainer>();
  for (const auto& [field, tracks] : {std::pair{"column_tracks", g.column_tracks()}, std::pair{"row_tracks", g.row_tracks()}}) {
    if (tracks == nullptr || !named(field_id(o, field))) continue;
    for (std::uint32_t i = 0; i < tracks->size(); ++i) {
      const schema::GridTrack& t = *tracks->Get(i);
      const std::string which = std::string("GridContainer.") + field + "[" + std::to_string(i) + "]";
      const double v = t.value();
      if (t.sizing() > schema::TrackSizing::MAX)
        fail(which + ": sizing " + std::to_string(int(t.sizing())) + " is not a TrackSizing");
      else if (t.sizing() == schema::TrackSizing::Fixed && !(std::isfinite(v) && v >= 0))
        fail(which + ": a Fixed track's value is a length, finite and >= 0, not " + std::to_string(v));
      else if (t.sizing() == schema::TrackSizing::Fraction && !(std::isfinite(v) && v > 0))
        fail(which + ": a Fraction track's value is finite and > 0, not " + std::to_string(v));
    }
  }
}

/// Whether `name` is a grid area's name (package.fbs LayoutItem.area): a letter or `_`, then letters, digits,
/// `_` and `-` (ASCII).
bool area_name(std::string_view name) {
  const auto letter = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; };
  if (name.empty() || !letter(name[0])) return false;
  return std::all_of(name.begin() + 1, name.end(),
                     [&](char c) { return letter(c) || (c >= '0' && c <= '9') || c == '-'; });
}

/// An item's members (LayoutItem), those `named` says: growth and shrink finite and >= 0, no span of 0, an
/// area that is a name, and no width or height on a container, which has its own.
template <class Named, class Fail>
void check_item(const schema::LayoutItem& item, bool container, Named&& named, Fail&& fail) {
  const reflection::Object& o = ir::object_of<schema::LayoutItem>();
  for (const auto& [f, v] : {std::pair{"grow", item.grow()}, std::pair{"shrink", item.shrink()}})
    if (named(field_id(o, f)) && !(std::isfinite(v) && v >= 0))
      fail(std::string("LayoutItem.") + f + " is finite and >= 0, not " + std::to_string(v));
  if (named(field_id(o, "column_span")) && item.column_span() == 0) fail("LayoutItem.column_span: a span is >= 1");
  if (named(field_id(o, "row_span")) && item.row_span() == 0) fail("LayoutItem.row_span: a span is >= 1");
  if (named(field_id(o, "area")) && item.area() && !area_name(item.area()->string_view()))
    fail("LayoutItem.area \"" + item.area()->str() +
         "\" is not a name: a letter or _, then letters, digits, _ and - (ASCII)");
  if (container)
    for (const char* f : {"width", "height"})
      if (named(field_id(o, f)) && (std::string_view(f) == "width" ? item.width() : item.height()))
        fail(std::string("LayoutItem.") + f + ": the node is a container, whose own size is its container's " + f);
}

/// A pose's set (LayoutSet): its node the pose's container with a state of its kind, or a child of it with a
/// LayoutItem; `fields` strictly ascending, each a member of the state's table (a union member by its value's
/// id); and the members it names, as on a node.
template <class Fail>
void check_set(const schema::ScenePackage& pkg, const schema::LayoutPose& pose, const schema::LayoutSet& set,
               Fail&& fail) {
  const auto* nodes = pkg.composition()->nodes();
  const std::uint32_t count = nodes ? nodes->size() : 0;
  if (set.node() >= count) return fail("node " + std::to_string(set.node()) + " does not exist");
  const schema::Node& n = *nodes->Get(set.node());
  const schema::Node& c = *nodes->Get(pose.node());
  schema::LayoutState expected = schema::LayoutState::LayoutItem;
  if (set.node() == pose.node())
    expected = c.kind_type() == schema::NodeKind::FlexContainer ? schema::LayoutState::FlexContainer
                                                                : schema::LayoutState::GridContainer;
  else if (n.parent() != std::int32_t(pose.node()))
    return fail("node " + std::to_string(set.node()) + " is neither the pose's container nor one of its children");
  const auto kind = [](schema::LayoutState s) { return std::string(schema::EnumNameLayoutState(s)); };
  if (set.state() == nullptr) return fail("it has no state");
  if (set.state_type() != expected)
    return fail("node " + std::to_string(set.node()) + " takes a " + kind(expected) + " state, not a " +
                kind(set.state_type()));
  const reflection::Object& o = expected == schema::LayoutState::FlexContainer ? ir::object_of<schema::FlexContainer>()
                                : expected == schema::LayoutState::GridContainer
                                    ? ir::object_of<schema::GridContainer>()
                                    : ir::object_of<schema::LayoutItem>();
  const auto* fields = set.fields();
  for (std::uint32_t i = 0; fields && i < fields->size(); ++i) {
    const std::uint16_t id = fields->Get(i);
    if (i > 0 && id <= fields->Get(i - 1)) return fail("its fields are not strictly ascending");
    const reflection::Field* f = nullptr;
    const reflection::Field* value = nullptr;  // a union's value, after its type field
    for (const reflection::Field* x : *o.fields()) {
      if (x->id() == id) f = x;
      if (x->id() == id + 1) value = x;
    }
    if (f == nullptr || f->deprecated())
      return fail("field " + std::to_string(id) + " is not a member of " + kind(expected));
    if (f->type()->base_type() == reflection::UType && value)
      return fail("field " + std::to_string(id) + " is the type of " + kind(expected) + "." + value->name()->str() +
                  ": a union member is named by its value's id, " + std::to_string(id + 1));
  }
  const auto named = [&](std::uint16_t id) { return fields && std::find(fields->begin(), fields->end(), id) != fields->end(); };
  // The state holds nothing unnamed (package.fbs LayoutSet), so every value the walk reaches in it is named.
  const auto& state = *static_cast<const flatbuffers::Table*>(set.state());
  for (const reflection::Field* f : ir::fields_by_id(o))
    if (f->type()->base_type() != reflection::UType && !named(f->id()) && holds(o, *f, state))
      fail("its state holds " + kind(expected) + "." + f->name()->str() + ", which its fields do not name");
  check_members(o, state, named, fail);
  if (const auto* g = set.state_as_GridContainer()) check_grid(*g, named, fail);
  if (const auto* item = set.state_as_LayoutItem()) check_item(*item, is_container(n), named, fail);
}

/// V8's layout members (C3 Z6): their structure (PACKAGE_INVALID, naming the node, the pose with its
/// provenance, or the travel). A node that states avoid (package.fbs Avoid) has at least one candidate, each
/// finite, obstacles that exist and are neither it, its ancestor nor its descendant, and a finite positive
/// clearance (PACKAGE_INVALID); it is no flex or grid container and no item in a container's flow
/// (LAYOUT_UNSUPPORTED, the layout stage's code, whose checks of the same these mirror). A pose with no sets is
/// a re-choice of a node that states avoid, or on a container a re-layout that changes nothing; a pose with sets
/// names a container.
bool check_layout(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  const std::uint32_t count = nodes ? nodes->size() : 0;
  bool ok = true;
  // At a node: its id, and the provenance given or the node's own.
  auto at = [&](std::int64_t node, const schema::Provenance* prov, const std::string& message,
                const ir::DiagnosticCode& code = ir::code("PACKAGE_INVALID")) {
    ir::Diagnostic& x = d.add(code, message);
    if (node >= 0 && node < std::int64_t(count)) {
      const schema::Node& n = *nodes->Get(std::uint32_t(node));
      x.node_id = n.id();
      if (prov == nullptr) prov = n.provenance();
    }
    if (prov) {
      if (prov->file()) x.file = prov->file()->str();
      x.line = prov->line();
    }
    ok = false;
  };
  const auto all = [](std::uint16_t) { return true; };
  const auto* poses = comp ? comp->layout_poses() : nullptr;
  std::vector<char> set_on;  // per node: a pose's set names it
  if (poses)
    for (const schema::LayoutPose* pose : *poses)
      for (std::uint32_t j = 0; pose->sets() && j < pose->sets()->size(); ++j)
        if (const std::uint32_t at_node = pose->sets()->Get(j)->node(); at_node < count) {
          set_on.resize(count, 0);
          set_on[at_node] = 1;
        }
  for (std::uint32_t i = 0; i < count; ++i) {
    const schema::Node& n = *nodes->Get(i);
    const auto fail = [&](const std::string& why) { at(i, nullptr, "node " + std::to_string(i) + ": " + why); };
    if (const auto* f = n.kind_as_FlexContainer())
      check_members(ir::object_of<schema::FlexContainer>(), *reinterpret_cast<const flatbuffers::Table*>(f),
                         all, fail);
    if (const auto* g = n.kind_as_GridContainer()) {
      check_members(ir::object_of<schema::GridContainer>(), *reinterpret_cast<const flatbuffers::Table*>(g),
                         all, fail);
      check_grid(*g, all, fail);
    }
    if (const auto* item = n.layout_item()) {
      check_members(ir::object_of<schema::LayoutItem>(), *reinterpret_cast<const flatbuffers::Table*>(item),
                         all, fail);
      check_item(*item, is_container(n), all, fail);
    }
    if (const schema::Avoid* av = n.avoid()) {
      const auto invalid = [&](const std::string& why) { fail("its Avoid " + why); };
      if (!av->candidates() || av->candidates()->size() == 0) invalid("has no candidates");
      for (std::uint32_t c = 0; av->candidates() && c < av->candidates()->size(); ++c)
        if (const schema::Vec2& v = *av->candidates()->Get(c); !std::isfinite(v.x()) || !std::isfinite(v.y()))
          invalid("candidate " + std::to_string(c) + " is not finite");
      for (std::uint32_t k = 0; av->obstacles() && k < av->obstacles()->size(); ++k) {
        const std::uint32_t o = av->obstacles()->Get(k);
        if (o >= count)
          invalid("obstacle " + std::to_string(k) + " names node " + std::to_string(o) + ", which does not exist");
        else if (holds_node(*nodes, o, i) || holds_node(*nodes, i, o))
          invalid("names " + node_named(*comp, o) +
                  " as an obstacle, which is the node, its ancestor or its descendant: a node cannot be clear of "
                  "what holds it or what it holds");
      }
      if (!(std::isfinite(av->clearance()) && av->clearance() > 0))
        invalid("clearance " + shortest(av->clearance()) + " is not a finite positive length");
      const std::string me = node_named(*comp, i);
      if (is_container(n))
        at(i, nullptr,
           me + " states avoid and is a flex or grid container, whose size the layout solves, while avoidance "
                "places a node of one extent measured before the solve (so a group holding a container cannot "
                "avoid either): place the container by its own transform, or let a node that holds no container "
                "avoid",
           ir::code("LAYOUT_UNSUPPORTED"));
      const std::int32_t parent = n.parent();
      if (parent >= 0 && std::uint32_t(parent) < count && is_container(*nodes->Get(std::uint32_t(parent)))) {
        const schema::LayoutItem* item = n.layout_item();
        if (!item || item->in_flow() || (!set_on.empty() && set_on[i]))
          at(i, nullptr,
             me + " states avoid and is an item of a container, which places it in its flow: take it out of the "
                  "flow (in_flow false, set by no pose), or place a label outside the container",
             ir::code("LAYOUT_UNSUPPORTED"));
      }
    }
  }
  const auto* intervals = comp && comp->timing() ? comp->timing()->intervals() : nullptr;
  if (poses)
    for (std::uint32_t k = 0; k < poses->size(); ++k) {
      const schema::LayoutPose& pose = *poses->Get(k);
      const std::string name = "Composition.layout_poses[" + std::to_string(k) + "]";
      const auto fail = [&](const std::string& why) { at(pose.node(), pose.provenance(), name + ": " + why); };
      if (pose.node() >= count) {
        fail("its node " + std::to_string(pose.node()) + " does not exist");
        continue;
      }
      const schema::Node& target = *nodes->Get(pose.node());
      if (!pose.sets() || pose.sets()->size() == 0) {
        if (!is_container(target) && !target.avoid()) {
          fail("it has no sets, and its node " + std::to_string(pose.node()) +
               " is neither a flex or grid container nor a node that states avoid: a pose with no sets is a "
               "re-choice of a node that avoids");
          continue;
        }
      } else if (!is_container(target)) {
        fail("its container, node " + std::to_string(pose.node()) + ", is not a flex or grid container");
        continue;
      }
      if (!intervals || pose.interval() >= intervals->size())
        fail("interval " + std::to_string(pose.interval()) + " does not exist");
      for (std::uint32_t j = 0; pose.sets() && j < pose.sets()->size(); ++j) {
        const schema::LayoutSet& set = *pose.sets()->Get(j);
        check_set(pkg, pose, set, [&](const std::string& why) {
          at(set.node() < count ? std::int64_t(set.node()) : std::int64_t(pose.node()), pose.provenance(),
             name + ".sets[" + std::to_string(j) + "]: " + why);
        });
      }
    }
  if (const auto* travel = pkg.baked() ? pkg.baked()->layout_travel() : nullptr)
    for (std::uint32_t k = 0; k < travel->size(); ++k) {
      const schema::LayoutTravel& t = *travel->Get(k);
      const auto fail = [&](const std::string& why) {
        at(t.node(), nullptr, "Baked.layout_travel[" + std::to_string(k) + "]: " + why);
      };
      if (t.node() >= count) {
        fail("node " + std::to_string(t.node()) + " does not exist");
        continue;
      }
      if (!(t.start() < t.until() && t.until() <= t.end()))
        fail("its frames are not start < until <= end (" + std::to_string(t.start()) + ", " +
             std::to_string(t.until()) + ", " + std::to_string(t.end()) + ")");
      const auto finite = [](const schema::Vec2* v) { return v && std::isfinite(v->x()) && std::isfinite(v->y()); };
      if (!finite(t.from()) || !finite(t.to())) fail("its from and to are finite points");
      if (k > 0) {
        const schema::LayoutTravel& p = *travel->Get(k - 1);
        if (p.node() > t.node() || (p.node() == t.node() && p.start() >= t.start()))
          fail("the travels are not sorted by node, then start");
        else if (p.node() == t.node() && p.until() > t.start())
          fail("it overlaps the node's travel before it ([" + std::to_string(p.start()) + ", " +
               std::to_string(p.until()) + ") and [" + std::to_string(t.start()) + ", " + std::to_string(t.until()) +
               "))");
      }
    }
  return ok;
}

/// Composition.view_group (C3 V1): the 2D camera's view group, as package.fbs states what it
/// may name. Parents need not precede children here (facts_through_reads refuses that later):
/// every walk is bounded.
bool check_view_group(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  const schema::Composition* comp = pkg.composition();
  const std::uint32_t g = comp ? comp->view_group() : kWorldFrame;
  if (g == kWorldFrame) return true;
  const auto* nodes = comp->nodes();
  const std::uint32_t count = nodes ? nodes->size() : 0;
  bool ok = true;
  auto name = [&](std::uint32_t i) { return ir::named(*nodes->Get(i), i); };
  auto fail = [&](std::int64_t node, const std::string& why,
                  const ir::DiagnosticCode& code = ir::code("PACKAGE_INVALID")) {
    ir::Diagnostic& x = d.add(code, "Composition.view_group: " + why);
    if (node >= 0 && node < std::int64_t(count)) {
      const schema::Node& n = *nodes->Get(std::uint32_t(node));
      x.node_id = n.id();
      if (const schema::Provenance* prov = n.provenance()) {
        if (prov->file()) x.file = prov->file()->str();
        x.line = prov->line();
      }
    }
    ok = false;
  };
  if (g >= count) {
    fail(-1, "node " + std::to_string(g) + " does not exist");
    return false;
  }
  auto parent = [&](std::uint32_t i) -> std::int64_t {
    const std::int32_t p = nodes->Get(i)->parent();
    return p >= 0 && std::uint32_t(p) < i ? p : -1;
  };
  // Each node's embedding resolved through its parents, as the evaluator resolves it
  // (scene.cpp Preparer::node), and whether it lies below the group.
  std::vector<schema::Embedding> embedding(count, schema::Embedding::Screen);
  std::vector<char> below(count, 0);
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::int64_t p = parent(i);
    const schema::Embedding own = nodes->Get(i)->embedding();
    embedding[i] = own != schema::Embedding::Inherit ? own : p >= 0 ? embedding[std::size_t(p)] : schema::Embedding::Screen;
    below[i] = p >= 0 && (std::uint32_t(p) == g || below[std::size_t(p)]);
  }
  const schema::Node& n = *nodes->Get(g);
  const std::string group = name(g);
  if (n.kind_type() != schema::NodeKind::Group)
    fail(g, group + " is a " + schema::EnumNameNodeKind(n.kind_type()) + "; the view group is a Group");
  for (std::int64_t a = g; a >= 0; a = parent(std::uint32_t(a)))
    if (embedding[std::size_t(a)] != schema::Embedding::Screen) {
      fail(g, a == g ? group + " is " + schema::EnumNameEmbedding(embedding[g]) + " content; the view group is Screen content"
                     : group + " lies under " + name(std::uint32_t(a)) + ", which is " +
                           schema::EnumNameEmbedding(embedding[std::size_t(a)]) +
                           " content; the view group is Screen content outside any in-world card");
      break;
    }
  // The camera turns its content in the frame's plane, by Angle: the group and every node that
  // holds it have no Rotation but the constant identity. A draw goes through the 2D rows of its
  // world transform (scene.cpp affine2), which compose across the group only while the group's and
  // its holders' transforms keep z apart from x and y; a tilt would couple the content's z into the
  // frame, while nothing computed below the group (its scene map, framed reads, warp captures)
  // sees it. The constant identity: no Rotation, or a Constant (no track, no expression) whose
  // matrix the evaluator computes as exactly the identity: x, y and z +0 and w 1 or -1
  // (properties.cpp unit_quaternion divides by a length of exactly 1; scene.cpp local_transform's
  // products of zeros are +0). An unnormalized, NaN or zero quaternion is refused, though the
  // evaluator would make some of them the identity.
  //
  // Nor a Skew other than a constant 0: the camera shows its content at one magnification in every direction, which is
  // what a stroke's width below the group and an enclosure of it are taken at (range.cpp view_group_stroke_problem).
  {
    const std::vector<char> skewed = skewed_nodes(*comp);
    std::vector<char> tracked(count, 0);
    if (const auto* tracks = comp->tracks())
      for (const schema::Track* t : *tracks)
        if (t->property() == schema::PropertyId::Rotation && t->node() < count) tracked[t->node()] = 1;
    for (std::int64_t a = g; a >= 0; a = parent(std::uint32_t(a))) {
      const std::uint32_t h = std::uint32_t(a);
      if (skewed[h])
        fail(h, (h == g ? group : name(h) + ", which holds the view group " + group + ",") +
                    " has a Skew other than a constant 0: the camera shows its content at one magnification in every "
                    "direction. Skew the content below it, and leave the camera's Skew unset");
      std::string why;
      if (tracked[h]) {
        why = "a track of clips on it";
      } else if (const auto* props = nodes->Get(h)->properties()) {
        for (const schema::Property* p : *props) {
          if (p->id() != schema::PropertyId::Rotation) continue;
          const schema::Constant* c = p->value_as_Constant();
          if (!c) {
            why = p->value_type() == schema::Value::ExprRef ? "an expression" : "a value taken from the current one";
            continue;
          }
          const auto* v = c->values();
          auto plus_zero = [&](std::uint32_t k) { return std::bit_cast<std::uint64_t>(v->Get(k)) == 0; };
          if (v && v->size() == 4 && plus_zero(0) && plus_zero(1) && plus_zero(2) &&
              (v->Get(3) == 1.0 || v->Get(3) == -1.0))
            continue;
          why = "a constant (";
          for (std::uint32_t k = 0; v && k < v->size(); ++k) why += (k ? ", " : "") + std::to_string(v->Get(k));
          why += ")";
        }
      }
      if (why.empty()) continue;
      fail(h, (h == g ? group : name(h) + ", which holds the view group " + group + ",") +
                  " has a Rotation other than the constant identity (" + why +
                  "): the camera would be tilted out of the frame's plane. Turn the camera with Angle, and leave "
                  "Rotation unset");
    }
  }
  // An item of a container in its flow, stated or not (a child of a flex or grid container is its
  // item, and an absent LayoutItem is in flow): its layout origin would be in the camera's transform.
  const std::int64_t up = parent(g);
  const schema::NodeKind holder = up >= 0 ? nodes->Get(std::uint32_t(up))->kind_type() : schema::NodeKind::NONE;
  const bool contained = holder == schema::NodeKind::FlexContainer || holder == schema::NodeKind::GridContainer;
  if (const auto* item = n.layout_item(); (item && item->in_flow()) || (contained && !item))
    fail(g, group + " is an item of a layout container; the view group's transform is the camera's alone");
  if (n.avoid()) fail(g, group + " is placed by avoidance; the view group's transform is the camera's alone");
  // A node that holds the group is under the same clause: the layout stage measures a Group item as
  // one box over its subtree under each node's constant base transform (layout_items.cpp), so the
  // camera's would enter the item's extent and its siblings' boxes. An item of a container in its
  // flow (stated, or by default with no LayoutItem), or one a pose sets in (a LayoutSet of its
  // LayoutItem). (A holder placed by avoidance is refused below; a layout row on one, after.)
  std::vector<char> holds_group(count, 0);
  for (std::int64_t a = parent(g); a >= 0; a = parent(std::uint32_t(a))) holds_group[std::size_t(a)] = 1;
  const std::string remedy =
      ": the item's box would be measured through the camera. Take the view group out of the item, or take the item "
      "out of the flow (LayoutItem.in_flow false, set by no layout pose)";
  for (std::int64_t a = parent(g); a >= 0; a = parent(std::uint32_t(a))) {
    const std::uint32_t h = std::uint32_t(a);
    const std::int64_t c = parent(h);
    if (c < 0) continue;
    const schema::NodeKind ck = nodes->Get(std::uint32_t(c))->kind_type();
    if (ck != schema::NodeKind::FlexContainer && ck != schema::NodeKind::GridContainer) continue;
    const auto* item = nodes->Get(h)->layout_item();
    if (!item || item->in_flow())
      fail(h, name(h) + ", which holds the view group " + group + ", is an in-flow item of " +
                  name(std::uint32_t(c)) + remedy);
  }
  // No layout pose sets the group or a node that holds it: a pose sets a node when it is on that node
  // or one of its sets names it (C3). check_layout, which runs first and stops a package it refuses
  // (validate_expressions), holds every set's node to the pose's container or a child of it
  // (check_set), so a set that names the group or a holder has a pose on a holder: the rule is the
  // pose's node alone. Each pose once, by the first of: a set of the group (its item); a set of an
  // out-of-flow holder's item, which would bring it into the flow; else the pose.
  if (const auto* poses = comp->layout_poses())
    for (std::uint32_t k = 0; k < poses->size(); ++k) {
      const schema::LayoutPose& pose = *poses->Get(k);
      const std::uint32_t on = pose.node();
      if (on >= count || !(on == g || holds_group[on])) continue;
      const std::string at = "Composition.layout_poses[" + std::to_string(k) + "]";
      const schema::LayoutSet* of_group = nullptr;
      const schema::LayoutSet* of_item = nullptr;
      for (std::uint32_t j = 0; pose.sets() && j < pose.sets()->size(); ++j) {
        const schema::LayoutSet* x = pose.sets()->Get(j);
        if (x->node() == g && !of_group) of_group = x;
        if (x->node() < count && x->node() != g && holds_group[x->node()] &&
            x->state_type() == schema::LayoutState::LayoutItem && !of_item) {
          const auto* item = nodes->Get(x->node())->layout_item();
          if (item && !item->in_flow()) of_item = x;  // in flow, the holder is refused as an item above
        }
      }
      if (of_group)
        fail(g, group + ": a layout pose sets its item's members (" + at +
                    "); the view group's transform is the camera's alone");
      else if (of_item)
        fail(of_item->node(), name(of_item->node()) + ", which holds the view group " + group +
                                  ", is set by a layout pose (" + at + ") as an item of " + name(on) +
                                  ": the item's box would be measured through the camera. Remove the pose");
      else
        fail(on, at + " is on " + name(on) + (on == g ? ", the view group" : ", which holds the view group " + group) +
                     ": a layout pose cannot be on the view group or a node that holds it. Remove the pose");
    }
  // A layout row names neither the group nor a node that holds it: the build writes one only for a
  // container's in-flow item or an avoider, neither of which holds the group, so a row there is
  // hand-written. (Under the group, items and avoiders get theirs.)
  if (const schema::Baked* baked = pkg.baked()) {
    std::vector<char> named(count, 0);  // 1: a box, 2: a travel, each reported once per node
    auto row = [&](std::uint32_t node, char bit, const char* what) {
      if (node >= count || (node != g && !holds_group[node]) || (named[node] & bit)) return;
      named[node] |= bit;
      fail(node, node == g ? group + " has a layout " + what + "; the view group's transform is the camera's alone"
                           : name(node) + ", which holds the view group " + group + ", has a layout " + what +
                                 ": its box would be measured through the camera, and no item or avoider in flow "
                                 "holds the view group");
    };
    if (const auto* boxes = baked->layout())
      for (const schema::LayoutBox* b : *boxes) row(b->node(), 1, "box");
    if (const auto* travels = baked->layout_travel())
      for (const schema::LayoutTravel* t : *travels) row(t->node(), 2, "travel");
  }
  // Avoidance (Node.avoid) measures no clearance across the camera: an avoider and every obstacle
  // it names are on one side of the group, all under it or none under it nor holding it (the group
  // or an ancestor of it, whose footprint takes in camera content), so no avoider holds it.
  {
    std::vector<char> holds(count, 0);
    for (std::int64_t a = g; a >= 0; a = parent(std::uint32_t(a))) holds[std::size_t(a)] = 1;
    for (std::uint32_t i = 0; i < count; ++i) {
      const schema::Avoid* avoid = nodes->Get(i)->avoid();
      if (!avoid || i == g) continue;
      if (holds[i])
        fail(i, name(i) + " is placed by avoidance and holds the view group " + group +
                    ": its footprint takes in camera content, so its clearance would be measured through the camera");
      if (const auto* obstacles = avoid->obstacles())
        for (const std::uint32_t o : *obstacles) {
          if (o >= count || (bool(below[o]) == bool(below[i]) && !holds[o])) continue;
          const std::string side = o == g       ? "is the view group " + group
                                   : holds[o]   ? "holds the view group " + group
                                   : below[o]   ? "lies under the view group " + group
                                                : "lies outside the view group " + group;
          fail(i, name(i) + " is placed by avoidance with the obstacle " + name(o) + ", which " + side +
                      ", while it lies " + (below[i] ? "under" : "outside") +
                      " it: an avoider and its obstacles are on one side of the view group, all under it or none "
                      "under it nor holding it");
        }
    }
  }
  // A node that draws a captured outline and the outline's two ends are all under the group or none of them is (main's
  // ruling, closed by default): an end reaches that node through the transforms between them, which hold the camera when
  // the two are on either side of it, and an end that holds the group takes in camera content.
  {
    std::vector<char> holds(count, 0);
    for (std::int64_t a = g; a >= 0; a = parent(std::uint32_t(a))) holds[std::size_t(a)] = 1;
    each_captured(*comp, [&](std::uint32_t i, std::uint32_t k, const schema::OutlineCapture& c) {
      for (const auto& [role, end] : {std::pair{"source", c.source()}, std::pair{"target", c.target()}}) {
        const std::uint32_t e = end->node();
        if (e == kNone || (!holds[e] && bool(below[e]) == bool(below[i]))) continue;
        const auto lies = [&](std::uint32_t x) { return holds[x] ? " holds" : below[x] ? " lies under" : " lies outside"; };
        fail(i,
             name(i) + lies(i) + " the view group " + group + ", and its captured outline " + std::to_string(k + 1) + "'s " +
                 role + " " + name(e) + lies(e) + " it" +
                 (holds[e] ? ": what an outline goes from or to does not hold the view group."
                           : ": the outline reaches its ends through the transforms between them, which would hold the "
                             "camera on one side and not the other.") +
                 " Put the node and both ends on one side of the view group: all under it, or none of them under it and "
                 "neither end holding it",
             ir::code("MORPH_ENDPOINT"));
      }
    });
  }
  // Below it, Screen 2D content only, by an allow-list closed by default (C3's ruling): groups,
  // 2D draws, trackers (V3's compile hangs a scene's read trackers at its root) and layout
  // containers, whose stage works in the container's own coordinates and reads no ancestor of it
  // (V8), and copies of 2D nodes. A 2D camera moves nothing through the world.
  const std::vector<char> flat = flat_copies(*comp);
  for (std::uint32_t i = 0; i < count; ++i) {
    if (!below[i] || flat[i]) continue;
    const schema::NodeKind kind = nodes->Get(i)->kind_type();
    switch (kind) {
      case schema::NodeKind::Group:
      case schema::NodeKind::Path2D:
      case schema::NodeKind::Text:
      case schema::NodeKind::Equation:
      case schema::NodeKind::Glyph:
      case schema::NodeKind::Tracker:
      case schema::NodeKind::GradientStop:
      case schema::NodeKind::StopList:
      case schema::NodeKind::ColorScale:
      case schema::NodeKind::LinearGradient:
      case schema::NodeKind::RadialGradient:
      case schema::NodeKind::SoftPicture:
      case schema::NodeKind::ImagePaint:
      case schema::NodeKind::Shader:
      case schema::NodeKind::Inside:
      case schema::NodeKind::ShaderValue:
      case schema::NodeKind::FieldPaint:
      case schema::NodeKind::FieldSet:
      case schema::NodeKind::Form:
      case schema::NodeKind::FormLamp:
      case schema::NodeKind::FormPaint:
      case schema::NodeKind::WideLight:
      case schema::NodeKind::FormLight:
      case schema::NodeKind::RestMesh:
      case schema::NodeKind::Edge:
      case schema::NodeKind::EdgePlace:
      case schema::NodeKind::Table:
      case schema::NodeKind::SampledField:
      case schema::NodeKind::Wind:
      case schema::NodeKind::Pin:
      case schema::NodeKind::Vent:
      case schema::NodeKind::Bake:
      case schema::NodeKind::Footage:
      case schema::NodeKind::Rig:
      case schema::NodeKind::FlexContainer:
      case schema::NodeKind::GridContainer:
        break;
      default:
        fail(i, name(i) + " is a " + schema::EnumNameNodeKind(kind) + " under the view group " + group +
                    ", which holds groups, trackers, layout containers and Screen 2D draws only" +
                    (kind == schema::NodeKind::Copies ? ", with copies of them" : ""));
        continue;
    }
    if (embedding[i] != schema::Embedding::Screen)
      fail(i, name(i) + " is " + schema::EnumNameEmbedding(embedding[i]) + " content under the view group " + group +
                  ", which holds groups, trackers, layout containers and Screen 2D draws only");
  }
  // A World or box read of the group or of anything under it answers at the group or below it:
  // unframed, or framed at an ancestor of the group (Read.frame is the node read or an ancestor of
  // it), its value holds the camera's transform, and so would whatever it places, directly or
  // through a node outside the group that a node under it reads. A Property read is left alone.
  // A writer outside the view group that reads camera content in world coordinates (a label fixed
  // to the screen) is refused; it is opened by whoever adds content fixed to the frame (`C5`), with
  // the flow analysis it needs.
  // A box (AnchorBox or PointsBox) of a node that holds the group, an ancestor of it, takes in the
  // camera's content whatever its frame: refused. A World read of it is its own transform alone.
  if (const auto* reads = comp->reads())
    for (std::uint32_t r = 0; r < reads->size(); ++r) {
      const schema::Read& e = *reads->Get(r);
      const ReadRule rule = read_rule(*comp, e.node(), e.channel(), e.property(), e.frame());
      if (rule == ReadRule::BoxHoldsViewGroup) {
        const std::string channel = schema::EnumNameReadChannel(e.channel());
        fail(e.node(), "Composition.reads[" + std::to_string(r) + "]: " + (channel[0] == 'A' ? "an " : "a ") +
                           channel + " read of " + name(e.node()) + ", which holds the view group " + group +
                           ": the box takes in the camera's content, whatever its frame");
        continue;
      }
      if (rule != ReadRule::UnframedUnderViewGroup && rule != ReadRule::FramedOutsideViewGroup) continue;
      const std::uint32_t f = e.frame();
      const std::string what = "Composition.reads[" + std::to_string(r) + "]: a " +
                               schema::EnumNameReadChannel(e.channel()) + " read of " + name(e.node());
      const std::string remedy =
          ": its value holds the camera's transform. A read of the view group or of anything under it is framed "
          "(Read.frame) at the group or below it";
      if (f == kWorldFrame)
        fail(e.node(), what + " is unframed, in world coordinates, under the view group " + group + remedy);
      else
        fail(e.node(), what + " is framed at " + (f < count ? name(f) : "node " + std::to_string(f)) +
                           ", which is not the view group " + group + " or under it" + remedy);
    }
  return ok;
}

}  // namespace

ReadRule read_rule(const schema::Composition& comp, std::uint32_t node, schema::ReadChannel channel,
                   schema::PropertyId property, std::uint32_t frame) {
  const auto* nodes = comp.nodes();
  const std::uint32_t count = nodes ? nodes->size() : 0;
  if (node >= count) return ReadRule::Fine;  // the shape's (read_entry_invalid)
  if (channel == schema::ReadChannel::Property)  // a Property read is not the view group's
    return property == schema::PropertyId::Choice && property_on_wrong_kind(*nodes->Get(node), property)
               ? ReadRule::ChoiceNotGlyph
               : ReadRule::Fine;
  // The three channels by name: any other (a value no channel has, which the shape refuses) is
  // not this rule's.
  const bool box = channel == schema::ReadChannel::AnchorBox || channel == schema::ReadChannel::PointsBox;
  const std::uint32_t g = comp.view_group();
  if ((!box && channel != schema::ReadChannel::World) || g >= count) return ReadRule::Fine;
  auto parent = [&](std::uint32_t i) -> std::int64_t {
    const std::int32_t p = nodes->Get(i)->parent();
    return p >= 0 && std::uint32_t(p) < i ? p : -1;
  };
  auto holds = [&](std::uint32_t a, std::uint32_t b) {  // a is b or an ancestor of it
    for (std::int64_t m = b; m >= 0; m = parent(std::uint32_t(m)))
      if (std::uint32_t(m) == a) return true;
    return false;
  };
  if (box && node != g && holds(node, g)) return ReadRule::BoxHoldsViewGroup;
  if (!holds(g, node)) return ReadRule::Fine;  // neither the group nor under it
  if (frame != kWorldFrame && frame < count && holds(g, frame)) return ReadRule::Fine;
  return frame == kWorldFrame ? ReadRule::UnframedUnderViewGroup : ReadRule::FramedOutsideViewGroup;
}

bool unimplemented(ir::Diagnostics& diagnostics, std::string message) {
  diagnostics.add(ir::code("SCHEMA_MEMBER_UNIMPLEMENTED"), std::move(message));
  return false;
}

bool check_redraw_slots(const schema::ScenePackage& pkg, ir::Diagnostics& d, const PackageResources* resources) {
  const bool slots = redraw_slots(pkg, d, resources);
  return check_switches(pkg, d, resources) && slots;
}

std::uint64_t points_scans() { return g_points_scans.load(std::memory_order_relaxed); }

std::optional<PathPointsMemo> hashed_points_memo(const ir::Container& container) {
  if (container.verified != ir::Verify::Full) return std::nullopt;
  // The process's hashes found finite; past a million of them (32 MiB) the set starts again.
  struct Set {
    std::mutex mutex;
    std::set<ir::Hash> finite;
  };
  static Set& set = *new Set;
  const ir::Container* c = &container;
  return PathPointsMemo{
      [c](std::uint32_t r) {
        if (r >= c->resources.size()) return false;
        std::lock_guard lock(set.mutex);
        return set.finite.count(c->resources[r].hash) != 0;
      },
      [c](std::uint32_t r) {
        if (r >= c->resources.size()) return;
        std::lock_guard lock(set.mutex);
        if (set.finite.size() >= (std::size_t(1) << 20)) set.finite.clear();
        set.finite.insert(c->resources[r].hash);
      }};
}

namespace {

/// The value of an expression whose binding time is Constant, at build: its Read leaves taken from
/// what they read where that is a constant too (a Property read of a node's base value, an
/// expression's in turn, or the unset value), never from a world or box read, which needs the
/// layout and the typeset outlines that come after validation. Nothing when it cannot be resolved.
/// Reads are resolved in a post-order walk with an explicit stack, into one buffer by read index
/// (package-wide, and a resolved constant never changes), each expression compiled from the
/// subgraph it reaches, so a chain of reads costs what it visits and no stack depth.
class Constants {
 public:
  Constants(const schema::ScenePackage& pkg, const Graph& graph)
      : pkg_(pkg), graph_(graph), stamp_(graph.nodes.size(), 0), remap_(graph.nodes.size(), 0) {
    if (const auto* tracks = pkg.composition()->tracks())
      for (const schema::Track* tr : *tracks)
        if (tr->clips() && tr->clips()->size()) tracked_.insert({tr->node(), tr->property()});
    const auto* reads = pkg.composition()->reads();
    values_.assign(reads ? reads->size() : 0, std::numeric_limits<double>::quiet_NaN());
    state_.assign(values_.size(), kUnseen);
  }

  std::optional<std::vector<double>> value(std::span<const std::uint32_t> outputs) {
    for (std::uint32_t r : reads_in(outputs))
      if (!resolve(r)) return std::nullopt;
    return evaluate(outputs);
  }

 private:
  enum State : std::uint8_t { kUnseen, kOpen, kDone, kFailed };

  /// The reads an expression reaches, with one stamp array for every walk (each a new mark).
  std::vector<std::uint32_t> reads_in(std::span<const std::uint32_t> outputs) {
    std::vector<std::uint32_t> out, stack(outputs.begin(), outputs.end());
    const std::uint32_t mark = ++mark_;
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (x >= graph_.nodes.size() || stamp_[x] == mark) continue;
      stamp_[x] = mark;
      const ExprNode& n = graph_.nodes[x];
      if (n.op == ExprOp::Read) out.push_back(n.index);
      for (std::uint32_t o : n.operands()) stack.push_back(o);
    }
    return out;
  }

  /// The outputs' values, compiled from the subgraph they reach alone (Program::compile costs
  /// the graph it is given: the whole graph's, once per read of a chain, would be quadratic).
  std::optional<std::vector<double>> evaluate(std::span<const std::uint32_t> outputs) {
    const std::size_t size = graph_.nodes.size();
    std::vector<std::uint32_t> live, stack(outputs.begin(), outputs.end());
    const std::uint32_t mark = ++mark_;
    while (!stack.empty()) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (x >= size) return std::nullopt;
      if (stamp_[x] == mark) continue;
      stamp_[x] = mark;
      live.push_back(x);
      for (std::uint32_t o : graph_.nodes[x].operands()) stack.push_back(o);
    }
    std::sort(live.begin(), live.end());  // source order: operands before their users
    Graph sub;
    sub.nodes.reserve(live.size());
    for (std::uint32_t k = 0; k < live.size(); ++k) remap_[live[k]] = k;
    for (std::uint32_t x : live) {
      ExprNode n = graph_.nodes[x];
      for (std::uint32_t* o : {&n.a, &n.b, &n.c})
        if (*o != kNone) *o = remap_[*o];
      for (std::uint32_t& o : n.args) o = remap_[o];
      if (n.op == ExprOp::Sampled)
        if (auto it = graph_.tables.find(n.resource); it != graph_.tables.end()) sub.tables.insert(*it);
      if (n.op == ExprOp::Field)
        if (auto it = graph_.fields.find(n.index); it != graph_.fields.end()) sub.fields.insert(*it);
      if (n.op == ExprOp::ScaleColor)
        if (auto it = graph_.scales.find(n.index); it != graph_.scales.end()) sub.scales.insert(*it);
      sub.nodes.push_back(std::move(n));
    }
    std::vector<std::uint32_t> outs;
    for (std::uint32_t o : outputs) outs.push_back(remap_[o]);
    std::string error;  // an unbound table does not compile
    auto program = Program::compile(sub, outs, 0, error);
    if (!program) return std::nullopt;
    std::vector<double> out(outputs.size());
    Point at;
    at.reads = values_;
    program->evaluate(at, out);
    return out;
  }

  /// What read `r` reads: its property's info and, when its base value is an expression, that
  /// expression; nothing when it is not a constant this resolves.
  struct Target {
    const PropertyInfo* info = nullptr;
    std::vector<double> value;               // a Constant or the unset value
    std::span<const std::uint32_t> outputs;  // or an expression
  };
  std::optional<Target> target(std::uint32_t r) const {
    const schema::Read& e = *pkg_.composition()->reads()->Get(r);
    const auto* nodes = pkg_.composition()->nodes();
    if (e.channel() != schema::ReadChannel::Property || e.captured() || !nodes || e.node() >= nodes->size())
      return std::nullopt;
    const schema::Node& n = *nodes->Get(e.node());
    const schema::PropertyId id = e.property();
    if (tracked_.count({e.node(), id})) return std::nullopt;  // no constant
    Target t;
    t.info = property_info(id);
    if (!t.info || e.component() >= t.info->components) return std::nullopt;
    t.value.assign(t.info->unset.begin(), t.info->unset.begin() + t.info->components);
    if (const auto* props = n.properties())
      for (const schema::Property* p : *props) {
        if (p->id() != id) continue;
        if (const schema::Constant* c = p->value_as_Constant()) {
          if (!c->values() || c->values()->size() != t.info->components) return std::nullopt;
          t.value.assign(c->values()->begin(), c->values()->end());
        } else if (const schema::ExprRef* ref = p->value_as_ExprRef(); ref && ref->outputs()) {
          if (ref->outputs()->size() != t.info->components) return std::nullopt;
          t.outputs = {ref->outputs()->data(), ref->outputs()->size()};
        } else {
          return std::nullopt;  // FromCurrent is no base value
        }
      }
    return t;
  }

  /// Read `r`'s value into values_, what it reads first: true when it is resolved.
  bool resolve(std::uint32_t root) {
    if (root >= state_.size()) return false;
    std::vector<std::uint32_t> stack{root};
    while (!stack.empty()) {
      const std::uint32_t r = stack.back();
      if (state_[r] == kDone || state_[r] == kFailed) {
        stack.pop_back();
        continue;
      }
      const auto t = target(r);
      if (!t) {
        state_[r] = kFailed;
        continue;
      }
      if (state_[r] == kUnseen) {  // open it: what its expression reads goes first
        state_[r] = kOpen;
        for (std::uint32_t q : reads_in(t->outputs)) {
          if (q >= state_.size() || state_[q] == kOpen) {  // a cycle: read_graph names it
            state_[r] = kFailed;
            break;
          }
          if (state_[q] == kUnseen) stack.push_back(q);
        }
        continue;
      }
      // Open, and what it reads is settled.
      std::vector<double> v = t->value;
      bool ok = true;
      if (!t->outputs.empty()) {
        for (std::uint32_t q : reads_in(t->outputs)) ok = ok && state_[q] == kDone;
        std::optional<std::vector<double>> x;
        if (ok) x = evaluate(t->outputs);
        ok = ok && x.has_value();
        if (ok) v = std::move(*x);
      }
      if (ok) {
        if (is_turn(pkg_.composition()->reads()->Get(r)->property())) {
          const auto q = unit_quaternion({v[0], v[1], v[2], v[3]});  // as evaluation takes it (scene.cpp)
          v.assign(q.begin(), q.end());
        }
        values_[r] = v[pkg_.composition()->reads()->Get(r)->component()];
      }
      state_[r] = ok ? kDone : kFailed;
      stack.pop_back();
    }
    return state_[root] == kDone;
  }

  const schema::ScenePackage& pkg_;
  const Graph& graph_;
  std::set<std::pair<std::uint32_t, schema::PropertyId>> tracked_;
  std::vector<std::uint32_t> stamp_;
  std::vector<std::uint32_t> remap_;  // a graph node's index in the subgraph being compiled
  std::uint32_t mark_ = 0;
  std::vector<double> values_;  // by read index: a resolved read's value, NaN until then
  std::vector<State> state_;    // by read index
};

}  // namespace

std::function<std::optional<std::vector<double>>(std::span<const std::uint32_t>)> constant_evaluator(
    const schema::ScenePackage& package, const Graph& graph) {
  return [constants = std::make_shared<Constants>(package, graph)](std::span<const std::uint32_t> outputs) {
    return constants->value(outputs);
  };
}

namespace {

/// Refuses glyph `i`'s constant choice `v`, which names neither an item nor explicit empty (check_choices
/// at validation; check_deferred_choices after the layout and the typesetting).
void refuse_choice_value(const schema::ScenePackage& pkg, std::uint32_t i, double v, std::uint32_t choices,
                         ir::Diagnostics& d) {
  char value[32];  // the shortest form that reads back as v, nan and inf included
  const auto end = std::to_chars(value, value + sizeof value, v).ptr;
  Context ctx;
  ctx.node = i;
  locate(d.add(ir::code("PACKAGE_INVALID"),
               "node " + std::to_string(i) + " (Glyph): its choice is the constant " + std::string(value, end) +
                   ", which selects no item: a constant choice is an integer from 0 to " + std::to_string(choices) +
                   ", the number of its alternates and outlines, or -1 for empty (C3 AD9)"),
         pkg, ctx);
}

bool valid_constant_glyph_choice(double v, std::uint32_t choices) {
  return v == -1 || (std::isfinite(v) && v >= 0 && v <= choices && v == std::floor(v));
}

}  // namespace

bool check_choices(const schema::ScenePackage& pkg, const Graph& graph, std::span<const NodeFacts> facts,
                   ir::Diagnostics& d, const PackageResources* resources, std::vector<std::uint32_t>* deferred) {
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  if (nodes == nullptr) return true;
  using P = schema::PropertyId;
  std::set<std::uint32_t> tracked;  // glyphs with a clip on their Choice
  if (const auto* tracks = comp->tracks())
    for (const schema::Track* tr : *tracks)
      if (tr->clips() && tr->property() == P::Choice && tr->clips()->size()) tracked.insert(tr->node());
  bool ok = true;
  Graph bound;
  std::optional<Constants> constants;
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    const schema::Glyph* g = n.kind_as_Glyph();
    if (g == nullptr) continue;  // a redraw slot's base is check_redraw_slots'

    const schema::Property* base = nullptr;
    if (const auto* props = n.properties())
      for (const schema::Property* p : *props)
        if (p->id() == P::Choice) base = p;
    const schema::ExprRef* ref = base ? base->value_as_ExprRef() : nullptr;
    std::span<const std::uint32_t> outputs;
    if (ref && ref->outputs()) outputs = {ref->outputs()->data(), ref->outputs()->size()};
    bool timed = tracked.count(i) > 0, valid = true;
    for (std::uint32_t o : outputs) {
      if (o >= facts.size()) {
        valid = false;  // the walk names it
        continue;
      }
      timed = timed || facts[o].has_time;
    }
    if (base == nullptr || timed || !valid) continue;
    // A constant: its one value, through what it reads where that is constant too.
    std::optional<double> v;
    if (const schema::Constant* c = base->value_as_Constant(); c && c->values() && c->values()->size() == 1) {
      v = c->values()->Get(0);
    } else if (outputs.size() == 1) {
      if (!constants) {  // Sampled tables bound where the package's resources are given
        if (resources) bound = package_graph(pkg, *resources);
        constants.emplace(pkg, resources ? bound : graph);
      }
      if (auto x = constants->value(outputs)) v = (*x)[0];
    }
    if (!v) {  // a world or box read: checked after the layout and the typesetting
      if (deferred && outputs.size() == 1) deferred->push_back(i);
      continue;  // another shape: the evaluator's load names it
    }
    const std::uint32_t choices = drawings_of(n) - 1;
    if (valid_constant_glyph_choice(*v, choices)) continue;
    refuse_choice_value(pkg, i, *v, choices, d);
    ok = false;
  }
  return ok;
}

bool check_deferred_choices(const ir::Container& package, std::span<const std::uint32_t> glyphs,
                            ir::Diagnostics& diagnostics, std::vector<std::uint32_t>* unchecked) {
  const schema::ScenePackage& pkg = *package.package();
  const auto* nodes = pkg.composition()->nodes();
  std::vector<std::uint32_t> checked;
  if (unchecked) unchecked->clear();
  for (std::uint32_t i : glyphs) {
    // One the typeset stage has not bound: the entity stage refuses it, or a later bake checks it.
    bool bound = i < nodes->size() && nodes->Get(i)->kind_as_Glyph();
    if (bound) {
      const schema::Glyph& g = *nodes->Get(i)->kind_as_Glyph();
      bound = g.item() != 0xFFFFFFFFu;
      if (g.alternates())
        for (const schema::GlyphAlt* a : *g.alternates()) bound = bound && a->item() != 0xFFFFFFFFu;
    }
    if (bound) checked.push_back(i);
    else if (unchecked) unchecked->push_back(i);
  }
  if (checked.empty()) return true;
  auto evaluator = SceneEvaluator::create(package, diagnostics);
  if (!evaluator) return false;
  // Constant: its value at any instant is its value.
  const EvaluatedScene scene = evaluator->evaluate(0);
  bool ok = true;
  for (std::uint32_t i : checked) {
    const double v = scene.nodes[i][schema::PropertyId::Choice][0];
    const std::uint32_t choices = drawings_of(*nodes->Get(i)) - 1;
    if (valid_constant_glyph_choice(v, choices)) continue;
    refuse_choice_value(pkg, i, v, choices, diagnostics);
    ok = false;
  }
  return ok;
}

namespace {
bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics, const WalkPlan& plan,
                          CheckedExpressions* made, const PackageResources* resources = nullptr,
                          std::vector<std::uint32_t>* deferred = nullptr);

/// The schema's own rule (SinkRule), planned once.
const WalkPlan& schema_plan() {
  static const WalkPlan plan(baked_sink_attribute);
  return plan;
}
}  // namespace

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  return validate_expressions(pkg, diagnostics, schema_plan(), nullptr);
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics,
                          const PackageResources& resources, std::vector<std::uint32_t>* deferred,
                          std::optional<ReadGraph>* order) {
  if (deferred) deferred->clear();
  if (order) order->reset();
  CheckedExpressions made;
  const bool ok = validate_expressions(pkg, diagnostics, schema_plan(), &made, &resources, deferred);
  if (order) *order = std::move(made.order);
  return ok;
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics,
                          CheckedExpressions& made, const PackageResources* resources) {
  made = {};
  return validate_expressions(pkg, diagnostics, schema_plan(), &made, resources);
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics, const SinkRule& is_sink) {
  return validate_expressions(pkg, diagnostics, WalkPlan(is_sink), nullptr);
}

namespace {
/// A value of a named row that a property has changes by itself as the time goes, where its table has samples: no Read tells of it.
/// What a table's formula reads of another is followed by where that one stands (RowSources).
void rows_that_move(const schema::Composition& comp, const Graph& graph, std::vector<NodeFacts>& facts) {
  if (!comp.column_reads() || !comp.column_reads()->size()) return;
  std::vector<char> of_property(graph.nodes.size(), 0);
  for (const schema::Node* n : *comp.nodes())
    for (std::uint32_t k = 0; n->properties() && k < n->properties()->size(); ++k)
      if (const auto* e = n->properties()->Get(k)->value_as_ExprRef(); e && e->outputs())
        for (const std::uint32_t o : *e->outputs())
          if (o < of_property.size()) of_property[o] = 1;
  for (std::size_t i = graph.nodes.size(); i-- > 0;)  // operands come before what they are of
    if (of_property[i])
      for (const std::uint32_t o : graph.nodes[i].operands()) of_property[o] = 1;
  for (std::size_t i = 0; i < graph.nodes.size(); ++i) {
    if (!of_property[i]) continue;
    const ExprNode& n = graph.nodes[i];
    if (n.op == ExprOp::Column && n.a != kNone) {
      const schema::Table* t = comp.nodes()->Get(comp.column_reads()->Get(n.index)->table())->kind_as_Table();
      facts[i].has_time = facts[i].has_time || (t->samples() && t->samples()->size());
    }
    for (const std::uint32_t o : n.operands()) facts[i].has_time = facts[i].has_time || facts[o].has_time;
  }
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics, const WalkPlan& plan,
                          CheckedExpressions* made, const PackageResources* resources,
                          std::vector<std::uint32_t>* deferred) {
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return true;
  // V2's checks, and the node kinds a trim or a choice may sit on (validate.h).
  bool members = check_path_attributes(pkg, diagnostics);
  members = check_property_kinds(pkg, diagnostics) && members;
  members = check_paints(pkg, diagnostics) && members;
  members = check_scales(pkg, diagnostics) && members;
  members = check_orders(pkg, diagnostics, resources) && members;
  members = check_layers(pkg, diagnostics) && members;
  members = check_lens(pkg, diagnostics) && members;
  members = check_places(pkg, diagnostics) && members;
  members = check_uprights(pkg, resources, diagnostics) && members;
  members = check_colors(pkg, diagnostics) && members;
  members = check_shapes(pkg, diagnostics) && members;
  members = check_bends(pkg, diagnostics) && members;
  members = check_rigs(pkg, diagnostics) && members;
  members = check_maps(pkg, diagnostics) && members;
  members = check_cuts(pkg, diagnostics) && members;
  members = check_marks(pkg, diagnostics) && members;
  members = check_clear(pkg, diagnostics) && members;
  members = check_not_drawn_yet(pkg, diagnostics) && members;
  members = check_lights(pkg, diagnostics) && members;
  members = check_shaders(pkg, diagnostics) && members;
  members = check_finish(pkg, diagnostics) && members;
  members = check_tables(pkg, diagnostics) && members;
  members = check_fields(pkg, diagnostics) && members;
  members = check_bakes(pkg, diagnostics) && members;
  members = check_path_ops(pkg, diagnostics) && members;
  members = check_outlines(pkg, diagnostics) && members;
  members = check_trails(pkg, diagnostics) && members;  // C3 V7 (trail.h)
  members = check_glyph_nodes(pkg, diagnostics) && members;
  members = check_switches(pkg, diagnostics, resources) && members;
  members = redraw_slots(pkg, diagnostics, resources) && members;  // C3's redraw floor (check_redraw_slots)
  if (!members) return false;
  // V8's (C3 Z6). Malformed, the package stops here, so every value the walk below reaches in a pose's set is
  // one the set names, and every obstacle avoidance names exists.
  if (!check_layout(pkg, diagnostics)) return false;
  if (!check_view_group(pkg, diagnostics)) return false;
  if (const std::uint32_t b = comp->background_of(); b != kWorldFrame) {
    const std::uint32_t count = comp->nodes() ? comp->nodes()->size() : 0;
    if (b >= count || comp->nodes()->Get(b)->kind_type() != schema::NodeKind::Path2D) {
      diagnostics.add(ir::code("PACKAGE_INVALID"),
                      "Composition.background_of: node " + std::to_string(b) + " is no Path2D, whose fill colour the background is");
      return false;
    }
  }
  CheckedExpressions here;
  CheckedExpressions& to = made ? *made : here;
  to.graph = from_schema(comp->expr());
  const Graph& graph = to.graph;
  std::string error;
  to.facts = validate(graph, error);
  if (to.facts.empty() && !graph.nodes.empty()) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), error);
    return false;
  }
  if (!check_column_reads(pkg, graph, diagnostics)) return false;
  rows_that_move(*comp, graph, to.facts);
  std::vector<std::int32_t> copied;  // by node: the Copies above it
  if (!check_copies(pkg, graph, diagnostics, copied) || !check_lines(pkg, graph, diagnostics)) return false;
  // Binding times through reads (reads.h), and the order they need: a cycle of
  // reads is EXPR_READ_CYCLE.
  auto through = facts_through_reads(pkg, graph, to.facts, diagnostics);
  if (!through) return false;
  to.through = std::move(*through);
  to.order = read_graph(pkg, graph, diagnostics);
  if (!to.order) return false;
  if (!check_bake_reads(pkg, graph, *to.order, diagnostics)) return false;
  const std::vector<NodeFacts>& facts = to.through;
  bool ok = check_choices(pkg, graph, facts, diagnostics, resources, deferred);
  ok = check_own_times(pkg, graph, *to.order, diagnostics) && ok;
  // Per expression node, whether it reaches a captured read (C3 AD7: valid only where
  // a clip's start is), in one pass: operands precede their users (validate()).
  std::vector<char> holds_capture;
  if (const auto* reads = comp->reads(); reads && std::any_of(reads->begin(), reads->end(), [](const schema::Read* r) {
        return r->captured();
      })) {
    holds_capture.assign(graph.nodes.size(), 0);
    for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
      const ExprNode& n = graph.nodes[i];
      char h = n.op == ExprOp::Read && n.index < reads->size() && reads->Get(n.index)->captured();
      for (std::uint32_t o : n.operands()) h = h || holds_capture[o];
      holds_capture[i] = h;
    }
  }
  // The same of a value of a table: 1 where it names its row, 2 where it is of the row that is worked out there.
  std::vector<char> holds_column;
  std::map<std::uint32_t, bool> by_the_scene;  // of each table that was asked for
  if (comp->column_reads() && comp->column_reads()->size()) {
    holds_column.assign(graph.nodes.size(), 0);
    for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
      const ExprNode& n = graph.nodes[i];
      char h = n.op != ExprOp::Column ? 0 : n.a == kNone ? 2 : 1;
      for (std::uint32_t o : n.operands()) h |= holds_column[o];
      holds_column[i] = h;
    }
  }
  const auto visit = [&](std::span<const std::uint32_t> outputs, const Context& ctx) {
    auto invalid = [&](const std::string& what) {
      ir::Diagnostic& d = diagnostics.add(ir::code("PACKAGE_INVALID"), ctx.path() + ": " + what);
      locate(d, pkg, ctx);
      ok = false;
    };
    for (std::uint32_t o : outputs)
      if (o >= graph.nodes.size()) return invalid("expression node " + std::to_string(o) + " does not exist");
    // A misplaced capture in any output first: invalid, before any member gate below.
    if (!holds_capture.empty() && !ctx.captures)
      for (std::uint32_t o : outputs) {
        if (!holds_capture[o]) continue;
        const std::uint32_t root[1] = {o};  // the offending read, named
        for (std::uint32_t r : reads_of(graph, root))
          if (comp->reads()->Get(r)->captured())
            return invalid("expression node " + std::to_string(o) + " holds Composition.reads[" + std::to_string(r) +
                           "], a captured read, which is taken at a clip's start: valid only in a ProgressClip's "
                           "value, a WarpClip's map or a StepClip's step");
      }
    // Whether a table's samples, if it has any, go by the scene's own time: its SampleTime says that and nothing else.
    const auto goes_by_the_scene = [&](std::uint32_t table) {
      const auto [at, fresh] = by_the_scene.try_emplace(table, false);
      if (!fresh) return at->second;
      const schema::Node& n = *comp->nodes()->Get(table);
      constexpr schema::PropertyId kAlong = schema::PropertyId::SampleTime;
      const schema::Table* t = n.kind_as_Table();
      if (!t) return false;
      if (t->sample_step() == 0) return at->second = true;
      for (std::uint32_t k = 0; comp->tracks() && k < comp->tracks()->size(); ++k)
        if (comp->tracks()->Get(k)->node() == table && comp->tracks()->Get(k)->property() == kAlong) return false;
      for (std::uint32_t k = 0; n.properties() && k < n.properties()->size(); ++k)
        if (const schema::Property& q = *n.properties()->Get(k); q.id() == kAlong)
          if (const auto* e = q.value_as_ExprRef(); e && e->outputs() && e->outputs()->size() == 1)
            return at->second = graph.nodes[e->outputs()->Get(0)].op == ExprOp::Time;
      return false;
    };
    // A value of what is copied may be of the copy's row, and of others beside it (check_copies), and so may where its points go.
    const bool of_a_copy = !holds_column.empty() && (ctx.of_property || ctx.of_bend) && ctx.node >= 0 && copied[std::size_t(ctx.node)] >= 0 &&
                           std::ranges::any_of(outputs, [&](std::uint32_t o) { return holds_column[o] & 2; });
    if (!holds_column.empty() && !ctx.of_row && !of_a_copy)
      for (std::uint32_t o : outputs) {
        if (!holds_column[o]) continue;
        const bool none = holds_column[o] & 2;
        // What a node states of a property may be a row's of a table that holds it itself, along the scene's time.
        const std::uint32_t root[1] = {o};
        if (!none && ctx.of_property && ctx.node >= 0 && std::ranges::all_of(column_reads_of(graph, root), [&](std::uint32_t r) {
              const schema::ColumnRead& x = *comp->column_reads()->Get(r);
              const schema::Table& t = *comp->nodes()->Get(x.table())->kind_as_Table();
              return goes_by_the_scene(x.table()) && (x.component() == kRowItself || x.component() == kRowNumber || t.columns()->Get(x.column())->source() != schema::ColumnSource::Formula);
            }))
          continue;
        ir::Diagnostic& d = diagnostics.add(none ? ir::code("TABLE_INVALID") : ir::code("NOT_DRAWN_YET"),
                                            ctx.path() + (none ? " reads a table's column of the row that is worked out, and none is here: name the row"
                                                               : " reads a row of a table that a formula makes or that has a time of its own, or is itself no property's value: that is not drawn yet"));
        locate(d, pkg, ctx);
        ok = false;
        return;
      }
    for (std::uint32_t o : outputs) {
      const NodeFacts& f = facts[o];
      if (graph.nodes[o].type == ExprType::Tuple)
        return invalid("expression node " + std::to_string(o) + " is a loop; its values are read with LoopResult");
      if (f.free) return invalid("expression node " + std::to_string(o) + " depends on a loop variable outside its loop");
      if (f.params > ctx.params)
        return invalid("expression node " + std::to_string(o) + " reads Param " + std::to_string(f.params - 1) +
                       ", but this field defines " + std::to_string(ctx.params) + " parameter(s)");
      // The bake that reads the scene: C3 V1, M4. A StepClip's step reads it by design
      // (C3 AD13): the step stage evaluates its reads, so it is no baked sink.
      if (ctx.sink && f.has_read) {
        ir::Diagnostic& d = diagnostics.add(
            ir::code("SCHEMA_MEMBER_UNIMPLEMENTED"),
            *ctx.sink + " is baked at build, and its value (" + ctx.path() +
                ") reads another node, which a bake does not evaluate yet (C3 V1, M4)");
        locate(d, pkg, ctx);
        ok = false;
        return;
      }
    }
  };
  walk(plan.of(ir::object_of<schema::ScenePackage>()), reinterpret_cast<const flatbuffers::Table&>(pkg), Context{}, visit);
  return ok && refuse_spring_reads(pkg, diagnostics);
}
}  // namespace

std::vector<std::string> direct_expression_fields() {
  std::vector<std::string> out{"ExprRef.outputs"};
  for (const DirectRef& r : direct_refs())
    for (const char* f : r.fields) out.push_back(std::string(r.table) + "." + f);
  return out;
}

std::vector<std::string> baked_sink_fields() {
  std::vector<std::string> out;
  for (const reflection::Object* o : *ir::schema().objects())
    for (const reflection::Field* f : *o->fields())
      if (ir::has_attribute(*f, "baked_sink")) out.push_back(std::string(short_name(*o)) + "." + f->name()->str());
  return out;
}

// ---------------------------------------------------------------- narrations (C1 K9)

namespace {

// Which of the timing's intervals lie under Timing.root (1) and which not (0), indexed as
// Timing.intervals: a clip's leaf must be one the solve places.
std::vector<char> intervals_under_root(const schema::Timing* timing) {
  const auto* intervals = timing ? timing->intervals() : nullptr;
  const std::uint32_t count = intervals ? intervals->size() : 0;
  std::vector<char> under(count, 0);
  if (timing && timing->root() < count) {
    std::vector<std::uint32_t> stack{timing->root()};
    while (!stack.empty()) {
      const std::uint32_t i = stack.back();
      stack.pop_back();
      if (i >= count || under[i]) continue;
      under[i] = 1;
      if (const auto* c = intervals->Get(i)->children())
        for (const std::uint32_t k : *c) stack.push_back(k);
    }
  }
  return under;
}

}  // namespace

bool check_narrations(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  const schema::Composition* comp = pkg.composition();
  const auto* clips = comp ? comp->narrations() : nullptr;
  if (clips == nullptr || clips->size() == 0) return true;
  const auto* blobs = pkg.blobs();
  const auto* timing = comp->timing();
  const auto* intervals = timing ? timing->intervals() : nullptr;
  const std::uint32_t count = intervals ? intervals->size() : 0;
  const std::vector<char> under = intervals_under_root(timing);
  const std::int64_t num = pkg.frame_rate() ? pkg.frame_rate()->num() : 0;
  const std::int64_t den = pkg.frame_rate() ? pkg.frame_rate()->den() : 0;
  bool ok = true;
  for (std::uint32_t k = 0; k < clips->size(); ++k) {
    const schema::NarrationClip* c = clips->Get(k);
    const std::string name = "narration clip " + std::to_string(k) + (c->key() ? " \"" + c->key()->str() + "\"" : "");
    auto fail = [&](const std::string& why) {
      diagnostics.add(ir::code("PACKAGE_INVALID"), name + ": " + why);
      ok = false;
    };
    if (!blobs || c->blob() >= blobs->size()) {
      fail("its blob " + std::to_string(c->blob()) + " is not in the package's blob table");
    } else if (!blobs->Get(c->blob())->role() || blobs->Get(c->blob())->role()->string_view() != "narration") {
      fail("its blob's role is not \"narration\"");
    }
    if (c->duration() <= 0) {
      fail("its duration is not positive");
      continue;
    }
    if (const auto* words = c->words()) {
      // The code points of the text: every byte that does not continue one.
      std::uint32_t points = 0, from = 0;
      if (c->text())
        for (const char ch : c->text()->string_view()) points += (static_cast<unsigned char>(ch) & 0xC0) != 0x80;
      for (std::uint32_t w = 0; w < words->size(); ++w) {
        const schema::SpokenWord* x = words->Get(w);
        if (x->c0() < from || x->c1() <= x->c0() || x->c1() > points) {
          fail("its word " + std::to_string(w) + " is not the text's next: code points " + std::to_string(x->c0()) +
               " to " + std::to_string(x->c1()) + " after " + std::to_string(from) + ", of " + std::to_string(points));
          break;
        }
        if (x->t0() < 0 || x->t1() < x->t0() || x->t1() > c->duration()) {
          fail("its word " + std::to_string(w) + " is spoken from " + std::to_string(x->t0()) + " to " +
               std::to_string(x->t1()) + " Flicks, which is not a span within the audio's " +
               std::to_string(c->duration()));
          break;
        }
        from = x->c1();
      }
    }
    if (c->interval() >= count || !under[c->interval()]) {
      fail("its interval " + std::to_string(c->interval()) + " is not an interval under the timing's root");
      continue;
    }
    const schema::Interval* iv = intervals->Get(c->interval());
    if (iv->group() != schema::IntervalGroup::Leaf) fail("its interval is not a leaf");
    if (num > 0 && den > 0) {
      const std::int64_t frame = kFlicksPerSecond * den / num;  // whole: the frame rate's check
      if (c->duration() > std::numeric_limits<std::int64_t>::max() - frame) {
        fail("its duration rounded up to the frame grid is not representable");
        continue;
      }
      const std::int64_t rounded = (c->duration() + frame - 1) / frame * frame;
      if (iv->min() != rounded || iv->preferred() != rounded || iv->max() != rounded)
        fail("its interval's min, preferred and max must all be its duration rounded up to the frame grid (" +
             std::to_string(rounded) + " Flicks)");
    }
  }
  return ok;
}

bool check_narration_overlap(const schema::ScenePackage& pkg, std::span<const schema::SolvedInterval> solved,
                             ir::Diagnostics& diagnostics) {
  const schema::Composition* comp = pkg.composition();
  const auto* clips = comp ? comp->narrations() : nullptr;
  if (clips == nullptr || clips->size() < 2) return true;
  auto name = [&](std::uint32_t k) {
    const schema::NarrationClip* c = clips->Get(k);
    return "narration " + std::to_string(k) + (c->key() ? " \"" + c->key()->str() + "\"" : std::string());
  };
  // In order of solved start, each clip against the one that plays latest so far: O(n log n),
  // and one diagnostic per clip that starts while another still plays.
  std::vector<std::uint32_t> order;
  for (std::uint32_t k = 0; k < clips->size(); ++k)
    if (clips->Get(k)->interval() < solved.size()) order.push_back(k);  // else check_narrations refused it
  auto span = [&](std::uint32_t k) -> const schema::SolvedInterval& { return solved[clips->Get(k)->interval()]; };
  std::stable_sort(order.begin(), order.end(),
                   [&](std::uint32_t a, std::uint32_t b) { return span(a).start() < span(b).start(); });
  bool ok = true;
  for (std::size_t i = 1, latest = 0; i < order.size(); ++i) {
    const std::uint32_t a = order[latest], b = order[i];
    const std::int64_t from = span(b).start(), to = std::min(span(a).end(), span(b).end());
    if (from < to) {
      ir::Diagnostic& d = diagnostics.add(ir::code("NARRATION_OVERLAP"), name(std::min(a, b)) + " and " +
                                                                            name(std::max(a, b)) +
                                                                            " both play from frame " +
                                                                            std::to_string(from) + " to frame " +
                                                                            std::to_string(to - 1));
      if (const schema::Provenance* p = comp->timing()->intervals()->Get(clips->Get(b)->interval())->provenance()) {
        if (p->file()) d.file = p->file()->str();
        d.line = p->line();
      }
      ok = false;
    }
    if (span(b).end() > span(a).end()) latest = i;
  }
  return ok;
}

// ---------------------------------------------------------------- generated clips (C3 AD12)

bool is_asset_id(std::string_view id) {
  constexpr std::size_t kMax = 200;  // formats/_check.py ID_MAX
  if (id.empty() || id.size() > kMax) return false;
  auto lower_digit = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
  std::size_t from = 0;
  while (true) {
    const std::size_t slash = id.find('/', from);
    const std::string_view seg = id.substr(from, slash == std::string_view::npos ? std::string_view::npos : slash - from);
    if (seg.empty() || !lower_digit(seg.front())) return false;
    for (const char c : seg)
      if (!lower_digit(c) && c != '.' && c != '_' && c != '-') return false;
    // The id is a path in the lock directory, where "x.json" is an entry file's own name.
    if (seg.ends_with(".json")) return false;
    if (slash == std::string_view::npos) return true;
    from = slash + 1;
  }
}

// Its colour is stated, as code points of H.273; a matrix of 0 is of a file in red, green and blue.
bool colour_stated(const schema::ClipFile& f) {
  return f.primaries() != 0 && f.primaries() != 2 && f.transfer() != 0 && f.transfer() != 2 && f.matrix() != 2;
}

bool check_generated(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  const schema::Composition* comp = pkg.composition();
  const auto* clips = comp ? comp->generated() : nullptr;
  if (clips == nullptr || clips->size() == 0) return true;
  const auto* blobs = pkg.blobs();
  const auto* timing = comp->timing();
  const auto* intervals = timing ? timing->intervals() : nullptr;
  const std::uint32_t count = intervals ? intervals->size() : 0;
  const std::vector<char> under = intervals_under_root(timing);
  const std::int64_t num = pkg.frame_rate() ? pkg.frame_rate()->num() : 0;
  const std::int64_t den = pkg.frame_rate() ? pkg.frame_rate()->den() : 0;
  constexpr std::uint32_t kUnbound = 0xFFFFFFFFu;
  std::set<std::string_view> keys;
  bool ok = true;
  for (std::uint32_t k = 0; k < clips->size(); ++k) {
    const schema::GeneratedClip* c = clips->Get(k);
    const std::string_view key = c->key() ? c->key()->string_view() : std::string_view();
    const std::string name = "generated clip " + std::to_string(k) + " \"" + std::string(key) + "\"";
    auto fail = [&](const std::string& why) {
      diagnostics.add(ir::code("PACKAGE_INVALID"), name + ": " + why);
      ok = false;
    };
    if (!is_asset_id(key))
      fail("its key is not an asset id (one or more '/'-separated segments of [a-z0-9][a-z0-9._-]*, at most 200 "
           "characters, no segment ending in \".json\")");
    else if (!keys.insert(key).second)
      fail("its key is another generated clip's");
    const auto named = [&](const std::string& what, std::uint32_t blob, std::string_view role) {
      if (!blobs || blob >= blobs->size())
        fail(what + " " + std::to_string(blob) + " is not in the package's blob table");
      else if (!blobs->Get(blob)->role() || blobs->Get(blob)->role()->string_view() != role)
        fail(what + "'s role is not \"" + std::string(role) + "\"");
    };
    const auto file = [&](const std::string& what, const schema::ClipFile& f, std::string_view role) {
      named(what + " blob", f.blob(), role);
      if (f.frames() <= 0 || f.width() == 0 || f.height() == 0) fail(what + " file has no frames or no size");
      if (!f.rate() || f.rate()->num() <= 0 || f.rate()->den() <= 0 || f.rate()->num() > 0xFFFFFFFFll ||
          f.rate()->den() > 0xFFFFFFFFll)
        fail(what + " file's frame rate is not positive, in 32-bit terms");
      if (f.alpha() != schema::ClipAlpha::None || f.matte()) fail(what + " file has an alpha, and a generated clip's picture is opaque");
      if (!colour_stated(f))
        fail(what + " file's colour is not specified, or not that of video planes (H.273 code points; what an untagged "
             "file holds is resolved before the package)");
    };
    if (c->file()) {
      file("its", *c->file(), "generated-video");
    } else if (c->interpolated() || c->first() != kUnbound || c->last() != kUnbound) {
      fail("it has an interpolated file or a conditioning frame and no file of its own");
    }
    if (c->interpolated()) {
      file("its interpolated", *c->interpolated(), "interpolated-video");
      if (c->interpolated()->sound()) fail("its interpolated file is marked as having sound, which only its own is mixed from");
    }
    if (c->first() != kUnbound) named("its first frame's blob", c->first(), "conditioning-frame");
    if (c->last() != kUnbound) named("its last frame's blob", c->last(), "conditioning-frame");
    if (c->duration() <= 0) {
      fail("its duration is not positive");
      continue;
    }
    if (c->interval() >= count || !under[c->interval()]) {
      fail("its interval " + std::to_string(c->interval()) + " is not an interval under the timing's root");
      continue;
    }
    const schema::Interval* iv = intervals->Get(c->interval());
    if (iv->group() != schema::IntervalGroup::Leaf) fail("its interval is not a leaf");
    if (num > 0 && den > 0) {
      // The solve's rounding of a bound to the grid (timing.cpp: FrameGrid::frames_ceil).
      const FrameGrid grid(num, den);
      const std::int64_t frames = grid.frames_ceil(c->duration());  // >= 1
      if (!grid.frame_in_range(frames - 1)) {
        fail("its duration rounded up to the frame grid is not representable");
        continue;
      }
      const std::int64_t rounded = grid.frame_start(frames);
      if (iv->min() != rounded || iv->preferred() != rounded || iv->max() != rounded)
        fail("its interval's min, preferred and max must all be its duration rounded up to the frame grid (" +
             std::to_string(rounded) + " Flicks)");
    }
  }
  return ok;
}

// ---------------------------------------------------------------- sound effects (C7)

bool check_footage(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  constexpr std::uint32_t kUnset = 0xFFFFFFFFu;
  const schema::Composition* comp = pkg.composition();
  const auto* nodes = comp ? comp->nodes() : nullptr;
  // A blob has one role, and a file that is footage may be a generated clip elsewhere in the scene, or heard.
  const auto shown = [](std::string_view role) { return role == "footage" || role == "generated-video" || role == "sound"; };
  bool ok = true;
  for (std::uint32_t i = 0; nodes && i < nodes->size(); ++i) {
    const schema::Node& n = *nodes->Get(i);
    const auto fail = [&](const std::string& why) {
      Context ctx;
      ctx.node = i;
      locate(diagnostics.add(ir::code("FOOTAGE_INVALID"), "node " + std::to_string(i) + " (" + schema::EnumNameNodeKind(n.kind_type()) + "): " + why), pkg, ctx);
      ok = false;
    };
    if (const schema::ImagePaint* image = n.kind_as_ImagePaint()) {
      if ((image->data() != nullptr) == (image->footage() != kUnset)) fail("it shows an image or a video, one of the two");
      else if (image->footage() != kUnset && (image->footage() >= nodes->size() || !nodes->Get(image->footage())->kind_as_Footage())) fail("it shows node " + std::to_string(image->footage()) + ", which is no Footage");
      continue;
    }
    const schema::Footage* f = n.kind_as_Footage();
    if (!f) continue;
    const schema::ClipFile* file = f->file();
    if ((file != nullptr) + (f->clip() != kUnset) + (f->view() != nullptr) != 1) {
      fail("it is a generated clip's picture, a file's or a view, one of the three");
      continue;
    }
    if (f->view()) continue;  // check_views' own
    if (!file) {
      const auto* clips = comp->generated();
      if (!clips || f->clip() >= clips->size()) {
        fail("there is no generated clip " + std::to_string(f->clip()));
        continue;
      }
      const schema::GeneratedClip& c = *clips->Get(f->clip());  // the file itself is check_generated's
      if (file = c.interpolated() ? c.interpolated() : c.file(); !file) {
        fail("the generated clip " + std::to_string(f->clip()) + (c.key() ? " \"" + c.key()->str() + "\"" : "") + " has no file yet; what stands in for it is a still picture");
        continue;
      }
    }
    // `whose`: "its file", or its matte.
    const auto check_file = [&](const schema::ClipFile* file, const std::string& whose) {
      if (!pkg.blobs() || file->blob() >= pkg.blobs()->size()) fail("its blob " + std::to_string(file->blob()) + " is not in the package's blob table");
      else if (!pkg.blobs()->Get(file->blob())->role() || !shown(pkg.blobs()->Get(file->blob())->role()->string_view())) fail("its blob's role is not \"footage\", nor that of a generated video or a sound");
      if (file->frames() <= 0) fail(whose + " has no frames");
      if (!file->rate() || file->rate()->num() <= 0 || file->rate()->den() <= 0 || file->rate()->num() > 0xFFFFFFFFll || file->rate()->den() > 0xFFFFFFFFll)
        fail(whose + "'s frame rate is not positive, in 32-bit terms");
      if (!colour_stated(*file))
        fail(whose + "'s colour is not specified, or not that of video planes (H.273 code points)");
    };
    if (f->file()) {
      check_file(file, "its file");
      if (const schema::ClipFile* matte = file->matte()) {
        check_file(matte, "its matte");
        if (matte->alpha() != schema::ClipAlpha::None || matte->matte()) fail("its matte has an alpha or a matte of its own; its brightness is the alpha");
        if (file->alpha() == schema::ClipAlpha::None) fail("it has a matte, and says that it has no alpha");
        if (matte->width() != file->width() || matte->height() != file->height() || matte->turned() != file->turned())
          fail("its matte is " + std::to_string(matte->width()) + " x " + std::to_string(matte->height()) + ", turned by " + std::to_string(matte->turned()) + " quarters, and its picture " +
               std::to_string(file->width()) + " x " + std::to_string(file->height()) + ", by " + std::to_string(file->turned()) + "; both are alike");
      }
    }
    if (file->turned() > 3) fail("its picture is turned by " + std::to_string(file->turned()) + " quarters; one is by 0 to 3");
    if (file->width() == 0 || file->height() == 0 || file->width() > 16384 || file->height() > 16384)
      fail("its picture is " + std::to_string(file->width()) + " x " + std::to_string(file->height()) + "; one has 1 to 16384 pixels a side");
  }
  return ok;
}

bool check_sounds(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  const schema::Composition* comp = pkg.composition();
  const auto* sounds = comp ? comp->sounds() : nullptr;
  if (sounds == nullptr || sounds->size() == 0) return true;
  const std::vector<char> under = intervals_under_root(comp->timing());
  // Longer than any video: their sum with a solved time stays far inside 64 bits.
  constexpr std::int64_t kMostOffset = 1'000'000 * kFlicksPerSecond;
  bool ok = true;
  for (std::uint32_t k = 0; k < sounds->size(); ++k) {
    const schema::SoundClip* c = sounds->Get(k);
    auto fail = [&](const std::string& why) {
      diagnostics.add(ir::code("PACKAGE_INVALID"),
                      "sound " + std::to_string(k) + (c->name() ? " \"" + c->name()->str() + "\"" : "") + ": " + why);
      ok = false;
    };
    if (!pkg.blobs() || c->blob() >= pkg.blobs()->size())
      fail("its blob " + std::to_string(c->blob()) + " is not in the package's blob table");
    if (c->interval() >= under.size() || !under[c->interval()])
      fail("its interval " + std::to_string(c->interval()) + " is not an interval under the timing's root");
    if (const auto* until = c->until()) {
      if (until->interval() >= under.size() || !under[until->interval()])
        fail("the interval it goes on until, " + std::to_string(until->interval()) + ", is not an interval under the timing's root");
      if (until->offset() < -kMostOffset || until->offset() > kMostOffset) fail("where it ends is later or earlier than any video");
    }
    for (const std::int64_t t : {c->overlap(), c->fade_in(), c->fade_out()})
      if (t < 0 || t > kMostOffset) fail("a fade of it, or how long its rounds overlap, is negative or longer than any video");
    if (c->overlap() && !c->loops()) fail("its rounds overlap, and it doesn't go round");
    if (c->loops() && c->duration()) fail("it goes round, and has a duration: its end is where it goes on until");
    if (c->with_picture() && (c->until() || c->loops() || c->fade_in() || c->fade_out() || c->gain_of() != 0xFFFFFFFFu))
      fail("a video's own sound ends, fades and goes round with its picture alone");
    if (c->under_speech() != -1 && !(c->under_speech() >= 0 && c->under_speech() <= 60)) fail("how far it stays under speech is not from 0 to 60 LU");
    if (c->under_speech() >= 0 && c->speech()) fail("it is speech, and makes way for speech");
    if (c->gain_of() != 0xFFFFFFFFu) {
      if (!comp->nodes() || c->gain_of() >= comp->nodes()->size() || !comp->nodes()->Get(c->gain_of())->kind_as_Tracker())
        fail("its gain is that of node " + std::to_string(c->gain_of()) + ", which is no Tracker");
      if (c->levels() && c->levels()->size()) fail("it has levels of its own and a node that says how loud it is");
    }
    for (const std::int64_t t : {c->offset(), c->delay()})
      if (t < -kMostOffset || t > kMostOffset) fail("its offset or its delay is longer than any video");
    if (!(c->gain_db() >= -100 && c->gain_db() <= 40)) fail("its gain is not a number of decibels from -100 to 40");
    for (const std::int64_t t : {c->from(), c->duration()})
      if (t < 0 || t > kMostOffset) fail("what is passed over of its file, or how long it plays, is negative or longer than any video");
    if (const auto* levels = c->levels()) {
      std::int64_t before = -1;
      for (const schema::SoundLevel* l : *levels) {
        if (l->at() <= before || l->at() > kMostOffset) fail("its levels are not in ascending order from where it starts");
        if (!(l->level() >= 0 && l->level() <= 1)) fail("a level of it is not from 0 to 1");
        before = std::max(before, l->at());
      }
    }
  }
  return ok;
}

}  // namespace palladion::eval
