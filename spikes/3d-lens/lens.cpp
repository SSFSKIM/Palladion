// pld-lens: what a lens does to a frame's solids, exactly and in the forms that an engine could afford.
//
//   pld-lens WORLD WIDTH HEIGHT OUT COMMAND...
//
//   exact:NAME,RAYS[,WHAT[,FIRST]]   the exact picture, RAYS a pixel, on top of FIRST in the file; WHAT 1 the lens alone (the middle of the shutter), 2 the shutter alone, 3 both
//   view:RAYS                the view from the lens's middle in the shutter's middle, made or read (OUT.view.*): light in two parts, and their discs
//   FORM:NAME,K=V...         a form from forms.slang (its kernels are listed in `forms` below)
// Pictures: OUT.NAME.f32, RGBA floats, scene light. Environment: WINDOW=W,H,X,Y (the whole picture's size, and where
// the drawn part begins in it), SLANGC, SHADERS.
#include "gpu.h"
#include <chrono>

struct Material { float base[3], metal, emit[3], rough; };
struct Lamp { float v[12]; };
struct Eye { float v[16]; };
struct Draw { U mesh, material, flags; };
struct Pose { float r[3][4]; };
struct Mesh { std::vector<float> v; std::vector<U> i; Buffer bv, bi; };
struct World {
  U head[16]; float sky[12];
  std::vector<Material> materials; std::vector<Lamp> lamps; std::vector<Eye> eyes; std::vector<Draw> draws; std::vector<Pose> poses; std::vector<Mesh> meshes;
  explicit World(const std::string& path) {
    std::ifstream in(path, std::ios::binary);
    const auto get = [&](void* p, std::size_t n) { if (n && !in.read(static_cast<char*>(p), std::streamsize(n))) fail("short file " + path); };
    get(head, 64), get(sky, 48);
    if (head[0] != 0x534E454C) fail("not a world");
    materials.resize(head[5]), lamps.resize(head[6]), eyes.resize(head[4]), draws.resize(head[7]), poses.resize(std::size_t(head[4]) * head[7]), meshes.resize(head[8]);
    get(materials.data(), materials.size() * 32), get(lamps.data(), lamps.size() * 48), get(eyes.data(), eyes.size() * 64), get(draws.data(), draws.size() * 12), get(poses.data(), poses.size() * 48);
    for (Mesh& m : meshes) { U n[2]; get(n, 8), m.v.resize(std::size_t(n[0]) * 6), m.i.resize(n[1]), get(m.v.data(), m.v.size() * 4), get(m.i.data(), m.i.size() * 4); }
  }
};
struct SceneData { Address materials, lamps, eyes, draws, poses, meshes; U size[2], steps, nlamps, ndraws, moments; float over[3], horizon[3], ground[3], exposure; std::int32_t from[2]; };
struct Push { Address scene = 0; U a[4]{}, b[4]{}, c[4]{}; float f[4]{}, g[4]{}; U size[2]{}, seed = 0, step = 0; Address box = 0; };
static_assert(sizeof(Push) == 112);

