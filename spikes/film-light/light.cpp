// pld-film-light: a stretch of frames (stage.md) lit by paths, on one GPU, outside the engine.
//
//   pld-film-light STAGE WIDTHxHEIGHT OUT COMMAND...
//
// See study.md for the commands. Environment: PALLADION_GPU_ADAPTER, SLANGC, SHADERS (this directory), TIMED (seconds of each timed
// row), CHOICES (1 sky, 2 fill, 4 what surfaces send back), BOUNCES.
#include <vulkan/vulkan.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

#include "gpu.h"

struct Shape { U first_vertex, vertices, first_index, triangles; };
struct Body { U node, material, flags, pad; };
struct SceneRec { Address vertices, indices, shapes, bodies, wears, poses, materials, lamps, cameras, skies, look; U nbodies, nlamps, moments, frames, width, height, bounces, choices; };
struct Push { Address s, p[8]; U slot, frame, moment, seed, n, x, y, z; };
static_assert(sizeof(Push) == 104);

template <class T>
std::vector<T> read(const std::string& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) fail("no file " + path);
  std::vector<T> v(std::size_t(in.tellg()) / sizeof(T));
  in.seekg(0), in.read(reinterpret_cast<char*>(v.data()), std::streamsize(v.size() * sizeof(T)));
  return v;
}

struct Stage {
  std::map<std::string, std::string> meta;
  std::vector<Shape> shapes;
  std::vector<Body> bodies;
  std::vector<U> wears;
  std::vector<std::array<float, 12>> poses;
  std::vector<std::array<float, 32>> materials;
  std::string dir;
  U frames, moments, lamps, first;
  explicit Stage(const std::string& d) : dir(d) {
    std::ifstream in(d + "/meta.txt");
    for (std::string line; std::getline(in, line);) { const auto s = line.find(' '); if (line.substr(0, s) != "body") meta[line.substr(0, s)] = line.substr(s + 1); }
    shapes = read<Shape>(d + "/shapes.bin"), bodies = read<Body>(d + "/bodies.bin"), wears = read<U>(d + "/wears.bin"), poses = read<std::array<float, 12>>(d + "/poses.bin");
    materials = read<std::array<float, 32>>(d + "/materials.bin");
    frames = U(std::stoul(meta.at("frames"))), moments = U(std::stoul(meta.at("moments"))), lamps = U(std::stoul(meta.at("lamps"))), first = U(std::stoul(meta.at("first")));
    if (moments > 8) fail("more than 8 moments need more than one structure");
  }
};

struct Tracer {
  Gpu& g;
  Stage stage;
  SceneRec rec{};
  Buffer scene;
  std::vector<Structure> shapes;
  std::vector<Structure> tops;  // by slot
  std::vector<int> top_of;      // by frame
  std::map<std::string, VkPipeline> kept;
  std::vector<Buffer> holds;
  double structure_ms = 0;
  U moving = 0, instances = 0;

  Tracer(Gpu& g_, const std::string& dir, U w, U h) : g(g_), stage(dir) {
    const auto up = [&](const char* name) { auto v = read<U>(dir + "/" + name + ".bin"); holds.push_back(g.upload(v)); return holds.back().a; };
    rec.vertices = up("vertices"), rec.indices = up("indices"), rec.shapes = up("shapes"), rec.bodies = up("bodies"), rec.wears = up("wears"), rec.poses = up("poses");
    rec.materials = up("materials"), rec.lamps = up("lamps"), rec.cameras = up("cameras"), rec.skies = up("skies");
    std::vector<float> look;
    std::ifstream in(env("LOOK", (env("SHADERS", ".") + "/../../cpp/render/frame/colour/agx_film_contrast.spi1d").c_str()));
    for (std::string line; std::getline(in, line);) if (line.starts_with("    ")) look.push_back(std::stof(line));
    if (look.size() != 4096) fail("the look's table");
    holds.push_back(g.upload(look)), rec.look = holds.back().a;
    rec.nbodies = U(stage.bodies.size()), rec.nlamps = stage.lamps, rec.moments = stage.moments, rec.frames = stage.frames, rec.width = w, rec.height = h;
    rec.bounces = U(std::stoul(env("BOUNCES", "8"))), rec.choices = U(std::stoul(env("CHOICES", "5")));
    scene = g.upload(std::vector<SceneRec>{rec});
    top_of.assign(stage.frames, -1);
    bottoms();
  }
  void set(const std::function<void(SceneRec&)>& f) { f(rec); g.write(scene, &rec, sizeof rec); }

