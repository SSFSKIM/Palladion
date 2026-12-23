#include "palladion/daemon/core/vector.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "palladion/daemon/wire/measure_generated.h"
#include "palladion_vector.h"

namespace palladion::daemon {
namespace {

using Answer = std::unique_ptr<PldVecAnswer, decltype(&pld_vector_free)>;

// The answer's parts as the reply's resources; a failure under the code that an author's diagnostic has.
JobReply reply_of(const std::string& job, PldVecAnswer* raw) {
  const Answer answer(raw, &pld_vector_free);
  if (!answer) throw JobError(job + ": the library gave no answer");
  if (answer->status != PLD_VEC_OK) {
    const std::string code = answer->status == PLD_VEC_ERR_UNREADABLE ? "SVG_UNREADABLE"
                             : answer->status == PLD_VEC_ERR_FAILED   ? "SHAPE_OP_FAILED"
                                                                      : job;
    throw JobError(code + ": " + std::string(answer->message.ptr, answer->message.len));
  }
  JobReply reply;
  reply.resources.reserve(answer->part_count);
  for (std::size_t i = 0; i < answer->part_count; ++i) {
    const PldVecBytes& part = answer->parts[i];
    reply.resources.emplace_back(part.ptr, part.ptr + part.len);
  }
  return reply;
}

JobReply import_svg(const JobRequest& q) {
  if (q.resources.size() != 1) throw JobError("import_svg takes one file as its only resource");
  const auto* request = flatbuffers::GetRoot<wire::SvgRequest>(q.payload.data());
  PldVecAnswer* answer = nullptr;
  pld_vector_import_svg(q.resources[0].data(), q.resources[0].size(), request->width(), request->height(), &answer);
  return reply_of("import_svg", answer);
}

JobReply shape(const JobRequest& q) {
  const auto* request = flatbuffers::GetRoot<wire::ShapeRequest>(q.payload.data());
  std::vector<std::vector<double>> points;  // aligned, whatever the payload is
  std::vector<PldVecPath> paths;
  if (request->paths()) {
    for (const wire::ShapePath* p : *request->paths()) {
      auto& own = points.emplace_back();
      if (p->points()) own.assign(p->points()->begin(), p->points()->end());
      if (own.size() % 2) throw JobError("shape: a point without a y");
      PldVecPath& path = paths.emplace_back();
      if (p->verbs()) path = {p->verbs()->data(), p->verbs()->size(), nullptr, 0, 0};
      path.points = own.data();
      path.point_count = own.size() / 2;
      path.even_odd = p->even_odd();
    }
  }
  std::vector<double> radii;
  if (request->radii()) radii.assign(request->radii()->begin(), request->radii()->end());
  PldVecShape ask{};
  ask.op = static_cast<std::uint32_t>(request->op());
  ask.join = static_cast<std::uint32_t>(request->join());
  ask.paths = paths.data();
  ask.path_count = paths.size();
  ask.distance = request->distance();
  ask.miter_limit = request->miter_limit();
  ask.radii = radii.data();
  ask.radius_count = radii.size();
  PldVecAnswer* answer = nullptr;
  pld_vector_shape(&ask, &answer);
  return reply_of("shape", answer);
}

// The library's numbers are the wire's.
static_assert(int(wire::ShapeOp::Union) == PLD_VEC_UNION && int(wire::ShapeOp::Intersection) == PLD_VEC_INTERSECTION &&
              int(wire::ShapeOp::Difference) == PLD_VEC_DIFFERENCE && int(wire::ShapeOp::Exclusion) == PLD_VEC_EXCLUSION &&
              int(wire::ShapeOp::Outset) == PLD_VEC_OUTSET && int(wire::ShapeOp::Round) == PLD_VEC_ROUND);
static_assert(int(wire::ShapeJoin::Round) == PLD_VEC_JOIN_ROUND && int(wire::ShapeJoin::Bevel) == PLD_VEC_JOIN_BEVEL &&
              int(wire::ShapeJoin::Miter) == PLD_VEC_JOIN_MITER);

}  // namespace

void register_vector_jobs(JobRegistry& registry) {
  registry.add_flatbuffer<wire::SvgRequest>("import_svg", Replay::Yes, import_svg, Lane::Processor);
  registry.add_flatbuffer<wire::ShapeRequest>("shape", Replay::Yes, shape, Lane::Processor);
}

}  // namespace palladion::daemon
