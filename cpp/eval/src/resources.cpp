#include "palladion/eval/resources.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"

#include "palladion/eval/expr_path.h"
#include "palladion/eval/shaders.h"

namespace palladion::eval {

namespace S = palladion::schema;

namespace {

template <class T>
const T* verified(std::span<const std::uint8_t> bytes) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  return verifier.VerifyBuffer<T>(nullptr) ? flatbuffers::GetRoot<T>(bytes.data()) : nullptr;
}

}  // namespace

std::string path_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* data = verified<S::PathData>(bytes);
  if (!data) return "is not a PathData buffer";
  const std::size_t points = data->points() ? data->points()->size() : 0;
  std::size_t used = 0;
  if (data->verbs())
    for (std::uint8_t v : *data->verbs()) {
      switch (S::PathVerb(v)) {
        case S::PathVerb::MoveTo:
        case S::PathVerb::LineTo: used += 1; break;
        case S::PathVerb::QuadTo: used += 2; break;
        case S::PathVerb::CubicTo: used += 3; break;
        case S::PathVerb::Close: break;
        default: return "holds a verb no path has";
      }
    }
  if (points % 2 || used * 2 != points) return "has verbs and points that disagree";
  if (data->verbs() && data->verbs()->size() && S::PathVerb(data->verbs()->Get(0)) != S::PathVerb::MoveTo)
    return "does not begin with a MoveTo";  // C3 V2: every path is drawn from its first point
  return {};
}

std::string sampled_function_problem(std::span<const std::uint8_t> bytes) {
  const auto* f = verified<S::SampledFunction>(bytes);
  if (!f) return "is not a SampledFunction buffer";
  const std::uint32_t dims = f->dims();
  const std::size_t values = f->values() ? f->values()->size() : 0;
  if ((dims != 1 && dims != 2) || values % dims != 0 || values / dims < 2)
    return "holds fewer than 2 samples, or samples of other than 1 (y = f(x)) or 2 (x, y) dimensions";
  if (dims == 1 && !(std::isfinite(f->domain_min()) && std::isfinite(f->domain_max())))
    return "has a domain that is not finite";
  return {};
}

std::string sampled_expression_problem(std::span<const std::uint8_t> bytes) {
  const auto* f = verified<S::SampledFunction>(bytes);
  if (!f) return "is not a SampledFunction buffer";
  const std::uint32_t dims = f->dims();
  const std::size_t values = f->values() ? f->values()->size() : 0;
  if (dims == 0 || values % dims != 0 || values / dims < 2)
    return "holds fewer than 2 samples, or a number of values that is not a multiple of its dims";
  if (!(f->domain_min() < f->domain_max() && std::isfinite(f->domain_max() - f->domain_min())))
    return "has a domain that is not finite with its minimum below its maximum and a finite width";
  const auto& v = *f->values();
  for (std::uint32_t k = 0; k < v.size(); ++k) {
    if (!std::isfinite(v[k])) return "holds a sample that is not finite";
    // Interpolation takes the difference of neighbouring samples of one component.
    if (k >= dims && !std::isfinite(v[k] - v[k - dims])) return "holds neighbouring samples whose difference overflows";
  }
  return {};
}

std::optional<SampledTable> sampled_table(std::span<const std::uint8_t> bytes) {
  if (!sampled_expression_problem(bytes).empty()) return std::nullopt;
  const auto* f = flatbuffers::GetRoot<S::SampledFunction>(bytes.data());
  SampledTable t;
  t.domain_min = f->domain_min();
  t.domain_max = f->domain_max();
  t.dims = f->dims();
  t.values.assign(f->values()->begin(), f->values()->end());
  return t;
}

std::string mesh_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* mesh = verified<S::MeshData>(bytes);
  if (!mesh) return "is not a MeshData buffer";
  const std::size_t positions = mesh->positions() ? mesh->positions()->size() : 0;
  const std::size_t vertices = positions / 3;
  const std::size_t normals = mesh->normals() ? mesh->normals()->size() : 0;
  const std::size_t uvs = mesh->uvs() ? mesh->uvs()->size() : 0;
  bool ok = positions % 3 == 0 && (normals == 0 || normals == positions) && (uvs == 0 || uvs == 2 * vertices);
  const std::size_t values = mesh->values() ? mesh->values()->size() : 0, colors = mesh->colors() ? mesh->colors()->size() : 0;
  ok = ok && (values == 0 || values == vertices) && (colors == 0 || colors == positions);
  if (const auto* idx = mesh->indices()) {
    ok = ok && idx->size() % 3 == 0;
    for (std::uint32_t k : *idx) ok = ok && k < vertices;
  }
  return ok ? std::string() : "is malformed (counts, or an index past its vertices)";
}