  void bottoms() {
    const auto t0 = std::chrono::steady_clock::now();
    for (std::size_t from = 0; from < stage.shapes.size();) {
      std::vector<VkAccelerationStructureGeometryKHR> geo;
      std::vector<VkAccelerationStructureBuildRangeInfoKHR> range;
      std::vector<VkAccelerationStructureBuildGeometryInfoKHR> info;
      std::size_t n = 0, tris = 0, scratch = 0;
      std::vector<VkAccelerationStructureBuildSizesInfoKHR> sizes;
      for (; from + n < stage.shapes.size() && (n == 0 || tris < 4000000) && n < 256; ++n) {
        const Shape& s = stage.shapes[from + n];
        tris += s.triangles;
        VkAccelerationStructureGeometryKHR a{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, nullptr, VK_GEOMETRY_TYPE_TRIANGLES_KHR, {}, 0};
        a.geometry.triangles = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR, nullptr, VK_FORMAT_R32G32B32_SFLOAT, {rec.vertices + std::uint64_t(s.first_vertex) * 32}, 32, s.vertices - 1,
                                VK_INDEX_TYPE_UINT32, {rec.indices + std::uint64_t(s.first_index) * 4}, {}};
        geo.push_back(a), range.push_back({s.triangles, 0, 0, 0});
      }
      for (std::size_t k = 0; k < n; ++k) {
        info.push_back({VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, nullptr, VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR,
                        VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &geo[k], nullptr, {}});
        VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
        g.vkGetAccelerationStructureBuildSizesKHR(g.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info[k], &range[k].primitiveCount, &z);
        sizes.push_back(z), scratch += (z.buildScratchSize + 255) / 256 * 256;
      }
      Buffer work = g.buffer(scratch + 256);
      Address at = (work.a + 255) / 256 * 256;
      std::vector<const VkAccelerationStructureBuildRangeInfoKHR*> ranges;
      for (std::size_t k = 0; k < n; ++k) {
        shapes.push_back(g.structure(VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, sizes[k].accelerationStructureSize));
        info[k].dstAccelerationStructure = shapes.back().s, info[k].scratchData.deviceAddress = at, at += (sizes[k].buildScratchSize + 255) / 256 * 256;
        ranges.push_back(&range[k]);
      }
      g.once([&](VkCommandBuffer c) { g.vkCmdBuildAccelerationStructuresKHR(c, U(n), info.data(), ranges.data()); });
      g.free(work);
      from += n;
    }
    std::fprintf(stderr, "%zu shapes built in %.2f s\n", shapes.size(), std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count());
  }
  // The frame's structure: what moves within the shutter once a moment, with that moment's bit in its mask.
  U top(U frame) {
    if (top_of[frame] >= 0) return U(top_of[frame]);
    const U slot = U(tops.size());
    if (slot >= 64) fail("too many frames at once");
    const std::size_t n = stage.bodies.size(), m = stage.moments;
    std::vector<VkAccelerationStructureInstanceKHR> all;
    moving = 0;
    for (std::size_t b = 0; b < n; ++b) {
      const auto at = [&](std::size_t k) { return (frame * m + k) * n + b; };
      const auto& mat = stage.materials[frame * n + stage.bodies[b].material];
      const U flags = stage.bodies[b].flags;
      bool same = true;
      for (std::size_t k = 1; k < m; ++k) same &= stage.wears[at(k)] == stage.wears[at(0)] && stage.poses[at(k)] == stage.poses[at(0)];
      moving += !same;
      for (std::size_t k = 0; k < (same ? 1 : m); ++k) {
        if (stage.wears[at(k)] == ~0u) continue;
        VkAccelerationStructureInstanceKHR i{};
        std::memcpy(&i.transform, stage.poses[at(k)].data(), 48);
        i.instanceCustomIndex = U(b), i.mask = same ? 0xffu : 1u << k;
        const bool plain = mat[11] >= 1 && (flags & 6u) == 2u;
        i.flags = (plain ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR) | VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR | ((flags & 1u) ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0);
        i.accelerationStructureReference = shapes[stage.wears[at(k)]].a;
        all.push_back(i);
      }
    }
    instances = U(all.size());
    Buffer list = g.upload(all);
    VkAccelerationStructureGeometryKHR a{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, nullptr, VK_GEOMETRY_TYPE_INSTANCES_KHR, {}, 0};
    a.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, nullptr, VK_FALSE, {list.a}};
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, nullptr, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
                                                     VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &a, nullptr, {}};
    VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    const U count = U(all.size());
    g.vkGetAccelerationStructureBuildSizesKHR(g.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &count, &z);
    tops.push_back(g.structure(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, z.accelerationStructureSize));
    Buffer work = g.buffer(z.buildScratchSize + 256);
    info.dstAccelerationStructure = tops.back().s, info.scratchData.deviceAddress = (work.a + 255) / 256 * 256;
    const VkAccelerationStructureBuildRangeInfoKHR range{count, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
    structure_ms = g.timed([&](VkCommandBuffer c) { g.vkCmdBuildAccelerationStructuresKHR(c, 1, &info, &ranges); });
    g.free(work), g.free(list);
    g.bind(slot, tops.back().s);
    top_of[frame] = int(slot);
    return slot;
  }
  void forget() { for (auto& t : tops) g.free(t); tops.clear(); std::fill(top_of.begin(), top_of.end(), -1); }

  VkPipeline kernel(const std::string& entry, const std::string& defines = "", const std::string& file = "light") {
    VkPipeline& k = kept[file + entry + defines];
    if (!k) k = g.pipeline(file, entry, defines);
    return k;
  }
  void run(VkCommandBuffer c, VkPipeline k, Push p, U x, U y = 1) {
    p.s = scene.a;
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, k);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipes, 0, 1, &g.set, 0, nullptr);
    vkCmdPushConstants(c, g.pipes, VK_SHADER_STAGE_ALL, 0, sizeof p, &p);
    vkCmdDispatch(c, x, y, 1);
  }
  U across() const { return (rec.width + 7) / 8; }
  U down() const { return (rec.height + 7) / 8; }
  std::size_t pixels() const { return std::size_t(rec.width) * rec.height; }
};

