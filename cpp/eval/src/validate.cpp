#include "palladion/eval/validate.h"

#include <optional>
#include <string_view>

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

    for (const reflection::Field* f : ir::fields_by_id(o)) {
      Context c = ctx;
      c.path += "." + f->name()->str();
      if (c.sink.empty() && is_sink_(o, *f)) c.sink = std::string(short_name(o)) + "." + f->name()->str();
      if (&o == expr_clip_ && f->name()->string_view() == "value") c.params = 1;  // clip-local time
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

}  // namespace

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics) {
  return validate_expressions(pkg, diagnostics, baked_sink_attribute);
}

bool validate_expressions(const schema::ScenePackage& pkg, ir::Diagnostics& diagnostics, const SinkRule& is_sink) {
  const schema::Composition* comp = pkg.composition();
  if (comp == nullptr) return true;
  const Graph graph = from_schema(comp->expr());
  const std::uint32_t inputs = pkg.runtime_inputs() ? pkg.runtime_inputs()->size() : 0;
  std::string error;
  const std::vector<NodeFacts> facts = validate(graph, inputs, error);
  if (facts.empty() && !graph.nodes.empty()) {
    diagnostics.add(ir::code("PACKAGE_INVALID"), error);
    return false;
  }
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
      if (!ctx.sink.empty() && f.has_runtime_input) {
        const auto slot = runtime_input_of(graph, o);
        std::string input = "a runtime input";
        if (slot && pkg.runtime_inputs() && pkg.runtime_inputs()->Get(*slot)->name())
          input = "runtime input '" + pkg.runtime_inputs()->Get(*slot)->name()->str() + "'";
        ir::Diagnostic& d = diagnostics.add(
            ir::code("RUNTIME_INPUT_IN_BAKED_SINK"),
            ctx.sink + " is baked at build, but its value (" + ctx.path.substr(1) + ") depends on " + input +
                (f.has_time ? " and on time" : "") +
                ". Make it independent of the runtime input, or drive a property evaluated at run time.");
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
