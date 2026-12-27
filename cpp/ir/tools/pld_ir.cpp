// pld-ir: the K1 build stages from the command line (C1 FD3), so G2 closes
// without the daemon. Wire in, .pldn and canonical hash out.
//
//   pld-ir build <wire> -o <out.pldn> [--steps-record <file>]
//                                       build a package; prints {"ir_hash", "package_hash"}; a
//                                       package with external StepClips is built from the
//                                       builder session recorded in <file> (step_record.h)
//   pld-ir solve <wire>                 the timing solve alone (C3 V3 B9): the wire verified as
//                                       the build's first stage verifies it, then eval's
//                                       solve_timing and no other stage (no validation, no bake,
//                                       no narration-overlap check); prints
//                                       {"intervals": [[start, end], ...], "frames": n}, the
//                                       intervals parallel to Timing.intervals and n the root's
//                                       end, all in frames
//   pld-ir verify <file.pldn>           full verification of a built package
//   pld-ir hash <file>                  {"ir_hash"[, "package_hash"]} of a wire or package
//   pld-ir dump <file>                  the IR as JSON, floats as exact bits
//   pld-ir codes                        the diagnostics registry
//   pld-ir ops                          the ExprIR operation table, one JSON object per op
//   pld-ir properties                   the property table (component counts, unset values)
//   pld-ir eval <graph> [--resource i=<file>]...
//                                       evaluates an ExprGraph buffer (the kernel-resource
//                                       form) at the points read from stdin, one per line:
//                                       `t=<v> p=<v>,...` (either part may be left out,
//                                       values as strtod reads them, hex floats included);
//                                       prints every node's value per line as a hex float,
//                                       `-` for a node a point cannot evaluate (a loop, or
//                                       inside one). For tests and for checking an expression.
//                                       A Sampled node's table is a package resource, which a
//                                       bare graph lacks: give resource i as a SampledFunction
//                                       buffer with --resource i=<file>.
//   pld-ir keys <file.pldn> [--steps n] [--shutter-angle a] [--frames a:b] [--reverse]
//                                       evaluates frames a..b-1 (default: the scene) under n
//                                       shutter steps (default 1), in reverse order if asked;
//                                       prints one JSON line per frame in
//                                       ascending order: {"frame", "frame_key", "view", "tier1",
//                                       "overlay", "snapshot"}, the last the BLAKE3 of its bytes
//   pld-ir snapshot <file.pldn> --frame f [--steps n] [--shutter-angle a] [-o <out>]
//                                       one frame's FrameSnapshot: its bytes to <out>, else
//                                       its JSON (floats as exact bits) to stdout
//   pld-ir evaluate <file.pldn> [--frames a:b] [--view node]...
//                                       the evaluated scene at the start of each of frames
//                                       a..b-1 (default: the scene's frames and the frame at
//                                       its end). One JSON line per frame, in double
//                                       precision: {"frame", "nodes": {"<node id>": {"world":
//                                       16 numbers, column-major, "visible" and "opacity" as
//                                       inherited, "properties": {"<schema name>": components},
//                                       "geometry": {"kind", and "resource" (a hash) or
//                                       "verbs" (the schema's PathVerb names), "points" and
//                                       "complete"}}}}, every number a hex float in a string.
//                                       A diagnostic of evaluation, for comparing it with a
//                                       reference: it says nothing about what a frame draws,
//                                       which only `snapshot` says. A LatticeLines path's
//                                       geometry also holds "lattice": true: its points are
//                                       its read path (level 0's lines), and its frames draw
//                                       its lines for the view. A StepTrail's is "Trail", its
//                                       polyline's "resource", the range's "first" and "last"
//                                       segment (last 0: nothing drawn) and, at a shutter step
//                                       inside a clip, its "head" point.
//   pld-ir field <file.pldn>            a package's numbers on grids (SampledField), read as
//                                       eval/fields.h defines them at the points on stdin, one
//                                       per line: `<node> <column> <seconds along the samples>
//                                       <place along each axis>`, the node by its place in the
//                                       composition. Prints the column's values per line as hex
//                                       floats. What Python's own reading is tested against.
//
// Diagnostics go to stderr as JSON lines; the exit status is 1 when any is an error.
#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "palladion/eval/expr_program.h"
#include "palladion/eval/fields.h"
#include "palladion/eval/loose_curves.h"
#include "palladion/eval/opened_package.h"
#include "palladion/eval/properties.h"
#include "palladion/eval/resources.h"
#include "palladion/eval/scene.h"
#include "palladion/eval/sent_light.h"
#include "palladion/eval/step_bake.h"
#include "palladion/eval/timing.h"
#include "palladion/ir/build.h"
#include "palladion/ir/container.h"
#include "palladion/ir/keys.h"
#include "palladion/ir/reflect.h"
#include "step_record.h"