namespace {
std::vector<std::string> split(const std::string& s, char by) {
  std::vector<std::string> o;
  std::stringstream in(s);
  for (std::string x; std::getline(in, x, by);) o.push_back(x);
  return o;
}
void write(const std::string& path, const void* p, std::size_t n) {
  std::ofstream o(path, std::ios::binary);
  o.write(static_cast<const char*>(p), std::streamsize(n));
  if (!o.good()) fail("not written: " + path);
}
std::pair<U, U> span_of(const std::string& s) {
  const auto d = s.find('-');
  const U a = U(std::stoul(s.substr(0, d)));
  return {a, d == std::string::npos ? a : U(std::stoul(s.substr(d + 1)))};
}

// truth:NAME,FRAMES,PATHS[,MOMENT[,center]]  the converged pictures of frames A-B of the stage (from 0): OUT/NAME/FRAME.f32 (float3 a pixel, encoded, not rounded) and
// FRAME.lin (float4 a pixel: S sum / W sum, W share). MOMENT: one, or "all" of the shutter (with the whole pixel unless `center`).
void truth(Tracer& t, const std::string& out, const std::vector<std::string>& a) {
  const auto [from, to] = span_of(a.at(1));
  const U paths = U(std::stoul(a.at(2)));
  const U moment = a.size() < 4 || a[3] == "all" ? ~0u : U(std::stoul(a[3]));
  const bool center = a.size() > 4 && a[4] == "center";
  Gpu& g = t.g;
  Buffer sum = g.buffer(t.pixels() * 32), shown = g.buffer(t.pixels() * 12), back = g.buffer(t.pixels() * 12, true), lin = g.buffer(t.pixels() * 32, true);
  const VkPipeline k = t.kernel("csTruth"), show = t.kernel("csShow");
  std::filesystem::create_directories(out + "/" + a[0]);
  for (U f = from; f <= to; ++f) {
    if (std::filesystem::exists(out + "/" + a[0] + "/" + std::to_string(t.stage.first + f) + ".f32")) continue;
    t.forget();
    Push p{};
    p.slot = t.top(f), p.frame = f, p.moment = moment, p.p[0] = sum.a, p.x = center, p.y = center;
    g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0); });
    double ms = 0;
    U each = 1;
    for (U done = 0; done < paths;) {
      p.n = std::min(each, paths - done), p.seed = done;
      const double took = g.timed([&](VkCommandBuffer c) { t.run(c, k, p, t.across(), t.down()); });
      ms += took, done += p.n;
      if (took < 60) each *= 2;
      else if (took > 200 && each > 1) each /= 2;
    }
    Push q{};
    q.p[0] = sum.a, q.p[1] = shown.a;
    g.once([&](VkCommandBuffer c) {
      t.run(c, show, q, U((t.pixels() + 63) / 64)), Gpu::barrier(c);
      VkBufferCopy r{0, 0, t.pixels() * 12}, r2{0, 0, t.pixels() * 32};
      vkCmdCopyBuffer(c, shown.b, back.b, 1, &r), vkCmdCopyBuffer(c, sum.b, lin.b, 1, &r2);
    });
    const std::string name = out + "/" + a[0] + "/" + std::to_string(t.stage.first + f);
    write(name + ".f32", back.p, t.pixels() * 12);
    if (!env("LINEAR").empty()) write(name + ".sum", lin.p, t.pixels() * 32);
    std::printf("{\"truth\":\"%s\",\"frame\":%u,\"paths\":%u,\"ms\":%.1f,\"ms_a_path\":%.3f,\"structure_ms\":%.3f,\"moving\":%u,\"instances\":%u}\n", a[0].c_str(), t.stage.first + f, paths, ms, ms / paths, t.structure_ms, t.moving, t.instances);
    std::fflush(stdout);
  }
  for (Buffer* b : {&sum, &shown, &back, &lin}) g.free(*b);
}

