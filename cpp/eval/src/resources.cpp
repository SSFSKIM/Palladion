#include "palladion/eval/resources.h"

#include <algorithm>
#include <limits>
#include <cmath>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "palladion/eval/expr_graph.h"

#include "palladion/eval/expr_path.h"
#include "palladion/eval/linear_path.h"
#include "palladion/eval/mapped_path.h"
#include "palladion/eval/reads.h"
#include "palladion/eval/shaders.h"
#include "palladion/eval/tables.h"
#include "palladion/ir/named.h"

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
  if (const auto* widths = data->widths()) {
    if (widths->size() != used) return "has widths that are not one for each of its points";
    for (const float w : *widths)
      if (!(w >= 0 && w <= std::numeric_limits<float>::max())) return "has a width that is no number of 0 or more";
  }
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
  if (values / dims > (1u << 24)) return "holds more than 2^24 samples";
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
  t.corners = f->corners();
  t.find_ranges();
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
  const std::size_t uvs2 = mesh->uvs2() ? mesh->uvs2()->size() : 0, tangents = mesh->tangents() ? mesh->tangents()->size() : 0;
  ok = ok && (values == 0 || values == vertices) && (colors == 0 || colors == positions || colors == 4 * vertices) && (uvs2 == 0 || uvs2 == 2 * vertices) &&
       (tangents == 0 || tangents == 4 * vertices);
  if (const auto* idx = mesh->indices()) {
    ok = ok && idx->size() % 3 == 0;
    for (std::uint32_t k : *idx) ok = ok && k < vertices;
  }
  return ok ? std::string() : "is malformed (counts, or an index past its vertices)";
}

std::string shape_mesh_problem(std::span<const std::uint8_t> bytes) {
  const auto* mesh = verified<S::ShapeMesh>(bytes);
  if (!mesh) return "is not a ShapeMesh buffer";
  const auto size = [](const auto* v) { return v ? std::size_t(v->size()) : std::size_t(0); };
  const std::size_t points = mesh->points(), vertices = size(mesh->vertices()) ? size(mesh->vertices()) : points;
  if (!points || !size(mesh->indices()) || size(mesh->indices()) % 3) return "has no points or no whole triangles";
  const auto below = [&](const flatbuffers::Vector<std::uint32_t>* v, std::size_t n) { return !v || std::ranges::all_of(*v, [&](std::uint32_t k) { return k < n; }); };
  if (!below(mesh->indices(), vertices)) return "has a triangle with a vertex that there is not";
  if (!below(mesh->vertices(), points)) return "has a vertex of a point that there is not";
  if (size(mesh->shares()) && (size(mesh->shares()) != vertices || !below(mesh->shares(), vertices))) return "says of its vertices what no vertices have";
  if (size(mesh->numbers()) && size(mesh->numbers()) != points) return "has numbers for other points than there are";
  if ((size(mesh->uvs()) && size(mesh->uvs()) != 2 * vertices) || (size(mesh->colors()) && size(mesh->colors()) != 3 * vertices && size(mesh->colors()) != 4 * vertices))
    return "has coordinates or colours for other vertices than there are";
  for (const auto* v : {mesh->uvs(), mesh->colors()})
    if (v && !std::ranges::all_of(*v, [](float x) { return std::isfinite(x); })) return "has a coordinate or a colour that is not finite";
  return {};
}

std::string image_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* image = verified<S::ImageData>(bytes);
  if (!image) return "is not an ImageData buffer";
  if (image->halves()) return "holds linear light in 16-bit floats, which only a sky's picture is read as";
  if (image->numbers() || image->channels()) return "holds numbers, which are no colours";
  const std::uint64_t w = image->width(), h = image->height(), pixels = image->pixels() ? image->pixels()->size() : 0;
  if (image->file()) {
    if (image->pixels()) return "holds pixels and a file of them";
    if (!w || !h || w > 65535 || h > 65535) return "is " + std::to_string(w) + " x " + std::to_string(h) + " pixels of a file";
    return {};
  }
  if (w == 0 || h == 0 || pixels == 0 || pixels / 4 / w != h || pixels != w * h * 4)
    return "holds " + std::to_string(pixels) + " bytes for " + std::to_string(w) + " x " + std::to_string(h) + " pixels of four";
  return {};
}