struct Study {
  Gpu g; World w; U W, H; std::string out;
  Buffer scene; std::vector<Buffer> keep; std::vector<Structure> bottoms, tops; U moments = 0;
  Image places, near, far, discs, mirror, shift, own, under, sum; Image pool[48]; Buffer lists, glints, goes, comes; std::map<std::string, Address> boxes; bool viewed = false;
  std::vector<std::pair<std::string, U>> marks;  // of a timed frame: what ended, and its query
  Study(const std::string& world, U W_, U H_, std::string out_) : w(world), W(W_), H(H_), out(std::move(out_)) {
    const VkFormat f32 = VK_FORMAT_R32G32B32A32_SFLOAT;
    places = g.image(W, H, f32), near = g.image(W, H, f32), far = g.image(W, H, f32), discs = g.image(W, H, f32), mirror = g.image(W, H, f32), shift = g.image(W, H, f32), own = g.image(W, H, f32), under = g.image(W, H, f32), sum = g.image(W, H, f32);
    build();
  }
  void build() {
    std::vector<std::array<Address, 2>> at;
    for (Mesh& m : w.meshes) {
      m.bv = g.upload(m.v), m.bi = g.upload(m.i), at.push_back({m.bv.a, m.bi.a});
      VkAccelerationStructureGeometryKHR q{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
      q.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR, q.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
      q.geometry.triangles = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR, nullptr, VK_FORMAT_R32G32B32_SFLOAT, {m.bv.a}, 24, U(m.v.size() / 6 - 1), VK_INDEX_TYPE_UINT32, {m.bi.a}, {0}};
      bottoms.push_back(g.structure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, q, U(m.i.size() / 3)));
    }
    const U steps = w.head[4], n = U(w.draws.size()); moments = (steps - 1) / 2;
    std::vector<bool> moves(n);
    for (U s = 0; s < steps; ++s) for (U d = 0; d < n; ++d) moves[d] = moves[d] || std::memcmp(&w.poses[s * n + d], &w.poses[d], 48) != 0;
    for (U k = 0; k <= moments / 8; ++k) {
      std::vector<VkAccelerationStructureInstanceKHR> all;
      const auto add = [&](U d, U step, U mask) { VkAccelerationStructureInstanceKHR i{}; std::memcpy(&i.transform, &w.poses[step * n + d], 48), i.instanceCustomIndex = d, i.mask = mask, i.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR, i.accelerationStructureReference = bottoms[w.draws[d].mesh].a, all.push_back(i); };
      for (U d = 0; d < n; ++d) if (k == 0) add(d, steps / 2, 0xff); else if (!moves[d]) add(d, 0, 0xff); else for (U b = 0; b < 8; ++b) add(d, 2 * ((k - 1) * 8 + b) + 1, 1u << b);
      keep.push_back(g.upload(all));
      VkAccelerationStructureGeometryKHR q{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR};
      q.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR, q.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, nullptr, VK_FALSE, {keep.back().a}};
      tops.push_back(g.structure(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, q, U(all.size()))), g.bind(k, tops.back());
    }
    const auto put = [&](const auto& v) { keep.push_back(g.upload(v)); return keep.back().a; };
    SceneData s{put(w.materials), put(w.lamps), put(w.eyes), put(w.draws), put(w.poses), put(at), {W, H}, steps, U(w.lamps.size()), n, moments, {}, {}, {}, w.sky[9], {0, 0}};
    if (const std::string v = env("WINDOW"); !v.empty()) std::sscanf(v.c_str(), "%u,%u,%d,%d", &s.size[0], &s.size[1], &s.from[0], &s.from[1]);
    std::memcpy(s.over, w.sky, 36);
    scene = g.upload(std::vector<SceneData>{s});
  }
  Push push() const { Push p; p.scene = scene.a, p.size[0] = W, p.size[1] = H; return p; }
  void run(VkCommandBuffer c, const std::string& file, const std::string& entry, const Push& p, U x, U y, const std::string& defines = "", bool wait = true) {
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, g.compute(file, entry, defines));
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipes, 0, 1, &g.set, 0, nullptr);
    vkCmdPushConstants(c, g.pipes, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p);
    if (y) vkCmdDispatch(c, x, y, 1); else vkCmdDispatchIndirect(c, lists.b, 16 * x);  // y 0: the groups that list x asks for
    if (wait) g.barrier(c);
  }
  U gx() const { return (W + 7) / 8; }
  U gy() const { return (H + 7) / 8; }
  void clear(const Image& i) { g.once([&](VkCommandBuffer c) { VkClearColorValue z{}; VkImageSubresourceRange r{VK_IMAGE_ASPECT_COLOR_BIT, 0, i.mips, 0, 1}; g.barrier(c), vkCmdClearColorImage(c, i.i, VK_IMAGE_LAYOUT_GENERAL, &z, 1, &r), g.barrier(c); }); }
  void save(const Image& i, const std::string& name) { const auto v = g.read(i, 4); std::ofstream o(out + "." + name + ".f32", std::ios::binary); o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4)); }
  bool load(const Image& i, const std::string& name) {
    std::ifstream in(out + "." + name + ".f32", std::ios::binary);
    std::vector<float> v(std::size_t(W) * H * 4);
    if (!in.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4))) return false;
    g.write(i, v);
    return true;
  }
  void exact(const std::string& name, U rays, U what, U first) {
    clear(sum);
    if (first) {
      std::ifstream in(out + "." + name + ".f32", std::ios::binary);
      std::vector<float> v(std::size_t(W) * H * 4);
      if (!in.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * 4))) fail("nothing to go on from");
      for (float& x : v) x *= float(first);
      g.write(sum, v);
    }
    rays += first;
    for (U k = first; k < rays; k += 4) { Push p = push(); p.a[0] = sum.slot, p.a[1] = 4, p.a[2] = k, p.a[3] = what; g.once([&](VkCommandBuffer c) { run(c, "exact.slang", "csExact", p, gx(), gy()); }); }
    auto v = g.read(sum, 4);
    for (std::size_t k = 0; k < v.size(); k += 4) for (int a = 0; a < 4; ++a) v[k + a] /= float(rays);
    std::ofstream o(out + "." + name + ".f32", std::ios::binary);
    o.write(reinterpret_cast<const char*>(v.data()), std::streamsize(v.size() * 4));
  }
  void view(U rays) {
    if (viewed) return;
    viewed = true;
    if (load(places, "view.places") && load(near, "view.near") && load(far, "view.far") && load(discs, "view.discs") && load(mirror, "view.mirror")) {
      if (!env("SHIFT").empty() || !load(shift, "view.shift") || !load(own, "view.own") || !load(under, "view.under")) turns();
      return;
    }
    Image raw[4];
    for (Image& i : raw) i = g.image(W, H, VK_FORMAT_R32G32B32A32_SFLOAT);
    Push p = push();
    p.a[0] = places.slot, p.b[0] = raw[0].slot, p.b[1] = raw[1].slot, p.b[2] = raw[2].slot, p.b[3] = raw[3].slot, p.c[3] = mirror.slot, p.c[0] = near.slot, p.c[1] = far.slot, p.c[2] = discs.slot;
    g.once([&](VkCommandBuffer c) { run(c, "exact.slang", "csStands", p, gx(), gy()); });
    for (U k = 0; k < rays; k += 4) { p.a[1] = 4, p.a[2] = k; g.once([&](VkCommandBuffer c) { run(c, "exact.slang", "csView", p, gx(), gy()); }); }
    g.once([&](VkCommandBuffer c) { run(c, "exact.slang", "csRest", p, gx(), gy()); });
    save(places, "view.places"), save(near, "view.near"), save(far, "view.far"), save(discs, "view.discs"), save(mirror, "view.mirror"), turns();
  }
  void turns() {  // the matrix of what each pixel mirrors, and whose surface it is
    Push q = push(); q.a[0] = shift.slot, q.a[1] = places.slot, q.a[2] = own.slot, q.a[3] = under.slot | U(env("CHAIN").empty() ? 4 : std::stoul(env("CHAIN"))) << 16; q.b[0] = env("LOBE").empty() ? 1 : U(std::stoul(env("LOBE"))); g.once([&](VkCommandBuffer c) { run(c, "exact.slang", "csShift", q, gx(), gy()); });
    save(shift, "view.shift"), save(own, "view.own"), save(under, "view.under");
  }
  // The frame `times` times over in one submission each; the median and the least of every part, in ms.
  template <class F> void timed(const std::string& name, U times, const F& frame) {
    std::vector<std::string> parts; std::vector<std::vector<double>> ms;
    for (U k = 0; k < times + 4; ++k) {
      U n = 0; parts.clear();
      g.once([&](VkCommandBuffer c) {
        vkCmdResetQueryPool(c, g.times, 0, 32), g.barrier(c), vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, g.times, n++);
        frame(c, [&](VkCommandBuffer d, const char* what) { vkCmdWriteTimestamp2(d, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, g.times, n++), parts.push_back(what); });
      });
      std::uint64_t t[32];
      VK(vkGetQueryPoolResults(g.device, g.times, 0, n, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
      if (k < 4) continue;                                                       // the clock comes up first
      ms.resize(n);
      for (U j = 1; j < n; ++j) ms[j - 1].push_back(double(t[j] - t[j - 1]) * g.period * 1e-6);
      ms[n - 1].push_back(double(t[n - 1] - t[0]) * g.period * 1e-6);
    }
    parts.push_back("all"); std::cout << "{\"timed\":\"" << name << "\"";
    for (std::size_t j = 0; j < ms.size(); ++j) { std::sort(ms[j].begin(), ms[j].end()); std::cout << ",\"" << parts[j] << "\":[" << ms[j][ms[j].size() / 2] << "," << ms[j][0] << "]"; }
    std::cout << "}" << std::endl;
  }
  Address box_of(U n, bool shut);
  void form(const std::string& kind, const std::string& name, std::map<std::string, std::string>& set);
};
#include "forms.h"