// rays:FRAME  how many rays a second, by kind, one and four a pixel in a dispatch; then whole paths by bounces
void rays(Tracer& t, const std::vector<std::string>& a) {
  Gpu& g = t.g;
  const U f = U(std::stoul(a.at(0)));
  Buffer vis = g.buffer(t.pixels() * 16), sum = g.buffer(t.pixels() * 32), counts = g.buffer(64), back = g.buffer(64, true);
  Push p{};
  p.slot = t.top(f), p.frame = f, p.moment = t.stage.moments / 2, p.p[0] = vis.a, p.p[1] = sum.a, p.p[7] = counts.a;
  const double seconds = std::stod(env("TIMED", "1"));
  const auto row = [&](const std::string& name, VkPipeline k, double rays_a_pixel) {
    std::vector<double> ms;
    g.timed([&](VkCommandBuffer c) { t.run(c, k, p, t.across(), t.down()); });
    const auto t0 = std::chrono::steady_clock::now();
    while (ms.size() < 9 || std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < seconds) ms.push_back(g.timed([&](VkCommandBuffer c) { t.run(c, k, p, t.across(), t.down()); }));
    std::sort(ms.begin(), ms.end());
    const double m = ms[ms.size() / 2];
    std::printf("{\"row\":\"%s\",\"ms\":%.4f,\"low\":%.4f,\"runs\":%zu,\"rays_a_pixel\":%.3f,\"grays_s\":%.3f}\n", name.c_str(), m, ms.front(), ms.size(), rays_a_pixel, rays_a_pixel * double(t.pixels()) / m / 1e6);
    std::fflush(stdout);
  };
  const auto see = t.kernel("csSee");
  row("the eye's rays, one in the middle of each pixel, what they hit stored", see, 1);
  static const char* kinds[] = {"the eye's", "a lamp's, any hit", "scattered, nearest hit", "scattered, with the surface met", "one bounce and the lamp from there"};
  for (U k = 0; k < 5; ++k)
    for (U n : {1u, 4u}) {
      if (k == 1 && !t.stage.lamps) continue;
      p.n = n;
      row(std::string(kinds[k]) + ", " + std::to_string(n), t.kernel("csRays", "-DKIND=" + std::to_string(k)), n * (k == 4 ? 2 : 1));
    }
  p.p[0] = sum.a, p.x = 0, p.y = 0;
  for (U bounces : {1u, 2u, 3u, 5u, 8u}) {
    t.set([&](SceneRec& r) { r.bounces = bounces; });
    p.n = 1;
    const auto k = t.kernel("csTruth", "-DCOUNT=1");
    g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, counts.b, 0, 64, 0), Gpu::barrier(c), t.run(c, k, p, t.across(), t.down()), Gpu::barrier(c); VkBufferCopy r{0, 0, 64}; vkCmdCopyBuffer(c, counts.b, back.b, 1, &r); });
    const U* n = static_cast<const U*>(back.p);
    const double all = double(n[0]) + n[1] + n[2];
    row("whole paths, " + std::to_string(bounces) + " surfaces at most", t.kernel("csTruth"), all / double(t.pixels()));
  }
  for (Buffer* b : {&vis, &sum, &counts, &back}) g.free(*b);
}

