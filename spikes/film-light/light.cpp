// pld-film-light: a stretch of frames (stage.md) lit by paths, on one GPU, outside the engine.
//
//   pld-film-light STAGE WIDTHxHEIGHT OUT COMMAND...
//
// See study.md for the commands. Environment: PALLADION_GPU_ADAPTER, SLANGC, SHADERS (this directory), TIMED (seconds of each timed
// row), MARGIN (pixels drawn beyond each side of the picture, counted in WIDTHxHEIGHT), CHOICES (1 sky, 2 fill, 4 what surfaces send back), BOUNCES, PLACES (a pixel's area is averaged after the look, in so many parts a side: 4).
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
  const U places = U(std::stoul(env("PLACES", "4")));  // parts of a pixel's side, each developed by itself
  const U margin = U(std::stoul(env("MARGIN", "0")));  // so many pixels more on every side: WIDTHxHEIGHT holds them
  float down0 = 1;                                     // the picture's height at depth 1, by the first camera
  Buffer scene, scaled[8];  // scaled: the same with a view an n-th as large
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
    rec.materials = up("materials"), rec.lamps = up("lamps"), rec.skies = up("skies");
    auto cameras = read<float>(dir + "/cameras.bin");
    if (margin) for (std::size_t k = 0; k < cameras.size(); k += 20) for (int x = 0; x < 3; ++x) cameras[k + 8 + x] *= float(w) / float(w - 2 * margin), cameras[k + 12 + x] *= float(h) / float(h - 2 * margin);
    holds.push_back(g.upload(cameras)), rec.cameras = holds.back().a, down0 = std::sqrt(cameras[12] * cameras[12] + cameras[13] * cameras[13] + cameras[14] * cameras[14]);
    std::vector<float> look;
    std::ifstream in(env("LOOK", (env("SHADERS", ".") + "/../../cpp/render/frame/colour/agx_film_contrast.spi1d").c_str()));
    for (std::string line; std::getline(in, line);) if (line.starts_with("    ")) look.push_back(std::stof(line));
    if (look.size() != 4096) fail("the look's table");
    holds.push_back(g.upload(look)), rec.look = holds.back().a;
    rec.nbodies = U(stage.bodies.size()), rec.nlamps = stage.lamps, rec.moments = stage.moments, rec.frames = stage.frames, rec.width = w, rec.height = h;
    rec.bounces = U(std::stoul(env("BOUNCES", "64"))), rec.choices = U(std::stoul(env("CHOICES", "5"))) | places << 8;
    scene = g.upload(std::vector<SceneRec>{rec});
    for (U k : {2u, 4u}) { SceneRec r = rec; r.width /= k, r.height /= k; scaled[k] = g.upload(std::vector<SceneRec>{r}); }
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
  void run(VkCommandBuffer c, VkPipeline k, Push p, U x, U y = 1, U scale = 1) {
    p.s = scale == 1 ? scene.a : scaled[scale].a;
    vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, k);
    vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipes, 0, 1, &g.set, 0, nullptr);
    vkCmdPushConstants(c, g.pipes, VK_SHADER_STAGE_ALL, 0, sizeof p, &p);
    vkCmdDispatch(c, x, y, 1);
  }
  U across() const { return (rec.width + 7) / 8; }
  U down() const { return (rec.height + 7) / 8; }
  std::size_t sums() const { return pixels() * places * places * 32; }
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
  Buffer sum = g.buffer(t.sums()), shown = g.buffer(t.pixels() * 12), back = g.buffer(t.pixels() * 12, true), lin = g.buffer(t.sums(), true);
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
      VkBufferCopy r{0, 0, t.pixels() * 12}, r2{0, 0, t.sums()};
      vkCmdCopyBuffer(c, shown.b, back.b, 1, &r), vkCmdCopyBuffer(c, sum.b, lin.b, 1, &r2);
    });
    const std::string name = out + "/" + a[0] + "/" + std::to_string(t.stage.first + f);
    write(name + ".f32", back.p, t.pixels() * 12);
    if (!env("LINEAR").empty()) write(name + ".sum", lin.p, t.sums());
    std::printf("{\"truth\":\"%s\",\"frame\":%u,\"paths\":%u,\"ms\":%.1f,\"ms_a_path\":%.3f,\"structure_ms\":%.3f,\"moving\":%u,\"instances\":%u}\n", a[0].c_str(), t.stage.first + f, paths, ms, ms / paths, t.structure_ms, t.moving, t.instances);
    std::fflush(stdout);
  }
  for (Buffer* b : {&sum, &shown, &back, &lin}) g.free(*b);
}

