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
constexpr U kMid = 63, kInner = 62;
struct Exact { float solid[4], clear[4], shown[4]; };
struct Settled { float lamps[3], n, mirrored[3], z; U body, normal; float round[3], colour[3], share[3]; };
struct Form { Address lobes, one, view, counts; U faces, splits, weaker, ends, places, dull, taps, pad; float least, slack; U cut; float around[3]; Address fills; };
static_assert(sizeof(Settled) == 76 && sizeof(Form) == 96);

void waits() { while (std::filesystem::exists(env("HOME") + "/clear-solids/pause")) std::this_thread::sleep_for(std::chrono::seconds(2)); }

struct Clear {
  Tracer& t;
  Gpu& g;
  Structure mid, inside;
  U mid_of = ~0u, moment;
  double mid_ms = 0;
  Buffer lobes{};
  explicit Clear(Tracer& t_) : t(t_), g(t_.g), moment(t_.stage.moments / 2) { ranks(), table(); }
  void table() {
    std::ifstream in(env("SHADERS", ".") + "/lobe_table.txt");
    std::vector<std::uint16_t> v;
    std::string word;
    std::getline(in, word);
    while (in >> word) v.push_back(std::uint16_t(std::stoul(word, nullptr, 16)));
    if (v.size() != 8192) fail("the lobes' table");
    lobes = g.upload(v);
  }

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
  // Whether a solid stands in a clear body: a twentieth of its box lies in the body's.
  std::vector<std::array<float, 6>> boxes;  // by shape
  std::array<float, 6> placed(std::size_t b, std::size_t at) {
    if (boxes.empty()) {
      const auto v = read<std::array<float, 8>>(t.stage.dir + "/vertices.bin");
      for (const Shape& s : t.stage.shapes) { std::array<float, 6> o{1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f}; for (U k = 0; k < s.vertices; ++k) for (std::size_t a = 0; a < 3; ++a) o[a] = std::min(o[a], v[s.first_vertex + k][a]), o[3 + a] = std::max(o[3 + a], v[s.first_vertex + k][a]); boxes.push_back(o); }
    }
    const auto& x = boxes[t.stage.wears[at]];
    const auto& m = t.stage.poses[at];
    (void)b;
    std::array<float, 6> o{1e30f, 1e30f, 1e30f, -1e30f, -1e30f, -1e30f};
    for (int k = 0; k < 8; ++k) for (std::size_t a = 0; a < 3; ++a) { const float p = m[4 * a] * x[k & 1 ? 3 : 0] + m[4 * a + 1] * x[k & 2 ? 4 : 1] + m[4 * a + 2] * x[k & 4 ? 5 : 2] + m[4 * a + 3]; o[a] = std::min(o[a], p), o[3 + a] = std::max(o[3 + a], p); }
    return o;
  }
  bool inner(std::size_t b, std::size_t at) {
    const std::size_t n = t.stage.bodies.size(), from = at - b, frame = at / n / t.stage.moments;
    const auto x = placed(b, at);
    const float whole = std::max(x[3] - x[0], 1e-4f) * std::max(x[4] - x[1], 1e-4f) * std::max(x[5] - x[2], 1e-4f);
    for (std::size_t c = 0; c < n; ++c) {
      if (c == b || !(t.stage.materials[frame * n + t.stage.bodies[c].material][12] > 0) || t.stage.wears[from + c] == ~0u) continue;
      const auto y = placed(c, from + c);
      float both = 1;
      for (std::size_t a = 0; a < 3; ++a) both *= std::max(std::min(x[3 + a], y[3 + a]) - std::max(x[a], y[a]), 0.f);
      if (both > 0.05f * whole) return true;
    }
    return false;
  }
  // The scene at the shutter's middle, solids and clear bodies apart by mask.
  void middle(U frame) {
    if (mid_of == frame) return;
    g.free(mid), g.free(inside);
    const std::size_t n = t.stage.bodies.size();
    std::vector<VkAccelerationStructureInstanceKHR> all;
    for (std::size_t b = 0; b < n; ++b) {
      const std::size_t at = (std::size_t(frame) * t.stage.moments + moment) * n + b;
      if (t.stage.wears[at] == ~0u) continue;
      const auto& m = t.stage.materials[frame * n + t.stage.bodies[b].material];
      const U flags = t.stage.bodies[b].flags;
      VkAccelerationStructureInstanceKHR i{};
      std::memcpy(&i.transform, t.stage.poses[at].data(), 48);
      i.instanceCustomIndex = U(b), i.mask = m[12] > 0 ? 0xbf : inner(b, at) ? 0x7f : 0x5f;
      i.flags = ((m[11] >= 1 && (flags & 6u) == 2u) ? VK_GEOMETRY_INSTANCE_FORCE_OPAQUE_BIT_KHR : VK_GEOMETRY_INSTANCE_FORCE_NO_OPAQUE_BIT_KHR) | VK_GEOMETRY_INSTANCE_TRIANGLE_FRONT_COUNTERCLOCKWISE_BIT_KHR | ((flags & 1u) ? VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR : 0);
      i.accelerationStructureReference = t.shapes[t.stage.wears[at]].a;
      all.push_back(i);
    }
    mid = top(all, kMid);
    std::erase_if(all, [](const auto& i) { return !(i.mask & 0x20); });
    inside = top(all, kInner), mid_of = frame;
  }
  Structure top(const std::vector<VkAccelerationStructureInstanceKHR>& all, U slot) {
    Buffer list = g.upload(all);
    VkAccelerationStructureGeometryKHR a{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR, nullptr, VK_GEOMETRY_TYPE_INSTANCES_KHR, {}, 0};
    a.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR, nullptr, VK_FALSE, {list.a}};
    VkAccelerationStructureBuildGeometryInfoKHR info{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR, nullptr, VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR,
                                                     VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, VK_NULL_HANDLE, VK_NULL_HANDLE, 1, &a, nullptr, {}};
    VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR};
    const U count = U(all.size());
    g.vkGetAccelerationStructureBuildSizesKHR(g.device, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &info, &count, &z);
    Structure o = g.structure(VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR, z.accelerationStructureSize);
    Buffer work = g.buffer(z.buildScratchSize + 256);
    info.dstAccelerationStructure = o.s, info.scratchData.deviceAddress = (work.a + 255) / 256 * 256;
    const VkAccelerationStructureBuildRangeInfoKHR range{count, 0, 0, 0};
    const VkAccelerationStructureBuildRangeInfoKHR* ranges = &range;
    mid_ms = g.timed([&](VkCommandBuffer c) { g.vkCmdBuildAccelerationStructuresKHR(c, 1, &info, &ranges); });
    g.free(work), g.free(list), g.bind(slot, o.s);
    return o;
  }
  VkPipeline kernel(const std::string& entry, const std::string& defines = "") { return t.kernel(entry, defines, "clear"); }

  // A kernel over the picture in bands and parts of `total`, none longer than about 0.05 s: the card is shared, and a dispatch that holds it too long loses it for everybody. Returns ms.
  double longest = 0;  // of all its dispatches, ms, while others share the card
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
      longest = std::max(longest, most);
      if (most < 12) { if (rows < t.down()) rows = std::min(t.down(), rows * 2); else each *= 2; }
      else if (most > 35) { if (each > 1) each /= 2; else rows = std::max(1u, rows / 2); }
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
      keep(name + ".sums", sum, bytes);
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

  // The fill about each body, by least squares over 2048 rays.
  Buffer fills{};
  U fills_of = ~0u;
  void fill(U frame) {
    if (fills_of == frame) return;
    fills_of = frame, g.free(fills);
    const std::size_t n = t.stage.bodies.size();
    std::vector<float> o(n * 12, 0.f);
    constexpr U rays = 2048;
    Buffer came = g.buffer(rays * 24);
    for (std::size_t b = 0; b < n; ++b) {
      if (t.stage.wears[(std::size_t(frame) * t.stage.moments + moment) * n + b] == ~0u) continue;
      Push p{};
      p.frame = frame, p.moment = moment, p.x = U(b), p.p[0] = came.a, p.n = 1;
      g.once([&](VkCommandBuffer c) { t.run(c, kernel("csFill"), p, rays / 64); });
      Buffer back = fetched(came, rays * 24);
      const auto* v = static_cast<const std::array<float, 6>*>(back.p);
      double A[4][7] = {};
      for (U k = 0; k < rays; ++k) {
        const double d[4] = {1, v[k][0], v[k][1], v[k][2]};
        for (int i = 0; i < 4; ++i) { for (int j = 0; j < 4; ++j) A[i][j] += d[i] * d[j]; for (int j = 0; j < 3; ++j) A[i][4 + j] += d[i] * std::min(double(v[k][std::size_t(3 + j)]), 8.0); }
      }
      for (int i = 1; i < 4; ++i) A[i][i] += 0.02 * rays;
      for (int i = 0; i < 4; ++i) { const double d = A[i][i]; for (int j = 0; j < 7; ++j) A[i][j] /= d; for (int m = 0; m < 4; ++m) if (m != i) { const double f = A[m][i]; for (int j = 0; j < 7; ++j) A[m][j] -= f * A[i][j]; } }
      for (int i = 0; i < 4; ++i) for (int j = 0; j < 3; ++j) o[b * 12 + std::size_t(i * 3 + j)] = float(A[i][4 + j]);
      g.free(back);
    }
    g.free(came), fills = g.upload(o);
  }

  void view(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    std::filesystem::create_directories(out + "/" + a[0]);
    Buffer v = g.buffer(t.pixels() * sizeof(Settled)), rec = g.upload(std::vector<Address>(16, lobes.a));
    for (U f = from; f <= to; ++f) {
      const std::string name = out + "/" + a[0] + "/" + std::to_string(t.stage.first + f) + ".view";
      if (std::filesystem::exists(name)) continue;
      middle(f);
      Push p{};
      p.frame = f, p.moment = moment, p.p[0] = v.a, p.p[7] = rec.a;
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, v.b, 0, VK_WHOLE_SIZE, 0); });
      const double ms = pieces(kernel("csSettle"), p, U(std::stoul(a.at(2))));
      put(name, v, t.pixels() * sizeof(Settled));
      std::printf("{\"view\":\"%s\",\"frame\":%u,\"s\":%.1f}\n", a[0].c_str(), f, ms / 1000), std::fflush(stdout);
    }
    g.free(v);
  }

  // The form's passes as the engine would run them (lean.slang).
  struct LeanRun {
    struct Rec { Address lobes, vis, view, list, counts, light, missed, fills, saw; U faces; float least; U most; U places; float least_there, shared; U two, pad; Address settled, recs, bodies, lit, soft, shows; };
    static_assert(sizeof(Rec) == 152 && offsetof(Rec, settled) == 104);  // struct Lean of lean.slang says the same: a kernel that reads an address from the wrong place loses the card for everybody
    Clear& c;
    Tracer& t;
    Gpu& g;
    std::size_t px;
    bool shared;
    Buffer vis, view, list, counts, light, missed, saw, recs, bodies, lit, soft, shows, rec;
    Push p{};
    LeanRun(Clear& c_, U f, Buffer& settled, U faces, float least, U places, float least_there, float shared_, U two) : c(c_), t(c_.t), g(c_.g), px(t.pixels()), shared(shared_ > 0) {
      constexpr U most = 6000000;
      vis = g.buffer(px * 80), view = g.buffer(px * 36), list = g.buffer(px * 24), counts = g.buffer(128), shows = g.buffer(px * 4), soft = g.buffer(px * 8 + 65536), bodies = g.buffer(px * 4), lit = g.buffer(px * 8), light = g.buffer(px * 84), missed = g.buffer(std::size_t(most) * 48), saw = g.buffer(px * 4), recs = g.buffer(t.stage.bodies.size() * 112);
      rec = g.upload(std::vector<Rec>{{c.lobes.a, vis.a, view.a, list.a, counts.a, light.a, missed.a, c.fills.a, saw.a, std::min(faces, 64u), least, most, std::min(places, 64u), least_there, shared_, two, 0, settled.a, recs.a, bodies.a, lit.a, soft.a, shows.a}});
      p.frame = f, p.moment = c.moment, p.p[7] = rec.a, p.x = U(px);
      g.once([&](VkCommandBuffer b) { t.run(b, lean("csRecs"), p, U(t.stage.bodies.size() + 63) / 64); });
      for (U k = 0; k < 5; ++k) { Push q = p; q.z = k; g.once([&](VkCommandBuffer b) { t.run(b, lean("csIds"), q, t.across(), t.down()); }); }
    }
    ~LeanRun() { for (Buffer* b : {&vis, &view, &list, &counts, &light, &missed, &saw, &recs, &bodies, &lit, &soft, &shows, &rec}) g.free(*b); }
    VkPipeline lean(const std::string& k, std::string d = "") { std::replace(d.begin(), d.end(), '+', ' '); return t.kernel(k, d, "lean"); }
    void indirect(VkCommandBuffer b, VkPipeline k, Push q, U at) {
      q.s = t.scene.a;
      vkCmdBindPipeline(b, VK_PIPELINE_BIND_POINT_COMPUTE, k), vkCmdBindDescriptorSets(b, VK_PIPELINE_BIND_POINT_COMPUTE, g.pipes, 0, 1, &g.set, 0, nullptr);
      vkCmdPushConstants(b, g.pipes, VK_SHADER_STAGE_ALL, 0, sizeof q, &q), vkCmdDispatchIndirect(b, counts.b, at * 4);
    }
    // The parts and their times. The list of pixels and their chains; with `again` four places where neighbours saw other things.
    std::vector<std::pair<std::string, double>> frame(const std::string& v, bool again) {
      const bool duty = v.find("DUTY") != std::string::npos;
      const VkPipeline chain = lean("csChain", v), listed = lean("csList"), groups = lean("csGroups"), misses = lean("csMissed"), share = lean("csShare", v);
      std::vector<std::string> names{"start"};
      const auto ms = g.marked([&](VkCommandBuffer b, const std::function<void()>& mark) {
        const auto part = [&](const std::string& n) { mark(), names.push_back(n); };
        vkCmdFillBuffer(b, counts.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(b, light.b, 0, VK_WHOLE_SIZE, 0), mark();
        const auto chains = [&](U k, const std::string& n) {
          const U at = k * 4;
          Push q = p, r = p;
          q.y = k, r.z = at + 3, r.y = at, r.n = 32, Gpu::barrier(b), t.run(b, groups, r, 1), part("list" + n);
          if (duty) t.run(b, chain, q, 2048); else indirect(b, chain, q, at);
          part("chain" + n);
        };
        const auto shade = [&] {
          Push r = p;
          Gpu::barrier(b), r.z = 11, r.y = 8, r.n = 32, t.run(b, groups, r, 1), Gpu::barrier(b), indirect(b, misses, p, 8), Gpu::barrier(b), vkCmdFillBuffer(b, counts.b, 44, 4, 0), Gpu::barrier(b);
        };
        if (v.find("DULL") != std::string::npos) {
          for (U k = 1; k < 8; ++k) { Push q = p; q.z = k, t.run(b, lean("csSoft"), q, ((t.rec.width >> k) + 8) / 8, ((t.rec.height >> k) + 8) / 8), Gpu::barrier(b); }
          part("soft");
        }
        t.run(b, listed, p, t.across(), t.down()), chains(0, "");
        shade();
        if (shared) t.run(b, share, p, t.across(), t.down()), Gpu::barrier(b);
        if (again) { part("shade"); Push q = p; q.y = 1, t.run(b, listed, q, t.across(), t.down()), chains(1, " places"), shade(); }
        names.push_back(again ? "shade places" : "shade");
      });
      std::vector<std::pair<std::string, double>> o;
      for (std::size_t k = 1; k < ms.size(); ++k) o.emplace_back(names.at(k), ms[k]);
      return o;
    }
  };
  // time:FRAME,key=value...  their times, each `times` times, after `warm` seconds
  void time(const std::vector<std::string>& a) {
    std::map<std::string, std::string> o{{"faces", "24"}, {"least", "0.02"}, {"warm", "12"}, {"times", "100"}, {"paths", "32"}, {"form", ""}, {"there", "24"}, {"least_there", "0.02"}, {"shared", "0.2"}, {"two", "0"}};
    for (std::size_t k = 1; k < a.size(); ++k) { const auto e = a[k].find('='); if (e == std::string::npos || !o.contains(a[k].substr(0, e))) fail("time does not take " + a[k]); o[a[k].substr(0, e)] = a[k].substr(e + 1); }
    const U f = U(std::stoul(a.at(0)));
    middle(f), fill(f);
    Buffer settled = g.buffer(t.pixels() * sizeof(Settled)), first = g.upload(std::vector<Address>(16, lobes.a));
    Push p{};
    p.frame = f, p.moment = moment, p.p[0] = settled.a, p.p[7] = first.a;
    g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, settled.b, 0, VK_WHOLE_SIZE, 0); });
    pieces(kernel("csSettle"), p, U(std::stoul(o["paths"])));
    const auto t0 = std::chrono::steady_clock::now();
    bool warm = false;
    for (const std::string& faces : split(o["faces"], '/')) for (const std::string& least : split(o["least"], '/')) {
      LeanRun run(*this, f, settled, U(std::stoul(faces)), std::stof(least), U(std::stoul(o["there"])), std::stof(o["least_there"]), std::stof(o["shared"]), U(std::stoul(o["two"])));
      while (!warm && std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count() < std::stod(o["warm"])) run.frame(o["form"], true);
      warm = true;
      for (const bool again : {false, true}) {
        std::vector<std::vector<double>> all;
        std::vector<std::pair<std::string, double>> m;
        for (U k = 0; k < U(std::stoul(o["times"])); ++k) { m = run.frame(o["form"], again); all.resize(m.size()); for (std::size_t j = 0; j < m.size(); ++j) all[j].push_back(m[j].second); }
        Buffer c = fetched(run.counts, 128);
        const U* u = static_cast<const U*>(c.p);
        const auto middle_ = [](std::vector<double> x) { std::sort(x.begin(), x.end()); return x[x.size() / 2]; };
        const double px = double(t.pixels());
        std::printf("{\"time\":\"%s\",\"faces\":%s,\"there\":%s,\"shared\":%s,\"two\":%s,\"chains\":%.4f,\"places\":%.4f", o["form"].c_str(), faces.c_str(), o["there"].c_str(), o["shared"].c_str(), o["two"].c_str(), u[3] / px, u[7] / px);
        double sum = 0;
        for (std::size_t j = 0; j < m.size(); ++j) { const double x = middle_(all[j]); sum += x, std::printf(",\"%s\":%.3f", m[j].first.c_str(), x); }
        std::printf(",\"ms\":%.3f}\n", sum), std::fflush(stdout), g.free(c);
      }
    }
    g.free(settled), g.free(first);
  }

  // thrown:NAME,FRAMES,kind=none|straight|cells|truth,key=...   the whole picture by the view and the lean form, with what lamps send through clear things by one of four forms (thrown.slang)
  void thrown(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    std::map<std::string, std::string> o{{"kind", "cells"}, {"variant", ""}, {"cells", "32"}, {"parts", "2"}, {"spread", "0.6"}, {"most", "12"}, {"paths", "1024"}, {"rounds", "256"}, {"faces", "24"}, {"least", "0.02"}, {"times", "1"}};
    for (std::size_t k = 2; k < a.size(); ++k) { const auto e = a[k].find('='); if (e == std::string::npos || !o.contains(a[k].substr(0, e))) fail("thrown does not take " + a[k]); o[a[k].substr(0, e)] = a[k].substr(e + 1); }
    const auto num = [&](const char* k) { return U(std::stoul(o.at(k))); };
    const bool truth = o["kind"] == "truth", cells = o["kind"] == "cells";
    std::filesystem::create_directories(out + "/" + a[0]), std::filesystem::create_directories(out + "/calm");
    struct Throw { float centre[3], radius; U body, lamp, cells, parts, seed, most; float spread; U pad; Address onto, counts; };
    const std::size_t levels = t.pixels() * 3 / 2 + 65536;
    Buffer onto = g.buffer(levels * 12), sum = g.buffer(t.pixels() * 12), light = g.buffer(t.pixels() * 64), counts = g.buffer(16);
    for (U f = from; f <= to; ++f) {
      const std::string number = std::to_string(t.stage.first + f), name = out + "/" + a[0] + "/" + number, calm = out + "/calm/" + number + ".view";
      middle(f), fill(f);
      Buffer first = g.upload(std::vector<Address>(16, lobes.a)), settled{};
      if (!std::filesystem::exists(calm)) {
        settled = g.buffer(t.pixels() * sizeof(Settled));
        Push p{};
        p.frame = f, p.moment = moment, p.p[0] = settled.a, p.p[7] = first.a;
        g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, settled.b, 0, VK_WHOLE_SIZE, 0); });
        pieces(kernel("csSettle", "-DCAUST=0"), p, num("paths")), put(calm, settled, t.pixels() * sizeof(Settled));
      } else settled = g.upload(read<Settled>(calm));
      LeanRun run(*this, f, settled, num("faces"), std::stof(o["least"]), 24, .02f, .2f, 0);
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, onto.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, sum.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, counts.b, 0, VK_WHOLE_SIZE, 0); });
      const VkPipeline thrower = t.kernel("csThrow", "", "thrown"), together = t.kernel("csThrown", "", "thrown");
      Push p = run.p;
      p.p[1] = sum.a, p.y = truth ? 1 : 7, p.n = 16;
      std::vector<Throw> all;
      const std::size_t n = t.stage.bodies.size(), base = (std::size_t(f) * t.stage.moments + moment) * n;
      for (std::size_t b = 0; b < n; ++b) {
        const auto& m = t.stage.materials[f * n + t.stage.bodies[b].material];
        if (!(m[12] > 0) || t.stage.wears[base + b] == ~0u) continue;
        const auto x = placed(b, base + b);
        // What stands wholly in another clear body never meets a lamp's ray first.
        bool within = false;
        for (std::size_t c = 0; c < n && !within; ++c) {
          if (c == b || !(t.stage.materials[f * n + t.stage.bodies[c].material][12] > 0) || t.stage.wears[base + c] == ~0u) continue;
          const auto y = placed(c, base + c);
          within = true;
          for (std::size_t k = 0; k < 3; ++k) within &= x[k] > y[k] && x[3 + k] < y[3 + k];
        }
        if (within) continue;
        Throw w{{}, 0, U(b), 0, num("cells"), num("parts"), ~0u, num("most"), std::stof(o["spread"]), 0, onto.a, counts.a};
        for (std::size_t k = 0; k < 3; ++k) w.centre[k] = 0.5f * (x[k] + x[3 + k]), w.radius += 0.25f * (x[3 + k] - x[k]) * (x[3 + k] - x[k]);
        w.radius = std::sqrt(w.radius);
        for (w.lamp = 0; w.lamp < t.stage.lamps; ++w.lamp) all.push_back(w);
      }
      double ms = 0;
      if (truth) {
        const U rounds = num("rounds");
        for (Throw& w : all) for (U r = 0; r < rounds; ++r) {
          waits();
          w.seed = r, w.cells = 1024, w.parts = 1;
          Buffer rec = g.upload(std::vector<Throw>{w});
          Push q = p;
          q.p[2] = rec.a, g.once([&](VkCommandBuffer c) { t.run(c, thrower, q, 1024 * 1024 / 64); }), g.free(rec);
        }
        // The rounds' sums to their mean: `spread` isn't read by chance, so the division is csThrown's push.
        p.x = rounds;
      }
      if (cells) {
        Buffer rec = g.upload(all);
        std::vector<double> took;
        for (U turn = 0; turn < num("times"); ++turn) {
          g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, onto.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, counts.b, 0, VK_WHOLE_SIZE, 0); });
          took.push_back(g.timed([&](VkCommandBuffer c) {
            for (std::size_t k = 0; k < all.size(); ++k) { Push q = p; q.p[2] = rec.a + k * sizeof(Throw); t.run(c, thrower, q, (all[k].cells * all[k].cells * all[k].parts * all[k].parts + 63) / 64); }
            Gpu::barrier(c);
            Push q = p;
            q.p[2] = rec.a;
            for (U level = 6; level < 7; --level) q.z = level, t.run(c, together, q, ((t.rec.width >> level) + 7) / 8, ((t.rec.height >> level) + 7) / 8), Gpu::barrier(c);
          }));
        }
        std::sort(took.begin(), took.end()), ms = took[took.size() / 2];
        Buffer got = fetched(counts, 16);
        const U* u = static_cast<const U*>(got.p);
        std::printf("{\"thrown\":\"%s\",\"frame\":%u,\"pairs\":%zu,\"rays from lamps\":%zu,\"landed\":%u,\"laid on\":%u,\"ms\":%.3f}\n", a[0].c_str(), f, all.size(), all.size() * num("cells") * num("cells") * num("parts") * num("parts"), u[0], u[1], ms), std::fflush(stdout);
        g.free(got), g.free(rec);
      }
      if (truth) { Buffer rec = g.upload(all); Push q = p; q.p[2] = rec.a, g.once([&](VkCommandBuffer c) { t.run(c, together, q, t.across(), t.down()); }), g.free(rec); }
      if (o["kind"] == "straight") ms = g.timed([&](VkCommandBuffer c) { t.run(c, t.kernel("csStraight", "", "thrown"), p, t.across(), t.down()); });
      g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csAdded", "", "thrown"), p, t.across(), t.down()); });
      run.frame(o["variant"], true);
      Push j = run.p;
      j.p[0] = light.a, g.once([&](VkCommandBuffer c) { t.run(c, run.lean("csJoin"), j, t.across(), t.down()); });
      j.p[1] = sum.a, g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csWhole", "", "thrown"), j, t.across(), t.down()); });
      put(name + ".f32", sum, t.pixels() * 12);
      g.free(settled), g.free(first);
    }
    g.free(onto), g.free(sum), g.free(light), g.free(counts);
  }

  // lens:NAME,FRAMES,mode=,paths=,exact=,view=   lens and shutter by true rays to the clear things; what is seen through them from one record a pixel of the sharp view (lens.slang)
  void lens(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    std::map<std::string, std::string> o{{"exact", "blur"}, {"view", "view"}, {"mode", "2"}, {"paths", "256"}, {"faces", "24"}, {"least", "0.02"}};
    for (std::size_t k = 2; k < a.size(); ++k) { const auto e = a[k].find('='); if (e == std::string::npos || !o.contains(a[k].substr(0, e))) fail("lens does not take " + a[k]); o[a[k].substr(0, e)] = a[k].substr(e + 1); }
    std::filesystem::create_directories(out + "/" + a[0]);
    Buffer light = g.buffer(t.pixels() * 64), shown = g.buffer(t.pixels() * 12), bent = g.buffer(t.pixels() * 128);
    for (U f = from; f <= to; ++f) {
      const std::string number = std::to_string(t.stage.first + f), name = out + "/" + a[0] + "/" + number;
      middle(f), fill(f), t.forget();
      std::vector<U> index;
      const auto settled = read<Settled>(out + "/" + o["view"] + "/" + number + ".view");
      if (settled.size() != t.pixels()) fail("a view of another format: " + number);
      Buffer sum = sums(out + "/" + o["exact"] + "/" + number + ".sums", index), v = g.upload(settled);
      LeanRun run(*this, f, v, U(std::stoul(o["faces"])), std::stof(o["least"]), 24, .02f, .2f, 0);
      run.frame("-DFRONT=0", false);
      struct Lens { Address lobes, bent; U mode, pad; };
      Buffer rec = g.upload(std::vector<Lens>{{lobes.a, bent.a, U(std::stoul(o["mode"])), 0}});
      g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, light.b, 0, VK_WHOLE_SIZE, 0); });
      Push p = run.p;
      p.slot = t.top(f), p.p[0] = light.a, p.p[1] = rec.a;
      g.once([&](VkCommandBuffer c) { t.run(c, t.kernel("csBent", "", "lens"), p, t.across(), t.down()); });
      const double ms = pieces(t.kernel("csBlur", "", "lens"), p, U(std::stoul(o["paths"])));
      Push m{};
      m.p[0] = light.a, m.x = U(t.pixels() * 4);
      g.once([&](VkCommandBuffer c2) { const U groups = (m.x + 63) / 64; t.run(c2, kernel("csOwn"), m, std::min(groups, 4096u), (groups + 4095) / 4096); });
      Push q{};
      q.p[0] = sum.a, q.p[1] = shown.a, q.p[2] = light.a, q.x = 4;
      g.once([&](VkCommandBuffer c2) { t.run(c2, kernel("csDevelop"), q, t.across(), t.down()); });
      Buffer s = fetched(shown, t.pixels() * 12);
      auto picture = read<float>(out + "/" + o["exact"] + "/" + number + ".f32");
      const float* own = static_cast<const float*>(s.p);
      for (U i : index) for (int x = 0; x < 3; ++x) picture[i * 3 + U(x)] = own[i * 3 + U(x)];
      write(name + ".f32", picture.data(), picture.size() * 4);
      std::printf("{\"lens\":\"%s\",\"frame\":%u,\"s\":%.2f}\n", a[0].c_str(), f, ms / 1000), std::fflush(stdout);
      g.free(s), g.free(sum), g.free(v), g.free(rec);
    }
    g.free(light), g.free(shown), g.free(bent);
  }

  void form(const std::string& out, const std::vector<std::string>& a) {
    const auto [from, to] = span_of(a.at(1));
    std::map<std::string, std::string> o{{"exact", "exact"}, {"view", "view"}, {"faces", "24"}, {"splits", "0"}, {"weaker", "1"}, {"ends", "1"}, {"places", "4"}, {"dull", "16"}, {"taps", "1"}, {"least", "0.002"}, {"slack", "0.01"}, {"cut", "0"}, {"paths", "64"}, {"again", "0"}, {"same", "0"}, {"lean", "0"}, {"variant", ""}, {"there", "24"}, {"least_there", "0.02"}, {"shared", "0.2"}, {"two", "0"}};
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
      if (num("cut") == 4 || num("lean")) fill(f);
      std::vector<U> index;
      const auto settled = read<Settled>(out + "/" + o["view"] + "/" + number + ".view");
      if (settled.size() != t.pixels()) fail("a view of another format: " + number);
      Buffer sum = sums(out + "/" + o["exact"] + "/" + number + ".sums", index), v = g.upload(settled);
      float around[3] = {0, 0, 0};
      for (const Settled& x : settled) for (int k = 0; k < 3; ++k) around[k] += std::min(((x.lamps[k] + x.round[k]) * x.colour[k] + x.mirrored[k]) / std::max(x.n, 1.f), 4.f) / float(settled.size());
      Buffer one{};
      if (num("same")) { one = g.buffer(t.pixels() * 16); g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, one.b, 0, VK_WHOLE_SIZE, 0); }); }
      const auto by = [&](U places, U same) {
        Buffer rec = g.upload(std::vector<Form>{{lobes.a, same ? one.a : 0, v.a, counts.a, std::min(num("faces"), 64u), num("splits"), num("weaker"), num("ends"), places, num("dull"), num("taps"), 0, std::stof(o["least"]), std::stof(o["slack"]), num("cut"), {around[0], around[1], around[2]}, fills.a}});
        const auto clear = [&] { g.once([&](VkCommandBuffer c) { vkCmdFillBuffer(c, light.b, 0, VK_WHOLE_SIZE, 0), vkCmdFillBuffer(c, counts.b, 0, VK_WHOLE_SIZE, 0); }); };
        clear();
        Push p{};
        p.frame = f, p.moment = moment, p.p[0] = light.a, p.p[7] = rec.a, p.x = 1;
        pieces(kernel("csForm"), p, 1);  // one path an end: what is met is counted
        Buffer c = fetched(counts, 64);
        for (U k = 0; k < 16; ++k) all[k] += static_cast<const float*>(c.p)[k];
        g.free(c), clear();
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
          longest = std::max(longest, most);
          if (most < 12 && bands < t.down()) bands = std::min(t.down(), bands * 2); else if (most < 12 && turns > 2) part = std::min(part * 2, 64u);
        }
        // The turns' estimates to their mean, which csDevelop reads: every place was added to `turns` times.
        Push m{};
        m.p[0] = light.a, m.p[1] = same && places == 1 ? one.a : 0, m.x = U(t.pixels() * places);
        g.once([&](VkCommandBuffer c2) { const U groups = (m.x + 63) / 64; t.run(c2, kernel("csOwn"), m, std::min(groups, 4096u), (groups + 4095) / 4096); });
        g.free(rec), rows += ms;
      };
      if (num("lean")) {  // 1: one place a pixel; 2: and four where the neighbours saw other things
        LeanRun run(*this, f, v, num("faces"), std::stof(o["least"]), U(std::stoul(o["there"])), std::stof(o["least_there"]), std::stof(o["shared"]), U(std::stoul(o["two"])));
        run.frame(o["variant"], num("lean") == 2);
        Push j = run.p;
        j.p[0] = light.a, g.once([&](VkCommandBuffer c) { t.run(c, run.lean("csJoin"), j, t.across(), t.down()); });
      } else {
        if (num("same")) by(1, 1);
        by(num("places"), num("same"));
      }
      Push q{};
      q.p[0] = sum.a, q.p[1] = shown.a, q.p[2] = light.a, q.x = num("places");
      g.once([&](VkCommandBuffer c2) { t.run(c2, kernel("csDevelop"), q, t.across(), t.down()); });
      g.free(one);
      // Pixels without anything clear are the exact picture's.
      Buffer s = fetched(shown, t.pixels() * 12);
      auto picture = read<float>(out + "/" + o["exact"] + "/" + number + ".f32");
      const float* own = static_cast<const float*>(s.p);
      for (U i : index) for (int x = 0; x < 3; ++x) picture[i * 3 + U(x)] = own[i * 3 + U(x)];
      write(name + ".f32", picture.data(), picture.size() * 4);
      g.free(s), g.free(sum), g.free(v);
    }
    static const char* names[] = {"sky", "lamps", "seen", "off", "hidden", "cut", "left", "rays", "places", "", "ends", "turned", "shadows"};
    std::printf("{\"form\":\"%s\"", a[0].c_str());
    const double pixels = double(t.pixels()) * (to - from + 1);
    std::printf(",\"rays_a_pixel\":%.3f,\"shadows\":%.3f,\"places\":%.3f,\"asked_again\":%.3f", all[7] / pixels, all[12] / pixels, all[8] / pixels, all[9] / pixels);
    if (all[8] > 0) for (int k : {0, 2, 3, 4, 11, 5, 6, 7, 10}) std::printf(",\"%s\":%.4f", names[k], all[std::size_t(k)] / all[8]);
    std::printf(",\"s\":%.1f}\n", rows / 1000), std::fflush(stdout);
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
    else if (what == "time") c.time(rest);
    else if (what == "lens") c.lens(argv[3], rest);
    else if (what == "thrown") c.thrown(argv[3], rest);
    else fail("no such command: " + what);
  }
  std::printf("longest dispatch %.1f ms\n", c.longest);
  return 0;
} catch (const std::exception& e) {
  std::fprintf(stderr, "pld-clear-solids: %s\n", e.what());
  return 1;
}