// film:NAME,FROM-TO[,key=value...]  pictures of those frames, light at the middle of the shutter, a pixel its middle: OUT/NAME/FRAME.f32, and each pass's time.
//   raw=N paths a pixel in each frame (0: none)      steps=1/3/9  each frame's light joined with that of the frames so far before and after it, one step on the other
//   key=K,kpaths=N[,ksteps=..]  views of every K-th frame with N paths, laid on the frames between two of them by their nearness
//   over=1/2/4/8 the filter over the picture, taps so far apart, with reach=R (share of the distance to what is near), apart=A (light, in errors); kover=... for key views
//   ref=N the paths of the converged parts (kept in REFS), mirrored=est: the mirrored part estimated too, not converged
void film(Tracer& t, const std::string& out, const std::vector<std::string>& a) {
  Gpu& g = t.g;
  const std::string name = a.at(0);
  const auto [from, to] = span_of(a.at(1));
  std::map<std::string, std::string> o{{"raw", "4"}, {"steps", ""}, {"key", "0"}, {"kpaths", "256"}, {"over", ""}, {"kover", ""}, {"reach", "0.3"}, {"apart", "4"}, {"ref", "8192"}, {"mirrored", "ref"}, {"slack", "2"}, {"seed", "0"}};
  for (std::size_t k = 2; k < a.size(); ++k) { const auto e = a[k].find('='); if (e == std::string::npos || !o.contains(a[k].substr(0, e))) fail("film does not take " + a[k]); o[a[k].substr(0, e)] = a[k].substr(e + 1); }
  const auto num = [&](const char* k) { return U(std::stoul(o.at(k))); };
  const auto real = [&](const char* k) { return std::stod(o.at(k)); };
  const auto list = [&](const char* k) { std::vector<U> v; for (const auto& x : split(o.at(k), '/')) if (!x.empty()) v.push_back(U(std::stoul(x))); return v; };
  const U raw = num("raw"), every = num("key"), kpaths = num("kpaths"), ref = num("ref"), moment = t.stage.moments / 2, last = t.stage.frames - 1;
  const std::vector<U> steps = list("steps"), over = list("over"), kover = list("kover");
  const std::size_t px = t.pixels();
  struct Rec { Address vis, geo, light; U frame, pad; };
  std::map<std::string, std::vector<double>> times;
  const auto pass = [&](const std::string& what, const std::function<void(VkCommandBuffer)>& f) { times[what].push_back(g.timed(f)); };
  const U gx = t.across(), gy = t.down();
  const auto push = [&](U f, std::initializer_list<Address> p) { Push q{}; q.frame = f, q.moment = moment; std::copy(p.begin(), p.end(), q.p); return q; };

  std::map<U, Buffer> vis, geo;
  const auto seen = [&](U f) {
    if (vis.contains(f)) return;
    vis[f] = g.buffer(px * 16), geo[f] = g.buffer(px * 12);
    Push q = push(f, {vis[f].a});
    q.slot = t.top(f);
    pass("see", [&](VkCommandBuffer c) { t.run(c, t.kernel("csSee"), q, gx, gy); });
    pass("geo", [&](VkCommandBuffer c) { t.run(c, t.kernel("csGeo", "", "film"), push(f, {vis[f].a, geo[f].a}), gx, gy); });
  };
  std::map<std::tuple<std::string, U, U>, Buffer> lights;  // (kind, level, frame)
  const auto paths_of = [&](const std::string& kind, U f, U n) -> Buffer& {
    const auto at = std::tuple(kind, 0u, f);
    if (lights.contains(at)) return lights[at];
    seen(f);
    Buffer b = g.buffer(px * 20);
    // Paths go out in parts that stay short; each part's mean is a frame's worth, laid together by the window's kernel at the end.
    const U part = kind == "key" ? 16u : n;
    if (n <= part) {
      Push q = push(f, {vis[f].a, b.a});
      q.slot = t.top(f), q.n = n, q.seed = 1000003 * num("seed") + (kind == "key" ? 500000 : 0);
      pass(kind + " paths", [&](VkCommandBuffer c) { t.run(c, t.kernel("csLight", "", "film"), q, gx, gy); });
    } else {
      Buffer one = g.buffer(px * 20), sum = g.buffer(px * 20);
      double ms = 0;
      for (U done = 0; done < n; done += part) {
        Push q = push(f, {vis[f].a, one.a});
        q.slot = t.top(f), q.n = part, q.seed = 1000003 * num("seed") + 500000 + done;
        ms += g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csLight", "", "film"), q, gx, gy); });
        std::vector<Rec> r{{vis[f].a, geo[f].a, one.a, f, 0}, {vis[f].a, geo[f].a, sum.a, f, 0}};
        Buffer rs = g.upload(r);
        Push w = push(f, {vis[f].a, geo[f].a, rs.a, b.a});
        w.n = done ? 2 : 1, w.x = 512;
        g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csWindow", "", "film"), w, gx, gy); Gpu::barrier(c); VkBufferCopy v{0, 0, px * 20}; vkCmdCopyBuffer(c, b.b, sum.b, 1, &v); });
        g.free(rs);
      }
      times[kind + " paths"].push_back(ms);
      g.free(one), g.free(sum);
    }
    return lights[at] = b;
  };
  const auto joined = [&](const std::string& what, U f, const std::vector<std::pair<U, Buffer>>& of, const std::vector<float>& shares) {
    std::vector<Rec> r;
    seen(f);
    for (const auto& [k, l] : of) seen(k), r.push_back({vis[k].a, geo[k].a, l.a, k, 0});
    Buffer rs = g.upload(r), sh = g.upload(shares.empty() ? std::vector<float>{1} : shares), b = g.buffer(px * 20);
    Push q = push(f, {vis[f].a, geo[f].a, rs.a, b.a, sh.a});
    q.n = U(r.size()), q.x = U(real("slack") * 256), q.y = !shares.empty();
    pass(what, [&](VkCommandBuffer c) { t.run(c, t.kernel("csWindow", "", "film"), q, gx, gy); });
    g.free(rs), g.free(sh);
    return b;
  };
  const auto filtered = [&](const std::string& what, U f, Buffer in, const std::vector<U>& levels, U each) {
    Buffer b[2] = {g.buffer(px * 20), g.buffer(px * 20)};
    U k = 0;
    for (const U apart : levels) {
      Push q = push(f, {geo[f].a, k ? b[(k - 1) & 1].a : in.a, b[k & 1].a});
      q.n = apart, q.x = U(real("reach") * 256), q.y = U(real("apart") * 16), q.z = each;
      pass(what, [&](VkCommandBuffer c) { t.run(c, t.kernel("csOver", "", "film"), q, gx, gy); });
      ++k;
    }
    g.free(b[k & 1]);
    return b[(k - 1) & 1];
  };
  std::function<Buffer&(U, U)> level = [&](U f, U k) -> Buffer& {  // after k steps of the window
    if (k == 0) return paths_of("raw", f, raw);
    const auto at = std::tuple(std::string("raw"), k, f);
    if (lights.contains(at)) return lights[at];
    const U d = steps[k - 1];
    std::vector<std::pair<U, Buffer>> of{{f, level(f, k - 1)}};
    if (f >= d) of.push_back({f - d, level(f - d, k - 1)});
    if (f + d <= last) of.push_back({f + d, level(f + d, k - 1)});
    return lights[at] = joined("window", f, of, {});
  };
  const auto key = [&](U f) -> Buffer& {
    const auto at = std::tuple(std::string("key"), 1u, f);
    if (lights.contains(at)) return lights[at];
    Buffer& b = paths_of("key", f, kpaths);
    return lights[at] = kover.empty() ? b : filtered("key over", f, b, kover, 16);
  };

  const std::string refs = env("REFS", "/tmp/film-light-refs") + "/" + std::to_string(std::hash<std::string>{}(t.stage.dir + std::to_string(t.rec.width) + "x" + std::to_string(t.rec.height) + "b" + std::to_string(t.rec.bounces) + "c" + std::to_string(t.rec.choices))) + "-" + std::to_string(ref);
  std::filesystem::create_directories(refs), std::filesystem::create_directories(out + "/" + name), std::filesystem::create_directories(out + "/ref");
  Buffer sum = g.buffer(px * 36), shown = g.buffer(px * 12), back = g.buffer(px * 36, true);
  for (U f = from; f <= to; ++f) {
    // What is no longer read is let go.
    if (t.tops.size() > 40) t.forget();
    seen(f);
    const std::string kept = refs + "/" + std::to_string(f);
    if (std::filesystem::exists(kept)) {
      const auto v = read<U>(kept);
      std::memcpy(back.p, v.data(), px * 36);
      g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 36}; vkCmdCopyBuffer(c, back.b, sum.b, 1, &r); });
    } else {
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0); });
      for (U done = 0; done < ref; done += 64) {
        Push q = push(f, {vis[f].a, sum.a});
        q.slot = t.top(f), q.n = std::min(64u, ref - done), q.seed = 0x40000000u + done;
        g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csLight", "-DPARTED=1", "film"), q, gx, gy); });
      }
      g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 36}; vkCmdCopyBuffer(c, sum.b, back.b, 1, &r); });
      write(kept + ".new", back.p, px * 36), std::filesystem::rename(kept + ".new", kept);
    }
    const auto show = [&](Address light, bool mirrored, const std::string& to_) {
      Push q = push(f, {vis[f].a, light, sum.a, shown.a});
      q.x = ref, q.y = mirrored;
      g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csPicture", "", "film"), q, gx, gy); Gpu::barrier(c); VkBufferCopy r{0, 0, px * 12}; vkCmdCopyBuffer(c, shown.b, back.b, 1, &r); });
      write(to_, back.p, px * 12);
    };
    const std::string file = "/" + std::to_string(t.stage.first + f) + ".f32";
    if (!std::filesystem::exists(out + "/ref" + file)) show(0, true, out + "/ref" + file);
    if (name == "ref") continue;
    std::vector<std::pair<U, Buffer>> of;
    std::vector<float> shares;
    if (every) {
      const U a0 = f / every * every, a1 = std::min(a0 + every, last / every * every);
      const float s = a1 > a0 ? float(f - a0) / float(a1 - a0) : 0.f, smooth = s * s * (3 - 2 * s);
      of.push_back({a0, key(a0)}), shares.push_back(1 - smooth + 1e-4f);
      if (a1 > a0) of.push_back({a1, key(a1)}), shares.push_back(smooth + 1e-4f);
    }
    if (raw) of.push_back({f, level(f, U(steps.size()))}), shares.push_back(1);
    Buffer b = of.size() == 1 && of[0].first == f ? of[0].second : joined("join", f, of, shares);
    const bool own = !(of.size() == 1 && of[0].first == f);
    Buffer e = over.empty() ? b : filtered("over", f, b, over, raw ? raw : 16);
    show(e.a, o.at("mirrored") == "ref", out + "/" + name + file);
    if (!over.empty()) g.free(e);
    if (own) g.free(b);
    U reach = 0;
    for (const U d : steps) reach += d;
    for (auto i = lights.begin(); i != lights.end();) {
      const U k = std::get<2>(i->first);
      const bool isKey = std::get<0>(i->first) == "key";
      if (isKey ? k + every <= f : k + reach < f + 1) {
        if (!(isKey && std::get<1>(i->first) == 1 && kover.empty())) g.free(i->second);
        i = lights.erase(i);
      } else ++i;
    }
    for (auto i = vis.begin(); i != vis.end();) {
      if (i->first + std::max(reach, every) < f) g.free(i->second), g.free(geo[i->first]), geo.erase(i->first), i = vis.erase(i);
      else ++i;
    }
  }
  for (auto& [k, b] : lights) if (!(std::get<0>(k) == "key" && std::get<1>(k) == 1 && kover.empty())) g.free(b);
  for (auto& [k, b] : vis) g.free(b), g.free(geo[k]);
  for (Buffer* b : {&sum, &shown, &back}) g.free(*b);
  std::printf("{\"film\":\"%s\",\"frames\":%u", name.c_str(), to - from + 1);
  for (auto& [k, v] : times) { std::sort(v.begin(), v.end()); std::printf(",\"%s\":[%.4f,%zu]", k.c_str(), v[v.size() / 2], v.size()); }
  std::printf("}\n"), std::fflush(stdout);
}
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 5) fail("usage: pld-film-light STAGE WIDTHxHEIGHT OUT COMMAND...");
  U w, h;
  if (std::sscanf(argv[2], "%ux%u", &w, &h) != 2) fail("a size, WIDTHxHEIGHT");
  Gpu g;
  Tracer t(g, argv[1], w, h);
  std::filesystem::create_directories(argv[3]);
  for (int i = 4; i < argc; ++i) {
    const std::string s = argv[i];
    const auto colon = s.find(':');
    const std::string what = s.substr(0, colon);
    const auto rest = split(colon == std::string::npos ? "" : s.substr(colon + 1), ',');
    if (what == "truth") truth(t, argv[3], rest);
    else if (what == "rays") rays(t, rest);
    else if (what == "film") film(t, argv[3], rest);
    else fail("no such command: " + what);
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-film-light: %s\n", e.what());
  return 1;
}
