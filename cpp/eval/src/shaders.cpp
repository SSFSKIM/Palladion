#include "palladion/eval/shaders.h"

#include "palladion/eval/reads.h"
#include "palladion/ir/light.h"
#include "palladion/eval/tables.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <string_view>
#include <tuple>

namespace palladion::eval {
namespace {

namespace S = schema;
using P = S::ShaderPoint;
constexpr std::uint32_t kNoNode = 0xFFFFFFFFu;

std::string_view text(const flatbuffers::String* s) { return s ? s->string_view() : std::string_view(); }

std::string in_quotes(std::string_view s) { return "\"" + std::string(s) + "\""; }

std::string name_of(const S::Composition& comp, std::uint32_t node) {
  const auto* nodes = comp.nodes();
  if (!nodes || node >= nodes->size()) return "node " + std::to_string(node) + ", which the composition does not have";
  const S::Node& n = *nodes->Get(node);
  const S::Shader* s = n.kind_as_Shader();
  return "node " + std::to_string(node) + " (" + S::EnumNameNodeKind(n.kind_type()) + (s ? " " + std::string(text(s->type_name())) : "") + ")";
}

/// The shader that makes what a shader's texture field reads: the node it names, or the maker of a Made column of the grid it
/// names; kNoNode where none does.
std::uint32_t maker_of(const S::Composition& comp, const S::ShaderTexture& t) {
  const S::SampledField* grid = t.node() < comp.nodes()->size() ? comp.nodes()->Get(t.node())->kind_as_SampledField() : nullptr;
  if (!grid) return t.node();
  return grid->columns() && t.column() < grid->columns()->size() ? grid->columns()->Get(t.column())->maker() : kNoNode;
}

/// What a scene gives a field, as a message has it: `threshold`, or `matrix[2]` where the field has several elements.
std::string element_name(std::string_view field, std::uint32_t element, bool several) {
  return std::string(field) + (several ? "[" + std::to_string(element) + "]" : "");
}

const char* type_word(S::ShaderFieldType t) {
  switch (t) {
    case S::ShaderFieldType::Float: return "float";
    case S::ShaderFieldType::Int: return "int";
    case S::ShaderFieldType::Uint: return "uint";
    case S::ShaderFieldType::Bool: return "bool";
    case S::ShaderFieldType::Texture: return "Tex2D";
    case S::ShaderFieldType::TextureUint: return "Tex2DUint";
    case S::ShaderFieldType::Sampler: return "Sampler";
    case S::ShaderFieldType::Field1: return "Field1";
    case S::ShaderFieldType::Field2: return "Field2";
    case S::ShaderFieldType::Field3: return "Field3";
    case S::ShaderFieldType::Points: return "Points";
    case S::ShaderFieldType::Eye: return "Eye";
  }
  return "";
}

std::uint32_t axes_of(const S::SampledField& f) { return f.axes() ? f.axes()->size() : 0; }

std::string type_name(const S::ShaderField& f) {
  if (grid_axes(f.type())) return std::string(type_word(f.type())) + "<float" + (f.size() > 1 ? std::to_string(f.size()) : "") + ">";
  return type_word(f.type()) + (holds_numbers(f.type()) && f.size() > 1 ? std::to_string(f.size()) : "") +
         (f.elements() > 1 ? "[" + std::to_string(f.elements()) + "]" : "");
}

bool whole_format(S::TexelFormat f) {
  return f == S::TexelFormat::Uint || f == S::TexelFormat::Uint2 || f == S::TexelFormat::Uint4;
}

class Check {
 public:
  Check(const S::ScenePackage& pkg, ir::Diagnostics& d) : pkg_(pkg), comp_(*pkg.composition()), nodes_(*comp_.nodes()), d_(d) {}

