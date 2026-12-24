#include "palladion/daemon/core/vector.h"

#include <blake3.h>

#include <algorithm>
#include <array>
#include <cstring>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "palladion/daemon/core/alone.h"
#include "palladion/daemon/ipc/wire.h"
#include "palladion/daemon/wire/measure_generated.h"
#include "palladion_vector.h"

namespace palladion::daemon {
namespace {

using Answer = std::unique_ptr<PldVecAnswer, decltype(&pld_vector_free)>;

constexpr const char* kUnreadable = "SVG_UNREADABLE";
constexpr const char* kNoPicture = "PICTURE_UNREADABLE";
constexpr const char* kFailed = "SHAPE_OP_FAILED";

// The answer's parts as the reply's resources. A request that says nothing sensible fails under the job's name, any
// other failure, a fault in the library included, under `code`: a diagnostic at the author's line.
JobReply reply_of(const std::string& job, const std::string& code, PldVecAnswer* raw) {
  const Answer answer(raw, &pld_vector_free);
  if (!answer) throw JobError(job + ": the library gave no answer");
  if (answer->status != PLD_VEC_OK) {
    throw JobError((answer->status == PLD_VEC_ERR_INVALID ? job : code) + ": " +
                   std::string(answer->message.ptr, answer->message.len));
  }
  JobReply reply;
  reply.resources.reserve(answer->part_count);
  for (std::size_t i = 0; i < answer->part_count; ++i) {
    const PldVecBytes& part = answer->parts[i];
    reply.resources.emplace_back(part.ptr, part.ptr + part.len);
  }
  return reply;
}

// The pictures imported last, since a script is run again and again on the same files. In memory: a daemon
// outlives the runs, and one that starts anew reads a file in tenths of a second.
class Pictures {
 public:
  using Key = std::array<std::uint8_t, BLAKE3_OUT_LEN>;

  static Key key(const JobRequest& q) {
    blake3_hasher h;
    blake3_hasher_init(&h);
    // Equal sizes are equal payloads: the numbers, not the buffer around them.
    const auto* request = flatbuffers::GetRoot<wire::SvgRequest>(q.payload.data());
    const double size[2] = {request->width(), request->height()};
    blake3_hasher_update(&h, size, sizeof size);
    blake3_hasher_update(&h, q.resources[0].data(), q.resources[0].size());
    Key key;
    blake3_hasher_finalize(&h, key.data(), key.size());
    return key;
  }

  std::shared_ptr<const std::vector<Bytes>> find(const Key& key) {
    const std::lock_guard lock(mutex_);
    const auto it = std::ranges::find(kept_, key, &Entry::key);
    if (it == kept_.end()) return nullptr;
    kept_.splice(kept_.begin(), kept_, it);
    return it->picture;
  }

  void keep(const Key& key, const std::vector<Bytes>& picture) {
    std::size_t size = 0;
    for (const Bytes& part : picture) size += part.size();
    if (size > kMost) return;
    auto copy = std::make_shared<const std::vector<Bytes>>(picture);
    const std::lock_guard lock(mutex_);
    if (std::ranges::find(kept_, key, &Entry::key) != kept_.end()) return;  // another job was as quick
    kept_.push_front({key, std::move(copy), size});
    for (held_ += size; held_ > kMost; kept_.pop_back()) held_ -= kept_.back().size;
  }