namespace ir = palladion::ir;
namespace ev = palladion::eval;

namespace {

int usage() {
  std::fputs(
      "usage: pld-ir build <wire> -o <out.pldn> [--steps-record <file>] | solve <wire> | verify <file.pldn> | hash <file> | dump <file> | codes | ops"
      " | properties | eval <graph> [--resource i=<file>]... | keys <file.pldn> [--steps n] [--shutter-angle a] [--frames a:b] [--reverse]"
      " | snapshot <file.pldn> --frame f [--steps n] [--shutter-angle a] [-o <out>]"
      " | evaluate <file.pldn> [--frames a:b] [--view node]... | field <file.pldn>\n",
      stderr);
  return 2;
}

const char* operand_name(ev::Operand o) {
  switch (o) {
    case ev::Operand::F64: return "f64";
    case ev::Operand::Bool: return "bool";
    case ev::Operand::Any: return "any";
    case ev::Operand::Tuple: return "tuple";
  }
  return "?";
}

int ops() {
  for (const ev::OpRow& r : ev::op_table()) {
    if (r.flags & ev::kOfKernel) continue;  // no operation of a package
    std::string flags;
    for (auto [bit, name] : {std::pair{ev::kLeaf, "leaf"}, {ev::kDecision, "decision"}, {ev::kMayJump, "may_jump"},
                             {ev::kLoop, "loop"}, {ev::kVariadic, "variadic"}, {ev::kResource, "resource"}, {ev::kOfGrid, "of_grid"}})
      if (r.flags & bit) flags += std::string(flags.empty() ? "" : ",") + "\"" + name + "\"";
    std::string operands;
    for (int k = 0; k < r.arity; ++k) operands += std::string(k ? "," : "") + "\"" + operand_name(r.operands[k]) + "\"";
    std::printf(
        "{\"id\":%d,\"name\":\"%.*s\",\"arity\":%d,\"operands\":[%s],\"result\":\"%s\",\"flags\":[%s],"
        "\"rules\":{\"value\":%s,\"derivative\":%s,\"interval\":%s,\"f32_bound\":%s,\"decide\":%s}}\n",
        int(r.op), int(r.name.size()), r.name.data(), r.arity, operands.c_str(), operand_name(r.result), flags.c_str(),
        r.value ? "true" : "false", r.derivative ? "true" : "false", r.interval ? "true" : "false",
        r.f32_bound ? "true" : "false", r.decide ? "true" : "false");
  }
  return 0;
}

std::vector<double> numbers(std::string_view list) {
  std::vector<double> out;
  std::string s(list);
  std::stringstream ss(s);
  std::string item;
  while (std::getline(ss, item, ',')) out.push_back(std::strtod(item.c_str(), nullptr));
  return out;
}

int eval(const char* path, const std::vector<std::pair<std::uint32_t, std::string>>& resources) {
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) {
    std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
    return 1;
  }
  flatbuffers::Verifier verifier(bytes->data(), bytes->size());
  if (!verifier.VerifyBuffer<palladion::schema::ExprGraph>(nullptr)) {
    std::fputs("pld-ir: not an ExprGraph buffer\n", stderr);
    return 1;
  }
  ev::Graph graph = ev::from_schema(flatbuffers::GetRoot<palladion::schema::ExprGraph>(bytes->data()));
  // A bare graph has no package: a Sampled node's table is given as `--resource i=<file>`
  // (a SampledFunction buffer standing for resource i).
  for (const auto& [index, file] : resources) {
    auto data = ir::read_file(file.c_str(), error);
    auto table = data ? ev::sampled_table(*data) : std::nullopt;
    if (!table) {
      std::fprintf(stderr, "pld-ir: %s is not a sampled function a Sampled node can read%s%s\n", file.c_str(),
                   error.empty() ? "" : ": ", error.c_str());
      return 1;
    }
    graph.tables[index] = std::make_shared<const ev::SampledTable>(std::move(*table));
  }
  const std::vector<ev::NodeFacts> facts = ev::validate(graph, error);
  if (facts.empty() && !graph.nodes.empty()) {
    std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
    return 1;
  }
  for (const ev::ExprNode& n : graph.nodes) {
    if (n.op == ev::ExprOp::Read) {  // a read's value comes from a scene, which eval has none of
      std::fprintf(stderr, "pld-ir: a Read leaf reads a scene's evaluated state; evaluate it with keys or snapshot\n");
      return 1;
    }
    if (n.op == ev::ExprOp::Sampled && !graph.tables.count(n.resource)) {  // a package's resource
      std::fprintf(stderr, "pld-ir: a Sampled node reads resource %u of a package, which a bare graph has none of; "
                           "give it with --resource %u=<file>, or evaluate the package with keys or snapshot\n",
                   n.resource, n.resource);
      return 1;
    }
  }
  std::vector<std::uint32_t> outputs;
  std::uint32_t params = 0;
  for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
    params = std::max(params, facts[i].params);
    if (!facts[i].free && graph.nodes[i].type != ev::ExprType::Tuple) outputs.push_back(i);
  }
  auto program = ev::Program::compile(graph, outputs, params, error);
  if (!program) {
    std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
    return 1;
  }
  std::vector<double> values(outputs.size());
  std::string line;
  while (std::getline(std::cin, line)) {
    ev::Point p;
    std::vector<double> par;
    std::stringstream ss(line);
    std::string token;
    while (ss >> token) {
      if (token.starts_with("t=")) p.time = std::strtod(token.c_str() + 2, nullptr);
      else if (token.starts_with("p=")) par = numbers(std::string_view(token).substr(2));
    }
    par.resize(params);
    p.params = par;
    program->evaluate(p, values);
    std::string out;
    std::size_t k = 0;
    for (std::uint32_t i = 0; i < graph.nodes.size(); ++i) {
      char buf[64];
      if (k < outputs.size() && outputs[k] == i)
        std::snprintf(buf, sizeof buf, "%a", values[k++]);
      else
        std::snprintf(buf, sizeof buf, "-");
      out += (i ? " " : "") + std::string(buf);
    }
    std::printf("%s\n", out.c_str());
  }
  return 0;
}

