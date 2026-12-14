// Tier 1's mesh cache (internal.h): MeshData resources verified, uploaded once and kept within a budget.
#include <flatbuffers/flatbuffers.h>

#include <cmath>
#include <stdexcept>

#include "internal.h"

namespace palladion::render::tier1::detail {

namespace S = palladion::schema;
using namespace palladion::rhi;

namespace {

Buffer* upload_buffer(Device& dev, uint64_t size, uint32_t usage, const char* label) {
  Buffer* b = dev.createBuffer({std::max<uint64_t>(size, 16), usage, label});
  if (!b) throw std::runtime_error(std::string("Tier1Pass: buffer ") + label);
  return b;
}

}  // namespace

Mesh::~Mesh() {
  if (vertices) dev.destroy(vertices);
  if (indices) dev.destroy(indices);
}

std::shared_ptr<const Mesh> MeshCache::get(const ir::Hash& h, const ResourceFn& resources, uint32_t draw) {
  auto it = meshes_.find(h);
  if (it != meshes_.end()) {
    it->second->last_used = frame_;
    return it->second;
  }
  const std::span<const uint8_t> bytes = resources ? resources(h) : std::span<const uint8_t>();
  const std::string where = "tier1.draws[" + std::to_string(draw) + "]: mesh " + h.hex();
  if (bytes.empty()) refuse(ir::code("TIER1_RESOURCE_INVALID"), where + " is not among the frame's resources");
  flatbuffers::Verifier v(bytes.data(), bytes.size());
  if (!v.VerifyBuffer<S::MeshData>(nullptr)) refuse(ir::code("TIER1_RESOURCE_INVALID"), where + " is not a MeshData");
  const S::MeshData* md = flatbuffers::GetRoot<S::MeshData>(bytes.data());
  const size_t np = md->positions() ? md->positions()->size() : 0;
  const size_t nn = md->normals() ? md->normals()->size() : 0;
  const size_t ni = md->indices() ? md->indices()->size() : 0;
  if (np == 0 || np % 3 || ni == 0 || ni % 3 || (nn != 0 && nn != np))
    refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": positions, normals or indices are not whole vertices and triangles");
  const size_t nv = np / 3;
  for (size_t i = 0; i < np; ++i)
    if (!std::isfinite(md->positions()->Get(flatbuffers::uoffset_t(i))))
      refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": a position is not finite");
  for (size_t i = 0; i < ni; ++i)
    if (md->indices()->Get(flatbuffers::uoffset_t(i)) >= nv)
      refuse(ir::code("TIER1_RESOURCE_INVALID"), where + ": an index is past the last vertex");
  std::vector<float> vb;
  std::vector<uint32_t> ib;
  auto pos = [&](size_t i, int c) { return md->positions()->Get(flatbuffers::uoffset_t(3 * i + size_t(c))); };
  if (nn != 0) {
    vb.resize(nv * 6);
    for (size_t i = 0; i < nv; ++i)
      for (int c = 0; c < 3; ++c) {
        vb[i * 6 + size_t(c)] = float(pos(i, c));
        vb[i * 6 + 3 + size_t(c)] = float(md->normals()->Get(flatbuffers::uoffset_t(3 * i + size_t(c))));
      }
    ib.assign(md->indices()->begin(), md->indices()->end());
  } else {  // no normals: each triangle flat, with its face normal (counter-clockwise is the front)
    vb.resize(ni * 6);
    ib.resize(ni);
    for (size_t t = 0; t < ni / 3; ++t) {
      double p[3][3];
      for (int k = 0; k < 3; ++k)
        for (int c = 0; c < 3; ++c) p[k][c] = pos(md->indices()->Get(flatbuffers::uoffset_t(3 * t + size_t(k))), c);
      const double e1[3] = {p[1][0] - p[0][0], p[1][1] - p[0][1], p[1][2] - p[0][2]};
      const double e2[3] = {p[2][0] - p[0][0], p[2][1] - p[0][1], p[2][2] - p[0][2]};
      double n[3] = {e1[1] * e2[2] - e1[2] * e2[1], e1[2] * e2[0] - e1[0] * e2[2], e1[0] * e2[1] - e1[1] * e2[0]};
      const double len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
      for (double& c : n) c = len > 0 ? c / len : 0;
      for (int k = 0; k < 3; ++k) {
        const size_t o = (3 * t + size_t(k)) * 6;
        for (int c = 0; c < 3; ++c) {
          vb[o + size_t(c)] = float(p[k][c]);
          vb[o + 3 + size_t(c)] = float(n[c]);
        }
        ib[3 * t + size_t(k)] = uint32_t(3 * t + size_t(k));
      }
    }
  }
  auto m = std::make_shared<Mesh>(dev_);
  // Only cold uploads. Split the local AABB into 4^3 bins; tight bounds per occupied bin.
  // The final screen rectangle contains the projected union's convex hull, not just each bin.
  auto empty=[] {return Mesh::Box{{INFINITY,INFINITY,INFINITY},{-INFINITY,-INFINITY,-INFINITY}};};
  auto include=[](Mesh::Box& box,const float* v){
    for(int i=0;i<3;i++){
      box.lo[i]=std::min(box.lo[i],v[i]);
      box.hi[i]=std::max(box.hi[i],v[i]);
    }
  };
  auto box=empty();
  for(size_t i=0;i<vb.size();i+=6)include(box,&vb[i]);
  std::array<Mesh::Box,64> cells;
  cells.fill(empty());
  for(size_t i=0;i<vb.size();i+=6){
    unsigned cell=0;
    for(int j=0;j<3;j++){
      double width=double(box.hi[j])-box.lo[j];
      cell=cell*4+(width>0 ? std::min(3u,unsigned(4*(double(vb[i+j])-box.lo[j])/width)) : 0u);
    }
    include(cells[cell],&vb[i]);
  }
  for(auto b:cells)if(b.lo[0]<=b.hi[0])m->boxes.push_back(b);
  m->vertices = upload_buffer(dev_, vb.size() * 4, kBufVertex | kBufCopyDst, "tier1.mesh.vertices");
  m->indices = upload_buffer(dev_, ib.size() * 4, kBufIndex | kBufCopyDst, "tier1.mesh.indices");
  dev_.writeBuffer(m->vertices, 0, vb.data(), vb.size() * 4);
  dev_.writeBuffer(m->indices, 0, ib.data(), ib.size() * 4);
  m->index_count = uint32_t(ib.size());
  m->bytes = (vb.size() + ib.size()) * 4;
  m->last_used = frame_;
  bytes_ += m->bytes;
  return meshes_.emplace(h, std::move(m)).first->second;
}

void MeshCache::evict() {
  if (bytes_ <= budget_) return;
  for (auto it = meshes_.begin(); it != meshes_.end() && bytes_ > budget_;) {
    if (it->second.use_count() == 1 && it->second->last_used + slots_ < frame_) {
      bytes_ -= it->second->bytes;
      it = meshes_.erase(it);
    } else {
      ++it;
    }
  }
}

}  // namespace palladion::render::tier1::detail