  bool run() {
    for (std::uint32_t i = 0; i < nodes_.size(); ++i) {
      const std::int32_t up = nodes_.Get(i)->parent();
      if (up >= 0 && up < std::int32_t(i)) {
        if (nodes_.Get(i)->kind_as_ShaderValue()) values_[std::uint32_t(up)].push_back(i);
        else if (nodes_.Get(std::uint32_t(up))->kind_as_ShaderValue()) wrong(i, "lies under a ShaderValue, which holds nothing");
      }
      if (nodes_.Get(i)->kind_as_ShaderValue() && (up < 0 || up >= std::int32_t(i) || !(nodes_.Get(std::uint32_t(up))->kind_as_Shader() || nodes_.Get(std::uint32_t(up))->kind_as_Inside())))
        wrong(i, "lies under no Shader, whose field it would give");
    }
    for (std::uint32_t i = 0; i < nodes_.size(); ++i)
      if (const S::Shader* s = nodes_.Get(i)->kind_as_Shader()) shader(i, *s);
      else if (const S::Inside* s = nodes_.Get(i)->kind_as_Inside()) made_of(i, *s);
      else if (const S::Surface* s = nodes_.Get(i)->kind_as_Surface(); s && (s->inside() != kNoNode || s->at_rest())) body(i, *s);
    if (const auto* effects = comp_.effects())
      for (std::uint32_t k = 0; k < effects->size(); ++k) {
        const std::uint32_t of = effects->Get(k);
        const S::Shader* s = of < nodes_.size() ? nodes_.Get(of)->kind_as_Shader() : nullptr;
        if (!s || (s->point() != P::FrameEffect && s->point() != P::FrameFilter))
          add(ir::code("SHADER_INVALID"), of, "the scene's effect " + std::to_string(k) + " is " + name_of(comp_, of) +
                                                  (s ? s->point() == P::DataTexel ? ", which makes a texture; an effect is a FrameEffect or a FrameFilter"
                                                                                   : s->point() == P::AlongRay ? ", which draws in space; an effect is a FrameEffect or a FrameFilter"
                                                                                   : s->point() == P::DataRow ? ", which gives rows of a table; an effect is a FrameEffect or a FrameFilter"
                                                                                   : s->point() == P::Matter ? ", which is what a body is made of; an effect is a FrameEffect or a FrameFilter"
                                                       : s->point() == P::Paint   ? ", which is a shape's paint; an effect is a FrameEffect or a FrameFilter"
                                                                                   : ", which is a surface's material; an effect is a FrameEffect or a FrameFilter"
                                                     : ", which is no Shader"));
      }
    for (std::uint32_t i = 0; i < nodes_.size(); ++i)
      if (const S::Surface* s = nodes_.Get(i)->kind_as_Surface(); s && s->shader() != kNoNode) surface(i, *s);
      else if (const S::Density* a = nodes_.Get(i)->kind_as_Density(); a && a->kind() == S::DensityKind::Shader) {
        const S::Shader* of = a->shader() < nodes_.size() ? nodes_.Get(a->shader())->kind_as_Shader() : nullptr;
        if (!of || of->point() != P::AlongRay) wrong(i, "is drawn by " + name_of(comp_, a->shader()) + (of ? ", whose type is no IAlongRay" : ", which is no Shader"));
      }
    if (ok_) cycles();
    return ok_;
  }

 private:
  void add(const ir::DiagnosticCode& code, std::uint32_t node, const std::string& what) {
    ir::Diagnostic& x = d_.add(code, what);
    ok_ = false;
    if (node >= nodes_.size()) return;
    const S::Node& n = *nodes_.Get(node);
    x.node_id = n.id();
    if (const auto* p = n.provenance()) {
      if (p->file()) x.file = p->file()->str();
      x.line = p->line();
    }
  }
  void wrong(std::uint32_t node, const std::string& what) { add(ir::code("SHADER_INVALID"), node, name_of(comp_, node) + " " + what); }
  void field(std::uint32_t node, const std::string& what) { add(ir::code("SHADER_FIELD"), node, name_of(comp_, node) + " " + what); }