int report(const ir::Diagnostics& diagnostics) {
  for (const ir::Diagnostic& d : diagnostics.items()) std::fprintf(stderr, "%s\n", d.to_json().c_str());
  return diagnostics.has_errors() ? 1 : 0;
}

std::optional<std::vector<std::uint8_t>> read(const char* path) {
  std::string error;
  auto bytes = ir::read_file(path, error);
  if (!bytes) std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
  return bytes;
}

/// A whole decimal integer of type T, the entire string, in range; nothing otherwise.
template <class T>
std::optional<T> integer(std::string_view text) {
  T v{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), v);
  if (error != std::errc() || end != text.data() + text.size() || text.empty()) return std::nullopt;
  return v;
}

/// solve: the wire verified by the build's own first stage, then the timing solve alone. A wire
/// the build would refuse at a later stage (validation, a bake) still solves.
int solve(const char* path) {
  auto wire = read(path);
  if (!wire) return 1;
  ir::Diagnostics diagnostics;
  auto build = ir::PackageBuild::from_wire(*wire, diagnostics);
  if (!build) return report(diagnostics) | 1;
  const auto solved = ev::solve_timing(build->view(), diagnostics);
  if (!solved) return report(diagnostics) | 1;
  std::string out = "{\"intervals\":[";
  for (std::size_t i = 0; i < solved->intervals.size(); ++i)
    out += (i ? ",[" : "[") + std::to_string(solved->intervals[i].start()) + "," +
           std::to_string(solved->intervals[i].end()) + "]";
  out += "],\"frames\":" + std::to_string(solved->duration) + "}";
  std::printf("%s\n", out.c_str());
  return report(diagnostics);
}

