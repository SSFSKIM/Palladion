#include "palladion/eval/resources.h"

#include <cmath>

#include "palladion/eval/expr_path.h"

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

std::string mesh_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* mesh = verified<S::MeshData>(bytes);
  if (!mesh) return "is not a MeshData buffer";
  const std::size_t positions = mesh->positions() ? mesh->positions()->size() : 0;
  const std::size_t vertices = positions / 3;
  const std::size_t normals = mesh->normals() ? mesh->normals()->size() : 0;
  const std::size_t uvs = mesh->uvs() ? mesh->uvs()->size() : 0;
  bool ok = positions % 3 == 0 && (normals == 0 || normals == positions) && (uvs == 0 || uvs == 2 * vertices);
  if (const auto* idx = mesh->indices()) {
    ok = ok && idx->size() % 3 == 0;
    for (std::uint32_t k : *idx) ok = ok && k < vertices;
  }
  return ok ? std::string() : "is malformed (counts, or an index past its vertices)";
}

bool check_geometry_resources(const S::ScenePackage& package, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource,
                              ir::Diagnostics& diagnostics) {
  const auto* nodes = package.composition() ? package.composition()->nodes() : nullptr;
  if (nodes == nullptr) return true;
  bool ok = true;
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
    } else if (const S::Surface* s = n.kind_as_Surface()) {
      if (const auto* m = s->source_as_MeshResource()) check(m->data(), "mesh", mesh_data_problem);
    }
  }
  return ok;
}

}  // namespace palladion::eval