  void shader(std::uint32_t i, const S::Shader& s) {
    if (text(s.type_name()).empty()) wrong(i, "names no type of its source");
    if (!s.source()) wrong(i, "has no source");
    const bool data = s.point() == P::DataTexel;
    constexpr std::uint32_t kLargest = 16384;  // what every device takes
    if (data ? !s.width() || !s.height() || s.width() > kLargest || s.height() > kLargest
             : s.width() || s.height() || s.format() != S::TexelFormat::Half)
      wrong(i, data ? "makes a texture of " + std::to_string(s.width()) + " x " + std::to_string(s.height()) + " texels; each side is 1 to " + std::to_string(kLargest)
                    : "states a texture's size or format, and makes none");
    const bool effect = s.point() == P::FrameEffect || s.point() == P::FrameFilter;
    if (!effect && states(i, S::PropertyId::Visible)) wrong(i, "states Visible, and is no effect to leave out");
    if (!effect && states(i, S::PropertyId::ShaderReach)) wrong(i, "states a reach, and is no effect");
    std::set<std::string_view> named;
    const auto once = [&](std::string_view f) {
      if (f.empty()) field(i, "gives a field without a name");
      else if (!named.insert(f).second) field(i, "gives its field " + in_quotes(f) + " twice");
    };
    if (s.textures())
      for (const S::ShaderTexture* t : *s.textures()) {
        once(text(t->field()));
        const std::string what = "gives its texture " + in_quotes(text(t->field())) + " ";
        if ((t->image() != nullptr) == (t->node() != kNoNode)) {
          field(i, what + (t->image() ? "an image and a node, of which it reads one" : "neither an image nor a node"));
          continue;
        }
        if (t->image()) {
          if (t->column() != kNoNode) field(i, what + "a column of an image");
          continue;
        }
        if (const S::SampledField* grid = t->node() < nodes_.size() ? nodes_.Get(t->node())->kind_as_SampledField() : nullptr) {
          const std::uint32_t columns = grid->columns() ? grid->columns()->size() : 0;
          if (t->column() >= columns) field(i, what + "column " + std::to_string(t->column()) + " of " + name_of(comp_, t->node()) + ", which has " + std::to_string(columns));
          else if (!GridTexture::of(*grid))
            add(ir::code("NOT_DRAWN_YET"), i, name_of(comp_, i) + " " + what + name_of(comp_, t->node()) + ", whose grid is larger than a shader reads yet: what one moment of it holds is a texture of " +
                                                  std::to_string(GridTexture::kMost) + " x " + std::to_string(GridTexture::kMost) + " at the most");
          continue;
        }
        if (t->column() != kNoNode) {
          field(i, what + "a column of " + name_of(comp_, t->node()) + ", which is no SampledField");
          continue;
        }
        if (t->node() < nodes_.size() && nodes_.Get(t->node())->kind_as_Footage()) continue;
        const S::Shader* from = t->node() < nodes_.size() ? nodes_.Get(t->node())->kind_as_Shader() : nullptr;
        if (!from || from->point() != P::DataTexel) field(i, what + name_of(comp_, t->node()) + ", which makes no texture; only a DataTexel Shader and a Footage do");
      }
    if (s.samplers())
      for (const S::ShaderSampler* t : *s.samplers()) once(text(t->field()));
    if (s.formulas())
      for (const S::ShaderFormula* f : *s.formulas()) {
        once(text(f->field()));
        formula(i, *f);
      }
    const bool rows = s.point() == P::DataRow;
    if (s.points())
      for (const S::ShaderPoints* p : *s.points()) {
        once(text(p->field()));
        if (p->surface() >= nodes_.size() || !nodes_.Get(p->surface())->kind_as_Surface())
          field(i, "gives its Points " + in_quotes(text(p->field())) + " the points of " + name_of(comp_, p->surface()) + ", which is no Surface");
      }
    if (!rows && s.points() && s.points()->size()) wrong(i, "reads the points of a mesh, and gives no rows: only a DataRow does");
    if (!rows && s.frame() != kNoNode) wrong(i, "names a frame, and gives no rows: only a DataRow stands in one");
    if (rows && s.frame() != kNoNode && (s.frame() >= nodes_.size() || nodes_.Get(s.frame())->kind_as_Shader() || nodes_.Get(s.frame())->kind_as_ShaderValue()))
      wrong(i, "stands in the space of " + name_of(comp_, s.frame()) + ", which has none");
    if (rows && ((s.textures() && s.textures()->size()) || (s.samplers() && s.samplers()->size()) || (s.formulas() && s.formulas()->size())))
      wrong(i, "gives rows, and is given a texture, a sampler or a formula: it reads numbers, Points and the Eye so far");
    std::set<std::uint32_t> lamps;
    if (s.lamps())
      for (const std::uint32_t l : *s.lamps()) {
        const S::Light* of = l < nodes_.size() ? nodes_.Get(l)->kind_as_Light() : nullptr;
        if (!of || !ir::is_lamp(of->kind()))
          wrong(i, "names " + name_of(comp_, l) + " as a lamp, and it is none");
        else if (!lamps.insert(l).second) wrong(i, "names " + name_of(comp_, l) + " twice among its lamps");
      }
    if (!lamps.empty() && !on_surface(s.point())) wrong(i, "names lamps, and is on no surface");
    std::set<std::pair<std::string_view, std::uint32_t>> given;
    for (const std::uint32_t v : values_[i]) {
      const S::ShaderValue& x = *nodes_.Get(v)->kind_as_ShaderValue();
      const std::string_view f = text(x.field());
      if (f.empty() || x.size() < 1 || x.size() > 4) field(v, f.empty() ? "gives a field without a name" : "gives " + in_quotes(f) + " in " + std::to_string(x.size()) + " numbers; an element has 1 to 4");
      else if (named.count(f)) field(v, "gives " + in_quotes(f) + ", which its shader has as a texture or a sampler, as a formula or as Points");
      else if (!given.insert({f, x.element()}).second) field(v, "gives " + in_quotes(element_name(f, x.element(), x.element() > 0)) + " a second time");
    }
    if (const std::int64_t row = baked_shader(pkg_, i); row >= 0) against(i, s, *pkg_.baked()->shaders()->Get(std::uint32_t(row)));
  }

  /// A formula stands by itself: of numbers that it is handed, and of nothing in the scene.
  void formula(std::uint32_t i, const S::ShaderFormula& f) {
    const std::string what = "gives its formula " + in_quotes(text(f.field())) + " ";
    const std::uint32_t outputs = f.formula() && f.formula()->outputs() ? f.formula()->outputs()->size() : 0;
    if (f.takes() < 1 || f.takes() > 4) return field(i, what + std::to_string(f.takes()) + " arguments; it has 1 to 4");
    if (outputs < 1 || outputs > 4) return field(i, what + std::to_string(outputs) + " outputs; it has 1 to 4");
    if (!graph_) graph_ = from_schema(comp_.expr());
    std::vector<std::uint32_t> stack(f.formula()->outputs()->begin(), f.formula()->outputs()->end());
    std::set<std::uint32_t> seen;
    while (!stack.empty()) {
      const std::uint32_t k = stack.back();
      stack.pop_back();
      if (k >= graph_->nodes.size()) return field(i, what + "a node of the scene's expressions that there is not");
      if (!seen.insert(k).second) continue;
      const ExprNode& n = graph_->nodes[k];
      if (n.op == ExprOp::Time || n.op == ExprOp::Read || n.op == ExprOp::Column || n.op == ExprOp::Sampled || n.op == ExprOp::Field)
        return field(i, what + "a " + std::string(op_row(n.op).name) + " leaf: what it goes by of the scene is a value of the shader, `" + std::string(text(f.field())) + kGivenField + "`");
      if (n.op == ExprOp::Param && n.index >= f.takes() + 1024) return field(i, what + "more than 1024 values of the scene");
      for (const std::uint32_t o : n.operands()) stack.push_back(o);
    }
  }