/// keys and snapshot: a built package evaluated frame by frame.
int frames(std::string_view cmd, int argc, char** argv) {
  ev::Shutter shutter;
  std::optional<std::int64_t> first, last, frame;
  bool reverse = false;
  const char* out = nullptr;
  for (int k = 3; k < argc; ++k) {
    const std::string_view a = argv[k];
    const bool more = k + 1 < argc;
    if (a == "--steps" && more) {
      const auto n = integer<std::uint32_t>(argv[++k]);
      if (!n) return usage();
      shutter.steps = *n;
    } else if (a == "--shutter-angle" && more) {
      const auto n = integer<std::uint32_t>(argv[++k]);
      if (!n) return usage();
      shutter.angle = *n;
    } else if (a == "--frame" && more) {
      if (!(frame = integer<std::int64_t>(argv[++k]))) return usage();
    } else if (a == "--frames" && more) {
      const std::string_view range = argv[++k];
      const auto colon = range.find(':');
      if (colon == std::string_view::npos) return usage();
      first = integer<std::int64_t>(range.substr(0, colon));
      last = integer<std::int64_t>(range.substr(colon + 1));
      if (!first || !last) return usage();
    } else if (a == "--reverse") {
      reverse = true;
    } else if (a == "-o" && more) {
      out = argv[++k];
    } else {
      return usage();
    }
  }
  if (cmd == "snapshot" && !frame) return usage();
  auto bytes = read(argv[2]);
  if (!bytes) return 1;
  ir::Diagnostics diagnostics;
  auto c = ir::parse_container(*bytes, ir::Verify::Full, diagnostics);
  if (!c) return report(diagnostics) | 1;
  auto evaluator = ev::SceneEvaluator::create(*c, diagnostics);
  if (!evaluator) return report(diagnostics) | 1;

  if (cmd == "snapshot") {
    auto snapshot = evaluator->snapshot(*frame, shutter, diagnostics);
    if (!snapshot) return report(diagnostics) | 1;
    if (out) {
      std::string error;
      if (!ir::write_file_atomic(out, *snapshot, error)) {
        std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
        return 1;
      }
    } else {
      std::printf("%s\n", ir::dump_json(ir::object_of<palladion::schema::FrameSnapshot>(),
                                        *flatbuffers::GetRoot<flatbuffers::Table>(snapshot->data()))
                              .c_str());
    }
    return report(diagnostics);
  }

  const std::int64_t a = first.value_or(0), b = last.value_or(std::max<std::int64_t>(evaluator->duration(), 1));
  std::vector<std::int64_t> order;
  for (std::int64_t f = a; f < b; ++f) order.push_back(f);
  if (reverse) std::reverse(order.begin(), order.end());
  std::vector<std::string> lines(order.size());
  ev::LooseCurves loose;
  for (std::int64_t f : order) {
    auto snapshot = evaluator->snapshot(f, shutter, diagnostics, &loose);
    if (!snapshot) return report(diagnostics) | 1;
    const auto& root = *flatbuffers::GetRoot<palladion::schema::FrameSnapshot>(snapshot->data());
    const ir::SectionHashes s = ir::section_hashes(root);
    lines[std::size_t(f - a)] = "{\"frame\":" + std::to_string(f) + ",\"frame_key\":\"" + ir::frame_key(s).hex() +
                                "\",\"view\":\"" + s.view.hex() + "\",\"tier1\":\"" + s.tier1.hex() +
                                "\",\"overlay\":\"" + s.overlay.hex() + "\",\"snapshot\":\"" +
                                ir::blake3(*snapshot).hex() + "\"}";
  }
  for (const std::string& line : lines) std::printf("%s\n", line.c_str());
  loose.report(*c->package()->composition(), evaluator->grid(), diagnostics);
  return report(diagnostics);
}

std::string hex_float(double v) {
  char buf[40];
  std::snprintf(buf, sizeof buf, "\"%a\"", v);
  return buf;
}

template <class Range>
std::string hex_floats(const Range& values, std::size_t count) {
  std::string out = "[";
  for (std::size_t k = 0; k < count; ++k) out += (k ? "," : "") + hex_float(values[k]);
  return out + "]";
}

