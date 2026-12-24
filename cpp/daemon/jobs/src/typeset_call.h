// The build's one door into the typesetting library (Y6), shared by the typeset and layout
// stages so that every call is counted (typeset_calls(), FD3's closure).
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "palladion/ir/build.h"

#include "palladion/ir/diagnostics.h"
#include "hang_report.h"
#include "palladion_typeset.h"

namespace palladion::daemon::jobs::detail {

/// What request `i` of a call is, for a message: "Equation (scene.py:12)".
using RequestName = std::function<std::string(std::size_t i)>;

/// pld_typeset, counted. Typst has no time budget and cannot be stopped, so inside a HangReport a call
/// that runs past its bound is reported, naming what it is setting, while it still runs; should it
/// return after that, typeset throws, since the job has been answered for.
/// The bound is 60 s for each 64 requests or part of them, or $PALLADION_TYPESET_LIMIT seconds a call,
/// from when the library first sets one of them.
std::int32_t typeset(const PldTsRequest* requests, std::size_t count, PldTsResults** out,
                     const RequestName& name = {});

/// For tests: what stands in for the library's two entry points here; null restores each.
using TypesetCall = std::int32_t (*)(const PldTsRequest*, std::size_t, PldTsResults**);
using TypesetRunning = std::size_t (*)(const PldTsRequest*, std::uint32_t*, std::size_t);
void set_typeset_call(TypesetCall call, TypesetRunning running = nullptr);

/// Owns one call's result arena.
struct Arena {
  PldTsResults* r = nullptr;
  Arena() = default;
  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;
  ~Arena() { pld_typeset_free(r); }
};

/// What the typeset stage asks of the library for one Text or Equation node, and the node's font
/// size. `request` points into `source`, `font`, `environment` and `markers`, which this object
/// owns; a copy points into its own (copying re-points, so a moved or copied ask stays valid).
struct TypesetAsk {
  std::string source, font;
  std::string environment;             // a Tex paragraph's (PLD_TS_TEX)
  std::vector<std::uint32_t> markers;  // a Tex paragraph's (PLD_TS_TEX)
  PldTsRequest request{};  // kind, flags, source, font, weight, and a paragraph's environment and
                           // markers, as the stage sets them; wrap_width 0
  double size = 1;         // frame units per em (TextStyle.font_size)

  TypesetAsk() = default;
  TypesetAsk(const TypesetAsk& o);
  TypesetAsk& operator=(const TypesetAsk& o);
  void point();  // re-points `request` at this object's strings
};

/// The typeset stage's request for `node`, composed as the stage composes it. Nothing for a node
/// the stage sends no request for (not a Text or an Equation, the external-TeX engine, an
/// Equation whose mode fields the stage refuses, a font size that is not a positive finite
/// number). Reads only the node: no library call, no
/// diagnostic.
std::optional<TypesetAsk> typeset_ask(const schema::ScenePackage& package, std::uint32_t node);

/// One text's set content, to be written as the typeset stage writes a result: `node`'s, from
/// `content`, which `arena` holds; `units` is frame units per unit of `content` (the font size
/// for a content set alone).
struct TypesetRewrite {
  std::uint32_t node = 0;
  const PldTsResults* arena = nullptr;
  const PldTsContent* content = nullptr;
  double units = 1;
};

/// Replaces each rewrite's node's one TypesetResult in `build` by what the typeset stage writes
/// had the library returned that content for it: the same members, resources and units, items as
/// the stage writes them (when the node declares Glyph children). Reads the package once and
/// makes one mutable pass, whatever the count. False, with a diagnostic naming the node, where
/// the stage would refuse, where the node is not a text the stage set, or where a node comes
/// twice; then no result changes (a result built before the refusal may leave its resources in
/// the build, unreferenced). Touches no other node's result and makes no library call, so
/// typeset_calls() does not count it. The replaced results' resources stay in the build
/// unreferenced; what finish() does with an unreferenced resource is its own rule
/// (palladion/ir/build.h). A package with no re-set text bakes the bytes it always did.
bool rewrite_typeset_results(ir::PackageBuild& build, std::span<const TypesetRewrite> rewrites,
                             ir::Diagnostics& diagnostics);

/// rewrite_typeset_results for one text.
inline bool rewrite_typeset_result(ir::PackageBuild& build, std::uint32_t node, const PldTsResults& arena,
                                   const PldTsContent& content, double units, ir::Diagnostics& diagnostics) {
  const TypesetRewrite one{node, &arena, &content, units};
  return rewrite_typeset_results(build, std::span<const TypesetRewrite>(&one, 1), diagnostics);
}

/// The registered code for a library status, and the status's name.
const ir::DiagnosticCode& code_of(std::int32_t status);
const char* status_name(std::int32_t status);

}  // namespace palladion::daemon::jobs::detail