int main(int argc, char** argv) try {
  if (argc < 6) fail("usage: pld-lens WORLD WIDTH HEIGHT OUT COMMAND...");
  Study s(argv[1], U(std::stoul(argv[2])), U(std::stoul(argv[3])), argv[4]);
  for (int k = 5; k < argc; ++k) {
    const auto began = std::chrono::steady_clock::now();
    const std::string all = argv[k]; const auto colon = all.find(':'); const std::string kind = all.substr(0, colon);
    std::vector<std::string> v; std::stringstream in(colon == std::string::npos ? "" : all.substr(colon + 1));
    for (std::string x; std::getline(in, x, ',');) v.push_back(x);
    if (kind == "exact") s.exact(v.at(0), U(std::stoul(v.at(1))), v.size() > 2 ? U(std::stoul(v[2])) : 3, v.size() > 3 ? U(std::stoul(v[3])) : 0);
    else if (kind == "view") s.view(U(std::stoul(v.at(0))));
    else {
      std::map<std::string, std::string> set;
      for (std::size_t i = 1; i < v.size(); ++i) { const auto e = v[i].find('='); set[v[i].substr(0, e)] = e == std::string::npos ? "1" : v[i].substr(e + 1); }
      s.view(1024), s.form(kind, v.at(0), set);
    }
    std::cout << "{\"done\":\"" << all << "\",\"s\":" << std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count() << "}" << std::endl;
  }
  return 0;
} catch (const std::exception& e) {
  std::cerr << "pld-lens: " << e.what() << '\n';
  return 1;
}
