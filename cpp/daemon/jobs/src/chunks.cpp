// The chunk jobs (C7): a video's plan, and chunks of it encoded into a directory by key. The client loops over
// chunk_encode, joins what is there and mixes the sound (cpp/daemon/cli's master).
#include "palladion/media/chunks.h"

#include <algorithm>
#include <atomic>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>

#include "chunk_path.h"
#include "frame_keys.h"
#include "mixed.h"
#include "palladion/daemon/ipc/frame_path.h"
#include "palladion/daemon/jobs/build.h"
#include "palladion/ir/keys.h"
#include "palladion/media/store.h"
#include "plan_ahead.h"
#include "render_job.h"

namespace palladion::daemon::jobs {

namespace S = palladion::schema;
namespace media = palladion::media;
namespace fs = std::filesystem;
using namespace detail;

namespace {

using Clock = std::chrono::steady_clock;

// While another master waits, a job works this long before it makes room: opening an encoder takes a third of a second on
// the L4, so two masters taking turns at every chunk would spend their time on that. An author's edit does not wait for it.
constexpr double kBeforeYielding = 1.5;

std::string sink_of(const flatbuffers::String* s, const char* job) {
  const std::string kind = s && s->size() ? s->str() : "hardware";
  if (kind != "hardware" && kind != "x264" && kind != "readback")
    throw JobError(std::string(job) + ": sink " + kind + " is not \"hardware\", \"x264\" or \"readback\"");
#ifndef __APPLE__
  if (kind == "x264") throw JobError(std::string(job) + ": the x264 sink is for previews on macOS; here --sink hardware is the fast one");
#endif
  return kind;
}

constexpr const char* kLoop = "loop";
constexpr const char* kPresent = "present";

// Whether the present renderer's encoder writes its pictures, which have 8 bits, into a stream of 10. So every shot of a
// film has one depth, whoever draws it, and one that the loop refuses costs the others nothing.
#ifdef __APPLE__
constexpr bool kPresentStreamsTen = false;
#else
constexpr bool kPresentStreamsTen = true;
#endif

// Who draws a request's chunks, by jobs.fbs's `renderer`, and with how many bits a sample, by its `bits`.
struct Drawn {
  std::unique_ptr<ChunkPath> path;
  const char* by = kPresent;
  bool may_refuse = false;  // it is the loop by the daemon's choice, so what it refuses is the present renderer's: of each
                            // package but one that holds what the loop alone draws (PackageFacts::loop_only)
  bool may_shorten = false;  // its 10 bits are the daemon's choice: where the encoder does not take them, it is made of 8
  std::uint32_t bits = 8;
  std::string refused;  // why the loop does not draw it, where it was asked first
};

// How a message names one of several packages.
std::string at(const ChunkAsk& a, const ChunkPackage& p) {
  return a.packages.size() > 1 ? p.file.path.string() + ": " : std::string();
}

void require_drawable(const ChunkAsk& a, bool by_loop) {
  if (all_light(a.settings) && (a.mixed || a.passages)) throw JobError("ALL_LIGHT_UNSUPPORTED: all the light isn't followed yet in a film with passages between its shots");
  for (const ChunkPackage& p : a.packages) {
    try {
      detail::require_drawable(a.settings, p.facts.frame_size, by_loop, by_loop);
    } catch (const JobError& e) {
      throw JobError(at(a, p) + e.what());
    }
    if (p.facts.rate != a.packages[0].facts.rate) {
      const auto rate = [](const ChunkPackage& x) { return std::to_string(x.facts.rate[0]) + "/" + std::to_string(x.facts.rate[1]); };
      throw JobError(at(a, p) + "the package's frame rate is " + rate(p) + ", and the first one's " + rate(a.packages[0]));
    }
  }
}

// Of how many pictures the frames are made that a request's video has blurred, by separate ones and unasked: 0 where none is.
std::uint8_t blur_steps(const ChunkMaker& maker, std::span<const ChunkPackage> packages) {
  return std::ranges::any_of(packages, [](const ChunkPackage& p) { return p.facts.draws_3d || p.facts.in_world; }) ? std::uint8_t(maker.unasked) : 0;
}

// The first of what is wrong with a frame, as a reason.
std::string reason(const ir::Diagnostics& said) {
  for (const ir::Diagnostic& i : said.items())
    if (i.severity() == ir::Severity::Error) return "a moment of its blurred frames cannot be drawn: " + i.message;
  return "a moment of its blurred frames cannot be drawn";
}

std::string drawn_sharp(const std::string& why) { return "the whole video is drawn sharp: " + why; }

// Into the log, one line for each video: a run over many scenes counts them.
void tell_refusal(const std::string& why) {
  std::fprintf(stderr, "palladiond: FRAME_LOOP_REFUSED: the present renderer draws this video: %s\n", why.c_str());
}

// Whether a package's pictures by the present renderer would leave out shadows that the loop draws here. Then what the loop
// refuses of it stops.
bool stops(const ChunkAsk& a, const ChunkPackage& p) { return !p.facts.casts.empty() && loop_traces_rays(); }
// What a video of another output than sRGB cannot be asked with, by name. It has 10 bits and is the frame loop's or nobody's.
void require_output(const ChunkAsk& a, const std::string& by, bool cache_write) {
  const ir::OutputTransform output = output_name(a.settings);
  if (output == ir::OutputTransform::Srgb) return;
  const auto refuse = [&](const std::string& why) {
    throw JobError(std::string(a.job) + ": FRAME_OUTPUT_TRANSFORM_UNAVAILABLE: a video in " + std::string(ir::name(output)) + " " + why);
  };
  if (a.sink != "hardware") refuse("comes from the hardware sink; the others write sRGB of 8 bits");
  if (a.bits == 8) refuse("has samples of 10 bits, not 8");
  if (by == kPresent) refuse("is the frame loop's to draw; the present renderer draws sRGB alone");
  if (cache_write) refuse("fills no frame cache, which holds the present renderer's sRGB pictures");
}

// `stand_in`: whether the present renderer is asked where the loop refuses; else there is no path then.
Drawn path_of(ChunkAsk a, const flatbuffers::String* asked, bool cache_write, bool stand_in) {
  const std::string by = asked ? asked->str() : "";
  if (!by.empty() && by != kLoop && by != kPresent)
    throw JobError(std::string(a.job) + ": renderer " + by.substr(0, 40) + " is not \"loop\" or \"present\"");
  if (a.bits != 0 && a.bits != 8 && a.bits != 10)
    throw JobError(std::string(a.job) + ": a video has samples of 8 or 10 bits, not " + std::to_string(a.bits));
  require_output(a, by, cache_write);
  if (output_name(a.settings) != ir::OutputTransform::Srgb) a.bits = 10;
  const bool deep = a.bits == 10, chosen_here = a.bits == 0;
  if (deep && a.sink != "hardware") throw JobError(std::string(a.job) + ": only the hardware sink writes samples of 10 bits");
  if (deep && by == kPresent)
    throw JobError(std::string(a.job) + ": the present renderer draws samples of 8 bits; the frame loop draws them of 10");
  const bool x264 = a.sink == "x264";
  if (x264 && by == kPresent) throw JobError(std::string(a.job) + ": the x264 sink takes the frame loop's pictures alone; --sink hardware takes the present renderer's");
  if (a.mixed && by == kPresent)
    throw JobError(std::string(a.job) + ": only the frame loop makes a frame of two pictures, as a film's passage has them");
  Drawn out;
  const bool loop_alone = ipc::frame_path_from_env() == ipc::FramePath::Loop;
  const std::string overlay = overlay_name(a.settings);
  const bool its_overlay = !overlay.empty() && overlay != ipc::kTodaysOverlay;  // a 2D function asked for by name: the loop's or nobody's
  // What only the loop draws goes to it whether or not a frame cache is asked for, and of a film's shots those that hold it.
  const bool needed = by.empty() && (all_light(a.settings) || plain_light(a.settings) || std::ranges::any_of(a.packages, [&](const ChunkPackage& p) {
    return !the_loops_alone(p.facts, [&] { return loop_traces_rays(); }).empty();
  }));
  const bool ten = a.sink == "hardware" && finished(a.settings);  // its samples' bits, unless the request says
  // A present renderer's shot would be a sharp one beside the loop's that are blurred.
  const bool sooner = !its_overlay && !blurred_unasked(a.settings) && !(ten && chosen_here && !kPresentStreamsTen) &&  // not at the price of two bits
                      std::ranges::all_of(a.packages, [](const ChunkPackage& p) { return p.facts.sooner_by_present; });
  const bool by_loop = by == kLoop || loop_alone || a.mixed || x264 ||
                       (by.empty() && the_loops({.needed = deep || needed, .cache_write = cache_write, .sooner_by_present = sooner, .passages = a.passages}));
  if (chosen_here) a.bits = ten && (by_loop || kPresentStreamsTen) ? 10 : 8;
  out.may_shorten = chosen_here && a.bits == 10;
  if (by_loop) {
    require_drawable(a, true);
    out.by = kLoop, out.bits = a.bits;
    out.may_refuse = by.empty() && !loop_alone && !deep && !x264 && !its_overlay && !all_light(a.settings) && !plain_light(a.settings);  // samples of 10 bits asked for are the loop's too
    try {
      out.path = loop_chunks(a);
      loop_makes_videos(true);
      return out;
    } catch (const LoopRefusal& e) {
      if (!out.may_refuse || a.mixed || std::ranges::any_of(a.packages, [&](const ChunkPackage& p) { return stops(a, p); })) throw;
      for (const ChunkPackage& p : a.packages)
        if (!p.facts.loop_only.empty()) throw JobError(std::string(e.what()) + "  The fallback renderer cannot take over because " + p.facts.loop_only);
      tell_refusal(out.refused = e.what());
      if (!stand_in) return out;
    }
    if (!kPresentStreamsTen) a.bits = 8;
  }
  out.by = kPresent, out.bits = a.bits, out.may_refuse = false, out.may_shorten &= a.bits == 10;
  loop_makes_videos(false);
  require_drawable(a, false);
  try {
    out.path = present_chunks(a);
  } catch (const JobError& e) {
    if (out.refused.empty()) throw;
    throw JobError(std::string(e.what()) + "; and the frame loop: " + out.refused);
  }
  return out;
}

// Whether the files of its pictures are in the job's store: what a shot in the middle of a film lacks is said before the first frame.
bool pictures_there(const JobRequest& q, const PackageFacts& facts, ir::Diagnostics& d) {
  std::size_t missing = 0;
  std::string first;
  for (const media::PictureFile& f : facts.pictures) {
    std::error_code ec;
    const std::string id = "sha256:" + f.sha256.hex();
    if (!q.roots.blobs.empty() && fs::is_regular_file(blob_path(q.roots.blobs, id), ec)) continue;
    if (!missing++) first = f.said + ", blob " + id;
  }
  if (missing)
    d.add(ir::code("LOCK_BLOB_MISSING"), "the picture " + first + ", is not in the blob store" + (q.roots.blobs.empty() ? ", which the job wasn't given" : " at " + q.roots.blobs.string()) +
                                             (missing > 1 ? ", nor are " + std::to_string(missing - 1) + " others" : "") + "; build the scene again");
  return !missing;
}

// One of a request's packages, which is not opened where its plan was made here: whoever describes or draws it opens the
// file, and says so where that is another package's by then. `opened`: it, where it was. Nothing, with the reason, where
// the file is not what the request says.
// Nor is a video made of a scene whose simulation would stand still from some moment on, nor a `finished` one of a draft.
std::optional<ChunkPackage> package_of(const JobRequest& q, const flatbuffers::String* path, const flatbuffers::String* hash, bool finished,
                                       ir::Diagnostics& d, std::unique_ptr<dl::PackageFrames>* opened = nullptr) {
  const auto whole = [&](ChunkPackage p) -> std::optional<ChunkPackage> {
    if (finished && !p.facts.draft.empty()) {
      d.add(ir::code("BAKE_DRAFT"), p.facts.draft + " was worked out as a draft, which has its large shapes and not its folds");
      return std::nullopt;
    }
    if (p.facts.unfinished.empty()) return p;
    d.add(ir::code("BAKE_UNFINISHED"), p.facts.unfinished + ", and from there on it would stand still in the video");
    return std::nullopt;
  };
  const fs::path file = resolve(q, path, "package");
  if (const std::optional<ir::Hash> h = hash ? ir::Hash::from_hex(hash->str()) : std::nullopt)
    if (const std::optional<PackageFacts> known = facts_of(*h)) return pictures_there(q, *known, d) ? whole({{file, *h}, *known}) : std::nullopt;
  std::unique_ptr<dl::PackageFrames> pkg = dl::PackageFrames::open(opened_packages().open(file, d), d);
  if (!pkg || !same_package(hash, pkg->container().package_hash, d)) return std::nullopt;
  ChunkPackage out{{file, pkg->container().package_hash}, facts_of(*pkg)};
  if (!pictures_there(q, out.facts, d)) return std::nullopt;
  if (opened) *opened = std::move(pkg);
  return whole(std::move(out));
}

// A request's list of them.
std::optional<std::vector<ChunkPackage>> packages_of(const JobRequest& q, const flatbuffers::Vector<flatbuffers::Offset<W::PackageRef>>& refs, bool finished,
                                                     ir::Diagnostics& d) {
  std::vector<ChunkPackage> out;
  for (const W::PackageRef* p : refs) {
    std::optional<ChunkPackage> package = package_of(q, p->path(), p->hash(), finished, d);
    if (!package) return std::nullopt;
    out.push_back(*std::move(package));
  }
  return out;
}

std::vector<W::MixedFrame> mixed_of(const std::string& what, const flatbuffers::Vector<const W::MixedFrame*>& given,
                                    const std::vector<ChunkPackage>& packages) {
  std::vector<std::int64_t> frames;
  for (const ChunkPackage& p : packages) frames.push_back(p.facts.frames);
  const std::span<const W::MixedFrame> all = frames_in(given);
  check_mixed(what, all, std::uint32_t(frames.size()), frames);
  return {all.begin(), all.end()};
}

// A plan is there for each package that one of `mixed` is of.
std::vector<ir::Hash> keys_of(std::span<const W::MixedFrame> mixed, std::span<const PackagePlan> plans) {
  const auto key = [&](std::uint32_t package, std::int64_t frame) { return plans[package]->keys()[std::size_t(frame)]; };
  std::vector<ir::Hash> out;
  for (const W::MixedFrame& m : mixed)
    out.push_back(mixed_key(m, key(m.package(), m.frame()), m.over() == W::Over::Picture ? key(m.over_package(), m.over_frame()) : ir::Hash{}));
  return out;
}

JobReply chunk_plan_job(const JobRequest& q) {
  const auto start = Clock::now();
  const W::ChunkPlanRequest& r = request<W::ChunkPlanRequest>(q);
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  const auto refused = [&] {
    const auto oc = outcome(fbb, false, d);
    W::ChunkPlanReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  };
  const std::string sink = sink_of(r.sink(), "chunk_plan");
  const bool mixing = r.mixed() && r.mixed()->size();
  std::unique_ptr<dl::PackageFrames> pkg;
  std::vector<ChunkPackage> packages;
  if (mixing) {
    if ((r.package() && r.package()->size()) || r.first() || r.end() || !r.packages())
      throw JobError("chunk_plan: frames made of two pictures are of the request's packages, and it names one package, frames of one, or no packages");
    std::optional<std::vector<ChunkPackage>> all = packages_of(q, *r.packages(), finished(r.settings()), d);
    if (!all) return refused();
    packages = *std::move(all);
  } else {
    std::optional<ChunkPackage> package = package_of(q, r.package(), r.package_hash(), finished(r.settings()), d, &pkg);
    if (!package) return refused();
    packages.push_back(*std::move(package));
  }
  const std::vector<W::MixedFrame> mixed = mixing ? mixed_of("chunk_plan", *r.mixed(), packages) : std::vector<W::MixedFrame>();
  const PackageFacts& facts = packages[0].facts;
  if (facts.frames <= 0) throw JobError("chunk_plan: the package has no frames: its scene plays and waits for no time at all, and `scene.wait(1)` holds it for a second");
  const std::int64_t first = r.first(), end = mixing ? std::int64_t(mixed.size()) : r.end() ? r.end() : facts.frames;
  if (!mixing && (first < 0 || first >= end || end > facts.frames))
    throw JobError("chunk_plan: the frames from " + std::to_string(first) + " to " + std::to_string(end) +
                   " are not all of this package, which has " + std::to_string(facts.frames));
  const Drawn drawn = path_of({q, "chunk_plan", packages, r.settings(), sink, r.bits(), mixing, r.passages()}, r.renderer(), r.cache_write(), true);
  if (!drawn.refused.empty()) d.add(ir::code("FRAME_LOOP_REFUSED"), drawn.refused);
  for (const ChunkPackage& p : packages) tell_shadows(q, p.facts, r.settings(), drawn.by == kLoop, d), tell_looks(p.facts, drawn.by == kLoop, d);
  const ChunkMaker& maker = drawn.path->maker();
  const media::VideoFormat& format = maker.format;
  std::vector<PackagePlan> plans;
  for (const ChunkPackage& p : packages) {
    PackagePlan plan = planned(p.file.hash, maker.blur);
    ir::Diagnostics said;
    if (!plan && !mixing && !pkg && !(pkg = open_package(q, r, d))) return refused();
    if (!plan) plan = mixing ? plan_of(p.file, maker.blur, said) : plan_of(*pkg, maker.blur, said);  // known, but not under this shutter
    if (!plan && maker.unasked) {  // where the shutter opens it may well be drawn, which is all that a sharp frame shows
      const std::string why = reason(said);
      d.add(ir::code("DRAWN_SHARP"), drawn_sharp(why));
      const auto oc = outcome(fbb, true, d);
      const auto text = fbb.CreateString(why);
      W::ChunkPlanReplyBuilder b(fbb);
      b.add_outcome(oc);
      b.add_refused(text);
      b.add_refused_blur(true);
      return reply_of(fbb, b.Finish());
    }
    d.add(said);
    if (!plan) return refused();
    plans.push_back(std::move(plan));
  }
  for (std::uint32_t i = 0; i < packages.size(); ++i) {
    const auto [from, to] = mixing ? frames_shown(i, mixed) : std::pair(first, end);
    report_loose(packages[i].file, plans[i]->loose(), d, from, to);
  }
  const std::vector<ir::Hash> made = keys_of(mixed, plans);
  const std::span<const ir::Hash> keys =
      mixing ? std::span<const ir::Hash>(made) : plans[0]->keys().subspan(std::size_t(first), std::size_t(end - first));
  std::vector<std::int64_t> beats = mixing ? std::vector<std::int64_t>() : facts.beats;
  for (std::int64_t& b : beats) b -= first;
  std::vector<flatbuffers::Offset<W::ChunkSpec>> specs;
  for (const media::ChunkRange& c : media::chunkRanges(keys, beats, media::CutRule::at(format.rate, bool(all_light(r.settings())))))
    specs.push_back(W::CreateChunkSpecDirect(
        fbb, first + c.first, c.count,
        media::chunkKey(maker.stream, maker.preset_key, keys.subspan(std::size_t(c.first), std::size_t(c.count))).hex().c_str()));
  std::uint8_t* raw = nullptr;
  const auto kv = fbb.CreateUninitializedVector(keys.size() * 32, &raw);
  for (std::size_t i = 0; i < keys.size(); ++i) std::copy(keys[i].bytes.begin(), keys[i].bytes.end(), raw + i * 32);
  const auto cv = fbb.CreateVector(specs);
  const auto oc = outcome(fbb, true, d);
  const auto ep = fbb.CreateString(maker.render_epoch.hex());
  const auto pk = fbb.CreateString(maker.preset_key.hex());
  const auto dev = fbb.CreateString(maker.device);
  const auto be = fbb.CreateString(maker.backend);
  const auto sp = fbb.CreateString(maker.shader_pack.hex());
  const auto cc = fbb.CreateString(maker.colour_config.hex());
  const auto by = fbb.CreateString(drawn.by);
  const auto why = fbb.CreateString(drawn.refused);
  W::ChunkPlanReplyBuilder b(fbb);
  b.add_renderer(by);
  b.add_refused(why);
  b.add_backend(be);
  b.add_shader_pack(sp);
  b.add_colour_config(cc);
  b.add_outcome(oc);
  b.add_render_epoch(ep);
  b.add_preset_key(pk);
  b.add_width(format.width);
  b.add_height(format.height);
  b.add_bits(std::uint8_t(drawn.bits));
  b.add_blur_steps(blur_steps(maker, packages));
  b.add_rate_num(format.rate.num);
  b.add_rate_den(format.rate.den);
  b.add_device(dev);
  b.add_frame_keys(kv);
  b.add_chunks(cv);
  b.add_job_seconds(seconds_since(start));
  return reply_of(fbb, b.Finish());
}

// The parts of a film that is planned while it is drawn (plan_ahead.h). Nothing where one is not of its packages.
std::vector<PlanAhead::Part> parts_of(const W::ChunkEncodeRequest& r, const std::vector<ChunkPackage>& packages) {
  std::vector<PlanAhead::Part> out;
  for (std::uint32_t i = 0; i < r.parts()->size(); ++i) {
    const W::ChunkPart& p = *r.parts()->Get(i);
    const std::string which = "chunk_encode: part " + std::to_string(i);
    PlanAhead::Part part{.package = p.package(), .first = p.first(), .count = 0, .mixed = {}};
    if (p.mixed() && p.mixed()->size()) {
      part.mixed = mixed_of(which, *p.mixed(), packages);
      part.count = std::int64_t(part.mixed.size());
    } else {
      const std::int64_t frames = p.package() < packages.size() ? packages[p.package()].facts.frames : 0;
      const std::int64_t end = p.end() ? p.end() : frames;
      if (p.first() < 0 || p.first() >= end || end > frames)
        throw JobError(which + ": the frames from " + std::to_string(p.first()) + " to " + std::to_string(end) +
                       " are not all of its package, which has " + std::to_string(frames));
      part.count = end - p.first();
    }
    out.push_back(std::move(part));
  }
  return out;
}

// What a chunk's files are published under, and where: the run's directory, and the store beside it.
struct Shelf {
  const JobRequest& q;
  const ChunkMaker& maker;
  const std::string epoch;
  const std::string file;  // of an entry
  media::EntryDir mine;
  std::optional<media::EntryDir> kept;
  std::string store_error;  // the first one's

