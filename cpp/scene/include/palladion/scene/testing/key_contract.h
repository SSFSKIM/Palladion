// The key's contract as a library of test cases (C12 N1, contract NX2; the plan's "What N3
// gets"): each case takes the frame key as a function from a frame description to a hash, so
// N1 runs them with sections_digest and N3 links the same library into its own test with its
// graph's Merkle hash. A consumer registers every case as a GoogleTest test of its own suite:
//
//   const bool registered = (scene::testing::register_key_contract("MyKey", my_key), true);
//
// before RUN_ALL_TESTS (a namespace-scope initializer under gtest_main does). The cases built
// from packages (the plan's M2: a hold, a shifted beat, the edits) join the same list.
#pragma once
#include <cstdint>
#include <functional>
#include <span>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "palladion/ir/schema.h"
#include "palladion/scene/description.h"

namespace palladion::scene::testing {

using KeyFn = std::function<ir::Hash(const FrameDescription&)>;

struct KeyCase {
  std::string name;
  /// Runs the case's GoogleTest assertions against `key`.
  std::function<void(const KeyFn& key)> run;
};

/// Every case of the contract, in a fixed order: those over hand-built snapshots, then those built
/// from packages (package_key_cases).
const std::vector<KeyCase>& key_contract_cases();

/// The cases built from packages with cpp/eval/tests/'s kit (the plan's M2): a hold, a shifted
/// beat, a frame inserted and deleted, a solve change, a colour, a position, a late animation on a
/// constant node, ranks renumbered without reordering, a constant plot made to read a tracker that
/// moves late; and one digest with nodes resident and with every step varying.
std::vector<KeyCase> package_key_cases();

/// Called, when set, by every case built from packages with its two built packages (base, edited)
/// before it judges them: N1's opening test runs the plan's D8 third count on each edit pair.
using EditPairFn = std::function<void(const std::string& what, std::span<const std::uint8_t> base,
                                      std::span<const std::uint8_t> edited)>;
void set_edit_pair_observer(EditPairFn fn);

/// Registers each case as the test `<suite>.<case name>`.
void register_key_contract(std::string_view suite, KeyFn key);

// ---- The walk over the snapshot's binary schema, shared with N1's bridge tests ---------------

/// A serialized FrameSnapshot of 2 shutter steps, valid (validate_snapshot), that holds every
/// field the binary schema reaches from FrameSnapshot and every member of every union, each
/// per-step vector at two entries that differ in more than one bit, built by hand with no
/// package and no evaluator. Without the fields of a frame that blends or has layers, which has no 3D:
/// those are the next ones'.
std::vector<std::uint8_t> rich_snapshot(bool usual_light = false);
/// A valid snapshot of one step without 3D: two draws, the second blending, and a group with a clip and a mask, over the
/// step's base.
std::vector<std::uint8_t> blended_snapshot();
/// The same over two layers in the world, the nearer smeared, and so without a base; a draw of the overlay is dimmed and
/// one of each layer brightened.
std::vector<std::uint8_t> world_snapshot();

/// One stored byte of a buffer: where it is, its path ("snapshot.tier1.draws[0].model[byte 3]")
/// and the field that holds it ("palladion.schema.Tier1Draw.model").
struct StoredByte {
  std::string path;
  std::size_t offset = 0;
  std::string field;
};

/// Every stored scalar, struct byte and vector element under a table, found through the binary
/// schema, and the fields that hold a value. A union's type field is not a byte here: its member
/// is the value's change.
void stored_bytes(const reflection::Object& type, const flatbuffers::Table& table, const std::uint8_t* base,
                  const std::string& path, std::vector<StoredByte>& out, std::set<std::string>& fields);

/// Every field of every table and struct type a FrameSnapshot can hold, by the binary schema.
std::set<std::string> reachable_fields();

/// Whether `field` is a lamp's kind, the steps of a light or a thing's place among the lamps' rows, or what a ball alone has: a number changed there may name what is not there, which
/// the bridge refuses.
bool names_a_light(const std::string& field);

/// Whether `field` ("palladion.schema.Draw2D.entity") carries `non_semantic`.
bool non_semantic(const std::string& field);

}  // namespace palladion::scene::testing