/// evaluate: the evaluated scene in double precision, frame by frame, each node under its id.
int evaluate(int argc, char** argv) {
  std::optional<std::int64_t> first, last;
  std::vector<std::uint32_t> views;  // each seen in the one before
  for (int k = 3; k < argc; ++k) {
    const std::string_view a = argv[k];
    const bool more = k + 1 < argc;
    if (a == "--frames" && more) {
      const std::string_view range = argv[++k];
      const auto colon = range.find(':');
      if (colon == std::string_view::npos) return usage();
      first = integer<std::int64_t>(range.substr(0, colon));
      last = integer<std::int64_t>(range.substr(colon + 1));
      if (!first || !last || *last < *first) return usage();
    } else if (a == "--view" && more) {
      const auto view = integer<std::uint32_t>(argv[++k]);
      if (!view) return usage();
      views.push_back(*view);
    } else {
      return usage();
    }
  }
  auto bytes = read(argv[2]);
  if (!bytes) return 1;
  ir::Diagnostics diagnostics;
  auto package = ev::OpenedPackage::open(std::move(*bytes), diagnostics);
  for (std::size_t k = 0; package && k < views.size(); ++k) {
    const auto& shown = package->views();
    if (std::ranges::find(shown, views[k]) == shown.end()) return std::fprintf(stderr, "pld-ir: the scene shows no view of node %u\n", views[k]), 1;
    package = ev::OpenedPackage::view(package, views[k], diagnostics);
  }
  if (!package) return report(diagnostics) | 1;
  const auto* evaluator = package->evaluator(diagnostics);
  if (!evaluator) return report(diagnostics) | 1;
  const auto* nodes = package->container().package()->composition()->nodes();
  const std::int64_t a = first.value_or(0), b = last.value_or(evaluator->duration() + 1);
  if (a < b) {  // both ends, before a frame is printed
    for (const std::int64_t f : {a, b - 1}) {
      if (evaluator->grid().frame_in_range(f)) continue;
      std::fprintf(stderr, "pld-ir: frame %lld is out of range\n", static_cast<long long>(f));
      return 1;
    }
  }
  for (std::int64_t f = a; f < b; ++f) {
    const ev::EvaluatedScene scene = evaluator->evaluate(evaluator->grid().frame_start(f));
    std::string line = "{\"frame\":" + std::to_string(f) + ",\"nodes\":{";
    for (std::size_t i = 0; i < scene.nodes.size(); ++i) {
      const ev::EvaluatedNode& n = scene.nodes[i];  // parallel to the package's nodes
      line += std::string(i ? "," : "") + "\"" + std::to_string(nodes->Get(flatbuffers::uoffset_t(i))->id()) +
              "\":{\"world\":" + hex_floats(n.world, 16) +
              ",\"visible\":" + (n.visible ? "true" : "false") + ",\"opacity\":" + hex_float(n.opacity);
      if (const std::int64_t at = evaluator->time_of(std::uint32_t(i), scene); at != scene.time)
        line += ",\"time\":" + std::to_string(at);  // its own, in Flicks
      line += ",\"properties\":{";
      bool any = false;
      for (const ev::PropertyInfo& p : ev::properties()) {
        if (p.name.empty()) continue;
        if (p.components == 0) continue;
        line += std::string(any ? "," : "") + "\"" + std::string(p.name) + "\":" + hex_floats(n[p.id], p.components);
        any = true;
      }
      line += "},\"geometry\":{\"kind\":";
      using Kind = ev::NodeGeometry::Kind;
      switch (n.geometry.kind) {
        case Kind::None: line += "\"None\""; break;
        case Kind::PathResource: line += "\"PathResource\",\"resource\":\"" + n.geometry.resource.hex() + "\""; break;
        case Kind::Mesh: line += "\"Mesh\",\"resource\":\"" + n.geometry.resource.hex() + "\""; break;
        case Kind::Kernel: line += "\"Kernel\",\"resource\":\"" + n.geometry.resource.hex() + "\""; break;
        case Kind::Shape:
          line += "\"Shape\",\"resource\":\"" + n.geometry.resource.hex() + "\",\"along\":" + hex_floats(&n.geometry.along, 1);
          if (n.geometry.bent) {
            const std::vector<double> bent(n.geometry.bent->begin(), n.geometry.bent->end());
            line += ",\"bent\":" + hex_floats(bent, bent.size());
          }
          break;
        case Kind::Trail:  // a range of its polyline (trail.h): segments first..last, last 0 for none
          line += "\"Trail\",\"resource\":\"" + n.geometry.resource.hex() + "\",\"first\":" +
                  std::to_string(n.geometry.first) + ",\"last\":" + std::to_string(n.geometry.last);
          if (n.geometry.head) line += ",\"head\":" + hex_floats(n.geometry.head_point, 2);
          break;
        case Kind::Path: {
          line += "\"Path\",\"verbs\":[";
          const ev::EvaluatedPath empty;
          const ev::EvaluatedPath& path = n.geometry.path ? *n.geometry.path : empty;
          for (std::size_t k = 0; k < path.verbs.size(); ++k) {
            const char* name = palladion::schema::EnumNamePathVerb(palladion::schema::PathVerb(path.verbs[k]));
            line += std::string(k ? "," : "") + "\"" + name + "\"";
          }
          line += "],\"points\":" + hex_floats(path.points, path.points.size()) +
                  ",\"complete\":" + (path.complete ? "true" : "false");
          if (const auto* p2 = nodes->Get(flatbuffers::uoffset_t(i))->kind_as_Path2D();
              p2 && p2->source_type() == palladion::schema::PathSource::LatticeLines)
            line += ",\"lattice\":true";  // the read path; the snapshot draws the lines for the view
          break;
        }
      }
      line += "}}";
    }
    std::printf("%s}}\n", line.c_str());
  }
  if (std::fflush(stdout) != 0 || std::ferror(stdout)) {
    std::fprintf(stderr, "pld-ir: the output could not be written\n");
    return 1;
  }
  return report(diagnostics);
}