  void surface(std::uint32_t i, const S::Surface& s) {
    const S::Shader* of = s.shader() < nodes_.size() ? nodes_.Get(s.shader())->kind_as_Shader() : nullptr;
    if (!of || !on_surface(of->point()))
      wrong(i, "has the material of " + name_of(comp_, s.shader()) + (of ? ", whose type is no ISurfaceMaterial, no IPaintedSurface and no IMatter" : ", which is no Shader"));
    if (const std::int64_t row = of && of->point() == P::Matter ? baked_shader(pkg_, s.shader()) : -1; row >= 0 && (pkg_.baked()->shaders()->Get(std::uint32_t(row))->reads() & kGivesWay))
      add(ir::code("NOT_DRAWN_YET"), i, name_of(comp_, i) + " is carved out of " + name_of(comp_, s.shader()) + ", which says how far light goes in it (`way`): a surface is drawn of what is opaque alone yet, so leave `way` out");
    const char* beside = s.color_by() ? "a colour by value" : s.maps() && s.maps()->size() ? "images" : s.lines() ? "lines of u and v" : nullptr;
    if (beside) wrong(i, std::string("has a shader's material and ") + beside + "; the shader alone gives a surface its colours: read a texture in it, or work the pattern out there");
  }

  void inside(std::uint32_t node, const std::string& what) { add(ir::code("INSIDE_INVALID"), node, name_of(comp_, node) + " " + what); }

  bool is_cut(std::uint32_t i) const {
    const S::Node& n = *nodes_.Get(i);
    if (n.cut_by() && n.cut_by()->size()) return true;
    return n.parent() >= 0 && std::uint32_t(n.parent()) < i && is_cut(std::uint32_t(n.parent()));
  }
  void body(std::uint32_t i, const S::Surface& s) {
    if (s.inside() != kNoNode) {
      if (s.inside() >= nodes_.size() || !nodes_.Get(s.inside())->kind_as_Inside()) inside(i, "is made inside of " + name_of(comp_, s.inside()) + ", which is no Inside");
      else if (s.body_with() != kNoNode) inside(i, "is made inside of " + name_of(comp_, s.inside()) + " beside others that bound its body: the first of them says it for all");
      else if (!s.body() && is_cut(i)) inside(i, "is made inside of " + name_of(comp_, s.inside()) + " and is cut, and bounds no body: with a hole in it nothing says how far its inside goes");
      else if (is_cut(i)) {
        // A cut face goes on in the skin's own shader where nothing gives it another look.
        const S::Shader* skin = s.shader() < nodes_.size() ? nodes_.Get(s.shader())->kind_as_Shader() : nullptr;
        const std::int64_t row = skin && skin->point() == P::PaintedSurface ? baked_shader(pkg_, s.shader()) : -1;
        const auto gives = [&](std::string_view f) { return std::ranges::any_of(values_[s.inside()], [&](std::uint32_t v) { return text(nodes_.Get(v)->kind_as_ShaderValue()->field()) == f; }); };
        if (row >= 0 && nodes_.Get(s.inside())->kind_as_Inside()->shader() == kNoNode && gives("light") &&
            ((!gives("color") && !states(i, S::PropertyId::CutColor)) || (pkg_.baked()->shaders()->Get(std::uint32_t(row))->reads() & kUsesBase)))
          add(ir::code("NOT_DRAWN_YET"), i, name_of(comp_, i) + " sends light inside, and its cut faces are painted by " + name_of(comp_, s.shader()) + ", which answers for all that shows there: give its inside a " + (gives("color") || states(i, S::PropertyId::CutColor) ? "shader" : "colour or a shader") + " of its own");
      }
    }
    if (const auto* m = s.at_rest()) {
      const auto at = [&](std::uint32_t k) { return m->Get(k); };
      const double det = m->size() != 12 ? 0 : at(0) * (at(4) * at(8) - at(5) * at(7)) - at(3) * (at(1) * at(8) - at(2) * at(7)) + at(6) * (at(1) * at(5) - at(2) * at(4));
      if (m->size() != 12 || !std::ranges::all_of(*m, [](double x) { return std::isfinite(x); }) || !std::isfinite(det) || det == 0)
        inside(i, m->size() != 12 ? "says how it lies in its body at rest in " + std::to_string(m->size()) + " numbers, not 12" : "lies flat in its body at rest, or nowhere");
    }
  }

  void made_of(std::uint32_t i, const S::Inside& s) {
    const S::Shader* of = s.shader() < nodes_.size() ? nodes_.Get(s.shader())->kind_as_Shader() : nullptr;
    const char* deep = ", how far light goes in it: only what is opaque is drawn yet, so leave it out";
    if (s.shader() != kNoNode) {
      if (!of || of->point() != P::Matter) inside(i, "is made of " + name_of(comp_, s.shader()) + (of ? ", whose type is no IMatter" : ", which is no Shader"));
      else if (const std::int64_t row = baked_shader(pkg_, s.shader()); row >= 0) {
        const std::uint32_t reads = pkg_.baked()->shaders()->Get(std::uint32_t(row))->reads();
        if (reads & kGivesWay) add(ir::code("NOT_DRAWN_YET"), i, name_of(comp_, s.shader()) + " says a `way`" + deep);
      }
    }
    if (!(s.forward() > -1 && s.forward() < 1)) inside(i, "throws light forward by " + std::to_string(s.forward()) + "; that is between -1 and 1");
    if (!(s.finest() >= 0 && std::isfinite(s.finest()))) inside(i, "changes on ways of " + std::to_string(s.finest()) + "; that is a length in metres, or 0");
    std::set<std::string_view> had;
    for (const std::uint32_t v : values_[i]) {
      const S::ShaderValue& x = *nodes_.Get(v)->kind_as_ShaderValue();
      const std::string_view f = text(x.field());
      if (f != "color" && f != "way" && f != "light") inside(v, "gives a body's inside " + in_quotes(f) + "; it has a color, a way and a light");
      else if (x.size() != 3 || x.element()) inside(v, "gives " + in_quotes(f) + " otherwise than in three numbers");
      else if (!had.insert(f).second) inside(v, "gives " + in_quotes(f) + " a second time");
      else if (f == "way") add(ir::code("NOT_DRAWN_YET"), i, name_of(comp_, i) + " states a `way`" + deep);
    }
  }