std::string image_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* image = verified<S::ImageData>(bytes);
  if (!image) return "is not an ImageData buffer";
  if (image->numbers() || image->channels()) return "holds numbers, which are no colours";
  const std::uint64_t w = image->width(), h = image->height(), pixels = image->pixels() ? image->pixels()->size() : 0;
  if (w == 0 || h == 0 || pixels == 0 || pixels / 4 / w != h || pixels != w * h * 4)
    return "holds " + std::to_string(pixels) + " bytes for " + std::to_string(w) + " x " + std::to_string(h) + " pixels of four";
  return {};
}

std::string number_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* image = verified<S::ImageData>(bytes);
  if (!image) return "is not an ImageData buffer";
  const std::uint64_t w = image->width(), h = image->height(), n = image->channels(), numbers = image->numbers() ? image->numbers()->size() : 0;
  if (image->pixels()) return "holds colours, where numbers are read";
  if (n < 1 || n > 4) return "holds numbers of " + std::to_string(n) + " channels, not 1 to 4";
  if (w == 0 || h == 0 || numbers == 0 || numbers / n / w != h || numbers != w * h * n)
    return "holds " + std::to_string(numbers) + " numbers for " + std::to_string(w) + " x " + std::to_string(h) + " of " + std::to_string(n);
  return {};
}

std::string field_set_problem(const S::FieldSet& set, std::span<const std::uint8_t> bytes) {
  if (std::string p = number_data_problem(bytes); !p.empty()) return p;
  const auto* image = flatbuffers::GetRoot<S::ImageData>(bytes.data());
  if (image->width() < 3 || image->height() < 3 || image->width() > 65535 || image->height() > 65535)
    return "is " + std::to_string(image->width()) + " x " + std::to_string(image->height()) + "; a set's has 3 to 65535 a side";
  if (set.distance() >= image->channels() || (set.softness() != 255 && set.softness() >= image->channels()))
    return "has " + std::to_string(image->channels()) + " channels, and not the one it names";
  return {};
}

bool check_sampled_expressions(const S::ScenePackage& package, std::uint32_t count,
                               const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource,
                               ir::Diagnostics& diagnostics) {
  const S::Composition* comp = package.composition();
  const auto* expr = comp ? comp->expr() : nullptr;
  if (expr == nullptr || expr->nodes() == nullptr) return true;
  const auto& nodes = *expr->nodes();
  bool ok = true;
  bool any = false;
  std::map<std::uint32_t, std::string> problems;  // by resource: a table read by many nodes is checked once
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const S::ExprNode& e = *nodes.Get(i);
    if (e.op() != S::ExprOp::Sampled) continue;
    any = true;
    const S::ResourceRef* ref = e.resource();
    std::string p;
    if (ref == nullptr || ref->index() >= count) {
      p = "names a resource that is missing or out of range";
    } else {
      auto [at, fresh] = problems.try_emplace(ref->index());
      if (fresh) at->second = sampled_expression_problem(resource(ref->index()));
      if (!at->second.empty()) {
        p = "names a sampled function that " + at->second;
      } else if (const auto* f = flatbuffers::GetRoot<S::SampledFunction>(resource(ref->index()).data());
                 e.index() >= f->dims()) {
        p = "reads component " + std::to_string(e.index()) + " of a sampled function of " + std::to_string(f->dims());
      }
    }
    if (p.empty()) continue;
    diagnostics.add(ir::code("PACKAGE_INVALID"), "expression node " + std::to_string(i) + " (Sampled) " + p);
    ok = false;
  }
  if (!any) return ok;
  const auto* pnodes = comp->nodes();
  if (pnodes == nullptr) return ok;
  for (std::uint32_t k = 0; k < pnodes->size(); ++k) {
    const S::Node& n = *pnodes->Get(k);
    const S::Surface* s = n.kind_as_Surface();
    const S::ParametricSurface* ps = s ? s->source_as_ParametricSurface() : nullptr;
    if (ps == nullptr) continue;
    // The first Sampled node the surface's outputs reach, depth first.
    std::vector<std::uint32_t> stack{ps->x(), ps->y(), ps->z()};
    std::vector<char> seen(nodes.size(), 0);
    std::uint32_t found = kNone;
    while (!stack.empty() && found == kNone) {
      const std::uint32_t x = stack.back();
      stack.pop_back();
      if (x >= nodes.size() || seen[x]) continue;
      seen[x] = 1;
      const S::ExprNode& e = *nodes.Get(x);
      if (e.op() == S::ExprOp::Sampled) found = x;
      for (std::uint32_t o : {e.a(), e.b(), e.c()})
        if (o != kNone) stack.push_back(o);
      if (e.args())
        for (std::uint32_t o : *e.args()) stack.push_back(o);
    }
    if (found == kNone) continue;
    ir::Diagnostic& d = diagnostics.add(
        ir::code("EXPR_SAMPLED_IN_KERNEL"),
        (n.type_name() ? n.type_name()->str() : "node") + " (node " + std::to_string(k) +
            "): its parametric surface reaches expression node " + std::to_string(found) +
            ", a sampled function, which only the CPU evaluates; the surface's position is evaluated on the GPU");
    d.node_id = n.id();
    if (const auto* pv = n.provenance()) {
      if (pv->file()) d.file = pv->file()->str();
      d.line = pv->line();
    }
    ok = false;
  }
  return ok;
}