// The light that a built package's surfaces send on, measured again, and how long that takes. What wears a shader is its one colour here: only a
// build has the code that is asked (cpp/daemon/jobs/src/shader_answers.cpp).
int light(const char* path, unsigned threads) {
  ir::Diagnostics said;
  const auto bytes = read(path);
  const auto package = bytes ? ir::parse_container(*bytes, ir::Verify::Full, said) : std::nullopt;
  ev::SentLightOptions::Times t;
  ev::SentLightOptions options{.threads = threads, .times = &t};
  const auto given = [](const char* name, std::uint32_t& to) { if (const char* v = std::getenv(name)) to = std::uint32_t(std::atoi(v)); };
  given("STILL", options.still), given("MOVING", options.moving), given("RAYS", options.rays), given("CHECK", options.check), given("PLACES", options.most_places), given("MOMENTS", options.most_moments);
  const auto began = std::chrono::steady_clock::now();
  const auto sent = package ? ev::bake_sent_light(*package, said, options) : std::nullopt;
  const double all = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count();
  if (!sent) {
    for (const auto& i : said.items()) std::fprintf(stderr, "%s\n", i.message.c_str());
    return 1;
  }
  std::printf("%s", ev::wants_sent_light(*package->package()) ? "" : "(its build doesn't measure it) ");
  std::printf("%.0f ms: gathered %.0f, traced %.0f, fitted %.0f; %u triangles, %u points, %zu places, %zu moments of %zu lights\n", all,
              t.gathered * 1e3, t.traced * 1e3, t.fitted * 1e3, t.triangles, t.points, sent->places.size(), sent->frames.size(), sent->lights.size());
  const std::span numbers(reinterpret_cast<const std::uint8_t*>(sent->numbers.data()), sent->numbers.size() * sizeof(sent->numbers[0]));
  std::string error;
  const auto held = ev::held_sent_light(*package, error);
  const bool same = held && held->places == sent->places && held->reaches == sent->reaches && held->near == sent->near && held->lights == sent->lights && held->frames == sent->frames &&
                    held->numbers == sent->numbers && held->rests == sent->rests;
  std::printf(" its numbers' hash %s; the package holds %s\n", ir::blake3(numbers).hex().substr(0, 16).c_str(), !held ? "none" : same ? "the same" : "another");
  std::printf(" near %.3g of %.3g:", sent->near, t.middle);
  for (const double l : t.nears) std::printf(" %.1f", l);
  std::printf("; places");
  for (const double l : t.lacked) std::printf(" %.1f", l);
  std::printf(" codes;");
  for (const double l : t.against) std::printf(" %.1f", l);
  std::printf(" at frames");
  for (const auto f : sent->frames) std::printf(" %lld", (long long)f);
  std::printf("\n");
  for (std::size_t m = 0; m < sent->frames.size(); ++m)
    for (std::size_t l = 0; l < sent->lights.size(); ++l) {
      std::array<double, 3> mean{};
      for (std::size_t k = 0; k < sent->places.size(); ++k)
        for (std::size_t c = 0; c < 3; ++c) mean[c] += double(sent->at(m, l, k)[c][0]) / double(sent->places.size());
      if (mean[0] != 0 || mean[1] != 0 || mean[2] != 0)
        std::printf("  frame %lld, light %d of node %u: %.4g %.4g %.4g\n", (long long)sent->frames[m], int(sent->lights[l].of), sent->lights[l].node, mean[0], mean[1], mean[2]);
    }
  return 0;
}

