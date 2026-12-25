// pld-clear-solids: clear solids that bend light, drawn exactly and by the forms that are tried, over a stage (../film-light/stage.md).
//
//   pld-clear-solids STAGE WIDTHxHEIGHT OUT COMMAND...
//
// exact:NAME,FRAMES,PATHS,MORE[,blur]    the converged picture, of PATHS a pixel and where something clear shows of MORE, sharp at the shutter's middle, or with lens and shutter: OUT/NAME/F.f32 (encoded), F.sums (its parts, for `form`), F.share (how much of a pixel is clear)
// view:NAME,FRAMES,PATHS            the same view without the clear things: OUT/NAME/F.view
// form:NAME,FRAMES,exact=NAME,view=NAME,key=value...   the clear things by a form (struct Form in clear.slang), all else from the exact picture
// A pause: while ~/clear-solids/pause exists nothing is sent to the card.
#define main pld_film_light_main
#include "light.cpp"
#undef main
#include <chrono>
#include <thread>

namespace {
constexpr U kMid = 63;
struct Exact { float solid[4], clear[4], shown[4]; };
struct Settled { float matte[3], n, mirrored[3], z; U body, normal; };
struct Form { Address view, counts; U faces, splits, weaker, ends, places, lobes, taps, pad; float least, slack; U cut; float around[3]; };
static_assert(sizeof(Settled) == 40 && sizeof(Form) == 72);

void waits() { while (std::filesystem::exists(env("HOME") + "/clear-solids/pause")) std::this_thread::sleep_for(std::chrono::seconds(2)); }

struct Clear {
  Tracer& t;
  Gpu& g;
  Structure mid;
  U mid_of = ~0u, moment;
  double mid_ms = 0;
  explicit Clear(Tracer& t_) : t(t_), g(t_.g), moment(t_.stage.moments / 2) { ranks(); }

  // The smaller body counts where two clear ones overlap.
  void ranks() {
    const std::size_t n = t.stage.bodies.size();
    const auto vertices = read<std::array<float, 8>>(t.stage.dir + "/vertices.bin");
    bool changed = false;
    for (std::size_t b = 0; b < n; ++b) {
      auto& m = t.stage.materials[t.stage.bodies[b].material];
      if (!(m[12] > 0) || m[30] > 0) continue;
      const Shape& s = t.stage.shapes[t.stage.wears[b]];
      float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
      for (U k = 0; k < s.vertices; ++k) for (int a = 0; a < 3; ++a) lo[a] = std::min(lo[a], vertices[s.first_vertex + k][std::size_t(a)]), hi[a] = std::max(hi[a], vertices[s.first_vertex + k][std::size_t(a)]);
      const auto& pose = t.stage.poses[b];
      const double turn = std::abs(pose[0] * (pose[5] * pose[10] - pose[6] * pose[9]) - pose[1] * (pose[4] * pose[10] - pose[6] * pose[8]) + pose[2] * (pose[4] * pose[9] - pose[5] * pose[8]));
      const double size = double(hi[0] - lo[0]) * (hi[1] - lo[1]) * (hi[2] - lo[2]) * turn;
      for (U f = 0; f < t.stage.frames; ++f) t.stage.materials[f * n + t.stage.bodies[b].material][30] = float(1 / std::max(size, 1e-30));
      changed = true;
    }
    if (changed) { t.holds.push_back(g.upload(t.stage.materials)); t.set([&](SceneRec& r) { r.materials = t.holds.back().a; }); }
  }
  // The scene at the shutter's middle, solids and clear bodies apart by mask.
  void middle(U frame) {
    if (mid_of == frame) return;
    g.free(mid);
    const std::size_t n = t.stage.bodies.size();
    std::vector<VkAccelerationStructureInstanceKHR> all;
    for (std::size_t b = 0; b < n; ++b) {
      const std::size_t at = (std::size_t(frame) * t.stage.moments + moment) * n + b;
      if (t.stage.wears[at] == ~0u) continue;
      const auto& m = t.stage.materials[frame * n + t.stage.bodies[b].material];
      const U flags = t.stage.bodies[b].flags;
      VkAccelerationStructureInstanceKHR i{};
      std::memcpy(&i.transform, t.stage.poses[at].data(), 48);
      i.instanceCustomIndex = U(b), i.mask = m[12] > 0 ? 0xbf : 0x7f;
      i.flags = ((m[11] >= 1 && (flags & 6u) == 2u) ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR) | VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR | ((flags & 1u) ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0);
      i.accelerationStructureReference = t.shapes[t.stage.wears[at]].a;
      all.push_back(i);
    }
    Buffer list = g.upload(all);
    VkAccelerationStructureGeometryKHR a{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, nullptr, VK_GEOMETRY_TYPE_INSTANCES_KHR, {}, 0};
    a.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, nullptr, VK_FALSE, {list.a}};
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, nullptr, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
                                                     VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &a, nullptr, {}};
    VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    const U count = U(all.size());
    g.vkGetAccelerationStructureBuildSizesKHR(g.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &count, &z);
    mid = g.structure(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, z.accelerationStructureSize);
    Buffer work = g.buffer(z.buildScratchSize + 256);
    info.dstAccelerationStructure = mid.s, info.scratchData.deviceAddress = (work.a + 255) / 256 * 256;
    const VkAccelerationStructureBuildRangeInfoKHR range{count, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
    mid_ms = g.timed([&](VkCommandBuffer c) { g.vkCmdBuildAccelerationStructuresKHR(c, 1, &info, &ranges); });
    g.free(work), g.free(list), g.bind(kMid, mid.s), mid_of = frame;
  }
  VkPipeline kernel(const std::string& entry, const std::string& defines = "") { return t.kernel(entry, defines, "clear"); }