std::string number_data_problem(std::span<const std::uint8_t> bytes) {
  const auto* image = verified<S::ImageData>(bytes);
  if (!image) return "is not an ImageData buffer";
  const std::uint64_t w = image->width(), h = image->height(), n = image->channels(), numbers = image->numbers() ? image->numbers()->size() : 0;
  if (image->pixels()) return "holds colours, where numbers are read";
  if (image->halves()) return "holds linear light in 16-bit floats, where numbers are read";
  if (n < 1 || n > 4) return "holds numbers of " + std::to_string(n) + " channels, not 1 to 4";
  if (w == 0 || h == 0 || numbers == 0 || numbers / n / w != h || numbers != w * h * n)
    return "holds " + std::to_string(numbers) + " numbers for " + std::to_string(w) + " x " + std::to_string(h) + " of " + std::to_string(n);
  return {};
}

std::string sky_picture_problem(std::span<const std::uint8_t> bytes) {
  const auto* image = verified<S::ImageData>(bytes);
  if (!image) return "is not an ImageData buffer";
  if (!image->halves() || image->pixels() || image->numbers() || image->channels() != 3)
    return "is no picture of linear light, three 16-bit floats a pixel";
  const std::uint64_t w = image->width(), h = image->height(), n = image->halves()->size();
  if (h == 0 || w != 2 * h) return "is " + std::to_string(w) + " x " + std::to_string(h) + "; a picture of all directions is twice as wide as high";
  if (n / 3 / w != h || n != 3 * w * h) return "holds " + std::to_string(n) + " numbers for " + std::to_string(w) + " x " + std::to_string(h) + " pixels of three";
  // Finite and not below 0: no exponent of all ones, and no sign but that of 0.
  const std::uint16_t* v = image->halves()->data();
  bool bad = false;
  for (std::uint64_t k = 0; k < n; ++k) bad |= v[k] >= 0x7C00 && v[k] != 0x8000;
  return bad ? "holds a number that is not finite or is below 0, which no light is" : std::string();
}

namespace {
std::string spline_problem(std::span<const std::uint8_t> bytes, std::uint8_t channel, std::uint8_t other) {
  if (std::string p = number_data_problem(bytes); !p.empty()) return p;
  const auto* image = flatbuffers::GetRoot<S::ImageData>(bytes.data());
  if (image->width() < 3 || image->height() < 3 || image->width() > 65535 || image->height() > 65535)
    return "is " + std::to_string(image->width()) + " x " + std::to_string(image->height()) + "; one that is read as a surface has 3 to 65535 a side";
  if (channel >= image->channels() || (other != 255 && other >= image->channels()))
    return "has " + std::to_string(image->channels()) + " channels, and not the one it names";
  return {};
}
}  // namespace

std::string field_set_problem(const S::FieldSet& set, std::span<const std::uint8_t> bytes) { return spline_problem(bytes, set.distance(), set.softness()); }

std::string form_picture_problem(const S::FormPiece& piece, std::span<const std::uint8_t> bytes) { return spline_problem(bytes, piece.channel(), 255); }