int field(const char* path) {
  auto bytes = read(path);
  if (!bytes) return 1;
  ir::Diagnostics diagnostics;
  const auto c = ir::parse_container(*bytes, ir::Verify::Full, diagnostics);
  if (!c) return report(diagnostics) | 1;
  const auto& nodes = *c->package()->composition()->nodes();
  const ev::PackageResources resources{[&c](std::uint32_t i) { return c->resource(i); }, std::uint32_t(c->resources.size())};
  std::map<std::uint32_t, ev::GridField> fields;
  std::string line;
  while (std::getline(std::cin, line)) {
    std::stringstream ss(line);
    std::uint32_t node = 0, column = 0;
    std::string item;
    std::vector<double> at;  // the seconds, then the place
    ss >> node >> column;
    while (ss >> item) at.push_back(std::strtod(item.c_str(), nullptr));
    const auto* f = node < nodes.size() ? nodes.Get(node)->kind_as_SampledField() : nullptr;
    if (!f || column >= f->columns()->size() || at.size() != f->axes()->size() + 1) {
      std::fprintf(stderr, "pld-ir: no column of a field is read by: %s\n", line.c_str());
      return 1;
    }
    const ev::GridField& grid = fields.try_emplace(node, *f, resources).first->second;
    std::vector<double> out(f->columns()->Get(column)->width());
    grid.value(column, std::span(at).subspan(1), grid.rows().after(at[0]), out);
    std::string text;
    char buf[40];
    for (const double v : out) {
      std::snprintf(buf, sizeof buf, "%s%a", text.empty() ? "" : " ", v);
      text += buf;
    }
    std::printf("%s\n", text.c_str());
  }
  return report(diagnostics);
}

}  // namespace

