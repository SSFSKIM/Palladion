#include "palladion/eval/expr_path.h"

namespace palladion::eval {

namespace S = palladion::schema;

std::string expr_path_problem(std::span<const std::uint8_t> bytes, std::size_t outputs) {
  flatbuffers::Verifier verifier(bytes.data(), bytes.size());
  if (!verifier.VerifyBuffer<S::PathVerbs>(nullptr)) return "is not a PathVerbs buffer";
  const S::PathVerbs& v = *flatbuffers::GetRoot<S::PathVerbs>(bytes.data());
  if (v.verbs() && v.verbs()->size() && S::PathVerb(v.verbs()->Get(0)) != S::PathVerb::MoveTo)
    return "does not start with MoveTo";  // a segment has no point to start from (cpp/curve's paths)
  std::size_t used = 0;
  if (v.verbs())
    for (std::uint8_t verb : *v.verbs()) {
      switch (S::PathVerb(verb)) {
        case S::PathVerb::MoveTo:
        case S::PathVerb::LineTo: used += 1; break;
        case S::PathVerb::QuadTo: used += 2; break;
        case S::PathVerb::CubicTo: used += 3; break;
        case S::PathVerb::Close: break;
        default: return "holds a verb no path has";
      }
    }
  if (used * 2 != outputs)
    return "has verbs that consume " + std::to_string(used) + " points, and the path's points hold " +
           std::to_string(outputs) + " outputs, not " + std::to_string(used * 2) + " (x and y per point)";
  return {};
}

std::string expr_path_refusal(const S::ExprPath& path, std::uint32_t count,
                              const std::function<std::span<const std::uint8_t>(std::uint32_t)>& resource) {
  const S::ResourceRef* ref = path.verbs();
  if (ref == nullptr || ref->index() >= count) return "its verbs resource is missing or out of range";
  const auto* outputs = path.points() ? path.points()->outputs() : nullptr;
  if (auto why = expr_path_problem(resource(ref->index()), outputs ? outputs->size() : 0); !why.empty())
    return "its ExprPath " + why;
  return {};
}

bool expr_path_varies(std::span<const NodeFacts> facts, std::span<const std::uint32_t> points) {
  for (std::uint32_t o : points)
    if (o < facts.size() && facts[o].has_time) return true;
  return false;
}

std::shared_ptr<const EvaluatedPath> realize_expr_path(const ExprPathPrep& prep, double seconds,
                                                       std::span<const double> inputs,
                                                       std::span<const double> reads) {
  auto out = std::make_shared<EvaluatedPath>();
  out->verbs = prep.verbs;
  out->points.resize(prep.points.size());
  prep.program->evaluate(Point{seconds, inputs, {}, reads}, std::span<double>(out->points));
  return out;
}

}  // namespace palladion::eval