  void publish(media::EntryDir::Staged staged, const std::string& key, std::int64_t frames, const media::SmallFrames& small,
               const std::vector<media::BlurSteps>& in_steps) {
    const auto n = [](auto v) { return std::to_string(v); };
    const media::VideoFormat& format = maker.format;
    media::Facts facts = {{"frames", n(frames)},
                          {"size", n(format.width) + "x" + n(format.height)},
                          {"rate", format.rate.str()},
                          {"settings", maker.stream},
                          {"preset_key", maker.preset_key.hex()},
                          {"render_epoch", epoch},
                          {"engine_build", std::string(q.build_id)},
                          {"shader_pack", maker.shader_pack.hex()},
                          {"colour_config", maker.colour_config.hex()},
                          {"backend", maker.backend},
                          {"device", maker.device}};
    // One that cannot be written is only not asked about.
    if (small.frames() == frames && small.write(staged.path() / media::SmallFrames::kFile)) facts["beside"] = media::SmallFrames::kFile;
    media::putSteps(facts, in_steps);
    std::string error;
    if (!mine.publish(std::move(staged), key, file, std::move(facts), &error)) throw JobError("chunk_encode: " + error);
    std::string why;
    if (kept && !kept->link(mine, key, &why) && store_error.empty()) store_error = key + ": " + why;
  }
};

// Whether the job that makes chunks is to leave after the one it is on: for another that waits, or since nobody waits for it
// any more. What is whole stays, so who asks again finds it.
bool makes_room(const JobRequest& q, Clock::time_point start) {
  const Waiting who = q.waiting ? (*q.waiting)() : Waiting::Nobody;
  return who == Waiting::Edit || who == Waiting::Gone || (who == Waiting::PatientJob && seconds_since(start) > kBeforeYielding);
}

// The planner's chunks as the draw's files.
class PlannedFiles final : public ChunkSupply {
 public:
  PlannedFiles(PlanAhead& plan, const std::vector<PlanAhead::Part>& parts, Shelf& shelf, std::function<bool()> room)
      : plan_(plan), parts_(parts), shelf_(shelf), room_(std::move(room)) {}
  struct Made : ChunkFile {
    const PlanAhead::Chunk* chunk = nullptr;
    media::EntryDir::Staged staged;
    bool published = false;
  };
  const std::deque<Made>& made() const { return files_; }