std::string image_numbers_problem(std::span<const std::uint8_t> bytes) {
  if (std::string p = image_data_problem(bytes); !p.empty()) return p;
  const auto* image = flatbuffers::GetRoot<S::ImageData>(bytes.data());
  const auto* pixels = image->pixels();
  if (!pixels) return image->opaque() ? "" : "has alpha; an image that is read as numbers has none, since a hole would be one too";
  for (std::uint32_t k = 3; k < pixels->size(); k += 4)
    if (pixels->Get(k) != 255) return "has alpha; an image that is read as numbers has none, since a hole would be one too";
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
  std::map<std::uint32_t, std::string> problems;  // by resource: a table read by many nodes is checked once
  for (std::uint32_t i = 0; i < nodes.size(); ++i) {
    const S::ExprNode& e = *nodes.Get(i);
    if (e.op() != S::ExprOp::Sampled) continue;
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
  return ok;
}

/// Whether a blob is one of those that the package names.
static bool names(const S::ScenePackage& package, const S::BlobDigest& blob) {
  const auto order = [](const S::BlobDigest& a, const S::BlobDigest& b) {
    return a.algorithm() != b.algorithm() ? int(a.algorithm()) - int(b.algorithm()) : std::memcmp(a.bytes()->data(), b.bytes()->data(), 32);
  };
  const auto* all = package.blobs();
  std::uint32_t low = 0, high = all ? all->size() : 0;
  while (low < high) {  // which are sorted (ir/build.cpp)
    const std::uint32_t mid = (low + high) / 2;
    const int o = order(*all->Get(mid)->digest(), blob);
    if (o == 0) return true;
    (o < 0 ? low = mid + 1 : high = mid);
  }
  return false;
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
    auto refuse = [&](const std::string& message, const ir::DiagnosticCode& as = ir::code("PACKAGE_INVALID")) {
      ir::Diagnostic& d = diagnostics.add(as, message);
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
        refuse(ir::named(n, i) + ": its " + what + " resource " + p);
    };
    // A source of the node's own, or one of its alternates: as evaluation words it, the key in the name.
    const auto source = [&](const auto& p, const std::string& kind, const std::string& which, const S::OutlineBake* bake) {
      std::string why;
      if (const auto* e = p.source_as_ExprPath()) why = expr_path_refusal(*e, count, resource);
      if (const auto* l = p.source_as_LinearPath()) why = linear_path_refusal(*l, bake, count, resource);
      if (const auto* m = p.source_as_MappedPath()) why = mapped_path_refusal(*m, count, resource);
      if (!why.empty())
        refuse(ir::named(n, i) + which + ": " + why);
      if (const auto* r = p.source_as_PathResource()) check(r->data(), (kind + "path").c_str(), path_data_problem);
      if (const auto* c = p.source_as_SampledCurve())
        check(c->data(), (kind + "sampled function").c_str(), sampled_function_problem);
    };
    if (const auto* alternates = alternates_of(n))
      for (std::uint32_t k = 0; k < alternates->size(); ++k)
        source(*alternates->Get(k), "alternate ", "'s alternate " + std::to_string(k + 1), outline_bake(package, i, k));
    if (const S::Path2D* path = n.kind_as_Path2D()) {
      source(*path, "", "", nullptr);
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
      if (const auto* m = s->source_as_SampledMesh()) check(m->mesh(), "mesh", shape_mesh_problem);
      if (const auto* m = s->source_as_SkinnedMesh()) (m->mesh() ? check(m->mesh(), "mesh", shape_mesh_problem) : void()), check(m->skin(), "skin", skin_data_problem);
    } else if (const S::Rig* rig = n.kind_as_Rig()) {
      check(rig->program(), "program", rig_program_problem);
    } else if (const S::ImagePaint* image = n.kind_as_ImagePaint()) {
      if (image->footage() == 0xFFFFFFFFu) {
        check(image->data(), "image", image_data_problem);
        const auto* data = image->data() && image->data()->index() < count ? verified<S::ImageData>(resource(image->data()->index())) : nullptr;
        if (data && data->file() && !names(package, *data->file()))
          refuse((n.type_name() ? n.type_name()->str() : "ImagePaint") + " (node " + std::to_string(i) + "): its picture's file is not in the package's blob table");
      }
    } else if (const S::Light* light = n.kind_as_Light(); light && light->picture()) {
      const std::uint32_t at = light->picture()->index();
      if (const std::string p = at < count ? sky_picture_problem(resource(at)) : "is out of range";
          !p.empty())
        refuse("Light (node " + std::to_string(i) + "): its picture " + p, ir::code("LIGHT_INVALID"));
    } else if (const S::FieldSet* set = n.kind_as_FieldSet()) {
      check(set->data(), "picture", number_data_problem);
      if (ok)
        if (const std::string p = field_set_problem(*set, resource(set->data()->index())); !p.empty())
          refuse("FieldSet (node " + std::to_string(i) + "): its picture resource " + p);
    } else if (const S::Form* form = n.kind_as_Form(); form && form->pieces()) {
      for (const S::FormPiece* q : *form->pieces()) {
        if (q->shape() != S::FormShape::Picture) continue;
        check(q->picture(), "picture", number_data_problem);
        if (ok)
          if (const std::string p = form_picture_problem(*q, resource(q->picture()->index())); !p.empty())
            refuse("Form (node " + std::to_string(i) + "): its picture resource " + p);
      }
    } else if (const S::PaintUse* read = n.kind_as_FormPaint() ? n.kind_as_FormPaint()->strokes() : n.kind_as_FieldPaint() ? n.kind_as_FieldPaint()->grain() : nullptr) {
      const std::uint32_t of = read->node();
      const S::ImagePaint* image = of < nodes->size() ? nodes->Get(of)->kind_as_ImagePaint() : nullptr;
      if (image && image->data() && image->data()->index() < count)  // else the image itself, or the paint, is refused
        if (const std::string p = image_numbers_problem(resource(image->data()->index())); !p.empty())
          refuse((n.kind_as_FormPaint() ? "FormPaint (node " + std::to_string(i) + "): its strokes' image " : "FieldPaint (node " + std::to_string(i) + "): its grain's image ") + p);
    } else if (const S::RestMesh* net = n.kind_as_RestMesh()) {
      if (auto why = rest_mesh_refusal(*net, count, resource); !why.empty())
        refuse((n.type_name() ? n.type_name()->str() : "RestMesh") + (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + "): " + why);
    } else if (const S::Lines* lines = n.kind_as_Lines()) {
      // Membership is tested on the GPU after narrowing. Don't let a large identifier
      // turn two adjacent strips into one. Check only the column used for membership.
      const auto* table = lines->table() < nodes->size() ? nodes->Get(lines->table())->kind_as_Table() : nullptr;
      if (!table || !table->columns() || lines->line() >= table->columns()->size()) continue;
      const auto* column = table->columns()->Get(lines->line());
      const auto* ref = column->data();
      if (!ref || ref->index() >= count) continue;
      const auto* data = verified<S::ColumnData>(resource(ref->index()));
      if (data && data->doubles())
        for (const double id : *data->doubles())
          if (double(float(id)) != id) {
            refuse("Lines: line number " + std::to_string(id) + " is not exact as a float; use small whole numbers from zero", ir::code("LINES_INVALID"));
            break;
          }
    } else if (n.kind_as_Table() || n.kind_as_SampledField()) {
      const S::Table* table = n.kind_as_Table();
      if (const std::string why = table ? table_data_problem(*table, {resource, count}) : field_data_problem(*n.kind_as_SampledField(), {resource, count}); !why.empty()) {
        ir::Diagnostic& d = diagnostics.add(table ? ir::code("TABLE_INVALID") : ir::code("FIELD_INVALID"), (n.type_name() ? n.type_name()->str() : S::EnumNameNodeKind(n.kind_type())) +
                                                (n.key() ? "[" + n.key()->str() + "]" : "") + " (node " + std::to_string(i) + "): " + why);
        d.node_id = n.id();
        if (const auto* pv = n.provenance()) {
          if (pv->file()) d.file = pv->file()->str();
          d.line = pv->line();
        }
        ok = false;
      }
    } else if (const S::Shader* shader = n.kind_as_Shader()) {
      check(shader->source(), "shader source", shader_source_problem);
      if (shader->textures())
        for (const S::ShaderTexture* t : *shader->textures())
          if (t->image()) check(t->image(), "image", [](std::span<const std::uint8_t> bytes) {
            std::string p = image_data_problem(bytes);
            return p.empty() && flatbuffers::GetRoot<S::ImageData>(bytes.data())->file() ? std::string("is a file, which an ImagePaint alone has") : p;
          });
    }
  }
  return ok;
}

}  // namespace palladion::eval