  // A kernel over the picture in bands and parts of `total`, none longer than about 0.12 s. Returns ms.
  double pieces(VkPipeline k, Push p, U total, const std::function<void()>& after = {}) {
    double ms = 0;
    U each = 1, rows = std::max(1u, t.down() / 8);
    for (U done = 0; done < total;) {
      const U n = std::min(each, total - done);
      double most = 0;
      for (U row = 0; row < t.down(); row += rows) {
        waits();
        Push q = p;
        q.n = n, q.seed = p.seed + done, q.z = row * 8;
        const double took = g.timed([&](VkCommandBuffer c) { t.run(c, k, q, t.across(), std::min(rows, t.down() - row)); });
        ms += took, most = std::max(most, took);
      }
      done += n;
      if (after) after();
      if (most < 45) { if (rows < t.down()) rows = std::min(t.down(), rows * 2); else each *= 2; }
      else if (most > 130) { if (each > 1) each /= 2; else rows = std::max(1u, rows / 2); }
    }
    return ms;
  }
  Buffer fetched(Buffer& from, std::size_t n) {
    Buffer back = g.buffer(n, true);
    g.once([&](VkCommandBuffer c) { VkBufferCopy r{0, 0, n}; vkCmdCopyBuffer(c, from.b, back.b, 1, &r); });
    return back;
  }
  void put(const std::string& path, Buffer& from, std::size_t n) { Buffer b = fetched(from, n); write(path + ".new", b.p, n), std::filesystem::rename(path + ".new", path), g.free(b); }

