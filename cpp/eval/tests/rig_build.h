// A sheet that a rig bends (package.fbs Rig, SkinnedMesh), built by hand: a joint that stays at the origin and one that turns there about
// x by the input "bend", which also carries the sheet's last point upward first.
#pragma once
#include <memory>
#include <utility>
#include <vector>

#include "palladion/eval/rig.h"
#include "palladion/eval/skin.h"
#include "shape_build.h"

namespace palladion::eval::test {

inline constexpr std::uint32_t kBend = 12;  // its place in the row

inline S::RigProgramT bend_program() {
  S::RigProgramT p;
  p.numbers = {1, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0, 0};  // a joint that stays, and the input at rest
  p.inputs = {"bend"};
  const auto step = [&](RigOp op, std::uint32_t count, std::vector<std::uint32_t> args) {
    p.steps.push_back(S::RigStep(std::uint16_t(op), 0, count));
    p.args.insert(p.args.end(), args.begin(), args.end());
  };
  step(RigOp::About, 9, {kBend});                                              // 13
  step(RigOp::Pack, 12, {13, 14, 15, 16, 17, 18, 19, 20, 21, 9, 10, 11});     // 22
  step(RigOp::ToQuat, 4, {13});                                                // 34
  p.outputs = {34, 35, 36, 37, 0};
  auto part = std::make_unique<S::RigPartT>();
  part->joints = {0, 22}, part->numbers = {kBend};
  p.parts.push_back(std::move(part));
  return p;
}
inline S::SkinDataT bend_skin() {
  S::SkinDataT s;
  s.rest = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 0};
  s.boxes = {0, 0, 0, 1, 0, 0, 0, 1, 0, 1, 1, 2};  // its key is told 2 at most
  auto keys = std::make_unique<S::SkinStageT>();
  keys->keys = std::make_unique<S::SkinKeysT>();
  keys->keys->begins = {0, 1}, keys->keys->points = {3}, keys->keys->moves = {0, 0, 1};
  auto joints = std::make_unique<S::SkinStageT>();
  joints->joints = std::make_unique<S::SkinJointsT>();
  joints->joints->begins = {0, 1, 2, 3, 4};
  for (const std::uint32_t j : {0u, 0u, 1u, 1u}) joints->joints->pulls.push_back(S::SkinPull(j, 1));
  s.stages.push_back(std::move(keys)), s.stages.push_back(std::move(joints));
  return s;
}
inline S::SkinStageT& divided(S::SkinDataT& s, std::uint32_t levels = 1) {
  auto d = std::make_unique<S::SkinStageT>();
  d->divide = std::make_unique<S::SkinDivideT>();
  d->divide->levels = levels, d->divide->sizes = {4}, d->divide->corners = {0, 1, 3, 2};
  s.stages.push_back(std::move(d));
  return *s.stages.back();
}
template <class Table, class T>
std::vector<std::uint8_t> packed(const T& t) {
  flatbuffers::FlatBufferBuilder fbb;
  return finish(fbb, Table::Pack(fbb, &t));
}

struct BentSheet : Package {
  std::uint32_t rig, mesh;
  explicit BentSheet(const S::RigProgramT& program = bend_program(), const S::SkinDataT& skin = bend_skin(), bool own_mesh = true) {
    camera();
    light();
    S::RigT r;
    r.program = std::make_unique<S::ResourceRef>(ref(packed<S::RigProgram>(program)));
    r.inputs = {0};
    r.values = std::make_unique<S::ExprRefT>();
    r.values->outputs = {(0.5 * b.time()).id};
    for (const auto& [name, count, waits] : {std::tuple{"elbow", 4u, std::vector<std::uint32_t>{0}}, std::tuple{"still", 1u, std::vector<std::uint32_t>{}}}) {
      auto reading = std::make_unique<S::RigReadingT>();
      reading->name = name, reading->count = count, reading->waits = waits;
      r.readings.push_back(std::move(reading));
    }
    S::NodeKindUnion k;
    k.Set(std::move(r));
    rig = add(std::move(k), 0, "Rig");
    S::SkinnedMeshT m;
    if (own_mesh) m.mesh = std::make_unique<S::ResourceRef>(ref(shape_mesh()));
    m.skin = std::make_unique<S::ResourceRef>(ref(packed<S::SkinData>(skin)));
    m.rig = rig;
    S::SurfaceT s;
    s.source.Set(std::move(m));
    S::NodeKindUnion q;
    q.Set(std::move(s));
    mesh = add(std::move(q), 0, "Mesh");
    t().root = frames(240);  // four seconds
  }
  S::RigT& its() { return *pkg->composition->nodes[rig]->kind.AsRig(); }
  S::SurfaceT& surface() { return *pkg->composition->nodes[mesh]->kind.AsSurface(); }
  S::SkinnedMeshT& bent() { return *surface().source.AsSkinnedMesh(); }
  E number(std::uint32_t k) {
    auto r = std::make_unique<S::ReadT>();
    r->node = rig, r->channel = S::ReadChannel::RigNumber, r->component = k;
    pkg->composition->reads.push_back(std::move(r));
    return b.read(std::uint32_t(pkg->composition->reads.size() - 1));
  }
};

}  // namespace palladion::eval::test