  bool states(std::uint32_t i, S::PropertyId id) const {
    if (const auto* p = nodes_.Get(i)->properties())
      for (const S::Property* x : *p)
        if (x->id() == id) return true;
    if (comp_.tracks())
      for (const S::Track* t : *comp_.tracks())
        if (t->node() == i && t->property() == id && t->clips() && t->clips()->size()) return true;
    return false;
  }

  /// What the scene gives against what the type declares.
  void against(std::uint32_t i, const S::Shader& s, const S::BakedShader& b) {
    if (ok_ && key_of(s.formula_key()) != formula_key(formulas_of(comp_, i, graph_))) return wrong(i, "has formulas that its code was not built with");
    if (b.point() != s.point()) return wrong(i, std::string("is a ") + S::EnumNameShaderPoint(s.point()) + ", and was built as a " + S::EnumNameShaderPoint(b.point()));
    if (const std::uint32_t names = s.lamps() ? s.lamps()->size() : 0; names != b.lamps())
      wrong(i, "names " + std::to_string(names) + (names == 1 ? " lamp" : " lamps") +
                   (b.point() == P::SurfaceMaterial ? ", and its type is an ISurfaceMaterial, which the engine lights: an IPaintedSurface is told of lamps"
                                                    : ", and its type is told of " + std::to_string(b.lamps()) + " (`static const uint lamps`)"));
    // Whether an effect reads the pixels round its own is known once its type is read.
    if (const bool reach = states(i, S::PropertyId::ShaderReach); reach != (s.point() == P::FrameFilter && !b.passes()) && (s.point() == P::FrameEffect || s.point() == P::FrameFilter))
      wrong(i, reach ? b.passes() ? "states a reach, and its type is an IFramePasses, which may read the whole frame"
                                  : "states a reach, and its type is an IFrameEffect, which reads no pixel round its own"
                     : "states no reach, and its type is an IFrameFilter; how far from a pixel does it read?");
    struct Given {
      std::uint32_t node;
      const S::ShaderValue* value;
    };
    std::map<std::string_view, std::vector<Given>> numbers;
    for (const std::uint32_t v : values_[i]) {
      const S::ShaderValue& x = *nodes_.Get(v)->kind_as_ShaderValue();
      numbers[text(x.field())].push_back({v, &x});
    }
    std::map<std::string_view, const S::ShaderTexture*> textures;
    std::set<std::string_view> samplers;
    if (s.textures())
      for (const S::ShaderTexture* t : *s.textures()) textures[text(t->field())] = t;
    if (s.samplers())
      for (const S::ShaderSampler* t : *s.samplers()) samplers.insert(text(t->field()));
    std::set<std::string_view> points;
    if (s.points())
      for (const S::ShaderPoints* p : *s.points()) points.insert(text(p->field()));
    std::string fields;
    if (b.fields())
      for (const S::ShaderField* f : *b.fields()) {
        const std::string_view name = text(f->name());
        if (name == kInsideWayField || name == kInsideLightField || name == kInsideRestField) continue;  // whoever asks gives them
        if (name != kSecondsField && !name.ends_with(kGivenField)) fields += (fields.empty() ? "" : ", ") + std::string(name);
        const std::string is = in_quotes(name) + ", a " + type_name(*f);
        if (f->type() == S::ShaderFieldType::Sampler) {
          if (!samplers.erase(name)) field(i, "gives no sampler for " + is);
        } else if (is_engines(f->type())) {  // and one that the scene gives is told below
        } else if (f->type() == S::ShaderFieldType::Points) {
          if (!points.erase(name)) field(i, "gives no mesh for " + is);
        } else if (!holds_numbers(f->type())) {
          const auto at = textures.find(name);
          if (at == textures.end()) {
            field(i, "gives no texture for " + is);
            continue;
          }
          const S::Node* made = at->second->node() < nodes_.size() ? nodes_.Get(at->second->node()) : nullptr;
          const S::SampledField* grid = made ? made->kind_as_SampledField() : nullptr;
          if (const std::uint32_t axes = grid_axes(f->type()); axes || grid) {
            const std::uint32_t column = at->second->column();
            textures.erase(at);
            if (!grid) {
              field(i, "gives " + is + ", a texture; it reads a column of a SampledField");
            } else if (f->type() == S::ShaderFieldType::Texture && axes_of(*grid) == 2) {
              // A table: its places are the texels, which hold its numbers as they are.
              const S::Column* of = grid->columns() && column < grid->columns()->size() ? grid->columns()->Get(column) : nullptr;
              if (of && of->source() != S::ColumnSource::Constant) field(i, "gives " + is + ", numbers on a grid that change; a Field2 reads those");
              if (f->color()) field(i, "gives " + is + " marked [Color], a table of numbers, which hold no colours; the field is a Tex2D without the mark");
              for (const S::FieldAxis* a : *grid->axes())
                if (a->count() > GridTexture::kMost) field(i, "gives " + is + ", a table of " + std::to_string(a->count()) + " places along a side; a texture has at most " + std::to_string(GridTexture::kMost));
            } else if (!axes) {
              field(i, "gives " + is + ", numbers on a grid; a Field" + std::to_string(axes_of(*grid)) + " reads them");
            } else {
              const std::uint32_t has = axes_of(*grid), width = grid->columns() && column < grid->columns()->size() ? grid->columns()->Get(column)->width() : 0;
              if (has != axes || width != f->size())
                field(i, "gives " + is + ", numbers on a grid of " + std::to_string(has) + (has == 1 ? " axis, " : " axes, ") + std::to_string(width) + " to a place: a Field" + std::to_string(has) +
                             "<float" + (width > 1 ? std::to_string(width) : "") + ">");
            }
            continue;
          }
          const S::Shader* from = made ? made->kind_as_Shader() : nullptr;
          if ((from && whole_format(from->format())) != (f->type() == S::ShaderFieldType::TextureUint))
            field(i, "gives " + is + ", a texture of " + (from && whole_format(from->format()) ? "whole numbers" : "colours or fractions"));
          textures.erase(at);
        } else {
          std::vector<char> have(f->elements(), 0);
          if (const auto at = numbers.find(name); at != numbers.end()) {
            // One row of several numbers, which can only be all of an array of them.
            const bool listed = at->second.size() == 1 && f->size() == 1 && f->elements() > 1 && at->second[0].value->size() > 1;
            for (const Given& g : at->second) {
              if (listed && is_whole_array(*f, g.value->size()))
                std::fill(have.begin(), have.end(), 1);
              else if (listed)
                field(g.node, "gives " + is + ", " + std::to_string(g.value->size()) + " numbers"), std::fill(have.begin(), have.end(), 1);
              else if (g.value->element() >= f->elements())
                field(g.node, "gives " + element_name(name, g.value->element(), true) + ", and " + is + " has " + std::to_string(f->elements()) + (f->elements() == 1 ? " element" : " elements"));
              else if (g.value->size() != f->size() && !(f->color() && g.value->size() == 4))  // a colour's alpha a float3 leaves
                field(g.node, "gives " + is + " in " + std::to_string(g.value->size()) + " numbers, not " + std::to_string(f->size()));
              else
                have[g.value->element()] = 1;
            }
            numbers.erase(at);
          } else {
            field(i, "gives no value for " + is);
            continue;
          }
          if (const auto gap = std::find(have.begin(), have.end(), 0); gap != have.end() && ok_)
            field(i, "gives no value for " + element_name(name, std::uint32_t(gap - have.begin()), true) + " of " + is);
        }
      }
    const auto unknown = [&](std::uint32_t node, std::string_view f, const char* what) {
      field(node, std::string("gives a ") + what + " for " + in_quotes(f) + ", which " + in_quotes(text(s.type_name())) + "'s Params does not have as one" +
                      (fields.empty() ? "; it has no field" : "; its fields are " + fields));
    };
    for (const auto& [f, list] : numbers)
      if (b.point() != P::Matter || f != kSecondsField) unknown(list.front().node, f, "value");
    for (const auto& [f, t] : textures) unknown(i, f, "texture");
    for (const std::string_view f : samplers) unknown(i, f, "sampler");
    for (const std::string_view f : points) unknown(i, f, "mesh");
    made_rows(i, b);
  }

