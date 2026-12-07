#include "palladion/eval/validate.h"

#include <algorithm>
#include <optional>
#include <string_view>

#include "palladion/eval/glyph_nodes.h"
#include "palladion/eval/morph_bake.h"
#include "palladion/eval/path_ops.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/reads.h"
#include "palladion/ir/schema.h"

namespace palladion::eval {

namespace {

std::string_view short_name(const reflection::Object& o) {
  const std::string_view n = o.name()->string_view();
  const auto dot = n.rfind('.');
  return dot == std::string_view::npos ? n : n.substr(dot + 1);
}

const reflection::Field* field_named(const reflection::Object& o, std::string_view name) {
  return o.fields()->LookupByKey(name.data());
}

/// The union's hidden type field (id - 1) and the member object of a value.
const reflection::Object* union_member(const reflection::Schema& s, const reflection::Object& o,
                                       const reflection::Field& f, const flatbuffers::Table& t) {
  for (const reflection::Field* tf : *o.fields()) {
    if (tf->id() + 1 != f.id() || tf->type()->base_type() != reflection::UType) continue;
    const std::uint8_t type = t.GetField<std::uint8_t>(tf->offset(), 0);
    const reflection::EnumVal* v = s.enums()->Get(f.type()->index())->values()->LookupByKey(type);
    if (v == nullptr || type == 0) return nullptr;
    return s.objects()->Get(v->union_type()->index());
  }
  return nullptr;
}

/// The tables whose fields name ExprGraph nodes directly, with their domains.
struct DirectRef {
  std::string_view table;
  std::vector<const char*> fields;
  std::uint32_t params;
  bool last_optional;  // a 2D curve's z, a linear tween's rate: `none` when absent
};
const std::vector<DirectRef>& direct_refs() {
  static const std::vector<DirectRef> refs = {
      {"ParametricCurve", {"x", "y", "z"}, 1, true},
      {"ParametricSurface", {"x", "y", "z"}, 2, false},
      {"Tween", {"rate"}, 1, true},
  };
  return refs;
}

/// Where a value sits: for diagnostics and for its consumer's rules.
struct Context {
  std::string path;
  std::int64_t node = -1;
  const flatbuffers::Table* provenance = nullptr;
  std::string sink;          // "Table.field" of the enclosing baked sink, if any
  std::uint32_t params = 0;  // the domain parameters an ExprRef here may read
  std::uint32_t components = 0;  // inside a Track: its property's component count
  bool captures = false;  // a ProgressClip's value or a WarpClip's map: a captured read may stand here
};

/// Walks a package by the binary schema, calling `ref` on every expression it names:
/// each ExprRef table (with the parameters its consumer defines) and the raw node
/// indices of ParametricCurve, ParametricSurface and Tween.rate.
class Walker {
 public:
  using Visit = std::function<void(std::span<const std::uint32_t> outputs, const Context&)>;

  Walker(Visit visit, SinkRule is_sink)
      : s_(ir::schema()),
        expr_ref_(&ir::object("palladion.schema.ExprRef")),
        node_(&ir::object("palladion.schema.Node")),
        expr_clip_(&ir::object("palladion.schema.ExprClip")),
        progress_clip_(&ir::object("palladion.schema.ProgressClip")),
        warp_clip_(&ir::object("palladion.schema.WarpClip")),
        track_(&ir::object("palladion.schema.Track")),
        visit_(std::move(visit)),
        is_sink_(std::move(is_sink)) {}