  std::vector<Stretch> film() const override {
    std::vector<Stretch> out;
    for (const PlanAhead::Part& p : parts_) out.push_back({p.package, p.first, p.count, p.mixed});
    return out;
  }
  std::vector<render::source::Brought> brought() override { return plan_.brought(); }
  std::vector<ChunkFile*> take(std::chrono::milliseconds most) override {
    std::vector<ChunkFile*> out;
    for (const PlanAhead::Chunk* c : plan_.take(most)) {
      const PlanAhead::Part& part = parts_[c->part];
      std::string error;
      std::optional<media::EntryDir::Staged> staged = shelf_.mine.stage(&error);
      if (!staged) throw JobError("chunk_encode: " + error);
      Made& m = files_.emplace_back();
      m.chunk = c, m.staged = std::move(*staged);
      m.first = part.first + c->first, m.count = c->count, m.package = part.package, m.keys = c->keys;
      m.path = m.staged.path() / shelf_.file;
      if (!part.mixed.empty()) m.mixed = std::span(part.mixed).subspan(std::size_t(c->first), std::size_t(c->count));
      out.push_back(&m);
    }
    return out;
  }
  bool over() const override { return plan_.over(); }
  void to_draw(std::size_t pictures) override { plan_.to_draw(pictures); }
  std::shared_ptr<const scene::FrameDescription> description(std::uint32_t package, std::int64_t frame) override {
    return plan_.description(package, frame);
  }
  void whole(ChunkFile& f) override {
    Made& m = static_cast<Made&>(f);
    shelf_.publish(std::move(m.staged), m.chunk->key, m.count, m.small, m.in_steps);
    m.small = {};
    m.published = true;
  }
  bool make_room() override { return room_(); }