  /// What the build says of a type that gives rows; and of any other that it says none of that.
  void made_rows(std::uint32_t i, const S::BakedShader& b) {
    const std::uint32_t outputs = b.outputs() ? b.outputs()->size() : 0;
    if (b.point() != P::DataRow) {
      if (outputs || b.run() != 1) wrong(i, "gives no rows, and was built with outputs or a run");
      return;
    }
    if (!outputs) wrong(i, "gives rows, and was built without outputs");
    if (!b.run()) wrong(i, "gives rows, and was built with a run of 0");
    std::set<std::string_view> named;
    for (std::uint32_t k = 0; k < outputs; ++k) {
      const S::ShaderField& f = *b.outputs()->Get(k);
      const std::string_view name = text(f.name());
      if (name.empty() || !named.insert(name).second) field(i, "was built with an output without a name of its own");
      if (f.size() < 1 || f.size() > 4 || f.elements() != 1 || !holds_numbers(f.type()) || f.type() == S::ShaderFieldType::Bool)
        field(i, "was built with the output " + in_quotes(name) + ", a " + type_name(f) + "; an output is 1 to 4 of float, int or uint");
    }
  }

  /// A texture made by a shader that reads it, directly or through others.
  void cycles() {
    std::vector<char> state(nodes_.size(), 0);  // 1: above the walk; 2: done
    struct At {
      std::uint32_t node, next;
    };
    for (std::uint32_t root = 0; root < nodes_.size(); ++root) {
      if (!nodes_.Get(root)->kind_as_Shader() || state[root]) continue;
      std::vector<At> walk{{root, 0}};
      state[root] = 1;
      while (!walk.empty()) {
        At& at = walk.back();
        const S::Shader* of = nodes_.Get(at.node)->kind_as_Shader();
        const auto* textures = of ? of->textures() : nullptr;
        if (!textures || at.next >= textures->size()) {
          state[at.node] = 2;
          walk.pop_back();
          continue;
        }
        const std::uint32_t from = maker_of(comp_, *textures->Get(at.next++));
        if (from >= nodes_.size() || state[from] == 2) continue;
        if (state[from] == 1) return wrong(from, "reads a texture that is made from its own");
        state[from] = 1;
        walk.push_back({from, 0});
      }
    }
  }