  void table(const reflection::Object& o, const flatbuffers::Table& t, Context ctx) {
    if (&o == expr_ref_) {
      const reflection::Field* of = field_named(o, "outputs");
      const auto* outputs = t.GetPointer<const flatbuffers::Vector<std::uint32_t>*>(of->offset());
      std::vector<std::uint32_t> out;
      if (outputs) out.assign(outputs->begin(), outputs->end());
      if (ctx.sink.empty() && is_sink_(o, *of)) ctx.sink = "ExprRef.outputs";
      visit_(out, ctx);
      return;
    }
    if (const reflection::Field* pf = field_named(o, "provenance");
        pf && pf->type()->base_type() == reflection::Obj)
      if (const auto* p = t.GetPointer<const flatbuffers::Table*>(pf->offset())) ctx.provenance = p;
    if (&o != node_)
      if (const reflection::Field* nf = field_named(o, "node"); nf && flatbuffers::IsInteger(nf->type()->base_type())) {
        const std::int64_t v = flatbuffers::GetAnyFieldI(t, *nf);
        if (v >= 0) ctx.node = v;
      }
    raw_indices(o, t, ctx);
    if (&o == track_) {
      const auto& track = reinterpret_cast<const schema::Track&>(t);
      const PropertyInfo* info = property_info(track.property());
      ctx.components = info ? info->components : 0;
    }

    for (const reflection::Field* f : ir::fields_by_id(o)) {
      Context c = ctx;
      c.path += "." + f->name()->str();
      if (c.sink.empty() && is_sink_(o, *f)) c.sink = std::string(short_name(o)) + "." + f->name()->str();
      if (&o == expr_clip_ && f->name()->string_view() == "value") c.params = 1;  // clip-local time
      // Progress, then the current value's components (C3 AD7).
      if (&o == progress_clip_ && f->name()->string_view() == "value") {
        c.params = 1 + ctx.components;
        c.captures = true;
      }
      if (&o == warp_clip_ && f->name()->string_view() == "map") {
        c.params = 3;  // progress, x, y
        c.captures = true;
      }
      const reflection::Type& type = *f->type();
      switch (type.base_type()) {
        case reflection::Obj: {
          const reflection::Object& sub = *s_.objects()->Get(type.index());
          if (sub.is_struct()) break;
          if (const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset())) table(sub, *st, c);
          break;
        }
        case reflection::Vector: {
          if (type.element() != reflection::Obj) break;
          const reflection::Object& sub = *s_.objects()->Get(type.index());
          if (sub.is_struct()) break;
          const auto* v = t.GetPointer<const flatbuffers::VectorOfAny*>(f->offset());
          if (v == nullptr) break;
          for (std::size_t i = 0; i < v->size(); ++i) {
            Context e = c;
            e.path += "[" + std::to_string(i) + "]";
            if (&sub == node_) e.node = static_cast<std::int64_t>(i);
            table(sub, *flatbuffers::GetAnyVectorElemPointer<const flatbuffers::Table>(v, i), e);
          }
          break;
        }
        case reflection::Union: {
          const reflection::Object* member = union_member(s_, o, *f, t);
          const auto* st = t.GetPointer<const flatbuffers::Table*>(f->offset());
          if (member == nullptr || st == nullptr) break;
          c.path += "<" + std::string(short_name(*member)) + ">";
          table(*member, *st, c);
          break;
        }
        default: break;
      }
    }
  }

 private:
  /// Fields that name ExprGraph nodes directly, with their domains.
  void raw_indices(const reflection::Object& o, const flatbuffers::Table& t, const Context& ctx) {
    const std::string_view name = short_name(o);
    for (const DirectRef& r : direct_refs()) {
      if (r.table != name) continue;
      for (const char* fname : r.fields) {
        const reflection::Field* f = field_named(o, fname);
        const auto v = static_cast<std::uint32_t>(flatbuffers::GetAnyFieldI(t, *f));
        if (v == kNone && r.last_optional && fname == r.fields.back()) continue;
        Context c = ctx;
        c.path += std::string(".") + fname;
        c.params = r.params;
        if (c.sink.empty() && is_sink_(o, *f)) c.sink = std::string(name) + "." + fname;
        const std::uint32_t one[1] = {v};
        visit_(one, c);
      }
    }
  }