  void exact(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    const U paths = U(std::stoul(a.at(2))), more = U(std::stoul(a.at(3)));
    const bool blur = a.size() > 4 && a[4] == "blur";
    const std::size_t parts = t.pixels() * t.places * t.places, bytes = parts * sizeof(Exact);
    std::filesystem::create_directories(out + "/" + a[0]);
    Buffer sum{}, shown = g.buffer(t.pixels() * 12), share = g.buffer(t.pixels() * 4);
    for (U f = from; f <= to; ++f) {
      const std::string name = out + "/" + a[0] + "/" + std::to_string(t.stage.first + f);
      if (std::filesystem::exists(name + ".share")) continue;
      if (!sum.b) sum = g.buffer(bytes);
      Push p{};
      p.frame = f, p.moment = moment, p.y = !blur, p.p[0] = sum.a;
      if (blur) t.forget(), p.slot = t.top(f); else middle(f);
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0); });
      double ms = pieces(kernel("csExact"), p, paths);
      if (more > paths) { p.x = 1, p.seed = paths; ms += pieces(kernel("csExact"), p, more - paths); }
      Push q{};
      q.p[0] = sum.a, q.p[1] = shown.a, q.p[3] = share.a;
      g.once([&](VkCommandBuffer c) { t.run(c, kernel("csDevelop"), q, t.across(), t.down()); });
      put(name + ".f32", shown, t.pixels() * 12);
      if (!blur) keep(name + ".sums", sum, bytes);
      put(name + ".share", share, t.pixels() * 4);
      std::printf("{\"exact\":\"%s\",\"frame\":%u,\"paths\":%u,\"s\":%.1f}\n", a[0].c_str(), f, more, ms / 1000), std::fflush(stdout);
    }
    g.free(sum), g.free(shown), g.free(share);
  }
  // The sums of the pixels that hold something clear, as means in half precision; the others' places are only needed as the finished picture.
  static std::uint16_t half(float v) { return std::bit_cast<std::uint16_t>(static_cast<_Float16>(std::min(v, 65000.f))); }
  static float whole(std::uint16_t v) { return float(std::bit_cast<_Float16>(v)); }
  void keep(const std::string& path, Buffer& sum, std::size_t bytes) {
    Buffer b = fetched(sum, bytes);
    const Exact* e = static_cast<const Exact*>(b.p);
    const U n = t.places * t.places;
    std::vector<U> index;
    std::vector<std::array<std::uint16_t, 11>> kept;
    for (U i = 0; i < t.pixels(); ++i) {
      bool any = false;
      for (U k = 0; k < n; ++k) any |= e[i * n + k].clear[3] > 0;
      if (!any) continue;
      index.push_back(i);
      for (U k = 0; k < n; ++k) {
        const Exact& x = e[i * n + k];
        const float all = std::max(x.shown[3], 1.f), s = std::max(x.solid[3], 1.f), c = std::max(x.clear[3], 1.f);
        kept.push_back({half(x.solid[0] / s), half(x.solid[1] / s), half(x.solid[2] / s), half(x.solid[3] / all), half(x.clear[0] / c), half(x.clear[1] / c), half(x.clear[2] / c), half(x.clear[3] / all), half(x.shown[0] / all), half(x.shown[1] / all), half(x.shown[2] / all)});
      }
    }
    std::ofstream o(path, std::ios::binary);
    const U count = U(index.size());
    o.write(reinterpret_cast<const char*>(&count), 4), o.write(reinterpret_cast<const char*>(index.data()), std::streamsize(count) * 4), o.write(reinterpret_cast<const char*>(kept.data()), std::streamsize(kept.size() * 22));
    g.free(b);
  }
  Buffer sums(const std::string& path, std::vector<U>& index) {
    std::ifstream in(path, std::ios::binary);
    if (!in) fail("no " + path);
    const U n = t.places * t.places;
    U count = 0;
    in.read(reinterpret_cast<char*>(&count), 4), index.resize(count), in.read(reinterpret_cast<char*>(index.data()), std::streamsize(count) * 4);
    std::vector<std::array<std::uint16_t, 11>> kept(std::size_t(count) * n);
    in.read(reinterpret_cast<char*>(kept.data()), std::streamsize(kept.size() * 22));
    std::vector<Exact> e(t.pixels() * n, Exact{});
    for (U j = 0; j < count; ++j) for (U k = 0; k < n; ++k) {
      const auto& x = kept[std::size_t(j) * n + k];
      Exact& y = e[std::size_t(index[j]) * n + k];
      constexpr float all = 4096;
      for (int a = 0; a < 3; ++a) y.solid[a] = whole(x[std::size_t(a)]) * whole(x[3]) * all, y.clear[a] = whole(x[std::size_t(4 + a)]) * whole(x[7]) * all, y.shown[a] = whole(x[std::size_t(8 + a)]) * all;
      y.solid[3] = whole(x[3]) * all, y.clear[3] = whole(x[7]) * all, y.shown[3] = all;
    }
    return g.upload(e);
  }

  void view(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    std::filesystem::create_directories(out + "/" + a[0]);
    Buffer v = g.buffer(t.pixels() * sizeof(Settled));
    for (U f = from; f <= to; ++f) {
      const std::string name = out + "/" + a[0] + "/" + std::to_string(t.stage.first + f) + ".view";
      if (std::filesystem::exists(name)) continue;
      middle(f);
      Push p{};
      p.frame = f, p.moment = moment, p.p[0] = v.a;
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, v.b, 0, VK_WHOLE_SIZE, 0); });
      const double ms = pieces(kernel("csSettle"), p, U(std::stoul(a.at(2))));
      put(name, v, t.pixels() * sizeof(Settled));
      std::printf("{\"view\":\"%s\",\"frame\":%u,\"s\":%.1f}\n", a[0].c_str(), f, ms / 1000), std::fflush(stdout);
    }
    g.free(v);
  }

  void form(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    std::map<std::string, std::string> o{{"exact", "exact"}, {"view", "view"}, {"faces", "8"}, {"splits", "0"}, {"weaker", "1"}, {"ends", "1"}, {"places", "4"}, {"lobes", "16"}, {"taps", "1"}, {"least", "0.002"}, {"slack", "0.01"}, {"cut", "0"}, {"paths", "64"}, {"again", "0"}};
    for (std::size_t k = 2; k < a.size(); ++k) { const auto e = a[k].find('='); if (e == std::string::npos || !o.contains(a[k].substr(0, e))) fail("form does not take " + a[k]); o[a[k].substr(0, e)] = a[k].substr(e + 1); }
    const auto num = [&](const char* k) { return U(std::stoul(o.at(k))); };
    std::filesystem::create_directories(out + "/" + a[0]);
    Buffer counts = g.buffer(64), light = g.buffer(t.pixels() * num("places") * 16), shown = g.buffer(t.pixels() * 12);
    std::vector<double> all(16, 0.0);
    double rows = 0;
    for (U f = from; f <= to; ++f) {
      const std::string number = std::to_string(t.stage.first + f), name = out + "/" + a[0] + "/" + number;
      if (std::filesystem::exists(name + ".f32") && !num("again")) continue;
      middle(f);
      std::vector<U> index;
      const auto settled = read<Settled>(out + "/" + o["view"] + "/" + number + ".view");
      Buffer sum = sums(out + "/" + o["exact"] + "/" + number + ".sums", index), v = g.upload(settled);
      float around[3] = {0, 0, 0};
      for (const Settled& x : settled) for (int k = 0; k < 3; ++k) around[k] += std::min((x.matte[k] + x.mirrored[k]) / std::max(x.n, 1.f), 4.f) / float(settled.size());
      Buffer rec = g.upload(std::vector<Form>{{v.a, counts.a, num("faces"), num("splits"), num("weaker"), num("ends"), num("places"), num("lobes"), num("taps"), 0, std::stof(o["least"]), std::stof(o["slack"]), num("cut"), {around[0], around[1], around[2]}}});
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, light.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, counts.b, 0, VK_WHOLE_SIZE, 0); });
      Push p{};
      p.frame = f, p.moment = moment, p.p[0] = light.a, p.p[7] = rec.a, p.x = 1;
      pieces(kernel("csForm"), p, 1);  // one path an end: what is met is counted
      Buffer c = fetched(counts, 64);
      for (U k = 0; k < 16; ++k) all[k] += static_cast<const float*>(c.p)[k];
      g.free(c);
      g.once([&](VkCommandBuffer c2) { vkCmdFillBuffer(c2, light.b, 0, VK_WHOLE_SIZE, 0); });
      p.x = 0;
      // Every dispatch adds a whole estimate: so many of them, each of up to 64 paths an end.
      U part = 1, done = 0, turns = 0;
      const U paths = num("paths");
      double ms = 0;
      U bands = std::max(1u, t.down() / 8);
      while (done < paths) {
        const U n = std::min(part, paths - done);
        double most = 0;
        for (U row = 0; row < t.down(); row += bands) {
          waits();
          Push q = p;
          q.n = n, q.seed = done, q.z = row * 8;
          const double took = g.timed([&](VkCommandBuffer c2) { t.run(c2, kernel("csForm"), q, t.across(), std::min(bands, t.down() - row)); });
          most = std::max(most, took), ms += took;
        }
        done += n, ++turns;
        if (most < 45 && bands < t.down()) bands = std::min(t.down(), bands * 2); else if (most < 45 && turns > 2) part = std::min(part * 2, 64u);
      }
      Push q{};
      q.p[0] = sum.a, q.p[1] = shown.a, q.p[2] = light.a, q.x = num("places");
      // The turns' estimates to their mean, which csDevelop reads: every place was added to `turns` times.
      Push m{};
      m.p[0] = light.a, m.x = U(t.pixels() * num("places"));
      g.once([&](VkCommandBuffer c2) { const U groups = (m.x + 63) / 64; t.run(c2, kernel("csOwn"), m, std::min(groups, 4096u), (groups + 4095) / 4096), Gpu::barrier(c2), t.run(c2, kernel("csDevelop"), q, t.across(), t.down()); });
      // Pixels without anything clear are the exact picture's.
      Buffer s = fetched(shown, t.pixels() * 12);
      auto picture = read<float>(out + "/" + o["exact"] + "/" + number + ".f32");
      const float* own = static_cast<const float*>(s.p);
      for (U i : index) for (int x = 0; x < 3; ++x) picture[i * 3 + U(x)] = own[i * 3 + U(x)];
      write(name + ".f32", picture.data(), picture.size() * 4);
      g.free(s), g.free(sum), g.free(v), g.free(rec), rows += ms;
    }
    static const char* names[] = {"sky", "lamps", "seen", "off", "hidden", "cut", "left", "rays", "places", "", "ends", "turned"};
    std::printf("{\"form\":\"%s\"", a[0].c_str());
    if (all[8] > 0) for (int k : {0, 2, 3, 4, 11, 5, 6, 7, 10}) std::printf(",\"%s\":%.4f", names[k], all[std::size_t(k)] / all[8]);
    std::printf(",\"clear\":%.4f,\"s\":%.1f}\n", all[8] / double(t.pixels()) / num("places") / (to - from + 1), rows / 1000), std::fflush(stdout);
    g.free(counts), g.free(light), g.free(shown);
  }
};
}  // namespace

int main(int argc, char** argv) try {
  if (argc < 5) fail("usage: pld-clear-solids STAGE WIDTHxHEIGHT OUT COMMAND...");
  U w, h;
  if (std::sscanf(argv[2], "%ux%u", &w, &h) != 2) fail("a size, WIDTHxHEIGHT");
  Gpu g;
  Tracer t(g, argv[1], w, h);
  Clear c(t);
  std::filesystem::create_directories(argv[3]);
  for (int i = 4; i < argc; ++i) {
    const std::string s = argv[i], what = s.substr(0, s.find(':'));
    const auto rest = split(s.substr(what.size() + 1), ',');
    if (what == "exact") c.exact(argv[3], rest);
    else if (what == "view") c.view(argv[3], rest);
    else if (what == "form") c.form(argv[3], rest);
    else fail("no such command: " + what);
  }
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-clear-solids: %s\n", e.what());
  return 1;
}