bool check_geometry_resources(const S::ScenePackage& package, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource,
                              ir::Diagnostics& diagnostics) {
  bool ok = check_sampled_expressions(package, count, resource, diagnostics);
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  if (nodes == nullptr) return ok;
  std::vector<char> alternate_ok;  // a redraw slot's alternate resources found good (a pool names one many times)
  for (std::uint32_t i = 0; i < nodes->size(); ++i) {
    const S::Node& n = *nodes->Get(i);
    auto refuse = [&](const std::string& message) {
      ir::Diagnostic& d = diagnostics.add(ir::code("PACKAGE_INVALID"), message);
      d.node_id = n.id();
      if (const auto* pv = n.provenance()) {
        if (pv->file()) d.file = pv->file()->str();
        d.line = pv->line();
      }
      ok = false;
    };
    auto check = [&](const S::ResourceRef* ref, const char* what, std::string (*problem)(std::span<const std::uint8_t>)) {
      std::string p = ref == nullptr || ref->index() >= count ? std::string("is missing or out of range")
                                                              : problem(resource(ref->index()));
      if (!p.empty())
        refuse((n.type_name() ? n.type_name()->str() : "node") + " (node " + std::to_string(i) + "): its " + what +
               " resource " + p);
    };
    if (const S::Path2D* path = n.kind_as_Path2D()) {
      if (const auto* r = path->source_as_PathResource()) check(r->data(), "path", path_data_problem);
      if (const auto* e = path->source_as_ExprPath())  // as evaluation words it (expr_path.h), the key in the name
        if (auto why = expr_path_refusal(*e, count, resource); !why.empty())
          refuse((n.type_name() ? n.type_name()->str() : "node") + (n.key() ? "[" + n.key()->str() + "]" : "") +
                 " (node " + std::to_string(i) + "): " + why);
      if (const auto* c = path->source_as_SampledCurve()) check(c->data(), "sampled function", sampled_function_problem);
      if (const auto* c = path->source_as_PathChoice(); c && c->alternates()) {  // a redraw slot's (C3's redraw floor)
        if (alternate_ok.empty()) alternate_ok.assign(count, 0);
        for (const S::PathAlt* a : *c->alternates()) {
          const std::uint32_t r = a->data().index();
          if (r < count && alternate_ok[r]) continue;  // checked good already: a bad one is named at each node
          const bool before = ok;
          ok = true;
          check(&a->data(), "alternate path", path_data_problem);
          if (ok && r < count) alternate_ok[r] = 1;
          ok = ok && before;
        }
      }
    } else if (const S::Surface* s = n.kind_as_Surface()) {
      if (const auto* m = s->source_as_MeshResource()) check(m->data(), "mesh", mesh_data_problem);
    } else if (const S::ImagePaint* image = n.kind_as_ImagePaint()) {
      check(image->data(), "image", image_data_problem);
    } else if (const S::FieldSet* set = n.kind_as_FieldSet()) {
      check(set->data(), "picture", number_data_problem);
      if (ok)
        if (const std::string p = field_set_problem(*set, resource(set->data()->index())); !p.empty())
          refuse("FieldSet (node " + std::to_string(i) + "): its picture resource " + p);
    } else if (const S::Shader* shader = n.kind_as_Shader()) {
      check(shader->source(), "shader source", shader_source_problem);
      if (shader->textures())
        for (const S::ShaderTexture* t : *shader->textures())
          if (t->image()) check(t->image(), "image", image_data_problem);
    }
  }
  return ok;
}

}  // namespace palladion::eval