  const reflection::Schema& s_;
  const reflection::Object* expr_ref_;
  const reflection::Object* node_;
  const reflection::Object* expr_clip_;
  const reflection::Object* progress_clip_;
  const reflection::Object* warp_clip_;
  const reflection::Object* track_;
  Visit visit_;
  SinkRule is_sink_;
};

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

/// The first runtime-input slot an expression reads.
std::optional<std::uint32_t> runtime_input_of(const Graph& g, std::uint32_t root) {
  std::vector<std::uint32_t> stack{root};
  std::vector<char> seen(g.nodes.size(), 0);
  while (!stack.empty()) {
    const std::uint32_t x = stack.back();
    stack.pop_back();
    if (seen[x]) continue;
    seen[x] = 1;
    if (g.nodes[x].op == ExprOp::RuntimeInput) return g.nodes[x].index;
    for (std::uint32_t o : g.nodes[x].operands()) stack.push_back(o);
  }
  return std::nullopt;
}

// ------------------------------------------------------------------ C3's members

/// Whether a node sets property `id` or a track writes it, and where.
std::string uses_property(const schema::ScenePackage& pkg, schema::PropertyId id) {
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return {};
  if (const auto* nodes = comp->nodes())
    for (std::uint32_t i = 0; i < nodes->size(); ++i)
      if (const auto* props = nodes->Get(i)->properties())
        for (const schema::Property* p : *props)
          if (p->id() == id) return "node " + std::to_string(i);
  if (const auto* tracks = comp->tracks())
    for (std::uint32_t t = 0; t < tracks->size(); ++t)
      if (tracks->Get(t)->property() == id) return "track " + std::to_string(t);
  return {};
}

/// Calls `visit(node index, Path2D)` on every Path2D node.
template <class F>
void each_path(const schema::ScenePackage& pkg, F&& visit) {
  const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr;
  if (nodes == nullptr) return;
  for (std::uint32_t i = 0; i < nodes->size(); ++i)
    if (const schema::Path2D* p = nodes->Get(i)->kind_as_Path2D()) visit(i, *p);
}

/// Calls `visit(track, clip index, Clip)` on every clip.
template <class F>
void each_clip(const schema::ScenePackage& pkg, F&& visit) {
  const auto* tracks = pkg.composition() ? pkg.composition()->tracks() : nullptr;
  if (tracks == nullptr) return;
  for (std::uint32_t t = 0; t < tracks->size(); ++t)
    if (const auto* clips = tracks->Get(t)->clips())
      for (std::uint32_t c = 0; c < clips->size(); ++c) visit(t, c, *clips->Get(c));
}

/// Refuses the property by name when the package uses it.
bool refuse_property(const schema::ScenePackage& pkg, schema::PropertyId id, const char* owner,
                     ir::Diagnostics& d) {
  const std::string where = uses_property(pkg, id);
  if (where.empty()) return true;
  return unimplemented(d, where + ": the property " + std::string(property_info(id)->name) +
                              " is not evaluated yet (" + owner + ")");
}

/// V1's members (C3 AD6, AD7) not evaluated yet.
bool refuse_v1_members(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return true;
  // A spring's bake evaluates its track's values without the scene: a read on a
  // track that holds a spring waits for the bake order (C3 V1, M4).
  if (const auto* tracks = comp->tracks(); tracks && comp->reads() && comp->reads()->size()) {
    const Graph graph = from_schema(comp->expr());
    for (std::uint32_t t = 0; t < tracks->size(); ++t) {
      const schema::Track& tr = *tracks->Get(t);
      bool spring = false;
      std::vector<std::uint32_t> roots;
      auto add = [&](schema::Value type, const void* v) {
        if (type == schema::Value::ExprRef && static_cast<const schema::ExprRef*>(v)->outputs())
          for (std::uint32_t o : *static_cast<const schema::ExprRef*>(v)->outputs()) roots.push_back(o);
      };
      for (std::uint32_t c = 0; tr.clips() && c < tr.clips()->size(); ++c) {
        const schema::Clip& clip = *tr.clips()->Get(c);
        if (const auto* sp = clip.content_as_Spring()) {
          spring = true;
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
      if (spring && !reads_of(graph, roots).empty())
        ok = unimplemented(d, "track " + std::to_string(t) +
                                  ": a spring on a track whose values read another node is not baked yet (C3 V1, M4)") &&
             ok;
    }
  }
  ok = refuse_property(pkg, schema::PropertyId::StrokeScale, "C3 V1, M4", d) && ok;
  each_path(pkg, [&](std::uint32_t i, const schema::Path2D& p) {
    const std::string node = "node " + std::to_string(i);
    if (p.source_type() == schema::PathSource::ExprPath)
      ok = unimplemented(d, node + ": an ExprPath is not evaluated yet (C3 V1, M4)") && ok;
    if (p.join() != schema::LineJoin::Miter || p.cap() != schema::LineCap::Butt || p.miter_limit() != 4.0)
      ok = unimplemented(d, node + ": a Path2D's join, cap and miter limit other than Miter, Butt and 4 are not "
                                   "evaluated yet (C3 V1, M4)") && ok;
  });
  return ok;
}

}  // namespace

bool unimplemented(ir::Diagnostics& diagnostics, std::string message) {
  diagnostics.add(ir::code("SCHEMA_MEMBER_UNIMPLEMENTED"), std::move(message));
  return false;
}

bool refuse_path_ops_members(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  each_path(pkg, [&](std::uint32_t i, const schema::Path2D& p) {
    if (p.dash() || p.trim_mode() != schema::TrimMode::Proportion)
      ok = unimplemented(d, "node " + std::to_string(i) + ": a dash pattern or an arc-length trim is not evaluated "
                                                          "yet (C3 V2)") && ok;
  });
  for (schema::PropertyId id : {schema::PropertyId::TrimStart, schema::PropertyId::TrimEnd,
                                schema::PropertyId::DashOffset})
    ok = refuse_property(pkg, id, "C3 V2", d) && ok;
  each_clip(pkg, [&](std::uint32_t t, std::uint32_t c, const schema::Clip& clip) {
    if (clip.content_type() == schema::ClipContent::WarpClip)
      ok = unimplemented(d, "track " + std::to_string(t) + ", clip " + std::to_string(c) +
                                ": a WarpClip is not evaluated yet (C3 V2)") && ok;
  });
  return ok;
}

bool refuse_morph_members(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  each_path(pkg, [&](std::uint32_t i, const schema::Path2D& p) {
    if (p.source_type() == schema::PathSource::Morph)
      ok = unimplemented(d, "node " + std::to_string(i) + ": a Morph is not evaluated yet (C3 V2)") && ok;
  });
  ok = refuse_property(pkg, schema::PropertyId::MorphProgress, "C3 V2", d) && ok;
  if (pkg.baked() && pkg.baked()->morphs() && pkg.baked()->morphs()->size())
    ok = unimplemented(d, "Baked.morphs: a morph bake is not evaluated yet (C3 V2)") && ok;
  return ok;
}

bool refuse_glyph_members(const schema::ScenePackage& pkg, ir::Diagnostics& d) {
  bool ok = true;
  if (const auto* nodes = pkg.composition() ? pkg.composition()->nodes() : nullptr)
    for (std::uint32_t i = 0; i < nodes->size(); ++i)
      if (nodes->Get(i)->kind_type() == schema::NodeKind::Glyph) {
        ok = unimplemented(d, "node " + std::to_string(i) + ": a Glyph node is not evaluated yet (C3 V2)") && ok;
        break;
      }
  if (pkg.baked() && pkg.baked()->typeset())
    for (const schema::TypesetResult* r : *pkg.baked()->typeset())
      if (r->items() && r->items()->size()) {
        ok = unimplemented(d, "TypesetResult.items: typeset items are not evaluated yet (C3 V2)") && ok;
        break;
      }
  return ok;
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  return validate_expressions(pkg, diagnostics, baked_sink_attribute);
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics, const SinkRule& is_sink) {
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return true;
  // C3's members not evaluated yet: each refused by name (validate.h).
  bool members = refuse_v1_members(pkg, diagnostics);
  members = check_path_ops(pkg, diagnostics) && members;
  members = check_morphs(pkg, diagnostics) && members;
  members = check_glyph_nodes(pkg, diagnostics) && members;
  if (!members) return false;
  const Graph graph = from_schema(comp->expr());
  const std::uint32_t inputs = pkg.runtime_inputs() ? pkg.runtime_inputs()->size() : 0;
  std::string error;
  const std::vector<NodeFacts> own = validate(graph, inputs, error);
  if (own.empty() && !graph.nodes.empty()) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), error);
    return false;
  }
  // Binding times through reads (reads.h), and the order they need: a cycle of
  // reads is EXPR_READ_CYCLE.
  const auto through = facts_through_reads(pkg, graph, own, diagnostics);
  if (!through || !read_graph(pkg, graph, diagnostics)) return false;
  const std::vector<NodeFacts>& facts = *through;
  bool captured = false;  // any captured read (C3 AD7): valid only where a clip's start is
  if (const auto* reads = comp->reads())
    for (const schema::Read* r : *reads) captured = captured || r->captured();
  bool ok = true;
  Walker walker([&](std::span<const std::uint32_t> outputs, const Context& ctx) {
    auto invalid = [&](const std::string& what) {
      ir::Diagnostic& d = diagnostics.add(ir::code("PACKAGE_INVALID"), ctx.path.substr(1) + ": " + what);
      locate(d, pkg, ctx);
      ok = false;
    };
    for (std::uint32_t o : outputs) {
      if (o >= graph.nodes.size()) return invalid("expression node " + std::to_string(o) + " does not exist");
      const NodeFacts& f = facts[o];
      if (graph.nodes[o].type == ExprType::Tuple)
        return invalid("expression node " + std::to_string(o) + " is a loop; its values are read with LoopResult");
      if (f.free) return invalid("expression node " + std::to_string(o) + " depends on a loop variable outside its loop");
      if (f.params > ctx.params)
        return invalid("expression node " + std::to_string(o) + " reads Param " + std::to_string(f.params - 1) +
                       ", but this field defines " + std::to_string(ctx.params) + " parameter(s)");
      if (captured && !ctx.captures) {
        const std::uint32_t root[1] = {o};
        for (std::uint32_t r : reads_of(graph, root))
          if (comp->reads()->Get(r)->captured())
            return invalid("expression node " + std::to_string(o) + " holds Composition.reads[" + std::to_string(r) +
                           "], a captured read, which is taken at a clip's start: valid only in a ProgressClip's "
                           "value or a WarpClip's map");
      }
      if (!ctx.sink.empty() && f.has_runtime_input) {
        const auto slot = runtime_input_of(graph, o);
        std::string input = "a runtime input";
        if (slot && pkg.runtime_inputs() && pkg.runtime_inputs()->Get(*slot)->name())
          input = "runtime input '" + pkg.runtime_inputs()->Get(*slot)->name()->str() + "'";
        else if (!slot && f.has_read)
          input = "a runtime input, through what it reads of another node";
        ir::Diagnostic& d = diagnostics.add(
            ir::code("RUNTIME_INPUT_IN_BAKED_SINK"),
            ctx.sink + " is baked at build, but its value (" + ctx.path.substr(1) + ") depends on " + input +
                (f.has_time ? " and on time" : "") +
                ". Make it independent of the runtime input, or drive a property evaluated at run time.");
        locate(d, pkg, ctx);
        ok = false;
        return;
      }
      if (!ctx.sink.empty() && f.has_read) {  // the bake that reads the scene: C3 V1, M4
        ir::Diagnostic& d = diagnostics.add(
            ir::code("SCHEMA_MEMBER_UNIMPLEMENTED"),
            ctx.sink + " is baked at build, and its value (" + ctx.path.substr(1) +
                ") reads another node, which a bake does not evaluate yet (C3 V1, M4)");
        locate(d, pkg, ctx);
        ok = false;
        return;
      }
    }
  }, is_sink);
  walker.table(ir::object_of<schema::ScenePackage>(), reinterpret_cast<const flatbuffers::Table&>(pkg), Context{});
  return ok;
}

std::vector<BakedSink> baked_sinks(const schema::ScenePackage& pkg) {
  std::vector<BakedSink> out;
  Walker walker([&](std::span<const std::uint32_t> outputs, const Context& ctx) {
    if (ctx.sink.empty()) return;
    const std::string prefix = ctx.path.substr(1);
    if (!out.empty() && out.back().path == prefix) {
      out.back().outputs.insert(out.back().outputs.end(), outputs.begin(), outputs.end());
      return;
    }
    out.push_back({prefix, ctx.sink, {outputs.begin(), outputs.end()}});
  }, baked_sink_attribute);
  walker.table(ir::object_of<schema::ScenePackage>(), reinterpret_cast<const flatbuffers::Table&>(pkg), Context{});
  return out;
}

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

}  // namespace palladion::eval