 private:
  static constexpr std::size_t kMost = 256 << 20;
  struct Entry {
    Key key;
    std::shared_ptr<const std::vector<Bytes>> picture;
    std::size_t size;
  };
  std::mutex mutex_;
  std::list<Entry> kept_;  // the last used first
  std::size_t held_ = 0;
};

JobReply read_svg(const JobRequest& q) {
  const auto* request = flatbuffers::GetRoot<wire::SvgRequest>(q.payload.data());
  PldVecAnswer* answer = nullptr;
  pld_vector_import_svg(q.resources[0].data(), q.resources[0].size(), request->width(), request->height(), &answer);
  return reply_of("import_svg", kUnreadable, answer);
}

JobReply import_svg(const JobRequest& q) {
  static Pictures pictures;
  if (q.resources.size() != 1) throw JobError("import_svg takes one file as its only resource");
  const Pictures::Key key = Pictures::key(q);
  if (const auto kept = pictures.find(key)) return {.payload = {}, .resources = *kept, .after = {}};
  JobReply reply = ask_alone(q, kUnreadable, read_svg);
  pictures.keep(key, reply.resources);
  return reply;
}

JobReply read_picture(const JobRequest& q) {
  const auto* request = flatbuffers::GetRoot<wire::TraceRequest>(q.payload.data());
  const auto bytes = [](const flatbuffers::Vector<std::uint8_t>* v, std::size_t of, const char* what) {
    if (!v || v->size() == 0) return std::vector<std::uint8_t>{};
    if (v->size() % of) throw JobError(std::string("trace_picture: ") + what + " of other than three bytes each");
    return std::vector<std::uint8_t>(v->begin(), v->end());
  };
  const std::vector<std::uint8_t> colors = bytes(request->colors(), 3, "colours");
  const std::vector<std::uint8_t> ground = bytes(request->ground(), 3, "a ground");
  std::vector<std::uint32_t> crop;
  if (request->crop() && request->crop()->size() != 0) {
    if (request->crop()->size() != 4) throw JobError("trace_picture: a crop is x, y, width and height");
    crop.assign(request->crop()->begin(), request->crop()->end());
  }
  std::vector<PldVecTracePart> parts;
  if (request->parts()) {
    for (const wire::TracePart* p : *request->parts()) {
      PldVecTracePart& part = parts.emplace_back();
      if (p->name()) {
        part.name = p->name()->Data();
        part.name_len = p->name()->size();
      }
      if (p->color() && p->color()->size() == 3) {
        part.by_color = 1;
        std::ranges::copy(*p->color(), part.color);
      } else if (p->area() && p->area()->size() == 4) {
        std::ranges::copy(*p->area(), part.area);
      } else {
        throw JobError("trace_picture: a part has an area of four numbers or a colour of three bytes");
      }
    }
  }
  PldVecTrace ask{};
  ask.picture = q.resources[0].data();
  ask.picture_len = q.resources[0].size();
  if (q.resources.size() > 1) {
    ask.labels = q.resources[1].data();
    ask.labels_len = q.resources[1].size();
  }
  ask.lines = request->lines();
  ask.most_colors = request->most_colors();
  ask.colors = colors.data();
  ask.color_count = colors.size() / 3;
  ask.ground = ground.empty() ? nullptr : ground.data();
  ask.crop = crop.empty() ? nullptr : crop.data();
  ask.tolerance = request->tolerance();
  ask.parts = parts.data();
  ask.part_count = parts.size();
  PldVecAnswer* answer = nullptr;
  pld_vector_trace(&ask, &answer);
  return reply_of("trace_picture", kNoPicture, answer);
}

JobReply trace_picture(const JobRequest& q) {
  if (q.resources.empty() || q.resources.size() > 2) throw JobError("trace_picture takes a picture, and one of labels");
  return ask_alone(q, kNoPicture, read_picture);
}

JobReply make_shape(const JobRequest& q) {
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
  return reply_of("shape", kFailed, answer);
}

// Points that every curve of can cross every other in under a second or two.
constexpr std::size_t kSmall = 2000;

JobReply shape(const JobRequest& q) {
  std::size_t doubles = 0;
  if (const auto* paths = flatbuffers::GetRoot<wire::ShapeRequest>(q.payload.data())->paths())
    for (const wire::ShapePath* p : *paths) doubles += p->points() ? p->points()->size() : 0;
  return doubles <= 2 * kSmall ? make_shape(q) : ask_alone(q, kFailed, make_shape);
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
  registry.add_flatbuffer<wire::TraceRequest>("trace_picture", Replay::Yes, trace_picture, Lane::Processor);
  registry.add_flatbuffer<wire::ShapeRequest>("shape", Replay::Yes, shape, Lane::Processor);
}

int run_vector_job_alone(const char* name) {
  if (std::strcmp(name, "import_svg") == 0) return run_alone(name, read_svg);
  if (std::strcmp(name, "trace_picture") == 0) return run_alone(name, read_picture);
  if (std::strcmp(name, "shape") == 0) return run_alone(name, make_shape);
  return 2;
}

}  // namespace palladion::daemon