  const S::ScenePackage& pkg_;
  const S::Composition& comp_;
  const flatbuffers::Vector<flatbuffers::Offset<S::Node>>& nodes_;
  ir::Diagnostics& d_;
  std::map<std::uint32_t, std::vector<std::uint32_t>> values_;  // per node, its ShaderValue children
  std::optional<Graph> graph_;                                  // the scene's, once a formula is met
  bool ok_ = true;
};

}  // namespace

bool check_shaders(const S::ScenePackage& pkg, ir::Diagnostics& d) {
  const S::Composition* comp = pkg.composition();
  if (!comp || !comp->nodes()) return true;
  bool any = comp->effects() && comp->effects()->size();
  for (std::uint32_t i = 0; !any && i < comp->nodes()->size(); ++i) {
    const S::NodeKind k = comp->nodes()->Get(i)->kind_type();
    const S::Surface* s = comp->nodes()->Get(i)->kind_as_Surface();
    any = k == S::NodeKind::Shader || k == S::NodeKind::ShaderValue || k == S::NodeKind::Inside || material_of(*comp->nodes()->Get(i)) != kNoNode || (s && (s->at_rest() || s->inside() != kNoNode));
  }
  return !any || Check(pkg, d).run();
}

std::int64_t baked_shader(const S::ScenePackage& pkg, std::uint32_t node) {
  const S::Shader* s = pkg.composition()->nodes()->Get(node)->kind_as_Shader();
  const auto* rows = pkg.baked() ? pkg.baked()->shaders() : nullptr;
  if (!s || !s->source() || !rows) return -1;
  for (std::uint32_t k = 0; k < rows->size(); ++k)
    if (const S::BakedShader& b = *rows->Get(k); b.source() && b.source()->index() == s->source()->index() && text(b.type_name()) == text(s->type_name()) && key_of(b.formula_key()) == key_of(s->formula_key()))
      return k;
  return -1;
}

ir::Hash key_of(const S::Hash256* h) {
  ir::Hash out;
  if (h) std::ranges::copy(*h->bytes(), out.bytes.begin());
  return out;
}

std::vector<FieldFormula> formulas_of(const S::Composition& comp, std::uint32_t node, std::optional<Graph>& whole) {
  std::vector<FieldFormula> out;
  const S::Shader* s = comp.nodes()->Get(node)->kind_as_Shader();
  if (!s || !s->formulas() || !s->formulas()->size()) return out;
  if (!whole) whole = from_schema(comp.expr());
  for (const S::ShaderFormula* f : *s->formulas()) {
    FieldFormula& o = out.emplace_back();
    o.field = text(f->field()), o.takes = f->takes();
    o.graph = part_of(*whole, {f->formula()->outputs()->data(), f->formula()->outputs()->size()}, o.outputs, [&](ExprNode& n) {
      if (n.op == ExprOp::Param && n.index >= o.takes) o.given = std::max(o.given, n.index + 1 - o.takes);
    });
  }
  return out;
}

ir::Hash formula_key(const std::vector<FieldFormula>& formulas) {
  if (formulas.empty()) return {};
  std::vector<std::uint8_t> b;
  const auto raw = [&](std::string_view s) { b.insert(b.end(), s.begin(), s.end()); };
  const auto word = [&](std::uint64_t v) {
    for (int k = 0; k < 8; ++k) b.push_back(std::uint8_t(v >> 8 * k));
  };
  raw("palladion.eval.shader-formulas.v1");
  word(formulas.size());
  for (const FieldFormula& f : formulas) {
    word(f.field.size()), raw(f.field), word(f.takes);
    word(f.outputs.size());
    for (const std::uint32_t o : f.outputs) word(o);
    word(f.graph.nodes.size());
    for (const ExprNode& n : f.graph.nodes) {
      word(std::uint64_t(n.op)), word(std::uint64_t(n.type)), word(n.a), word(n.b), word(n.c), word(std::bit_cast<std::uint64_t>(n.value)), word(n.index);
      word(n.args.size());
      for (const std::uint32_t a : n.args) word(a);
    }
  }
  return ir::blake3(b);
}

static std::vector<std::uint32_t> led_to(const S::Composition& comp, std::span<const std::uint32_t> from) {
  std::vector<std::uint32_t> out;
  std::set<std::uint32_t> seen;
  const auto visit = [&](auto&& self, std::uint32_t i) -> void {
    if (i >= comp.nodes()->size() || !comp.nodes()->Get(i)->kind_as_Shader() || !seen.insert(i).second) return;
    if (const auto* textures = comp.nodes()->Get(i)->kind_as_Shader()->textures())
      for (const S::ShaderTexture* t : *textures)
        if (const std::uint32_t by = maker_of(comp, *t); by != kNoNode) self(self, by);
    out.push_back(i);
  };
  for (const std::uint32_t i : from) visit(visit, i);
  return out;
}
std::vector<std::uint32_t> shaders_of(const S::Composition& comp, std::uint32_t node) { return led_to(comp, {&node, 1}); }
std::vector<std::uint32_t> shaders_in_use(const S::Composition& comp) {
  std::vector<std::uint32_t> from;
  if (comp.effects()) from.assign(comp.effects()->begin(), comp.effects()->end());
  for (std::uint32_t i = 0; i < comp.nodes()->size(); ++i) {
    for (const std::uint32_t shader : shaders_worn(comp, i)) from.push_back(shader);
    // Lines read the place and presence by column number, without an expression to lead us there.
    const auto* lines = comp.nodes()->Get(i)->kind_as_Lines();
    if (!lines || lines->table() >= comp.nodes()->size()) continue;
    const auto* table = comp.nodes()->Get(lines->table())->kind_as_Table();
    if (!table || !table->columns()) continue;
    for (const auto field : {lines->place(), lines->shown()})
      if (field < table->columns()->size())
        if (const auto* c = table->columns()->Get(field); c->source() == S::ColumnSource::Made) from.push_back(c->maker());
  }
  // What makes the numbers that a formula reads, whichever formula it is.
  if (const auto* reads = comp.column_reads())
    for (const S::ColumnRead* r : *reads) {
      const S::SampledField* f = r->table() < comp.nodes()->size() ? comp.nodes()->Get(r->table())->kind_as_SampledField() : nullptr;
      const S::Column* c = f && f->columns() && r->column() < f->columns()->size() ? f->columns()->Get(r->column()) : nullptr;
      if (c && c->source() == S::ColumnSource::Made) from.push_back(c->maker());
    }
  return led_to(comp, from);
}

std::vector<std::uint32_t> values_of(const S::Composition& comp, std::uint32_t node) {
  std::vector<std::uint32_t> out;
  const auto& nodes = *comp.nodes();
  if (node >= nodes.size() || !nodes.Get(node)->kind_as_Shader()) return out;
  for (std::uint32_t i = node + 1; i < nodes.size(); ++i)  // parents precede children
    if (nodes.Get(i)->parent() == std::int32_t(node) && nodes.Get(i)->kind_as_ShaderValue()) out.push_back(i);
  return out;
}

std::vector<std::uint32_t> lamps_of(const S::Composition& comp, std::uint32_t node) {
  const auto* lamps = comp.nodes()->Get(node)->kind_as_Shader()->lamps();
  return lamps ? std::vector<std::uint32_t>(lamps->begin(), lamps->end()) : std::vector<std::uint32_t>();
}

std::vector<std::uint32_t> fields_of(const S::Composition& comp, std::uint32_t node) {
  std::set<std::uint32_t> out;
  for (const std::uint32_t i : shaders_of(comp, node))
    if (const auto* textures = comp.nodes()->Get(i)->kind_as_Shader()->textures())
      for (const S::ShaderTexture* t : *textures)
        if (t->node() < comp.nodes()->size())
          if (const S::Node& n = *comp.nodes()->Get(t->node()); n.kind_as_SampledField() || n.kind_as_Footage()) out.insert(t->node());
  return {out.begin(), out.end()};
}

std::uint32_t field_bits(S::ShaderFieldType type, double given) {
  switch (type) {
    case S::ShaderFieldType::Int: {
      constexpr double lo = std::numeric_limits<std::int32_t>::min(), hi = std::numeric_limits<std::int32_t>::max();
      return std::uint32_t(std::int32_t(std::clamp(std::nearbyint(given), lo, hi)));
    }
    case S::ShaderFieldType::Uint: return std::uint32_t(std::clamp(std::nearbyint(given), 0.0, double(std::numeric_limits<std::uint32_t>::max())));
    case S::ShaderFieldType::Bool: return given != 0 ? 1 : 0;
    default: return std::bit_cast<std::uint32_t>(float(given) == 0 ? 0.0f : float(given));  // one zero
  }
}

std::uint32_t bare_bits(double given) { return std::isnan(given) ? 0x7fc00000u : std::bit_cast<std::uint32_t>(float(given)); }

std::string shader_source_problem(std::span<const std::uint8_t> bytes) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::ShaderSource>(nullptr)) return "is not a ShaderSource buffer";
  const auto* files = flatbuffers::GetRoot<S::ShaderSource>(bytes.data())->files();
  if (!files || !files->size()) return "holds no file";
  std::string_view before;
  for (std::uint32_t k = 0; k < files->size(); ++k) {
    const std::string_view path = text(files->Get(k)->path());
    if (path.empty() || path.front() == '/' || path.find('\\') != path.npos || ("/" + std::string(path) + "/").find("/../") != std::string::npos)
      return "names a file " + in_quotes(path) + ", which is not a path an import finds";
    if (k > 0 && path == text(files->Get(0)->path())) return "holds " + in_quotes(path) + " twice";
    if (k > 1 && !(before < path)) return "does not hold its imported files in order of their paths, each once";
    before = path;
  }
  return {};
}

}  // namespace palladion::eval
