// The build's one door into the typesetting library (Y6), shared by the typeset and layout
// stages so that every call is counted (typeset_calls(), FD3's closure).
#pragma once
#include <cstdint>
#include <optional>
#include <string>

#include "palladion/ir/build.h"

#include "palladion/ir/diagnostics.h"
#include "palladion_typeset.h"

namespace palladion::daemon::jobs::detail {

/// pld_typeset, counted.
std::int32_t typeset(const PldTsRequest* requests, std::size_t count, PldTsResults** out);

/// Owns one call's result arena.
struct Arena {
  PldTsResults* r = nullptr;
  Arena() = default;
  Arena(const Arena&) = delete;
  Arena& operator=(const Arena&) = delete;
  ~Arena() { pld_typeset_free(r); }
};

/// What the typeset stage asks of the library for one Text or Equation node, and the node's font
/// size. `request` points into `source` and `font`, which this object owns; a copy points into
/// its own (copying re-points, so a moved or copied ask stays valid).
struct TypesetAsk {
  std::string source, font;
  PldTsRequest request{};  // kind, flags, source, font, weight as the stage sets them; wrap_width 0
  double size = 1;         // frame units per em (TextStyle.font_size)

  TypesetAsk() = default;
  TypesetAsk(const TypesetAsk& o);
  TypesetAsk& operator=(const TypesetAsk& o);
  void point();  // re-points `request` at this object's strings
};

/// The typeset stage's request for `node`, composed as the stage composes it. Nothing for a node
/// the stage sends no request for (not a Text or an Equation, the external-TeX engine, a font
/// size that is not a positive finite number). Reads only the node: no library call, no
/// diagnostic.
std::optional<TypesetAsk> typeset_ask(const schema::ScenePackage& package, std::uint32_t node);

/// Replaces `node`'s one TypesetResult in `build` by what the typeset stage writes had the library
/// returned `content` for it: the same members, resources and units, items as the stage writes
/// them (when the node declares Glyph children). `arena` is the arena `content` came from;
/// `units` is frame units per unit of `content` (the font size for a content set alone). False,
/// with a diagnostic naming the node, where the stage would refuse, or where the node is not a
/// text the stage set. Touches no other node's result and makes no library call. The replaced
/// result's resources stay in the build unreferenced; what finish() does with an unreferenced
/// resource is its own rule (palladion/ir/build.h). A package with no re-set text bakes the bytes
/// it always did.
bool rewrite_typeset_result(ir::PackageBuild& build, std::uint32_t node, const PldTsResults& arena,
                            const PldTsContent& content, double units, ir::Diagnostics& diagnostics);

/// The registered code for a library status, and the status's name.
const ir::DiagnosticCode& code_of(std::int32_t status);
const char* status_name(std::int32_t status);

}  // namespace palladion::daemon::jobs::detail