// moves:NAME,FROM-TO,K,SAMPLES  where what each pixel shows lies in the K frames before and after: OUT/NAME/FRAME.mov (csMoves)
void moves(Tracer& t, const std::string& out, const std::vector<std::string>& a) {
  Gpu& g = t.g;
  const auto [from, to] = span_of(a.at(1));
  const U k = U(std::stoul(a.at(2)));
  if (k > 8) fail("eight frames to a side at most");
  const std::size_t size = t.pixels() * 2 * k * 16;
  Buffer o = g.buffer(size), back = g.buffer(size, true);
  std::filesystem::create_directories(out + "/" + a[0]);
  for (U f = from; f <= to; ++f) {
    Push p{};
    p.slot = t.top(f), p.frame = f, p.p[0] = o.a, p.x = k, p.n = U(std::stoul(a.at(3)));
    const double ms = g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csMoves", "", "film"), p, t.across(), t.down()); });
    g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, size}; vkCmdCopyBuffer(c, o.b, back.b, 1, &r); });
    write(out + "/" + a[0] + "/" + std::to_string(t.stage.first + f) + ".mov", back.p, size);
    std::printf("{\"moves\":%u,\"ms\":%.2f}\n", t.stage.first + f, ms), std::fflush(stdout);
  }
  g.free(o), g.free(back);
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
//   raw=N paths a pixel in each frame, joined with steps=1/3/9: with the light of the frames so far before and after it, one step on the other
//   key=K (a power of two), kpaths=N, kscale=1|2|4: light that is kept. Every K-th frame's view is lit whole, at a kscale-th of the size; then the frame halfway between two, only where
//     neither shows its surface; then the quarters. A frame reads all the views about it, each by its nearness.  kover=1/2/4: the filter over each of those
//   cells=METRES: those views gather from light kept in the scene, in cells of that size, that rounds=16/64/256 rays each have filled (kept.slang); guide=SHARE of the
//     samples follow what learn=N samples a pixel found in the tile about them, tile=PIXELS
//     wide=1: a lobe that light goes through widens the next one's by so much of its own width; blunt=0.1: after a matte surface by that
//     again=64: where things move, the cells are lit again for each of those frames, from the first one's, by rounds of so many rays
//     bends=N: so many rays follow what is mirrored; the light kept at what the last one meets stands for what that mirrors
//     cellkey=K: and at every K-th frame, more often or less than the key frames. What is kept is the first light and the change by the same rays
//     even=CODES: between two views a place is lit itself where the light of the cells about it, at any of those times, is off by more than that from an even course from the one to the other; by fine=N samples (or as those of kleast);
//       or mend=N: by the views' light and N samples of what has changed since
//   follow=0: what is mirrored is taken from the frames about without asking whether it moves
//   test=N: samples a pixel that ask in the frame between two views whether the light between them is even, within differ=0.02 of it; where it is not, the frame is lit
//     itself, with kpaths for each 8 frames or more between views and fewer below, never under kleast
//   change=N: samples a pixel in each frame that say how its light differs from the views', joined with csteps=1/3 as raw's are, filtered with cover=1/2/4
//   over=1/2/4 the filter over the picture, taps so far apart, with reach=R (share of the distance to what is near), apart=A (light, in errors)
//   samples=N: the whole picture, by so many samples a pixel over its area, the lens and the shutter (csFilm); its reference is truth:ref,...
//     most=M: where a pixel's error is still over error=1.5 codes, as many again, up to M
//     shine=N: its light is found apart from its samples, by N a pixel, joined with ssteps=1/3 frames, filtered with calm=1/2/4 (lobe=, near=: how far what is mirrored and
//     how far light may differ); what mirrors more sharply than sharp=0.02 is asked by each sample, and the lamps too unless lamps=look
//     again_at=8/32: where what is mirrored would show an error over dim=4 codes, 8 more samples; then 32 where it still would
//     aux=1: beside each picture what denoise.py reads: .sum (the light of a pixel's parts) and .aux (colours and normals)
//   one=exact|few|middle|shared: one sharp view at the shutter's middle, with a second depth, and what is mirrored apart with where it stands (one.slang): OUT/NAME/FRAME.view.*.f32 (files=1), as the lens
//     study reads them; and, in OUT/NAME+KIND/, the picture that look=N true rays through lens and shutter read from it, for each of looks=all/lens/stuck/sharp (rays, lens-rays: whole paths for what the view does not show); view=NAME: the light and depth of that view's files, vrays=0. The light: by vrays=N whole
//     paths a pixel (exact); or by rays=N along each lobe (shared), what they bring as the rest of the tracer finds it, or closed=1: with the lamps in closed form at all they meet (closed.slang),
//     closes=1 lamp each, widened there by blur=0.25 of what the ray stands for; the pixel's own lamps in closed form at spots=8 places, with about shades=8 rays for their shadows; clears=2 whole paths a
//     sample for clear things; behind=1: the second depth only where the lens can see it; nears=1: an edge's samples take the pixel about them that stands most alike. bends=4: what is followed
//     fours=1: the lamps' mirrored part is kept for each quarter of a pixel, and the picture reads it there (with PLACES=2 each quarter gets the look by itself)
//     Tried and out: about=1: the rays of the pixels about too; still=1: the same numbers each frame, 2: each pixel's by themselves; carry=K,near=CODES: the K views to each side of view=NAME laid
//     on this one (they and NAME+calm lie in files; calmed=1: as the denoiser left them, moves=1: what is mirrored moves by itself too, others=1: this view's own counts for nothing);
//     chain=32: where what is mirrored stands, as a mean over so many rays of the lobe; sends=METRES: light that arrives kept by place and way (table=, settle=, evenly=, reads=, sendrays=,
//     cones=, cone=, soft=, lobes=: from which width on); guides=8: each ray the best of so many by that
void film(Tracer& t, const std::string& out, const std::vector<std::string>& a) {
  Gpu& g = t.g;
  const std::string name = a.at(0);
  const auto [from, to] = span_of(a.at(1));
  std::map<std::string, std::string> o{{"raw", "0"}, {"one", ""}, {"rays", "1"}, {"follows", "4"}, {"still", "0"}, {"vrays", "64"}, {"look", "256"}, {"files", "0"}, {"held", "1"}, {"about", "2"}, {"sends", "0"}, {"ways", "16"}, {"lobes", "0.025"}, {"cones", "0"}, {"cone", "1"}, {"soft", "0"}, {"reads", "16"}, {"owns", "0"}, {"guides", "0"}, {"hard", "0"}, {"settle", "3"}, {"spreads", "0"}, {"evenly", "0.1"}, {"table", "24"}, {"blurs", "1"}, {"nears", "1"}, {"clears", "2"}, {"shades", "8"}, {"behind", "1"}, {"sendrays", "64"}, {"spots", "8"}, {"fours", "0"}, {"view", ""}, {"looks", "all"}, {"steps", ""}, {"key", "0"}, {"kpaths", "256"}, {"kscale", "1"}, {"cells", "0"}, {"rounds", "16/64/256"}, {"guide", "0"}, {"tile", "16"}, {"learn", "16"}, {"far", "2"}, {"wide", "0"}, {"blunt", "0"}, {"again", ""}, {"change", "0"}, {"csteps", ""}, {"cover", ""}, {"test", "0"}, {"differ", "0.02"}, {"kleast", "8"}, {"cellkey", "0"}, {"even", "0"}, {"fine", "0"}, {"mend", "0"}, {"bends", "0"}, {"aux", "0"}, {"follow", "1"}, {"samples", "0"}, {"most", "0"}, {"shine", "0"}, {"ssteps", ""}, {"calm", ""}, {"again_at", ""}, {"dim", "4"}, {"lobe", "0.35"}, {"near", "3"}, {"sharp", "0.02"}, {"lamps", "ask"}, {"error", "1.5"}, {"over", ""}, {"kover", ""}, {"reach", "0.3"}, {"apart", "4"}, {"ref", "8192"}, {"mirrored", "ref"}, {"slack", "2"}, {"seed", "0"}, {"closed", "0"}, {"carry", "0"}, {"chain", "0"}, {"moves", "1"}, {"others", "0"}, {"calmed", "0"}, {"blur", "1"}, {"closes", "1"}};
  for (std::size_t k = 2; k < a.size(); ++k) { const auto e = a[k].find('='); if (e == std::string::npos || !o.contains(a[k].substr(0, e))) fail("film does not take " + a[k]); o[a[k].substr(0, e)] = a[k].substr(e + 1); }
  const auto num = [&](const char* k) { return U(std::stoul(o.at(k))); };
  const auto real = [&](const char* k) { return std::stod(o.at(k)); };
  const auto list = [&](const char* k) { std::vector<U> v; for (const auto& x : split(o.at(k), '/')) if (!x.empty()) v.push_back(U(std::stoul(x))); return v; };
  const U raw = num("raw"), every = num("key"), kpaths = num("kpaths"), kscale = num("kscale"), ref = num("ref"), moment = t.stage.moments / 2, last = t.stage.frames - 1, seed = 1000003 * num("seed");
  const std::vector<U> steps = list("steps"), over = list("over"), kover = list("kover");
  constexpr std::size_t kLight = 24, kSum = 56;
  struct Rec { Address vis, geo, light; U frame, w, h; float share; U slot; float mix; Address cells; };
  struct View { Buffer vis, geo; U w, h; };
  struct Lit { U frame, scale; Buffer light; };
  std::map<std::string, std::vector<double>> times;
  double spent = 0, traced = 0;  // ms, and paths, of the frames asked for
  U now = 0;
  const auto booked = [&](U f, double ms) { if (f >= from && f <= to) spent += ms; };
  const auto pass = [&](const std::string& what, U f, const std::function<void(VkCommandBuffer)>& go) { if (!env("TELLS").empty()) std::fprintf(stderr, "%s %u\n", what.c_str(), f); const double ms = g.timed(go); times[what].push_back(ms), booked(f, ms); };
  const auto push = [&](U f, std::initializer_list<Address> p) { Push q{}; q.frame = f, q.moment = moment; std::copy(p.begin(), p.end(), q.p); return q; };
  // A kernel over a view a `scale`-th of the picture's size; and one over a row of things.
  const auto over2 = [&](VkCommandBuffer c, const char* k, Push q, U scale, const char* d = "") { t.run(c, t.kernel(k, d, "film"), q, (t.rec.width / scale + 7) / 8, (t.rec.height / scale + 7) / 8, scale); };
  const auto row = [&](VkCommandBuffer c, const char* k, Push q, std::size_t n, U scale, const char* d = "") { const U groups = U((n + 63) / 64); t.run(c, t.kernel(k, d, "film"), q, std::min(groups, 4096u), (groups + 4095) / 4096, scale); };
  const auto pixels = [&](U scale) { return std::size_t(t.rec.width / scale) * (t.rec.height / scale); };
  const std::size_t px = t.pixels();

  std::map<std::pair<U, U>, View> views;  // (frame, scale)
  const auto view = [&](U f, U scale) -> View& {
    const auto at = std::pair(f, scale);
    if (views.contains(at)) return views[at];
    View v{g.buffer(pixels(scale) * 16), g.buffer(pixels(scale) * 12), t.rec.width / scale, t.rec.height / scale};
    Push q = push(f, {v.vis.a});
    q.slot = t.top(f);
    pass("see", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csSee"), q, (v.w + 7) / 8, (v.h + 7) / 8, scale), Gpu::barrier(c), over2(c, "csGeo", push(f, {v.vis.a, v.geo.a}), scale); });
    return views[at] = v;
  };
  // The light kept in the scene.
  struct Cells { Address keys, spots, filled, light, next, list, count, guide, seen; U mask; float size; U tile, across; float share, far; Address other; float mix, wide, blunt; U steps; Address lobes; float blurs; U closes; };
  static_assert(sizeof(Cells) == 136);
  constexpr std::size_t kSlots = 1u << 21, kBins = 256;
  const float size = float(real("cells"));
  Cells cells{};
  std::vector<Buffer> held;
  Buffer cells_at, cell_count, cell_counted;
  std::function<Buffer(U, const std::string&, Buffer)> relight;
  const auto held_buffer = [&](std::size_t n) { held.push_back(g.buffer(n)); return held.back(); };
  const auto kept_row = [&](VkCommandBuffer c, const char* k, Push q, std::size_t n, U scale, const char* d = "") { const U groups = U((n + 63) / 64); t.run(c, t.kernel(k, d, "kept"), q, std::min(groups, 4096u), (groups + 4095) / 4096, scale); };
  if (size > 0) {
    if (!every) fail("cells are for key views");
    std::vector<Buffer> all;
    for (const std::size_t n : {kSlots * 4, kSlots * 4 * 20, kSlots * 4, std::size_t(16), std::size_t(16), kSlots * 4}) all.push_back(held_buffer(n));
    cell_count = held_buffer(16), cell_counted = g.buffer(16, true);
    cells = {all[0].a, all[1].a, all[2].a, all[3].a, all[4].a, all[5].a, cell_count.a, 0, 0, U(kSlots - 1), size, num("tile"), 0, float(real("guide")), float(real("far")), 0, 0, float(real("wide")), float(real("blunt")), num("bends")};
    cells_at = held_buffer(sizeof cells);
    g.once([&](VkCommandBuffer c) { for (int k : {0, 2, 3}) vkCmdFillBuffer(c, all[std::size_t(k)].b, 0, VK_WHOLE_SIZE, 0); });
    g.write(cells_at, &cells, sizeof cells);
    double ms = 0;
    const U first = from / every * every, by = num("cellkey") ? std::min(num("cellkey"), every) : every;
    for (U f = first; f <= std::min(to / every * every + every, last); f += by) {
      Push q = push(f, {view(f, 1).vis.a, 0, 0, cells_at.a});
      q.slot = t.top(f), q.n = 1, q.x = std::max(1u, t.rec.height / 270) * (f % every ? 3 : 1);
      ms += g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csSow", "", "kept"), q, t.across() / q.x + 1, t.down() / q.x + 1); });
    }
    times["cells sown"].push_back(ms);
    relight = [&, all](U f, const std::string& rounds, Buffer light) mutable {
      double took = 0;
      U n = 0, round = 0;
      Buffer next = g.buffer(kSlots * 16);
      Buffer at[2] = {light, next};
      cells.mix = 0, cells.other = 0;
      for (const auto& r : split(rounds, '/')) {
        cells.light = at[round & 1].a, cells.next = at[~round & 1].a;
        g.write(cells_at, &cells, sizeof cells);
        Push q = push(f, {0, 0, 0, cells_at.a});
        took += g.timed([&](VkCommandBuffer c) { vkCmdFillBuffer(c, cell_count.b, 0, 16, 0), Gpu::barrier(c), kept_row(c, "csCells", q, kSlots, 1), Gpu::barrier(c); VkBufferCopy v{0, 0, 16}; vkCmdCopyBuffer(c, cell_count.b, cell_counted.b, 1, &v); });
        n = *static_cast<const U*>(cell_counted.p);
        q.slot = t.top(f), q.x = n, q.y = round, q.n = U(std::stoul(r)), q.seed = seed;
        g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, at[~round & 1].b, 0, VK_WHOLE_SIZE, 0); });
        took += g.timed([&](VkCommandBuffer c) { kept_row(c, "csGrow", q, n, 1); });
        ++round;
      }
      times["cells"].push_back(took), times["cells, 1000s"].push_back(n / 1000.), booked(f, took);
      g.free(at[~round & 1]);
      return at[round & 1];
    };
  }
  std::map<U, Buffer> cell_light;  // by key frame
  const U ckey = num("cellkey") ? num("cellkey") : std::max(every, 1u), first_cells = from / ckey * ckey;
  std::function<Address(U)> cells_of = [&](U f) -> Address {
    const bool again = !o.at("again").empty();
    const U at = again ? f : ~0u;
    if (!cell_light.contains(~0u)) {
      Buffer b = g.buffer(kSlots * 16);
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, b.b, 0, VK_WHOLE_SIZE, 0); });
      cell_light[~0u] = relight(first_cells, o.at("rounds"), b);
    }
    if (!cell_light.contains(at)) {
      Buffer b = g.buffer(kSlots * 16);
      g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, kSlots * 16}; vkCmdCopyBuffer(c, cell_light[~0u].b, b.b, 1, &r); });
      cell_light[at] = relight(at, o.at("again"), b);
      if (at != first_cells) {
        cells_of(first_cells);
        Push q = push(at, {cell_light[at].a, cell_light[first_cells].a, cell_light[~0u].a});
        q.x = U(kSlots);
        const double ms = g.timed([&](VkCommandBuffer c) { kept_row(c, "csMoved", q, kSlots, 1); });
        times["cells moved"].push_back(ms), booked(at, ms);
      }
    }
    return cell_light[at].a;
  };
  // The cells' light at a frame: between the two key frames about it.
  // The engine's table of lobes, for the lamps in closed form.
  Buffer lobes{};
  const auto lobe_table = [&] {
    if (!lobes.b) {
      std::ifstream in(env("SHADERS", ".") + "/lobe_table.txt");
      std::vector<std::uint16_t> v;
      std::string word;
      std::getline(in, word);
      while (in >> word) v.push_back(std::uint16_t(std::stoul(word, nullptr, 16)));
      if (v.size() != 8192) fail("the lobes' table");
      lobes = g.upload(v);
    }
    return lobes.a;
  };
  const auto closes = [&] { cells.lobes = num("closed") ? lobe_table() : 0, cells.blurs = float(real("blur")), cells.closes = std::max(num("closes"), 1u); };
  const auto cells_for = [&](U f) {
    cells.lobes = 0;
    const U a0 = f / ckey * ckey, a1 = a0 + ckey;
    const Address la = cells_of(a0), lb = a1 <= last ? cells_of(a1) : 0;
    cells.light = la, cells.other = lb, cells.mix = lb ? float(f - a0) / float(ckey) : 0;
    cells.across = (t.rec.width + cells.tile - 1) / cells.tile;
  };
  // N paths for each pixel of the list, or of all: in parts that stay short. A list's light is laid over that of `under`.
  const auto lit = [&](const std::string& what, U f, U scale, U n, U first, const Buffer* list, std::size_t listed, const Buffer* under = nullptr) {
    View& v = view(f, scale);
    const std::size_t many = list ? listed : pixels(scale);
    // A list is short, so its pixels' samples go to threads of their own, eight to each.
    const U each = list ? std::min(n, 8u) : 0, threads = list ? U(std::clamp<std::size_t>(8000000 / std::max<std::size_t>(many * each, 1), 1, (n + each - 1) / each)) : 1;
    Buffer sum = g.buffer(many * threads * kSum), b = g.buffer(pixels(scale) * kLight);
    pass("clear", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0); });
    const U part = list ? each * threads : U(std::clamp<std::size_t>(8000000 / std::max<std::size_t>(many, 1), 1, 64));
    double ms = 0;
    const bool gathers = size > 0 && what != "raw paths";
    const auto gather = [&](U samples, U from_, U all, bool learns) {
      for (U done = 0; done < samples && many; done += part) {
        Push q = push(f, {v.vis.a, sum.a, list ? list->a : 0, cells_at.a});
        q.slot = t.top(f), q.n = list ? each : std::min(part, samples - done), q.seed = from_ + done, q.x = U(many), q.y = U(learns) | threads << 8, q.z = all;
        ms += g.timed([&](VkCommandBuffer c) { if (list) kept_row(c, "csGather", q, many * threads, scale, "-DLISTED=1"); else t.run(c, t.kernel("csGather", "", "kept"), q, (v.w + 7) / 8, (v.h + 7) / 8, scale); });
      }
    };
    if (gathers) {
      Buffer guide{}, seen{};
      const bool guided = real("guide") > 0 && !list;
      cells_for(f), cells.share = 0;
      if (guided) {
        cells.across = (v.w + cells.tile - 1) / cells.tile;
        const std::size_t tiles = std::size_t(cells.across) * ((v.h + cells.tile - 1) / cells.tile);
        guide = g.buffer(tiles * kBins * 4), seen = g.buffer(tiles * kBins * 4), cells.guide = guide.a, cells.seen = seen.a;
        g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, seen.b, 0, VK_WHOLE_SIZE, 0); });
        g.write(cells_at, &cells, sizeof cells);
        gather(num("learn"), 0, num("learn"), true);
        Push q = push(f, {0, 0, 0, cells_at.a});
        ms += g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csGuide", "", "kept"), q, U(tiles), 1, scale); });
        g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0); });
        cells.share = float(real("guide"));
      }
      g.write(cells_at, &cells, sizeof cells);
      gather(n, 0, n, false);
      if (guided) g.free(guide), g.free(seen);
    } else
      for (U done = 0; done < n && many; done += part) {
        Push q = push(f, {v.vis.a, sum.a, list ? list->a : 0});
        q.slot = t.top(f), q.n = list ? each : std::min(part, n - done), q.seed = seed + first + done, q.x = U(many), q.y = threads << 8;
        ms += g.timed([&](VkCommandBuffer c) { if (list) row(c, "csLight", q, many * threads, scale, "-DLISTED=1"); else over2(c, "csLight", q, scale); });
      }
    times[what].push_back(ms), booked(f, ms);
    if (f >= from && f <= to) traced += double(many) * n;
    Push m = push(f, {sum.a, b.a, list ? list->a : 0});
    m.x = U(many), m.y = threads;
    if (list) pass("mean of few", f, [&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * kLight}; vkCmdCopyBuffer(c, under->b, b.b, 1, &r), Gpu::barrier(c), row(c, "csMean", m, many, 1, "-DLISTED=1"); });
    else pass("mean", f, [&](VkCommandBuffer c) { row(c, "csMean", m, pixels(scale), scale); });
    g.free(sum);
    return b;
  };
  const auto joined = [&](const std::string& what, U f, const std::vector<std::pair<Lit, float>>& of, bool pairs = false) {
    std::vector<Rec> r;
    View own = view(f, 1);
    for (const auto& [l, share] : of) { const View& v = view(l.frame, l.scale); r.push_back({v.vis.a, v.geo.a, l.light.a, l.frame, v.w, v.h, share, 0, 0, 0}); }
    Buffer rs = g.upload(r), b = g.buffer(px * kLight);
    Push q = push(f, {own.vis.a, own.geo.a, rs.a, b.a});
    q.n = U(r.size()), q.x = U(real("slack") * 256), q.y = pairs;
    pass(what, f, [&](VkCommandBuffer c) { over2(c, "csWindow", q, 1); });
    g.free(rs);
    return b;
  };
  const auto filtered = [&](const std::string& what, U f, U scale, Buffer in, const std::vector<U>& levels) {
    Buffer b[2] = {g.buffer(pixels(scale) * kLight), g.buffer(pixels(scale) * kLight)};
    U k = 0;
    for (const U apart : levels) {
      Push q = push(f, {view(f, scale).geo.a, k ? b[(k - 1) & 1].a : in.a, b[k & 1].a});
      q.n = apart, q.x = U(real("reach") * 256), q.y = k ? U(real("apart") * 16) : 0;
      pass(what, f, [&](VkCommandBuffer c) { over2(c, "csOver", q, scale); });
      ++k;
    }
    g.free(b[k & 1]);
    return b[(k - 1) & 1];
  };

  std::map<std::pair<U, U>, Buffer> window;  // (frame, steps done)
  std::function<Buffer&(U, U)> level = [&](U f, U k) -> Buffer& {
    const auto at = std::pair(f, k);
    if (window.contains(at)) return window[at];
    if (k == 0) return window[at] = lit("raw paths", f, 1, raw, 0, nullptr, 0);
    const U d = steps[k - 1];
    std::vector<std::pair<Lit, float>> of{{{f, 1, level(f, k - 1)}, 1.f}};
    if (f >= d) of.push_back({{f - d, 1, level(f - d, k - 1)}, 1.f});
    if (f + d <= last) of.push_back({{f + d, 1, level(f + d, k - 1)}, 1.f});
    return window[at] = joined("window", f, of);
  };

  // Views as a kernel reads them, with their structures and how far on their cells are.
  const auto recs = [&](U f, const std::vector<std::pair<Lit, float>>& of) {
    std::vector<Rec> r;
    const U a0 = f / ckey * ckey;
    for (const auto& [l, share] : of) { const View& v = view(l.frame, l.scale); r.push_back({v.vis.a, v.geo.a, l.light.a, l.frame, v.w, v.h, share, t.top(l.frame), float(l.frame - a0) / float(ckey), !o.at("again").empty() && l.frame % ckey == 0 ? cells_of(l.frame) : 0}); }
    return r;
  };

  // The kept light: by frame, what was lit for it.
  std::map<U, std::vector<Lit>> kept;
  Buffer count = g.buffer(16), counted = g.buffer(16, true), listed = g.buffer(px * 4), mending = g.buffer(px * 4);
  const auto level_of = [&](U f) { U d = every; while (f % d) d /= 2; return d; };
  std::function<std::vector<std::pair<Lit, float>>(U)> about;
  std::function<std::vector<Lit>&(U)> keep = [&](U f) -> std::vector<Lit>& {
    if (kept.contains(f)) return kept[f];
    std::vector<Lit> own;
    if (f % every == 0) {
      Buffer b = lit("key paths", f, kscale, kpaths, 500000, nullptr, 0);
      if (!kover.empty()) { Buffer e = filtered("key over", f, kscale, b, kover); g.free(b), b = e; }
      own.push_back({f, kscale, b});
    }
    if (f % every || kscale > 1) {
      auto of = f % every ? about(f) : std::vector<std::pair<Lit, float>>{};
      for (const Lit& l : own) of.push_back({l, 1.f});
      Buffer have = joined("join", f, of, true);
      const U step = f % every ? level_of(f) : every, paths = f % every && f % ckey == 0 && num("fine") ? num("fine") : f % every ? std::max(num("kleast"), U(std::min(1., step / 8.) * kpaths)) : kpaths;
      const U tests = f % every ? num("test") : 0;
      if (tests) {
        std::vector<Rec> r = recs(f, of);
        cells_for(f), cells.share = 0;
        g.write(cells_at, &cells, sizeof cells);
        const View own_view = view(f, 1);
        Buffer rs = g.upload(r), tiles = g.buffer(std::size_t(cells.across) * ((t.rec.height + cells.tile - 1) / cells.tile) * 16), words = g.buffer(px * 4);
        Push q = push(f, {own_view.vis.a, own_view.geo.a, rs.a, cells_at.a, tiles.a, words.a});
        q.n = U(r.size()), q.x = U(real("slack") * 256), q.y = tests, q.z = 2 * step, q.slot = t.top(f);
        pass("test", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, tiles.b, 0, VK_WHOLE_SIZE, 0), Gpu::barrier(c), t.run(c, t.kernel("csTest", "", "kept"), q, t.across(), t.down()); });
        Push w = push(f, {tiles.a, words.a, listed.a, cells_at.a, count.a});
        w.y = U(real("differ") * 1024);
        pass("list", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, count.b, 0, 16, 0), Gpu::barrier(c), t.run(c, t.kernel("csNeeds", "", "kept"), w, t.across(), t.down()), Gpu::barrier(c); VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, count.b, counted.b, 1, &r); });
        for (Buffer* b : {&rs, &tiles, &words}) g.free(*b);
      } else if (real("even") > 0 && f % every) {
        struct Then { Address light; U frame, pad; };
        struct Asked { Address views, times; U nviews, ntimes, every, code; Address words; };
        std::vector<Then> then;
        for (U m = f / every * every; m <= std::min(f / every * every + every, last); m += ckey) then.push_back({cells_of(m), m, 0});
        const std::vector<Rec> r = recs(f, of);
        cells_for(f), cells.share = 0;
        g.write(cells_at, &cells, sizeof cells);
        const View own_view = view(f, 1);
        Buffer words = g.buffer((px / 16 + t.rec.width + t.rec.height) * 4), rs = g.upload(r), ts = g.upload(then), as = g.upload(std::vector<Asked>{{rs.a, ts.a, U(r.size()), U(then.size()), ckey, U(real("even") * 1024), words.a}});
        Push q = push(f, {own_view.vis.a, own_view.geo.a, as.a, cells_at.a, have.a, listed.a, count.a, num("mend") ? mending.a : 0});
        q.x = U(real("slack") * 256);
        pass("uneven", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, count.b, 0, 16, 0), vkCmdFillBuffer(c, words.b, 0, VK_WHOLE_SIZE, 0), Gpu::barrier(c), t.run(c, t.kernel("csUneven", "-DBLOCKS=1", "kept"), q, (t.rec.width + 31) / 32, (t.rec.height + 31) / 32), Gpu::barrier(c), t.run(c, t.kernel("csUneven", "", "kept"), q, t.across(), t.down()), Gpu::barrier(c); VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, count.b, counted.b, 1, &r); });
        for (Buffer* b : {&rs, &ts, &as, &words}) g.free(*b);
      } else {
        Push q = push(f, {have.a, view(f, 1).geo.a, listed.a, count.a});
        q.y = 1;
        pass("list", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, count.b, 0, 16, 0), Gpu::barrier(c), over2(c, "csHoles", q, 1), Gpu::barrier(c); VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, count.b, counted.b, 1, &r); });
      }
      if (const U m = static_cast<const U*>(counted.p)[1]) {
        // Places that the views hold but whose light goes unevenly: the views' light and what has changed by rays that go the same ways at both times.
        times["mended at step " + std::to_string(step) + ", 1000ths"].push_back(1000. * m / double(px));
        const View own_view = view(f, 1);
        Buffer rs = g.upload(recs(f, of)), only = g.buffer(px * kLight), two[2] = {g.buffer(px * kLight), g.buffer(px * kLight)};
        Push q = push(f, {own_view.vis.a, own_view.geo.a, rs.a, cells_at.a, two[0].a, mending.a});
        q.n = U(of.size()), q.x = U(real("slack") * 256), q.y = num("mend"), q.z = m, q.slot = t.top(f);
        pass("clear", f, [&](VkCommandBuffer c) { for (const Buffer& b : {two[0], two[1], only}) vkCmdFillBuffer(c, b.b, 0, VK_WHOLE_SIZE, 0); });
        pass("mend", f, [&](VkCommandBuffer c) { kept_row(c, "csMend", q, m, 1); });
        if (f >= from && f <= to) traced += 3. * m * num("mend");
        U k = 0;
        for (const U apart : kover) {
          Push w = push(f, {own_view.geo.a, two[k & 1].a, two[~k & 1].a, mending.a});
          w.n = apart, w.x = U(real("reach") * 256), w.y = k ? U(real("apart") * 16) : 0, w.z = m;
          pass("mend over", f, [&](VkCommandBuffer c) { row(c, "csOver", w, m, 1, "-DLISTED=1"); });
          ++k;
        }
        Push w = push(f, {have.a, two[k & 1].a, mending.a, only.a});
        w.x = m;
        Push over_old = push(f, {only.a, 0, mending.a, have.a});  // so that what is lit anew is not filtered with light that is over
        over_old.x = m;
        pass("mended", f, [&](VkCommandBuffer c) { kept_row(c, "csMended", w, m, 1), Gpu::barrier(c), row(c, "csPut", over_old, m, 1); });
        g.free(rs), g.free(two[0]), g.free(two[1]);
        own.push_back({f, 1, only});
      }
      const U n = *static_cast<const U*>(counted.p);
      times["lit at step "  + std::to_string(step) + ", 1000ths"].push_back(1000. * n / double(px));
      if (n) {
        Buffer b = lit("hole paths", f, 1, paths, 500000, &listed, n, &have), only = g.buffer(px * kLight);
        Buffer two[2] = {b, kover.empty() ? Buffer{} : g.buffer(px * kLight)};
        if (!kover.empty()) pass("copy", f, [&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * kLight}; vkCmdCopyBuffer(c, have.b, two[1].b, 1, &r); });
        U k = 0;
        for (const U apart : kover) {
          Push q = push(f, {view(f, 1).geo.a, two[k & 1].a, two[~k & 1].a, listed.a});
          q.n = apart, q.x = U(real("reach") * 256), q.y = k ? U(real("apart") * 16) : 0, q.z = n;
          pass("hole over", f, [&](VkCommandBuffer c) { row(c, "csOver", q, n, 1, "-DLISTED=1"); });
          ++k;
        }
        Push q = push(f, {two[k & 1].a, 0, listed.a, only.a});
        q.x = n;
        pass("put", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, only.b, 0, VK_WHOLE_SIZE, 0), Gpu::barrier(c), row(c, "csPut", q, n, 1); });
        for (Buffer& x : two) if (x.b) g.free(x);
        b = only;
        own.push_back({f, 1, b});
      }
      g.free(have);
    }
    return kept[f] = own;
  };
  // What is kept about a frame, by nearness: a view that was lit between two others d apart reaches as far as they lie from it.
  about = [&](U f) {
    std::vector<std::pair<Lit, float>> of;
    std::vector<U> done;
    for (U d = every; d; d /= 2) {
      if (f % d == 0 && d < every) break;
      for (const U at : {f / d * d, f / d * d + d}) {
        if (at > last || std::find(done.begin(), done.end(), at) != done.end() || (at == f && d < every)) continue;
        done.push_back(at);
        const float s = 1.f - float(at > f ? at - f : f - at) / float(level_of(at));
        if (s > 0) for (const Lit& l : keep(at)) of.push_back({l, s * s * (3 - 2 * s) + 1e-4f});
      }
      if (f % d == 0) break;
    }
    return of;
  };

  // The cells at all their times first: the views' rays make new cells, and add places to the old ones, so rays at two times would no longer be the same.
  if (size > 0 && !o.at("again").empty()) for (U f = first_cells; f <= std::min(to / every * every + every, last); f += ckey) cells_of(f);

  // What has changed about a frame since the views were lit.
  const U changes = num("change");
  const std::vector<U> csteps = list("csteps"), cover = list("cover");
  std::map<std::pair<U, U>, Buffer> change;  // (frame, steps done)
  std::map<U, Buffer> change_base;
  std::function<Buffer&(U, U)> changed = [&](U f, U k) -> Buffer& {
    const auto at = std::pair(f, k);
    if (change.contains(at)) return change[at];
    if (k) {
      const U d = csteps[k - 1];
      std::vector<std::pair<Lit, float>> of{{{f, 1, changed(f, k - 1)}, 1.f}};
      if (f >= d) of.push_back({{f - d, 1, changed(f - d, k - 1)}, 1.f});
      if (f + d <= last) of.push_back({{f + d, 1, changed(f + d, k - 1)}, 1.f});
      return change[at] = joined("change window", f, of);
    }
    auto mine = keep(f);
    auto of = about(f);
    if (f % every) for (const Lit& l : mine) of.push_back({l, 1.f});
    std::vector<Rec> r = recs(f, of);
    const View own = view(f, 1);
    cells_for(f);
    g.write(cells_at, &cells, sizeof cells);
    Buffer rs = g.upload(r), base = g.buffer(px * kLight), b = g.buffer(px * kLight);
    Push q = push(f, {own.vis.a, own.geo.a, rs.a, cells_at.a, base.a, b.a});
    q.n = U(r.size()), q.x = U(real("slack") * 256), q.y = f % every ? changes : 0, q.slot = t.top(f);
    pass("change", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csChange", "", "kept"), q, (own.w + 7) / 8, (own.h + 7) / 8); });
    g.free(rs), change_base[f] = base;
    return change[at] = b;
  };

  // The lamps' light and what is mirrored, of a frame's sharp view.
  const std::vector<U> ssteps = list("ssteps"), calm = list("calm");
  const U sharp = U(std::min(real("sharp"), 0.9999) * 65536) << 16 | (o.at("lamps") == "ask");
  std::map<U, Buffer> rounds;  // the light from all round, by frame
  const auto round_of = [&](U f) -> Buffer& {
    if (rounds.contains(f)) return rounds[f];
    auto mine = keep(f);
    auto of = about(f);
    if (f % every) for (const Lit& l : mine) of.push_back({l, 1.f});
    return rounds[f] = joined("join", f, of, true);
  };
  std::map<std::pair<U, U>, Buffer> shines;  // (frame, steps done)
  std::function<Buffer&(U, U)> shine = [&](U f, U k) -> Buffer& {
    const auto at = std::pair(f, k);
    if (shines.contains(at)) return shines[at];
    const View own = view(f, 1);
    Buffer b = g.buffer(px * kLight);
    if (k == 0) {
      cells_for(f), g.write(cells_at, &cells, sizeof cells);
      Push q = push(f, {own.vis.a, own.geo.a, 0, cells_at.a, b.a});
      q.slot = t.top(f), q.n = num("shine"), q.seed = seed, q.y = sharp;
      pass("shine", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csShine", "", "kept"), q, t.across(), t.down()); });
      U had = num("shine");
      for (const U more : list("again_at")) {
        Push w = push(f, {own.vis.a, own.geo.a, b.a, round_of(f).a, listed.a, count.a});
        w.y = U(real("dim") * 1024);
        pass("dim", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, count.b, 0, 16, 0), Gpu::barrier(c), t.run(c, t.kernel("csDim", "", "kept"), w, t.across(), t.down()), Gpu::barrier(c); VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, count.b, counted.b, 1, &r); });
        const U n = *static_cast<const U*>(counted.p);
        times["asked " + std::to_string(more) + " more, 1000ths"].push_back(1000. * n / double(px));
        if (!n) break;
        cells_for(f), g.write(cells_at, &cells, sizeof cells);
        q.p[2] = listed.a, q.n = more, q.x = n, q.z = had, had += more;
        pass("shine more", f, [&](VkCommandBuffer c) { kept_row(c, "csShine", q, n, 1, "-DLISTED=1"); });
      }
      return shines[at] = b;
    }
    const U d = ssteps[k - 1];
    std::vector<std::pair<Lit, float>> of{{{f, 1, shine(f, k - 1)}, 1.f}};
    if (f >= d) of.push_back({{f - d, 1, shine(f - d, k - 1)}, 1.f});
    if (f + d <= last) of.push_back({{f + d, 1, shine(f + d, k - 1)}, 1.f});
    Buffer rs = g.upload(recs(f, of));
    Push q = push(f, {own.vis.a, own.geo.a, rs.a, b.a});
    q.n = U(of.size()), q.x = U(real("slack") * 256), q.y = num("follow");
    pass("shine window", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csShineWindow", "", "kept"), q, t.across(), t.down()); });
    g.free(rs);
    return shines[at] = b;
  };

  const std::string refs = env("REFS", "/tmp/film-light-refs") + "/" + std::to_string(std::hash<std::string>{}(t.stage.dir + std::to_string(t.rec.width) + "x" + std::to_string(t.rec.height) + "b" + std::to_string(t.rec.bounces) + "c" + std::to_string(t.rec.choices & 255))) + "s-" + std::to_string(ref);
  std::filesystem::create_directories(refs), std::filesystem::create_directories(out + "/" + name), std::filesystem::create_directories(out + "/ref");
  Buffer sum = g.buffer(px * kSum), shown = g.buffer(px * 12), back = g.buffer(px * kSum, true), gloss_at{}, sent_count{};
  for (U f = from; f <= to; ++f) {
    now = f;
    if (t.tops.size() > 40 && !changes && !num("test")) t.forget();
    const View own = view(f, 1);
    if (const std::string how = o.at("one"); !how.empty()) {
      // One sharp view at the shutter's middle, and the picture that true rays through lens and shutter read from it.
      struct One { Address lobes; U rays, steps, still; float unit; U held, places; float cones, soft; U owns; float blurs; U nears, guides, hard; float cone; U shades, clears; Address gloss; };
      lobe_table();
      struct Glosses { Address keys, from, filled, light, opens, list, count; U mask; float size; U bins; float least; U looks; float even; };
      const std::size_t kSenders = std::size_t(1) << num("table");
      if (real("sends") > 0 && !gloss_at.b) {
        std::vector<Buffer> b;
        for (const std::size_t n : {kSenders * 4, kSenders * 4 * 28, kSenders * 4, kSenders * 16, kSenders * 4, kSenders * 4, std::size_t(16)}) b.push_back(held_buffer(n));
        gloss_at = g.upload(std::vector<Glosses>{{b[0].a, b[1].a, b[2].a, b[3].a, b[4].a, b[5].a, b[6].a, U(kSenders - 1), float(real("sends")), num("ways"), float(real("lobes")), num("reads"), float(real("evenly"))}}), sent_count = b[6];
        g.once([&](VkCommandBuffer c) { for (int k : {0, 2, 3}) vkCmdFillBuffer(c, b[std::size_t(k)].b, 0, VK_WHOLE_SIZE, 0); });
      }
      Buffer set = g.upload(std::vector<One>{{lobes.a, num("rays"), num("follows"), num("still"), float(t.rec.height) / t.down0, num("held"), std::max(num("spots"), 1u), float(real("cones")), float(real("soft")), num("owns"), float(real("blurs")), num("nears"), num("guides"), num("hard"), float(real("cone")), num("shades"), std::max(num("clears"), 1u), gloss_at.a}});
      Buffer places = g.buffer(px * 16), parts = g.buffer(px * 144), planes = g.buffer(px * 192), sums = g.buffer(t.sums()), host = g.buffer(px * 192, true), quarters = g.buffer(px * 64), missed = g.buffer(16), hard = g.buffer(px * 4);
      const std::string fours = num("fours") ? "-DFOURS=1" : "";
      const int kPlanes = num("fours") ? 12 : 8;
      const auto one_push = [&](std::initializer_list<Address> a) { Push q = push(f, a); q.slot = t.top(f), q.p[7] = set.a; return q; };
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, parts.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, sums.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, missed.b, 0, VK_WHOLE_SIZE, 0); });
      pass("stands", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csStands", "", "one"), one_push({places.a, hard.a}), t.across(), t.down()); });
      if (num("behind")) {
        Push q = one_push({places.a, hard.a, 0, 0, 0, missed.a});
        q.x = num("behind") > 1 ? num("behind") : std::max(t.rec.height * 24 / 540, 1u);
        pass("behind", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csBehind", "", "one"), q, t.across(), t.down()); });
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, missed.b, counted.b, 1, &r); });
        times["pixels looked behind, 1000ths"].push_back(1000. * *static_cast<const U*>(counted.p) / double(px));
      }
      const bool exact = how == "exact";
      Buffer bs{}, two[2]{}, shine_ = g.buffer(px * kLight);
      if (!exact) {
        Buffer round = round_of(f);
        cells_for(f), closes(), g.write(cells_at, &cells, sizeof cells);
        Push q = one_push({own.vis.a, own.geo.a, 0, cells_at.a, shine_.a});
        q.seed = seed;
        {
          Buffer sent = g.buffer(px * num("rays") * 20);
          q.p[2] = sent.a, q.p[4] = 0;
          if (gloss_at.b) {  // what the rays will ask of the kept light, made first; then what has none is lit, or all of it again
            const auto senders = [&](VkCommandBuffer c, const char* k, Push u, std::size_t n) { const U groups = U((n + 63) / 64); if (n) t.run(c, t.kernel(k, "", "one"), u, std::min(groups, 4096u), (groups + 4095) / 4096); };
            std::string said;
            double took = 0;
            for (U turn = 0; turn < num("settle"); ++turn) {
              q.y = q.z = 1;
              pass("ask", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csOneRays", "", "one"), q, t.across(), t.down()); });
              q.p[4] = shine_.a, q.x = num("about");
              pass("ask", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csOneJoin", "", "one"), q, t.across(), t.down()); });
              q.p[4] = 0, q.x = q.y = q.z = 0;
              Push w = one_push({0, 0, 0, cells_at.a});
              pass("list", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, sent_count.b, 0, 16, 0), Gpu::barrier(c), senders(c, "csSenders", w, kSenders), Gpu::barrier(c); VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, sent_count.b, counted.b, 1, &r); });
              const U n = *static_cast<const U*>(counted.p);
              w.n = num("sendrays"), w.y = num("spreads");
              U part = 1u << 17;
              for (U done = 0; done < n;) {
                w.x = std::min(part, n - done), w.seed = done;
                const double ms = g.timed([&](VkCommandBuffer c) { senders(c, "csArrive", w, w.x); });
                took += ms, done += w.x;
                if (ms < 30) part *= 2; else if (ms > 100 && part > 4096) part /= 2;
              }
              g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, sent_count.b, counted.b, 1, &r); });
              said += " " + std::to_string(n / 1000) + " (" + std::to_string(static_cast<const U*>(counted.p)[1] / 1000) + ")";
              times["entries, 1000s"].push_back(n / 1000.);
              if (n < 1000) break;
            }
            std::printf("  %u new entries, 1000s (uneven):%s\n", f, said.c_str());
            times["send"].push_back(took), booked(f, took);
          }
          pass("one rays", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csOneRays", "", "one"), q, t.across(), t.down()); });
          q.p[4] = shine_.a, q.p[5] = quarters.a, q.x = num("about");
          pass("one join", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csOneJoin", fours, "one"), q, t.across(), t.down()); });
          g.free(sent);
        }
        two[0] = g.buffer(px * kLight), two[1] = g.buffer(px * kLight);
        U k = 0;
        for (const U apart : list("calm")) {
          Push w = push(f, {own.geo.a, k ? two[(k - 1) & 1].a : shine_.a, two[k & 1].a});
          w.n = apart, w.x = U(real("lobe") * 256), w.y = U(real("near") * 16);
          pass("calm", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csShineOver", "", "kept"), w, t.across(), t.down()); });
          ++k;
        }
        bs = g.upload(recs(f, {{{f, 1, round}, 1.f}, {{f, 1, k ? two[(k - 1) & 1] : shine_}, 1.f}}));
        cells_for(f), closes(), g.write(cells_at, &cells, sizeof cells);
      }
      double ms = 0;
      U each = exact ? 1 : 4;
      for (U done = 0; done < num("vrays");) {
        Push q = one_push({places.a, parts.a, bs.a, cells_at.a, quarters.a, hard.a});
        q.n = std::min(each, num("vrays") - done), q.seed = done, q.y = gloss_at.b != VK_NULL_HANDLE;
        const double took = g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csView", exact ? (fours.empty() ? "-DEXACT=1" : "-DEXACT=1 -DFOURS=1") : fours, "one"), q, t.across(), t.down()); });
        ms += took, done += q.n;
        if (took < 60) each *= 2; else if (took > 200 && each > 1) each /= 2;
      }
      times["view"].push_back(ms), booked(f, ms);
      pass("rest", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csRest", fours, "one"), one_push({places.a, parts.a, 0, 0, planes.a}), t.across(), t.down()); });
      const std::string file = out + "/" + name + "/" + std::to_string(t.stage.first + f);
      if (const std::string v = o.at("view"); !v.empty()) {  // the light and the discs of a view that lies in files
        static const char* names[] = {"near", "far", "discs", "mirror"};
        for (int k = 0; k < 4; ++k) { const auto b = read<U>(out + "/" + v + "/" + std::to_string(t.stage.first + f) + ".view." + names[k] + ".f32"); std::memcpy(static_cast<char*>(host.p) + std::size_t(k) * px * 16, b.data(), px * 16); }
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 64}; vkCmdCopyBuffer(c, host.b, planes.b, 1, &r); });
        if (!fours.empty()) {
          for (int k = 0; k < 4; ++k) { const auto b = read<U>(out + "/" + v + "/" + std::to_string(t.stage.first + f) + ".view.lamps" + std::to_string(k) + ".f32"); std::memcpy(static_cast<char*>(host.p) + std::size_t(k) * px * 16, b.data(), px * 16); }
          g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, px * 128, px * 64}; vkCmdCopyBuffer(c, host.b, planes.b, 1, &r); });
        }
      }
      const U chain = num("closed") && size > 0 ? num("chain") : 0;
      if (chain) cells_for(f), closes(), g.write(cells_at, &cells, sizeof cells);
      pass("shift", f, [&](VkCommandBuffer c) { Push q = one_push({places.a, 0, 0, chain ? cells_at.a : 0, planes.a}); q.x = chain; t.run(c, t.kernel("csShift", chain ? "-DCHAIN=1" : "", "one"), q, t.across(), t.down()); });
      if (const U reach = num("carry")) {  // the frames about, from their views' files (view=), which NAME+calm has cleaned
        static const char* names[] = {"near", "far", "discs", "mirror", "shift", "own", "under", "paint"};
        const auto load = [&](const std::string& v, U f2, int n) {
          Buffer b = g.buffer(px * 16 * std::size_t(n));
          for (int k = 0; k < n; ++k) { const auto x = read<U>(out + "/" + v + "/" + std::to_string(t.stage.first + f2) + ".view." + names[k] + ".f32"); std::memcpy(static_cast<char*>(host.p) + std::size_t(k) * px * 16, x.data(), px * 16); }
          g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 16 * std::size_t(n)}; vkCmdCopyBuffer(c, host.b, b.b, 1, &r); });
          return b;
        };
        const std::string v = o.at("view");
        // calmed=1: what is carried, and what it is laid on, are the views as the denoiser left them.
        const auto lay_over = [&](const Buffer& from, const Buffer& to) { g.once([&](VkCommandBuffer c) { for (const std::size_t k : {std::size_t(0), std::size_t(1), std::size_t(3)}) { VkBufferCopy r{k * px * 16, k * px * 16, px * 16}; vkCmdCopyBuffer(c, from.b, to.b, 1, &r); } }); };
        Buffer mine = load(v + "+calm", f, 4), carried = g.buffer(px * 32), worth = g.buffer(16);
        g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, carried.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, worth.b, 0, VK_WHOLE_SIZE, 0); });
        if (num("calmed")) lay_over(mine, planes);
        for (U f2 = f > reach ? f - reach : 0; f2 <= std::min(f + reach, last); ++f2) {
          if (f2 == f || !std::filesystem::exists(out + "/" + v + "/" + std::to_string(t.stage.first + f2) + ".view.near.f32")) continue;
          Buffer clean = load(v + "+calm", f2, 4), whole = load(v, f2, 8);
          if (num("calmed")) lay_over(clean, whole);
          Push q = one_push({carried.a, mine.a, clean.a, 0, whole.a});
          q.x = f2, q.y = U(real("near") * 256), q.z = num("moves");
          pass("carry", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csCarry", "", "one"), q, t.across(), t.down()); });
          g.free(clean), g.free(whole);
        }
        pass("carried", f, [&](VkCommandBuffer c) { Push q = one_push({carried.a, 0, 0, 0, planes.a, worth.a}); q.y = num("others"); t.run(c, t.kernel("csCarried", "", "one"), q, t.across(), t.down()); });
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, worth.b, host.b, 1, &r); });
        times["frames that count, what stays"].push_back(1 + static_cast<const U*>(host.p)[0] / 16. / double(px)), times["frames that count, what is mirrored"].push_back(1 + static_cast<const U*>(host.p)[1] / 16. / double(px));
        g.free(mine), g.free(carried), g.free(worth);
      }
      if (num("files")) {
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 16 * std::size_t(kPlanes)}; vkCmdCopyBuffer(c, planes.b, host.b, 1, &r); });
        static const char* names[] = {"near", "far", "discs", "mirror", "shift", "own", "under", "paint", "lamps0", "lamps1", "lamps2", "lamps3"};
        for (int k = num("files") == 2 ? 4 : 0; k < kPlanes; ++k) write(file + ".view." + names[k] + ".f32", static_cast<const char*>(host.p) + std::size_t(k) * px * 16, px * 16);
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 16}; vkCmdCopyBuffer(c, places.b, host.b, 1, &r); });
        write(file + ".view.places.f32", host.p, px * 16);
      }
      const bool by_closed = num("closed") && size > 0;
      if (by_closed) cells_for(f), closes(), g.write(cells_at, &cells, sizeof cells);
      for (const std::string& kind : split(o.at("looks"), '/')) {  // all; lens: the shutter's middle alone; stuck: what is mirrored stays on what mirrors it; sharp: neither lens nor shutter
        g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sums.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, missed.b, 0, VK_WHOLE_SIZE, 0); });
        ms = 0;
        for (U done = 0; done < num("look"); done += 16) {
          Push q = one_push({sums.a, 0, 0, by_closed ? cells_at.a : 0, planes.a, missed.a});
          q.n = std::min(16u, num("look") - done), q.seed = done, q.x = (kind == "stuck" ? 1 : 0) | (kind.ends_with("rays") ? 2 : 0), q.y = kind == "sharp", q.z = kind.starts_with("lens") || kind == "sharp";
          ms += g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csLook", std::string(by_closed ? "-DCLOSED=1" : "") + (by_closed && !fours.empty() ? " " : "") + fours, "one"), q, t.across(), t.down()); });
        }
        times["look " + kind].push_back(ms);
        Push q{};
        q.p[0] = sums.a, q.p[1] = shown.a;
        g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csShow"), q, U((px + 63) / 64)), Gpu::barrier(c); VkBufferCopy r{0, 0, px * 12}, r2{0, px * 12, 16}; vkCmdCopyBuffer(c, shown.b, back.b, 1, &r), vkCmdCopyBuffer(c, missed.b, back.b, 1, &r2); });
        const U* m = reinterpret_cast<const U*>(static_cast<const char*>(back.p) + px * 12);
        times["unseen by " + kind + ", 1000ths"].push_back(1000. * m[1] / std::max(double(m[0]), 1.));
        times["mirrored outside by " + kind + ", 1000ths"].push_back(1000. * m[2] / std::max(double(m[0]), 1.));
        const std::string dir = out + "/" + name + "+" + kind;
        std::filesystem::create_directories(dir);
        const U b = t.margin, w = t.rec.width - 2 * b, h = t.rec.height - 2 * b;
        std::vector<float> cut(std::size_t(w) * h * 3);
        for (U y = 0; y < h; ++y) std::memcpy(cut.data() + std::size_t(y) * w * 3, static_cast<const float*>(back.p) + (std::size_t(y + b) * t.rec.width + b) * 3, w * 12);
        write(dir + "/" + std::to_string(t.stage.first + f) + ".f32", cut.data(), cut.size() * 4);
      }
      for (Buffer* b : {&set, &places, &parts, &planes, &sums, &host, &missed, &shine_, &quarters}) g.free(*b);
      if (bs.b) g.free(bs), g.free(two[0]), g.free(two[1]);
      goto let_go;
    }
    if (const U samples = num("samples")) {
      auto mine = keep(f);
      auto of = about(f);
      if (f % every) for (const Lit& l : mine) of.push_back({l, 1.f});
      const std::vector<Rec> r = recs(f, of);
      cells_for(f), closes(), g.write(cells_at, &cells, sizeof cells);
      Buffer rs = g.upload(r), sums = g.buffer(t.sums()), bright = g.buffer(px * 12), aux = num("aux") ? g.buffer(px * 24) : Buffer{};
      if (aux.b) g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, aux.b, 0, VK_WHOLE_SIZE, 0); });
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sums.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, bright.b, 0, VK_WHOLE_SIZE, 0); });
      double ms = 0, taken = samples;
      const U most = std::max(samples, num("most"));
      const auto take = [&](U done, U upto, std::size_t many) {
        const U part = U(std::clamp<std::size_t>((num("closed") ? 2000000 : 8000000) / std::max<std::size_t>(many, 1), 1, 64));
        for (; done < upto; done += part) {
          Push q = push(f, {sums.a, bright.a, rs.a, cells_at.a, listed.a, aux.a});
          q.slot = t.top(f), q.n = std::min(part, upto - done), q.seed = done, q.x = U(r.size()), q.y = U(many), q.z = most;
          ms += g.timed([&](VkCommandBuffer c) { if (many < px) kept_row(c, "csFilm", q, many, 1, "-DLISTED=1"); else t.run(c, t.kernel("csFilm", "", "kept"), q, t.across(), t.down()); });
        }
      };
      if (num("shine")) {
        Buffer round = round_of(f), two[2] = {g.buffer(px * kLight), g.buffer(px * kLight)}, lit_ = shine(f, U(ssteps.size()));
        U k = 0;
        for (const U apart : calm) {
          Push q = push(f, {own.geo.a, k ? two[(k - 1) & 1].a : lit_.a, two[k & 1].a});
          q.n = apart, q.x = U(real("lobe") * 256), q.y = U(real("near") * 16);
          pass("calm", f, [&](VkCommandBuffer c) { t.run(c, t.kernel("csShineOver", "", "kept"), q, t.across(), t.down()); });
          ++k;
        }
        const std::vector<Rec> both = recs(f, {{{f, 1, round}, 1.f}, {{f, 1, k ? two[(k - 1) & 1] : lit_}, 1.f}});
        Buffer bs = g.upload(both);
        cells_for(f), g.write(cells_at, &cells, sizeof cells);
        const U part = U(std::clamp<std::size_t>(32000000 / px, 1, 64));
        pass("clear", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, count.b, 0, 16, 0); });
        for (U done = 0; done < samples; done += part) {
          Push q = push(f, {sums.a, bright.a, bs.a, cells_at.a, 0, aux.a, 0, count.a});
          q.slot = t.top(f), q.n = std::min(part, samples - done), q.seed = done, q.x = U(real("slack") * 256), q.y = sharp, q.z = samples;
          ms += g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csResolve", "", "kept"), q, t.across(), t.down()); });
        }
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, count.b, counted.b, 1, &r); });
        times["samples without light, 1000ths"].push_back(1000. * *static_cast<const U*>(counted.p) / double(samples) / double(px));
        for (Buffer* b : {&two[0], &two[1], &bs}) g.free(*b);
      } else take(0, samples, px);
      for (U have = samples; have < most; have *= 2) {
        Push q = push(f, {0, bright.a, 0, 0, listed.a, count.a});
        q.y = U(real("error") * 1024);
        pass("ask", f, [&](VkCommandBuffer c) { vkCmdFillBuffer(c, count.b, 0, 16, 0), Gpu::barrier(c), t.run(c, t.kernel("csAsk", "", "kept"), q, t.across(), t.down()), Gpu::barrier(c); VkBufferCopy r{0, 0, 16}; vkCmdCopyBuffer(c, count.b, counted.b, 1, &r); });
        const U n = *static_cast<const U*>(counted.p);
        if (!n) break;
        if (n < px) take(have, 2 * have, n); else take(have, 2 * have, px);
        taken += double(n) * have / double(px);
      }
      times["samples a pixel"].push_back(taken);
      times["samples"].push_back(ms), booked(f, ms);
      Push q{};
      q.p[0] = sums.a, q.p[1] = shown.a;
      g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csShow"), q, U((px + 63) / 64)), Gpu::barrier(c); VkBufferCopy r{0, 0, px * 12}; vkCmdCopyBuffer(c, shown.b, back.b, 1, &r); });
      write(out + "/" + name + "/" + std::to_string(t.stage.first + f) + ".f32", back.p, px * 12);
      if (aux.b) {
        // For denoise.py: the light of each part of a pixel, and what the denoiser is told (sums over the samples).
        Buffer host = g.buffer(std::max(t.sums(), px * 24), true);
        const std::string file = out + "/" + name + "/" + std::to_string(t.stage.first + f);
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, t.sums()}; vkCmdCopyBuffer(c, sums.b, host.b, 1, &r); }), write(file + ".sum", host.p, t.sums());
        g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * 24}; vkCmdCopyBuffer(c, aux.b, host.b, 1, &r); }), write(file + ".aux", host.p, px * 24);
        g.free(host), g.free(aux);
      }
      g.free(rs), g.free(sums), g.free(bright);
      goto let_go;
    }
    {
    const std::string file_of = refs + "/" + std::to_string(f);
    if (std::filesystem::exists(file_of)) {
      const auto v = read<U>(file_of);
      std::memcpy(back.p, v.data(), px * kSum);
      g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * kSum}; vkCmdCopyBuffer(c, back.b, sum.b, 1, &r); });
    } else {
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0); });
      for (U done = 0; done < ref; done += 64) {
        Push q = push(f, {own.vis.a, sum.a});
        q.slot = t.top(f), q.n = std::min(64u, ref - done), q.seed = 0x40000000u + done;
        g.once([&](VkCommandBuffer c) { over2(c, "csLight", q, 1); });
      }
      g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, px * kSum}; vkCmdCopyBuffer(c, sum.b, back.b, 1, &r); });
      write(file_of + ".new", back.p, px * kSum), std::filesystem::rename(file_of + ".new", file_of);
    }
    const auto show = [&](Address light, bool mirrored, const std::string& to_) {
      Push q = push(f, {own.vis.a, light, sum.a, shown.a});
      q.y = mirrored;
      g.once([&](VkCommandBuffer c) { over2(c, "csPicture", q, 1), Gpu::barrier(c); VkBufferCopy r{0, 0, px * 12}; vkCmdCopyBuffer(c, shown.b, back.b, 1, &r); });
      write(to_, back.p, px * 12);
    };
    const std::string file = "/" + std::to_string(t.stage.first + f) + ".f32";
    if (!std::filesystem::exists(out + "/ref" + file)) show(0, true, out + "/ref" + file);
    if (name == "ref") continue;
    std::vector<std::pair<Lit, float>> of;
    if (every) {
      auto mine = keep(f);
      of = about(f);
      if (f % every) for (const Lit& l : mine) of.push_back({l, 1.f});
    }
    if (changes) {
      Buffer d = changed(f, U(csteps.size()));
      const Buffer views_light = change_base[f];
      Buffer e = cover.empty() ? d : filtered("change over", f, 1, d, cover);
      Buffer b = g.buffer(px * kLight);
      pass("add", f, [&](VkCommandBuffer c) { row(c, "csAdd", push(f, {views_light.a, e.a, 0, b.a}), px, 1); });
      show(b.a, o.at("mirrored") == "ref", out + "/" + name + file);
      if (!cover.empty()) g.free(e);
      g.free(b);
      goto let_go;
    }
    {
    if (raw) of.push_back({{f, 1, level(f, U(steps.size()))}, 1.f});
    if (of.empty()) fail("a film of no paths");
    const bool plain = of.size() == 1 && of[0].first.frame == f && of[0].first.scale == 1;
    Buffer b = plain ? of[0].first.light : joined("join", f, of, every && !raw);
    Buffer e = over.empty() ? b : filtered("over", f, 1, b, over);
    show(e.a, o.at("mirrored") == "ref", out + "/" + name + file);
    if (!over.empty()) g.free(e);
    if (!plain) g.free(b);
    }
    }
  let_go:
    // What is no longer read is let go.
    U reach = 0;
    for (const U d : steps) reach += d;
    for (const U d : csteps) reach += d;
    for (const U d : ssteps) reach += d;
    for (auto i = rounds.begin(); i != rounds.end();) if (i->first + reach < f + 1) g.free(i->second), i = rounds.erase(i); else ++i;
    for (auto i = shines.begin(); i != shines.end();) if (i->first.first + reach < f + 1) g.free(i->second), i = shines.erase(i); else ++i;
    for (auto i = change.begin(); i != change.end();) if (i->first.first + reach < f + 1) g.free(i->second), i = change.erase(i); else ++i;
    for (auto i = change_base.begin(); i != change_base.end();) if (i->first + reach < f + 1) g.free(i->second), i = change_base.erase(i); else ++i;
    for (auto i = window.begin(); i != window.end();) if (i->first.first + reach < f + 1) g.free(i->second), i = window.erase(i); else ++i;
    for (auto i = kept.begin(); i != kept.end();) if (i->first + level_of(i->first) <= f + 1) { for (Lit& l : i->second) g.free(l.light); i = kept.erase(i); } else ++i;
    for (auto i = views.begin(); i != views.end();) if (i->first.first + std::max(reach, every) < f) g.free(i->second.vis), g.free(i->second.geo), i = views.erase(i); else ++i;
  }
  for (auto& [k, b] : window) g.free(b);
  for (auto& [k, b] : change) g.free(b);
  for (auto& [k, b] : shines) g.free(b);
  for (auto& [k, b] : rounds) g.free(b);
  for (auto& [k, b] : change_base) g.free(b);
  for (auto& [k, v] : kept) for (Lit& l : v) g.free(l.light);
  for (auto& [k, v] : views) g.free(v.vis), g.free(v.geo);
  for (Buffer& b : held) g.free(b);
  for (auto& [k, b] : cell_light) g.free(b);
  if (size > 0) g.free(cell_counted);
  for (Buffer* b : {&sum, &shown, &back, &count, &counted, &listed, &mending}) g.free(*b);
  const double frames = to - from + 1;
  std::printf("{\"film\":\"%s\",\"frames\":%.0f,\"paths_a_pixel_a_frame\":%.2f,\"ms_a_frame\":%.3f", name.c_str(), frames, traced / frames / double(px), spent / frames);
  for (auto& [k, v] : times) { double all = 0; for (double x : v) all += x; std::sort(v.begin(), v.end()); std::printf(",\"%s\":[%.3f,%zu]", k.c_str(), all / double(v.size()), v.size()); }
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
    else if (what == "moves") moves(t, argv[3], rest);
    else fail("no such command: " + what);
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-film-light: %s\n", e.what());
  return 1;
}