 private:
  PlanAhead& plan_;
  const std::vector<PlanAhead::Part>& parts_;
  Shelf& shelf_;
  const std::function<bool()> room_;
  std::deque<Made> files_;  // where the draw has them
};

// A request of `parts`.
JobReply film_encode_job(const JobRequest& q, const W::ChunkEncodeRequest& r) {
  const auto start = Clock::now();
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  const auto short_reply = [&](bool ok, const auto& more) {
    const auto oc = outcome(fbb, ok, d);
    W::ChunkEncodeReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_job_seconds(seconds_since(start));
    more(b);
    return reply_of(fbb, b.Finish());
  };
  const auto by_plans = [&] { return short_reply(true, [](auto& b) { b.add_by_plans(true); }); };
  if (!r.packages() || r.packages()->empty()) throw JobError("chunk_encode: the request has parts, and no packages");
  const std::optional<std::vector<ChunkPackage>> packages = packages_of(q, *r.packages(), finished(r.settings()), d);
  if (!packages) return short_reply(false, [](auto&) {});
  const std::vector<PlanAhead::Part> parts = parts_of(r, *packages);
  const std::string sink = sink_of(r.sink(), "chunk_encode");
  if (!coded(sink) || r.cache_write()) return by_plans();
  const bool mixed = std::ranges::any_of(parts, [](const PlanAhead::Part& p) { return !p.mixed.empty(); });
  const ChunkAsk asked{q, "chunk_encode", *packages, r.settings(), sink, r.bits(), mixed, mixed};
  const Drawn drawn = path_of(asked, r.renderer(), false, false);
  if (!drawn.path || drawn.by != std::string_view(kLoop)) return by_plans();
  ChunkPath& path = *drawn.path;
  const ChunkMaker& maker = path.maker();
  const std::string epoch = maker.render_epoch.hex();
  const media::CutRule rule = media::CutRule::at(maker.format.rate, bool(all_light(r.settings())));
  const auto name = [&](std::span<const ir::Hash> keys) { return media::chunkKey(maker.stream, maker.preset_key, keys).hex(); };

  const fs::path out = resolve(q, r.out(), "output directory") / epoch.substr(0, 16);
  const media::InUse used(out);
  Shelf shelf{q, maker, epoch, chunk_file(sink), media::EntryDir(out, false), std::nullopt, {}};
  if (r.store() && r.store()->size()) shelf.kept = media::chunkStore(resolve(q, r.store(), "store"), epoch);

  if (r.look()) {  // by what is remembered of the packages
    std::int64_t left = 0;
    for (const PlanAhead::Part& p : parts) {
      const PackagePlan plan = p.mixed.empty() ? planned((*packages)[p.package].file.hash, maker.blur) : nullptr;
      if (!plan) {
        left += p.count;
        continue;
      }
      std::vector<std::int64_t> beats = (*packages)[p.package].facts.beats;
      for (std::int64_t& b : beats) b -= p.first;
      const auto keys = plan->keys().subspan(std::size_t(p.first), std::size_t(p.count));
      for (const media::ChunkRange& c : media::chunkRanges(keys, beats, rule))
        if (const std::string key = name(keys.subspan(std::size_t(c.first), std::size_t(c.count))); !shelf.kept || !shelf.kept->find(key))
          left += c.count;
    }
    return short_reply(true, [&](auto& b) { b.add_frames_left(std::uint64_t(left)), b.add_blur_steps(blur_steps(maker, *packages)); });
  }

  if (std::error_code ec; fs::create_directory(out, ec), ec) throw JobError("chunk_encode: cannot create " + out.string() + ": " + ec.message());
  std::mutex m;
  std::vector<std::string> damaged;
  // First in the run's own directory, then read there: what is joined is what was read, whatever becomes of the store.
  const auto there = [&](const PlanAhead::Chunk& c) {
    std::optional<media::Entry> e = shelf.mine.find(c.key);
    if (!e && shelf.kept) e = shelf.mine.link(*shelf.kept, c.key, nullptr);
    if (!e || media::EntryDir::intact(*e)) return e.has_value();
    shelf.mine.remove(c.key);
    if (shelf.kept) shelf.kept->remove(c.key);
    std::lock_guard l(m);
    damaged.push_back(c.key);
    return false;
  };

  std::optional<PlanAhead> plan;
  plan.emplace(PlanAhead::With{.packages = *packages, .parts = parts, .blur = maker.blur, .rule = rule, .name = name, .there = there,
                               .give_way = loop_draws_for_authors});
  const auto sharp = [&](const std::string& why) {
    d.add(ir::code("DRAWN_SHARP"), drawn_sharp(why));
    const auto text = fbb.CreateString(why);
    return short_reply(true, [&](auto& b) { b.add_refused(text), b.add_refused_blur(true); });
  };
  PlannedFiles files(*plan, parts, shelf, [&] { return makes_room(q, start); });
  ChunkCounts counts;
  try {
    counts = path.draw_planned(files, d);
  } catch (const LoopRefusal& e) {
    if (e.of_blur) return sharp(e.what());
    // Every part's plan is asked for next, and then the loop again, which refuses it by name and says whose frames it is about.
    const bool shorter = e.of_bits && drawn.may_shorten;
    if (!shorter && !drawn.may_refuse) throw;
    return by_plans();
  }
  plan->stop();  // it may have made room, and be planning yet
  const bool over = plan->over();
  std::optional<std::uint32_t> failed;
  if (over && maker.unasked) {
    ir::Diagnostics said;
    try {
      failed = plan->failed(said);
    } catch (const JobError& e) {
      return sharp(e.what());
    }
    if (failed) return sharp(reason(said));
  } else if (over) {
    failed = plan->failed(d);
  }
  if (failed) return short_reply(false, [&](auto& b) { b.add_failed_part(std::int32_t(*failed)); });

  std::vector<flatbuffers::Offset<W::ChunkDone>> done;
  bool unfinished = !over;
  for (const PlannedFiles::Made& f : files.made()) {
    unfinished |= !f.published;
    if (f.published) done.push_back(W::CreateChunkDoneDirect(fbb, f.chunk->key.c_str(), false, &f.sources));
  }
  std::vector<flatbuffers::Offset<W::PlannedPart>> plans;
  for (std::size_t i = 0; i < parts.size(); ++i) {
    unfinished |= !plan->whole(i);
    std::vector<flatbuffers::Offset<W::ChunkSpec>> chunks;
    for (const PlanAhead::Chunk* c : plan->chunks(i))
      chunks.push_back(W::CreateChunkSpecDirect(fbb, parts[i].first + c->first, c->count, c->key.c_str()));
    const std::span<const ir::Hash> keys = plan->keys(i);
    std::uint8_t* raw = nullptr;
    const auto kv = fbb.CreateUninitializedVector(keys.size() * 32, &raw);
    for (std::size_t k = 0; k < keys.size(); ++k) std::copy(keys[k].bytes.begin(), keys[k].bytes.end(), raw + k * 32);
    plans.push_back(W::CreatePlannedPart(fbb, kv, fbb.CreateVector(chunks)));
  }
  if (!unfinished) {  // once, whatever the film made room for
    plan->report_loose(d);
    for (const ChunkPackage& p : *packages) tell_shadows(q, p.facts, r.settings(), true, d), tell_looks(p.facts, true, d);
  }
  const auto hurt = fbb.CreateVectorOfStrings(damaged);
  const auto by = W::CreateChunkMakerDirect(fbb, epoch.c_str(), maker.preset_key.hex().c_str(), maker.format.width, maker.format.height,
                                            maker.format.rate.num, maker.format.rate.den, maker.device.c_str(), std::uint8_t(drawn.bits));
  const auto dv = fbb.CreateVector(done);
  const auto pv = fbb.CreateVector(plans);
  const auto se = fbb.CreateString(shelf.store_error);
  const auto pw = fbb.CreateString(counts.processor_why);
  return short_reply(true, [&](auto& b) {
    b.add_done(dv);
    b.add_parts(pv);
    b.add_maker(by);
    b.add_damaged(hurt);
    b.add_unfinished(unfinished);
    b.add_frames(counts.frames);
    b.add_rendered(counts.rendered);
    b.add_reused(counts.reused);
    b.add_bitstream_bytes(counts.bitstream_bytes);
    b.add_frame_bytes_read_on_cpu(counts.frame_bytes_read_on_cpu);
    b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
    b.add_blur_steps(blur_steps(maker, *packages));
    b.add_backend_errors(path.errors());
    b.add_store_error(se);
    b.add_processor_frames(counts.processor_frames);
    b.add_processor_draws(counts.processor_draws);
    b.add_processor_why(pw);
  });
}

struct Chunk {
  std::int64_t first = 0, count = 0;
  std::string key;
  std::uint32_t package = 0;
  std::vector<W::MixedFrame> mixed;  // its frames, where they are made of two pictures: not `first` and `package` then
  std::vector<ir::Hash> mixed_keys;
  bool found = false, published = false;
  std::vector<W::ChunkFrameSource> sources;
  media::EntryDir::Staged staged;
};

JobReply chunk_encode_job(const JobRequest& q) {
  const auto start = Clock::now();
  const W::ChunkEncodeRequest& r = request<W::ChunkEncodeRequest>(q);
  if (r.parts() && r.parts()->size()) return film_encode_job(q, r);
  const std::uint64_t calls = typeset_calls_on_this_thread();
  ir::Diagnostics d;
  flatbuffers::FlatBufferBuilder fbb;
  std::optional<std::vector<ChunkPackage>> packages;
  if (r.packages() && r.packages()->size()) packages = packages_of(q, *r.packages(), finished(r.settings()), d);
  else if (std::optional<ChunkPackage> one = package_of(q, r.package(), r.package_hash(), finished(r.settings()), d)) packages.emplace().push_back(*std::move(one));
  if (!packages) {
    const auto oc = outcome(fbb, false, d);
    W::ChunkEncodeReplyBuilder b(fbb);
    b.add_outcome(oc);
    return reply_of(fbb, b.Finish());
  }
  const std::string sink_kind = sink_of(r.sink(), "chunk_encode");
  std::vector<Chunk> chunks;
  for (std::uint32_t i = 0; r.chunks() && i < r.chunks()->size(); ++i) {
    const W::ChunkSpec& c = *r.chunks()->Get(i);
    const std::string which = "chunk_encode: chunk " + std::to_string(i);
    const bool mixing = c.mixed() && c.mixed()->size();
    chunks.push_back({.first = c.first(), .count = c.count(), .key = c.key() ? c.key()->str() : "", .package = c.package(),
                      .mixed = mixing ? mixed_of(which, *c.mixed(), *packages) : std::vector<W::MixedFrame>(), .mixed_keys = {}, .sources = {}, .staged = {}});
    const bool whole = mixing ? c.count() == std::int64_t(c.mixed()->size())
                              : c.package() < packages->size() && c.first() >= 0 && c.count() > 0 &&
                                    c.count() <= (*packages)[c.package()].facts.frames - c.first();
    if (!whole || !ir::Hash::from_hex(chunks.back().key)) throw JobError(which + " is not of its package's plan");
  }
  const ChunkAsk asked{q, "chunk_encode", *packages, r.settings(), sink_kind, r.bits(),
                       std::ranges::any_of(chunks, [](const Chunk& c) { return !c.mixed.empty(); }), r.passages()};
  const Drawn drawn = path_of(asked, r.renderer(), r.cache_write(), false);
  // The loop, a plan's choice, refuses: the client asks for the present renderer's plan.
  const auto refused = [&](const std::string& why, std::uint32_t package, bool bits = false, const std::string& chunk = {}, const LoopRefusal* e = nullptr) {
    std::vector<flatbuffers::Offset<W::ChunkDone>> done;
    std::uint64_t frames = 0, rendered = 0;
    for (const Chunk& c : chunks)
      if (c.published) {
        done.push_back(W::CreateChunkDoneDirect(fbb, c.key.c_str(), false, &c.sources));
        frames += c.sources.size(), rendered += std::uint64_t(std::ranges::count(c.sources, W::ChunkFrameSource::Rendered));
      }
    const bool blur = e && e->of_blur;
    d.add(blur ? ir::code("DRAWN_SHARP") : bits ? ir::code("TEN_BITS_REFUSED") : ir::code("FRAME_LOOP_REFUSED"), blur ? drawn_sharp(why) : why);
    const auto oc = outcome(fbb, false, d);
    const auto dv = fbb.CreateVector(done);
    const auto text = fbb.CreateString(why);
    const auto key = fbb.CreateString(chunk);
    const auto pw = fbb.CreateString(e ? e->processor_why : std::string());
    W::ChunkEncodeReplyBuilder b(fbb);
    b.add_outcome(oc);
    b.add_done(dv);
    b.add_frames(frames);
    b.add_rendered(rendered);
    b.add_reused(frames - rendered);
    b.add_refused(text);
    if (e) b.add_processor_frames(e->processor_frames), b.add_processor_draws(e->processor_draws), b.add_processor_why(pw);
    b.add_refused_bits(bits);
    b.add_refused_blur(blur);
    b.add_refused_package(package);
    b.add_refused_chunk(key);
    b.add_job_seconds(seconds_since(start));
    return reply_of(fbb, b.Finish());
  };
  if (!drawn.path) return refused(drawn.refused, 0);
  ChunkPath* const path = drawn.path.get();
  const ChunkMaker& maker = path->maker();
  const std::string epoch = maker.render_epoch.hex();
  if (!r.render_epoch() || r.render_epoch()->str() != epoch)
    throw JobError("chunk_encode: the plan was made under render epoch " +
                   (r.render_epoch() ? r.render_epoch()->str() : "(none)") + ", and this daemon's is " + epoch);

  const fs::path out = resolve(q, r.out(), "output directory");
  const media::InUse used(out);
  Shelf shelf{q, maker, epoch, chunk_file(sink_kind), media::EntryDir(out, false), std::nullopt, {}};
  if (r.store() && r.store()->size()) shelf.kept = media::chunkStore(resolve(q, r.store(), "store"), epoch);
  std::string error;
  std::vector<Chunk*> todo;
  for (Chunk& c : chunks) {
    c.found = shelf.mine.find(c.key) || (shelf.kept && shelf.mine.link(*shelf.kept, c.key, nullptr));
    if (!c.found) todo.push_back(&c);
  }

  ChunkCounts counts;
  if (!todo.empty()) {
    std::vector<PackagePlan> plans(packages->size());
    const auto require_plan = [&](std::uint32_t package) {
      PackagePlan& plan = plans[package];
      if (!plan) plan = plan_of((*packages)[package].file, maker.blur, d);
      if (!plan) throw JobError("chunk_encode: " + at(asked, (*packages)[package]) + "the package has a frame that cannot be drawn");
    };
    for (Chunk* c : todo) {
      if (c->mixed.empty()) require_plan(c->package);
      for (const W::MixedFrame& m : c->mixed) {
        require_plan(m.package());
        if (m.over() == W::Over::Picture) require_plan(m.over_package());
      }
      c->mixed_keys = keys_of(c->mixed, plans);
    }
    const auto keys_of = [&](const Chunk& c) {
      return c.mixed.empty() ? plans[c.package]->keys().subspan(std::size_t(c.first), std::size_t(c.count))
                             : std::span<const ir::Hash>(c.mixed_keys);
    };
    // A chunk under a key its frames do not have is never made.
    for (const Chunk* c : todo)
      if (media::chunkKey(maker.stream, maker.preset_key, keys_of(*c)).hex() != c->key)
        throw JobError("chunk_encode: the frames from " + std::to_string(c->first) + " on are not those of chunk " + c->key);

    std::vector<ChunkFile> files;
    for (Chunk* c : todo) {
      std::optional<media::EntryDir::Staged> s = shelf.mine.stage(&error);
      if (!s) throw JobError("chunk_encode: " + error);
      c->staged = std::move(*s);
      files.push_back({c->first, c->count, c->staged.path() / shelf.file, keys_of(*c), {}, c->package, c->mixed});
    }
    const auto keep_sources = [&] {
      for (std::size_t i = 0; i < files.size(); ++i) todo[i]->sources = std::move(files[i].sources);
    };
    try {
      counts = path->draw({.files = files,
                           .plans = plans,
                           .cache = r.cache(),
                           .cache_write = r.cache_write(),
                           .whole = [&](std::size_t i) {
                             shelf.publish(std::move(todo[i]->staged), todo[i]->key, todo[i]->count, files[i].small, files[i].in_steps);
                             todo[i]->published = true;
                           },
                           .make_room = [&] { return makes_room(q, start); }},
                          d);
    } catch (const LoopRefusal& e) {
      if (e.of_blur) {
        keep_sources();
        return refused(e.what(), e.package, false, {}, &e);
      }
      if (e.of_bits && drawn.may_shorten) {
        std::fprintf(stderr, "palladiond: TEN_BITS_REFUSED: this video's samples have 8 bits: %s\n", e.what());
        return refused(e.what(), e.package, true, {}, &e);
      }
      if (!drawn.may_refuse || stops(asked, (*packages)[e.package])) throw;
      if (const std::string& what = (*packages)[e.package].facts.loop_only; !what.empty()) throw JobError(std::string(e.what()) + "  The fallback renderer cannot take over because " + what);
      tell_refusal(e.what());
      keep_sources();
      return refused(e.what(), e.package, false, e.file ? todo[std::size_t(e.file - files.data())]->key : "", &e);
    }
    keep_sources();
  }

  std::vector<flatbuffers::Offset<W::ChunkDone>> done;
  for (const Chunk& c : chunks) {
    if (!c.found && !c.published) continue;  // it made room for another job before this one
    done.push_back(W::CreateChunkDoneDirect(fbb, c.key.c_str(), c.found, &c.sources));
  }
  const auto dv = fbb.CreateVector(done);
  const auto oc = outcome(fbb, true, d);
  const auto se = fbb.CreateString(shelf.store_error);
  const auto pw = fbb.CreateString(counts.processor_why);
  W::ChunkEncodeReplyBuilder b(fbb);
  b.add_outcome(oc);
  b.add_done(dv);
  b.add_frames(counts.frames);
  b.add_rendered(counts.rendered);
  b.add_reused(counts.reused);
  b.add_cached(counts.cached);
  b.add_bitstream_bytes(counts.bitstream_bytes);
  b.add_frame_bytes_read_on_cpu(counts.frame_bytes_read_on_cpu);
  b.add_host_barriers(counts.host_barriers);
  b.add_readbacks(counts.readbacks);
  b.add_cache_readback_bytes(counts.cache_readback_bytes);
  b.add_typeset_calls(typeset_calls_on_this_thread() - calls);
  b.add_backend_errors(path->errors());
  b.add_store_error(se);
  b.add_processor_frames(counts.processor_frames);
  b.add_processor_draws(counts.processor_draws);
  b.add_processor_why(pw);
  b.add_job_seconds(seconds_since(start));
  return reply_of(fbb, b.Finish());
}

}  // namespace

namespace detail {

void register_chunk_jobs(JobRegistry& registry) {
  // An author who edits while a master is made goes first.
  registry.add_flatbuffer<W::ChunkPlanRequest>("chunk_plan", Replay::Yes, chunk_plan_job, Calls::No, Patient::BesidePictures);
  registry.add_flatbuffer<W::ChunkEncodeRequest>("chunk_encode", Replay::Yes, chunk_encode_job, Calls::No, Patient::BesidePictures);
}

}  // namespace detail

}  // namespace palladion::daemon::jobs