int main(int argc, char** argv) {
  if (argc < 2) return usage();
  const std::string_view cmd = argv[1];
  ir::Diagnostics diagnostics;

  if (cmd == "codes" && argc == 2) {
    for (const ir::DiagnosticCode& c : ir::diagnostic_codes())
      std::printf("%.*s\t%.*s\n", int(c.code.size()), c.code.data(), int(c.source.size()), c.source.data());
    return 0;
  }
  if (cmd == "ops" && argc == 2) return ops();
  if (cmd == "properties" && argc == 2) {
    // The property table evaluation uses: one JSON line per PropertyId, the unset
    // value's components exactly (%.17g round-trips a double), and whether it is discrete.
    for (const ev::PropertyInfo& p : ev::properties()) {
      if (p.name.empty()) continue;  // nobody's yet
      std::string unset;
      for (std::uint32_t k = 0; k < p.components; ++k) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%s%.17g", k ? "," : "", p.unset[k]);
        unset += buf;
      }
      std::printf("{\"id\":%d,\"name\":\"%.*s\",\"components\":%u,\"unset\":[%s],\"discrete\":%s}\n",
                  int(p.id), int(p.name.size()), p.name.data(), p.components, unset.c_str(),
                  p.discrete ? "true" : "false");
    }
    return 0;
  }
  if (cmd == "eval" && argc >= 3) {
    std::vector<std::pair<std::uint32_t, std::string>> resources;
    for (int k = 3; k < argc; ++k) {
      const std::string_view a = argv[k];
      const std::size_t eq = k + 1 < argc ? std::string_view(argv[k + 1]).find('=') : std::string_view::npos;
      if (a != "--resource" || eq == std::string_view::npos) return usage();
      const std::string_view spec = argv[++k];
      const auto index = integer<std::uint32_t>(std::string(spec.substr(0, eq)).c_str());
      if (!index) return usage();
      resources.emplace_back(*index, std::string(spec.substr(eq + 1)));
    }
    return eval(argv[2], resources);
  }
  if ((cmd == "keys" || cmd == "snapshot") && argc >= 3) return frames(cmd, argc, argv);
  if (cmd == "evaluate" && argc >= 3) return evaluate(argc, argv);
  if (cmd == "field" && argc == 3) return field(argv[2]);
  if (cmd == "solve" && argc == 3) return solve(argv[2]);
  if (cmd == "build" && (argc == 5 || (argc == 7 && std::string_view(argv[5]) == "--steps-record")) &&
      std::string_view(argv[3]) == "-o") {
    auto wire = read(argv[2]);
    if (!wire) return 1;
    // External StepClips are the builder's: rebuilt from its recorded session (step_record.h),
    // and refused by name with none (bake_steps).
    std::optional<ir::tools::ReplayCallout> replay;
    ev::ExternalOutcome outcome;
    ir::BuildOptions options;
    if (argc == 7) {
      auto record = read(argv[6]);
      if (!record) return 1;
      std::string error;
      auto rec = ir::tools::decode_record(*record, error);
      if (!rec) {
        std::fprintf(stderr, "pld-ir: %s: %s\n", argv[6], error.c_str());
        return 1;
      }
      // The record's indices are its package's own: replayed on another, a builder's writes would
      // land on whichever tracks hold those numbers there.
      if (rec->wire != ir::blake3(*wire)) {
        diagnostics.add(ir::code("STEP_REPLY_INVALID"),
                        "the step record is of another package: it was recorded on wire " + rec->wire.hex() +
                            ", this wire is " + ir::blake3(*wire).hex() + " (record a new session)");
        return report(diagnostics) | 1;
      }
      replay.emplace(std::move(rec->calls));
      options.step_callout = &*replay;
      options.step_outcome = &outcome;
    }
    auto built = ir::build_package(*wire, diagnostics, options);
    if (!built && outcome.kind == ev::ExternalOutcome::Kind::Rebuild)
      diagnostics.add(ir::code("STEP_REPLY_INVALID"),
                      "the recorded builder session ends in a rebuild: it records no whole build of this scene");
    if (built && replay && replay->unused()) {
      diagnostics.add(ir::code("STEP_REPLY_INVALID"),
                      "the recorded builder session diverges from this build: " + std::to_string(replay->unused()) +
                          " recorded calls past the build's last (record a new session)");
      built.reset();
    }
    if (!built) return report(diagnostics) | 1;
    std::string error;
    if (!ir::write_file_atomic(argv[4], built->file, error)) {
      std::fprintf(stderr, "pld-ir: %s\n", error.c_str());
      return 1;
    }
    std::printf("{\"ir_hash\":\"%s\",\"package_hash\":\"%s\"}\n", built->ir_hash.hex().c_str(),
                built->package_hash.hex().c_str());
    return report(diagnostics);
  }
  if (cmd == "light" && (argc == 3 || argc == 4)) return light(argv[2], argc == 4 ? unsigned(std::atoi(argv[3])) : 0);
  if ((cmd == "verify" || cmd == "hash" || cmd == "dump") && argc == 3) {
    auto bytes = read(argv[2]);
    if (!bytes) return 1;
    auto c = ir::parse_container(*bytes, cmd == "verify" ? ir::Verify::Full : ir::Verify::Structure, diagnostics);
    if (!c) return report(diagnostics) | 1;
    if (cmd == "verify" && !c->built()) {
      std::fputs("pld-ir: not a built package (the wire form)\n", stderr);
      return 1;
    }
    const auto& pkg = *c->package();
    if (cmd == "dump") {
      std::printf("%s\n", ir::dump_json(ir::object_of<palladion::schema::ScenePackage>(),
                                        reinterpret_cast<const flatbuffers::Table&>(pkg))
                              .c_str());
    } else {
      const ir::Hash h = ir::canonical_hash(pkg);
      if (c->built())
        std::printf("{\"ir_hash\":\"%s\",\"package_hash\":\"%s\"}\n", h.hex().c_str(), c->package_hash.hex().c_str());
      else
        std::printf("{\"ir_hash\":\"%s\"}\n", h.hex().c_str());
    }
    return report(diagnostics);
  }
  return usage();
}
