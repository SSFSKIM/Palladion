// dense <suite>... : ways to have a structure for rays of a shape with new points in every frame, timed with what it
// costs to ask it, and the raster of the same shape. The suites are in main().
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <numeric>
#include <random>
#include <string>
#include <vector>
using U = uint32_t;
using Addr = VkDeviceAddress;
using Bytes = VkDeviceSize;
using Flags = VkBuildAccelerationStructureFlagsKHR;
#define FNS(X) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) X(vkGetPhysicalDeviceMemoryProperties) X(vkEnumerateDeviceExtensionProperties) X(vkCreateDevice) X(vkGetDeviceQueue) \
 X(vkCreateBuffer) X(vkDestroyBuffer) X(vkFreeMemory) X(vkGetBufferMemoryRequirements) X(vkAllocateMemory) X(vkBindBufferMemory) X(vkMapMemory) X(vkGetBufferDeviceAddress) X(vkCreateImage) \
 X(vkGetImageMemoryRequirements) X(vkBindImageMemory) X(vkCreateImageView) X(vkCreateShaderModule) X(vkCreatePipelineLayout) X(vkCreateGraphicsPipelines) \
 X(vkCreateComputePipelines) X(vkCreateDescriptorSetLayout) X(vkCreateDescriptorPool) X(vkAllocateDescriptorSets) X(vkUpdateDescriptorSets) X(vkCreateCommandPool) \
 X(vkAllocateCommandBuffers) X(vkBeginCommandBuffer) X(vkEndCommandBuffer) X(vkCmdBindPipeline) X(vkCmdPushConstants) X(vkCmdDraw) X(vkCmdDrawIndexed) \
 X(vkCmdBindIndexBuffer) X(vkCmdDispatch) X(vkCmdBeginRendering) X(vkCmdEndRendering) X(vkCmdPipelineBarrier2) \
 X(vkCmdSetViewport) X(vkCmdSetScissor) X(vkCreateQueryPool) X(vkCmdResetQueryPool) X(vkCmdWriteTimestamp2) X(vkGetQueryPoolResults) X(vkQueueSubmit) X(vkQueueWaitIdle) \
 X(vkCmdBindDescriptorSets) X(vkCmdCopyBuffer) X(vkCmdUpdateBuffer) X(vkResetCommandPool) X(vkCmdDrawMeshTasksEXT) \
 X(vkCreateAccelerationStructureKHR) X(vkDestroyAccelerationStructureKHR) X(vkGetAccelerationStructureBuildSizesKHR) X(vkGetAccelerationStructureDeviceAddressKHR) \
 X(vkCmdBuildAccelerationStructuresKHR) X(vkCmdCopyAccelerationStructureKHR) X(vkCmdWriteAccelerationStructuresPropertiesKHR) \
 X(vkGetClusterAccelerationStructureBuildSizesNV) X(vkCmdBuildClusterAccelerationStructureIndirectNV)
#define D(f) PFN_##f f;
FNS(D)
#define OK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) { std::fprintf(stderr, "%s: %d\n", #x, int(r_)); std::exit(1); } } while (0)

// ---- the device
VkDevice dev; VkPhysicalDevice phys; VkQueue queue; VkPhysicalDeviceMemoryProperties mem; VkCommandBuffer c; VkCommandPool cpool;
VkPhysicalDeviceClusterAccelerationStructurePropertiesNV cp{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_PROPERTIES_NV};
VkPhysicalDeviceAccelerationStructurePropertiesKHR ap{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_PROPERTIES_KHR, &cp};
VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &ap};
bool clusters_here = false;
void device();

struct Buffer { VkBuffer b = nullptr; VkDeviceMemory m = nullptr; Addr at = 0; void* p = nullptr; Bytes n = 0; };
U type_of(U bits, VkMemoryPropertyFlags want) {
  for (U i = 0; i < mem.memoryTypeCount; ++i) if ((bits >> i & 1) && (mem.memoryTypes[i].propertyFlags & want) == want) return i;
  std::fprintf(stderr, "no memory\n"); std::exit(1);
}
std::vector<Buffer> held;  // let go together, when a shape goes
Buffer buffer(Bytes n, bool host = false) {
  Buffer o; o.n = n = std::max<Bytes>(n, 64);
  VkBufferCreateInfo ci{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO}; ci.size = n;
  ci.usage = VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_TRANSFER_SRC_BIT |
             VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_BUILD_INPUT_READ_ONLY_BIT_KHR | VK_BUFFER_USAGE_ACCELERATION_STRUCTURE_STORAGE_BIT_KHR;
  OK(vkCreateBuffer(dev, &ci, nullptr, &o.b));
  VkMemoryRequirements r; vkGetBufferMemoryRequirements(dev, o.b, &r);
  VkMemoryAllocateFlagsInfo fl{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_FLAGS_INFO}; fl.flags = VK_MEMORY_ALLOCATE_DEVICE_ADDRESS_BIT;
  VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &fl}; a.allocationSize = r.size;
  const VkMemoryPropertyFlags hv = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
  a.memoryTypeIndex = type_of(r.memoryTypeBits, host ? hv | VK_MEMORY_PROPERTY_HOST_CACHED_BIT : hv | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
  OK(vkAllocateMemory(dev, &a, nullptr, &o.m)); OK(vkBindBufferMemory(dev, o.b, o.m, 0)); OK(vkMapMemory(dev, o.m, 0, VK_WHOLE_SIZE, 0, &o.p));
  VkBufferDeviceAddressInfo ai{VK_STRUCTURE_TYPE_BUFFER_DEVICE_ADDRESS_INFO}; ai.buffer = o.b; o.at = vkGetBufferDeviceAddress(dev, &ai);
  held.push_back(o);
  return o;
}
void release(std::size_t from) { for (; held.size() > from; held.pop_back()) vkDestroyBuffer(dev, held.back().b, nullptr), vkFreeMemory(dev, held.back().m, nullptr); }
template <class T> Buffer put(const std::vector<T>& v) { Buffer b = buffer(v.size() * sizeof(T)); std::memcpy(b.p, v.data(), v.size() * sizeof(T)); return b; }
Bytes up(Bytes v, Bytes a) { return (v + a - 1) / a * a; }
Buffer scratch_buffer(Bytes n) { Buffer b = buffer(n + 65536); b.at = up(b.at, 65536); return b; }

struct Tile { U first, points, triangles, pad; };
struct Push {
  float toClip[16], eye[3], right[3], up[3], ahead[3], sun[3]; U pad;
  Addr grid, points, indices, to, seen, fold, tiles, boxes, bytes;
  U nx, ny, count, stride, shape, width, height, order; float amount, extent_x, extent_y, slack;
} p{};
static_assert(sizeof(Push) == 248);
constexpr U W = 1920, H = 1080;
VkPipelineLayout layout; VkDescriptorSet set; VkQueryPool q; U stamps = 0;
VkPipeline kPose, kCorners, kGather, kSeen, kAsk[4], kCompare, kWhich[2], gPull[2], gIndexed[2], gTile[2];
const char* asks[4] = {"first", "shadow", "sky x4", "fill"};
VkImage ids[2], depth[2]; VkImageView vids[2], vdepth[2];
constexpr VkShaderStageFlags kAll = VK_SHADER_STAGE_ALL_GRAPHICS | VK_SHADER_STAGE_COMPUTE_BIT | VK_SHADER_STAGE_MESH_BIT_EXT;

void barrier() {
  VkMemoryBarrier2 m{VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; d.memoryBarrierCount = 1, d.pMemoryBarriers = &m; vkCmdPipelineBarrier2(c, &d);
}
void begin() { OK(vkResetCommandPool(dev, cpool, 0)); VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO}; OK(vkBeginCommandBuffer(c, &bi)); vkCmdResetQueryPool(c, q, 0, 16); stamps = 0; }
void stamp() { barrier(); vkCmdWriteTimestamp2(c, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, q, stamps++); barrier(); }
std::vector<double> end() {  // the milliseconds between stamps
  OK(vkEndCommandBuffer(c)); VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO}; si.commandBufferCount = 1, si.pCommandBuffers = &c; OK(vkQueueSubmit(queue, 1, &si, nullptr)); OK(vkQueueWaitIdle(queue));
  std::vector<double> ms; if (!stamps) return ms;
  uint64_t t[16]; OK(vkGetQueryPoolResults(dev, q, 0, stamps, sizeof t, t, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
  for (U i = 1; i < stamps; ++i) ms.push_back(double(t[i] - t[i - 1]) * props.properties.limits.timestampPeriod / 1e6);
  return ms;
}
void run(VkPipeline k, U x, U y = 1) { vkCmdPushConstants(c, layout, kAll, 0, sizeof p, &p); vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_COMPUTE, k); vkCmdDispatch(c, x, y, 1); }
void run_all(VkPipeline k, U count) { p.count = count; const U groups = (count + 63) / 64; if (groups <= 65535) run(k, groups); else run(k, 65535, (groups + 65534) / 65535); }

// ---- a shape: a grid's points in one of the orders, its triangles, and its clusters
enum Order { Row, Tiles, Morton, Random };
const char* order_names[] = {"by rows", "in tiles", "in tiles along a Morton curve", "at random"};
const char* shape_names[] = {"sea", "tube", "cloth", "whirl"};
struct Shape {
  U kind, nx, ny; Order order; float ex, ey;
  U NP, NT, cw, ch, NC = 0, NQ = 0;  // points, triangles, cells of a cluster, clusters, their corners
  std::vector<Tile> tile; std::vector<uint8_t> bytes;
  Buffer grid, indices, fold, tiles, bytes_, corner_of, shared, points12, points24, corners, gathered, boxes;
  U most() const { return 2 * cw * ch; }
};
// `cw` x `ch` cells a cluster: 8 x 8 for 128 triangles, 8 x 4 for 64.
Shape shape(U kind, U nx, U ny, Order order, U cw = 8, U ch = 8) {
  Shape s; s.kind = kind, s.nx = nx, s.ny = ny, s.order = order, s.cw = cw, s.ch = ch, s.NP = nx * ny, s.NT = 2 * (nx - 1) * (ny - 1);
  s.ex = kind == 0 ? 60 : kind == 3 ? 8 : 10, s.ey = s.ex * float(ny - 1) / float(nx - 1);
  struct Cell { U x, y; };
  const auto of_tiles = [&](U w, U h) {
    std::vector<Cell> t; for (U y = 0; y < ny - 1; y += h) for (U x = 0; x < nx - 1; x += w) t.push_back({x, y});
    if (order == Morton) {
      const auto spread = [](uint64_t v) { uint64_t r = 0; for (int i = 0; i < 20; ++i) r |= (v >> i & 1) << 2 * i; return r; };
      std::stable_sort(t.begin(), t.end(), [&](Cell a, Cell b) { return (spread(a.x / w) | spread(a.y / h) << 1) < (spread(b.x / w) | spread(b.y / h) << 1); });
    }
    return t;
  };
  std::vector<U> tri; tri.reserve(3ull * s.NT);  // by the grid's points
  const auto cell = [&](U x, U y) { const U i = y * nx + x; for (U v : {i, i + 1, i + nx, i + 1, i + nx + 1, i + nx}) tri.push_back(v); };
  if (order == Tiles || order == Morton) { for (Cell t : of_tiles(8, 8)) for (U y = t.y; y < std::min(t.y + 8, ny - 1); ++y) for (U x = t.x; x < std::min(t.x + 8, nx - 1); ++x) cell(x, y); }
  else for (U y = 0; y < ny - 1; ++y) for (U x = 0; x < nx - 1; ++x) cell(x, y);
  std::vector<U> grid(s.NP), name(s.NP, ~0u);  // a point's place in the grid, and back
  std::iota(grid.begin(), grid.end(), 0u);
  if (order == Random) {
    std::mt19937 r(7); std::shuffle(grid.begin(), grid.end(), r);
    for (std::size_t t = s.NT - 1; t > 0; --t) if (const std::size_t o = r() % (t + 1); o != t) std::swap_ranges(&tri[3 * t], &tri[3 * t] + 3, &tri[3 * o]);
  } else if (order != Row) { U n = 0; for (U v : tri) if (name[v] == ~0u) name[v] = n, grid[n++] = v; }
  for (U i = 0; i < s.NP; ++i) name[grid[i]] = i;
  for (U& v : tri) v = name[v];
  // clusters: their corners in one run each
  std::vector<U> corner, shared; const std::size_t each = 3 * s.most();
  for (Cell t : of_tiles(cw, ch)) {
    const U w = std::min(cw, nx - 1 - t.x), h = std::min(ch, ny - 1 - t.y);
    s.tile.push_back({U(corner.size()), (w + 1) * (h + 1), 2 * w * h, 0});
    for (U y = 0; y <= h; ++y) for (U x = 0; x <= w; ++x) corner.push_back(name[(t.y + y) * nx + t.x + x]);
    for (U y = 0; y < h; ++y) for (U x = 0; x < w; ++x) { const U i = y * (w + 1) + x; for (U v : {i, i + 1, i + w + 1, i + 1, i + w + 2, i + w + 1}) s.bytes.push_back(uint8_t(v)); }
    while (s.bytes.size() % each) s.bytes.push_back(0);
  }
  s.NC = U(s.tile.size()), s.NQ = U(corner.size());
  for (U k = 0; k < s.NC; ++k) for (U i = 0; i < each; ++i) shared.push_back(corner[s.tile[k].first + s.bytes[k * each + i]]);
  s.grid = put(grid), s.indices = put(tri), s.fold = buffer(8ull * nx), s.tiles = put(s.tile), s.bytes_ = put(s.bytes), s.corner_of = put(corner), s.shared = put(shared);
  s.points12 = buffer(12ull * s.NP), s.points24 = buffer(24ull * s.NP), s.corners = buffer(36ull * s.NT), s.gathered = buffer(12ull * s.NQ), s.boxes = buffer(24ull * s.NC);
  return s;
}
int g_holes = 0;  // points without a place, their first number NaN: 1, here and there; 2, one alone
// The shape's points at `amount`, how far it is from rest.
void pose(const Shape& s, float amount, bool twelve, bool twenty_four) {
  p.nx = s.nx, p.ny = s.ny, p.shape = s.kind, p.amount = amount, p.extent_x = s.ex, p.extent_y = s.ey, p.fold = s.fold.at, p.tiles = s.tiles.at, p.bytes = s.bytes_.at, p.boxes = s.boxes.at;
  p.slack = s.kind == 0 ? 1e-3f : 2e-4f;
  if (s.kind == 2) {  // the sheet's course: a meander whose turn is 2.3 at `amount` 1. No command that reads it is under way
    float* f = (float*)s.fold.p; double x = 0, z = 0; std::vector<double> xs(s.nx), zs(s.nx);
    for (U i = 0; i < s.nx; ++i) { const double turn = 2.3 * amount * std::cos(2 * M_PI * 4 * i / (s.nx - 1)), step = s.ex / (s.nx - 1); xs[i] = x, zs[i] = z, x += std::cos(turn) * step, z += std::sin(turn) * step; }
    const double mid = (xs.front() + xs.back()) / 2; for (U i = 0; i < s.nx; ++i) f[2 * i] = float(xs[i] - mid), f[2 * i + 1] = float(zs[i]);
  }
  p.grid = s.grid.at, p.order = g_holes && amount != 0 ? 6 + g_holes : 0;
  if (twelve) p.stride = 3, p.to = s.points12.at, run_all(kPose, s.NP);
  if (twenty_four) p.stride = 6, p.to = s.points24.at, run_all(kPose, s.NP);
}
void corners(const Shape& s) { p.stride = 3, p.points = s.points12.at, p.indices = s.indices.at, p.to = s.corners.at, run_all(kCorners, s.NT); }
void gather(const Shape& s) {
  p.stride = 3, p.points = s.points12.at, p.grid = s.corner_of.at, p.to = s.gathered.at, p.count = s.NC; if (s.NC <= 65535) run(kGather, s.NC); else run(kGather, 65535, (s.NC + 65534) / 65535);
}
void look(const Shape& s, float a) {
  const auto cross = [](const float a[3], const float b[3], float o[3]) { o[0] = a[1] * b[2] - a[2] * b[1], o[1] = a[2] * b[0] - a[0] * b[2], o[2] = a[0] * b[1] - a[1] * b[0]; };
  const auto unit = [](float* v) { const float l = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); for (int i = 0; i < 3; ++i) v[i] /= l; };
  struct View { float eye[3], at[3], sun[3], wide; };
  const View v = s.kind == 0 ? View{{2, -29, 4.5f}, {0, 0, -1.2f}, {.35f, .75f, .3f}, .75f} : s.kind == 1 ? View{{2 + a, -2.6f - 6 * a, 1 + a}, {1.8f * a, 0, 0}, {.4f, -.5f, .7f}, .6f}
               : s.kind == 2 ? View{{3.5f + 2 * a, -9 + 5 * a, 4.5f - 2 * a}, {0, -.5f * a, .3f}, {.4f, -.4f, .7f}, .62f} : View{{0, -7, 5.5f}, {0, -.3f, 0}, {.5f, -.4f, .35f}, .6f};
  float up_[3] = {0, 0, 1}, f[3], r[3], u[3]; for (int i = 0; i < 3; ++i) f[i] = v.at[i] - v.eye[i], p.sun[i] = v.sun[i], p.eye[i] = v.eye[i];
  unit(f), unit(p.sun), cross(f, up_, r), unit(r), cross(r, f, u);
  const float tx = v.wide, ty = tx * H / W, near = .05f;
  for (int i = 0; i < 3; ++i) p.right[i] = r[i] * tx, p.up[i] = u[i] * ty, p.ahead[i] = f[i];
  const auto dot = [&](const float* a) { return a[0] * v.eye[0] + a[1] * v.eye[1] + a[2] * v.eye[2]; };
  for (int i = 0; i < 4; ++i)  // by columns: x, y, depth (near / w: nearer is greater), w
    p.toClip[4 * i] = (i < 3 ? r[i] : -dot(r)) / tx, p.toClip[4 * i + 1] = (i < 3 ? u[i] : -dot(u)) / ty, p.toClip[4 * i + 2] = i < 3 ? 0 : near, p.toClip[4 * i + 3] = i < 3 ? f[i] : -dot(f);
  p.width = W, p.height = H;
}

// ---- structures
constexpr Flags kTrace = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_TRACE_BIT_KHR, kBuild = VK_BUILD_ACCELERATION_STRUCTURE_PREFER_FAST_BUILD_BIT_KHR,
                kUpdate = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_UPDATE_BIT_KHR, kCompact = VK_BUILD_ACCELERATION_STRUCTURE_ALLOW_COMPACTION_BIT_KHR;
std::vector<VkAccelerationStructureKHR> objects;
VkAccelerationStructureKHR object(const Buffer& b, Bytes n, bool is_top = false, Bytes from = 0) {
  VkAccelerationStructureCreateInfoKHR ci{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_CREATE_INFO_KHR}; ci.buffer = b.b, ci.offset = from, ci.size = n, ci.type = is_top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR;
  VkAccelerationStructureKHR o; OK(vkCreateAccelerationStructureKHR(dev, &ci, nullptr, &o)); objects.push_back(o); return o;
}
Addr address(VkAccelerationStructureKHR o) { VkAccelerationStructureDeviceAddressInfoKHR a{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_DEVICE_ADDRESS_INFO_KHR}; a.accelerationStructure = o; return vkGetAccelerationStructureDeviceAddressKHR(dev, &a); }

enum Kind { LooseRefit, Refit12, Refit24, Fresh, ClusterBuild, Instantiate };
struct Form {
  const char* name; Kind kind;
  Flags flags = 0;                           // of the structure; of clusters: of the bottom level
  bool compacted = false, in_place = false;  // refits: from a compacted structure; over the last one
  Flags cluster = 0, templ = 0;              // of the clusters made, of the templates
  bool shared = false;                       // the clusters' corners by 32-bit numbers from the shape's own points; else from the gathered
  U stride = 24;                             // of the shared points
  bool one = false;                          // one template for all clusters with the same triangles
  bool implicit = false;                     // the driver places the clusters
  U truncate = 0;
  bool numbered = false;                      // a cluster's number is its triangles' geometry index too
  U parts = 1; bool in_turn = false;         // not clusters: so many structures of a run of triangles each; one after another
  // made by prepare() and place()
  std::vector<VkAccelerationStructureKHR> rest, out; std::vector<Addr> blas; Bytes each = 0, each_scratch = 0, bottom = 0;
  Bytes structure = 0, scratch = 0, kept = 0, used = 0;  // a frame's structure, its scratch, what lies ready beside, what of the first is written
  Buffer infos, dst, sizes, blas_info; U n = 0;
};
Buffer g_dst, g_scratch, g_top, g_top_scratch, g_instance; VkAccelerationStructureKHR top;

VkAccelerationStructureGeometryKHR geometry(const Shape& s, Kind k) {
  VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR}; g.geometryType = VK_GEOMETRY_TYPE_TRIANGLES_KHR, g.flags = VK_GEOMETRY_OPAQUE_BIT_KHR;
  auto& t = g.geometry.triangles = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_TRIANGLES_DATA_KHR}; t.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT;
  if (k == LooseRefit) t.vertexData.deviceAddress = s.corners.at, t.vertexStride = 12, t.maxVertex = 3 * s.NT - 1, t.indexType = VK_INDEX_TYPE_NONE_KHR;
  else t.vertexData.deviceAddress = k == Refit24 ? s.points24.at : s.points12.at, t.vertexStride = k == Refit24 ? 24 : 12, t.maxVertex = s.NP - 1, t.indexType = VK_INDEX_TYPE_UINT32, t.indexData.deviceAddress = s.indices.at;
  return g;
}
VkAccelerationStructureBuildGeometryInfoKHR info(const VkAccelerationStructureGeometryKHR& g, Flags f, bool is_top) {
  VkAccelerationStructureBuildGeometryInfoKHR i{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_GEOMETRY_INFO_KHR}; i.type = is_top ? VK_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL_KHR : VK_ACCELERATION_STRUCTURE_TYPE_BOTTOM_LEVEL_KHR, i.flags = f, i.geometryCount = 1, i.pGeometries = &g; return i;
}
VkAccelerationStructureBuildSizesInfoKHR sizes(const VkAccelerationStructureGeometryKHR& g, Flags f, U n, bool is_top = false) {
  const auto i = info(g, f, is_top); VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR}; vkGetAccelerationStructureBuildSizesKHR(dev, VK_ACCELERATION_STRUCTURE_BUILD_TYPE_DEVICE_KHR, &i, &n, &z); return z;
}
void build(const VkAccelerationStructureGeometryKHR& g, Flags f, U n, VkAccelerationStructureKHR from, VkAccelerationStructureKHR to, Addr scratch, bool is_top = false, U first = 0) {
  auto i = info(g, f, is_top); i.mode = from ? VK_BUILD_ACCELERATION_STRUCTURE_MODE_UPDATE_KHR : VK_BUILD_ACCELERATION_STRUCTURE_MODE_BUILD_KHR, i.srcAccelerationStructure = from, i.dstAccelerationStructure = to, i.scratchData.deviceAddress = scratch;
  const VkAccelerationStructureBuildRangeInfoKHR r{n, g.geometry.triangles.indexType == VK_INDEX_TYPE_NONE_KHR ? first * 36 : first * 12, 0, 0}; const auto* rp = &r; vkCmdBuildAccelerationStructuresKHR(c, 1, &i, &rp);
}
// Two commands with nothing between them may run side by side, as one with several builds.
void build_parts(const Shape& s, const Form& f, const std::vector<VkAccelerationStructureKHR>& from, const std::vector<VkAccelerationStructureKHR>& to, Addr scratch, Bytes each_scratch) {
  const auto g = geometry(s, f.kind); const U each = (s.NT / f.parts + 127) / 128 * 128;
  for (U k = 0; k < f.parts; ++k) { build(g, f.flags, std::min(each, s.NT - k * each), from.empty() ? nullptr : from[k], to[k], f.in_turn ? scratch : scratch + k * each_scratch, false, k * each); if (f.in_turn) barrier(); }
}
// The cluster extension's one command. `count`: how many things it makes.
constexpr auto kImplicit = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_IMPLICIT_DESTINATIONS_NV, kExplicit = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_EXPLICIT_DESTINATIONS_NV, kSizes = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_MODE_COMPUTE_SIZES_NV;
constexpr auto kOpBuild = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_TRIANGLE_CLUSTER_NV, kOpTemplate = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_TRIANGLE_CLUSTER_TEMPLATE_NV,
               kOpInstance = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_INSTANTIATE_TRIANGLE_CLUSTER_NV, kOpBottom = VK_CLUSTER_ACCELERATION_STRUCTURE_OP_TYPE_BUILD_CLUSTERS_BOTTOM_LEVEL_NV;
using TemplateInfo = VkClusterAccelerationStructureBuildTriangleClusterTemplateInfoNV; using ClusterInfo = VkClusterAccelerationStructureBuildTriangleClusterInfoNV;
using InstanceInfo = VkClusterAccelerationStructureInstantiateClusterInfoNV; using BottomInfo = VkClusterAccelerationStructureBuildClustersBottomLevelInfoNV;
struct Op {
  VkClusterAccelerationStructureOpTypeNV type; VkClusterAccelerationStructureOpModeNV mode; Flags flags; U count; const Shape& s; const Form& f;
  VkClusterAccelerationStructureClustersBottomLevelInputNV bottom{VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_CLUSTERS_BOTTOM_LEVEL_INPUT_NV};
  VkClusterAccelerationStructureTriangleClusterInputNV tri{VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_TRIANGLE_CLUSTER_INPUT_NV};
  VkClusterAccelerationStructureInputInfoNV input() {
    const U points = (s.cw + 1) * (s.ch + 1);
    bottom.maxTotalClusterCount = bottom.maxClusterCountPerAccelerationStructure = s.NC;
    tri.vertexFormat = VK_FORMAT_R32G32B32_SFLOAT, tri.maxClusterUniqueGeometryCount = 1, tri.maxGeometryIndexValue = f.numbered ? s.NC - 1 : 0, tri.maxClusterTriangleCount = s.most(), tri.maxClusterVertexCount = points, tri.maxTotalTriangleCount = count * s.most(), tri.maxTotalVertexCount = count * points, tri.minPositionTruncateBitCount = f.truncate;
    VkClusterAccelerationStructureInputInfoNV i{VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_INPUT_INFO_NV}; i.maxAccelerationStructureCount = count, i.flags = flags, i.opType = type, i.opMode = mode;
    if (type == kOpBottom) i.opInput.pClustersBottomLevel = &bottom; else i.opInput.pTriangleClusters = &tri;
    return i;
  }
  VkAccelerationStructureBuildSizesInfoKHR sizes() { const auto i = input(); VkAccelerationStructureBuildSizesInfoKHR z{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_BUILD_SIZES_INFO_KHR}; vkGetClusterAccelerationStructureBuildSizesNV(dev, &i, &z); return z; }
  void record(Addr infos, U stride, Addr dst, Addr sizes_, Addr implicit, Addr scratch) {
    VkClusterAccelerationStructureCommandsInfoNV i{VK_STRUCTURE_TYPE_CLUSTER_ACCELERATION_STRUCTURE_COMMANDS_INFO_NV}; i.input = input(), i.scratchData = scratch, i.dstImplicitData = implicit;
    i.srcInfosArray = {infos, stride, Bytes(stride) * count}; if (dst) i.dstAddressesArray = {dst, 8, 8ull * count}; if (sizes_) i.dstSizesArray = {sizes_, 4, 4ull * count};
    vkCmdBuildClusterAccelerationStructureIndirectNV(c, &i);
  }
};
template <class Info> Info cluster_info(const Shape& s, const Form& f, U k, U id, bool with_places) {
  Info i{}; i.clusterID = id, i.triangleCount = s.tile[k].triangles, i.vertexCount = s.tile[k].points, i.positionTruncateBitCount = f.truncate, i.opacityMicromapIndexType = VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_8BIT_NV;
  i.baseGeometryIndexAndGeometryFlags.geometryFlags = VK_CLUSTER_ACCELERATION_STRUCTURE_GEOMETRY_OPAQUE_BIT_NV;
  if (f.shared) i.indexType = VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_32BIT_NV, i.indexBufferStride = 4, i.indexBuffer = s.shared.at + 12ull * s.most() * k, i.vertexBufferStride = uint16_t(f.stride), i.vertexBuffer = with_places ? (f.stride == 24 ? s.points24.at : s.points12.at) : 0;
  else i.indexType = VK_CLUSTER_ACCELERATION_STRUCTURE_INDEX_FORMAT_8BIT_NV, i.indexBufferStride = 1, i.indexBuffer = s.bytes_.at + 3ull * s.most() * k, i.vertexBufferStride = 12, i.vertexBuffer = with_places ? s.gathered.at + 12ull * s.tile[k].first : 0;
  return i;
}
// What a form keeps beside the frames, made from the shape at `rest`.
void prepare(const Shape& s, Form& f, float rest) {
  if (f.kind <= Fresh) {
    const auto z = sizes(geometry(s, f.kind), f.flags, f.parts == 1 ? s.NT : (s.NT / f.parts + 127) / 128 * 128); const auto each = [&](Bytes n) { return up(n, 256); };
    f.each = each(z.accelerationStructureSize), f.each_scratch = each(f.kind == Fresh ? z.buildScratchSize : z.updateScratchSize), f.structure = f.used = f.each * f.parts, f.scratch = f.each_scratch * (f.in_turn ? 1 : f.parts);
    if (f.kind == Fresh) return;
    const Buffer rests = buffer(f.structure); for (U k = 0; k < f.parts; ++k) f.rest.push_back(object(rests, f.each, false, k * f.each));
    const Buffer sc = scratch_buffer(each(z.buildScratchSize) * f.parts);
    begin(), pose(s, rest, true, true), barrier(), corners(s), barrier(), build_parts(s, f, {}, f.rest, sc.at, each(z.buildScratchSize)), barrier(), end();
    if (f.compacted) {
      VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qi.queryType = VK_QUERY_TYPE_ACCELERATION_STRUCTURE_COMPACTED_SIZE_KHR, qi.queryCount = 1; VkQueryPool cq; OK(vkCreateQueryPool(dev, &qi, nullptr, &cq));
      begin(), vkCmdResetQueryPool(c, cq, 0, 1), vkCmdWriteAccelerationStructuresPropertiesKHR(c, 1, &f.rest[0], qi.queryType, cq, 0), end(); uint64_t n = 0; OK(vkGetQueryPoolResults(dev, cq, 0, 1, 8, &n, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT));
      const auto small = object(buffer(n), n); VkCopyAccelerationStructureInfoKHR ci{VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR}; ci.src = f.rest[0], ci.dst = small, ci.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_COMPACT_KHR;
      begin(), vkCmdCopyAccelerationStructureKHR(c, &ci), end(); f.rest[0] = small, f.each = f.structure = f.used = n;
    }
    f.kept = f.structure; return;
  }
  const U n = f.n = s.NC; Bytes clusters = 0; Op make{f.kind == Instantiate ? kOpInstance : kOpBuild, f.implicit ? kImplicit : kExplicit, f.cluster, n, s, f};
  f.sizes = buffer(4ull * n), f.dst = buffer(8ull * n);
  std::vector<Addr> off(n);
  if (f.kind == Instantiate) {
    begin(), pose(s, rest, true, true), barrier(), gather(s), barrier(), end();
    std::vector<TemplateInfo> t; std::vector<U> which(n);
    if (f.one) {  // clusters of one size have the same triangles
      std::vector<Tile> seen; for (U k = 0; k < n; ++k) { U i = 0; while (i < seen.size() && (seen[i].points != s.tile[k].points || seen[i].triangles != s.tile[k].triangles)) ++i; if (i == seen.size()) seen.push_back(s.tile[k]), t.push_back(cluster_info<TemplateInfo>(s, f, k, 0, false)); which[k] = i; }
    } else for (U k = 0; k < n; ++k) t.push_back(cluster_info<TemplateInfo>(s, f, k, 0, true)), which[k] = k;
    const U m = U(t.size()); const Buffer ti = put(t), td = buffer(8ull * m), tz = buffer(4ull * m);
    Op size{kOpTemplate, kSizes, f.templ, m, s, f}, fill{kOpTemplate, kExplicit, f.templ, m, s, f}; const Buffer sc = scratch_buffer(std::max(size.sizes().buildScratchSize, fill.sizes().buildScratchSize));
    begin(), size.record(ti.at, sizeof t[0], 0, tz.at, 0, sc.at), barrier(), end();
    Bytes sum = 0; std::vector<Addr> where(m); for (U k = 0; k < m; ++k) where[k] = sum, sum += up(((U*)tz.p)[k], cp.clusterTemplateByteAlignment);
    const Buffer templates = buffer(sum + 256); f.kept = sum; for (Addr& a : where) a += up(templates.at, 256); std::memcpy(td.p, where.data(), 8ull * m);
    begin(), fill.record(ti.at, sizeof t[0], td.at, tz.at, 0, sc.at), barrier(), end();
    std::vector<InstanceInfo> in(n);
    for (U k = 0; k < n; ++k) { in[k] = {}, in[k].clusterIdOffset = k, in[k].geometryIndexOffset = f.numbered ? k : 0, in[k].clusterTemplateAddress = where[which[k]]; if (f.one) in[k].vertexBuffer = {s.gathered.at + 12ull * s.tile[k].first, 12}; }
    f.infos = put(in);
    // the most a cluster takes whatever its points are, which are not given (they must be where the template has none)
    Op ask{kOpInstance, kSizes, f.cluster, n, s, f}; const Buffer sc2 = scratch_buffer(ask.sizes().buildScratchSize); begin(), ask.record(f.infos.at, sizeof in[0], 0, f.sizes.at, 0, sc2.at), barrier(), end();
    for (U k = 0; k < n; ++k) in[k].vertexBuffer = f.shared ? VkStridedDeviceAddressNV{f.stride == 24 ? s.points24.at : s.points12.at, f.stride} : VkStridedDeviceAddressNV{s.gathered.at + 12ull * s.tile[k].first, 12};
    std::memcpy(f.infos.p, in.data(), n * sizeof in[0]);
    for (U k = 0; k < n; ++k) off[k] = clusters, clusters += up(((U*)f.sizes.p)[k], cp.clusterByteAlignment);
  } else {
    std::vector<ClusterInfo> b(n); for (U k = 0; k < n; ++k) b[k] = cluster_info<ClusterInfo>(s, f, k, k, true);
    f.infos = put(b); const Bytes each = up(Op{kOpBuild, kExplicit, f.cluster, n, s, f}.sizes().accelerationStructureSize, cp.clusterByteAlignment); for (U k = 0; k < n; ++k) off[k] = clusters, clusters += each;
  }
  if (f.implicit) clusters = make.sizes().accelerationStructureSize;
  const auto bz = Op{kOpBottom, kExplicit, f.flags, 1, s, f}.sizes();
  clusters = up(clusters, 65536), f.bottom = clusters, f.structure = clusters + bz.accelerationStructureSize, f.scratch = std::max(bz.buildScratchSize, make.sizes().buildScratchSize);
  const BottomInfo bi{n, 8, f.dst.at}; f.blas_info = buffer(64); std::memset(f.blas_info.p, 0, 64), std::memcpy(f.blas_info.p, &bi, sizeof bi); std::memcpy(f.dst.p, off.data(), 8ull * n);
}
// One destination and one scratch serve all forms: each frame makes its structure whole.
void place(std::vector<Form>& forms) {
  Bytes dst = 0, scratch = 0; for (const Form& f : forms) dst = std::max(dst, f.structure), scratch = std::max(scratch, f.scratch);
  g_dst = buffer(dst + 65536), g_scratch = scratch_buffer(scratch); const Addr base = up(g_dst.at, 65536);
  for (Form& f : forms)
    if (f.kind <= Fresh) for (U k = 0; k < f.parts; ++k) f.out.push_back(object(g_dst, f.each, false, k * f.each)), f.blas.push_back(address(f.out[k]));
    else { Addr* a = (Addr*)f.dst.p; for (U k = 0; k < f.n; ++k) a[k] += base; f.blas.push_back(base + f.bottom); std::memcpy((char*)f.blas_info.p + 32, &f.blas[0], 8); }
}
// The frame's own work for a form, with a stamp before and after each part: what it reads made ready (corners,
// gathering); the structure, or the clusters; the bottom level over clusters.
void make(const Shape& s, const Form& f) {
  if (f.in_place) { VkCopyAccelerationStructureInfoKHR ci{VK_STRUCTURE_TYPE_COPY_ACCELERATION_STRUCTURE_INFO_KHR}; ci.src = f.rest[0], ci.dst = f.out[0], ci.mode = VK_COPY_ACCELERATION_STRUCTURE_MODE_CLONE_KHR; vkCmdCopyAccelerationStructureKHR(c, &ci); }
  stamp();
  if (f.kind == LooseRefit) corners(s); else if (f.kind >= ClusterBuild && !f.shared) gather(s);
  stamp();
  if (f.kind <= Fresh) build_parts(s, f, f.kind == Fresh ? std::vector<VkAccelerationStructureKHR>{} : f.in_place ? f.out : f.rest, f.out, g_scratch.at, f.each_scratch);
  else Op{f.kind == Instantiate ? kOpInstance : kOpBuild, f.implicit ? kImplicit : kExplicit, f.cluster, f.n, s, f}.record(f.infos.at, f.kind == Instantiate ? sizeof(InstanceInfo) : sizeof(ClusterInfo), f.dst.at, f.sizes.at, f.implicit ? up(g_dst.at, 65536) : 0, g_scratch.at);
  stamp();
  if (f.kind >= ClusterBuild) Op{kOpBottom, kExplicit, f.flags, 1, s, f}.record(f.blas_info.at, sizeof(BottomInfo), f.blas_info.at + 32, f.blas_info.at + 48, 0, g_scratch.at);
  stamp();
}
VkAccelerationStructureGeometryKHR instances() { VkAccelerationStructureGeometryKHR g{VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_KHR}; g.geometryType = VK_GEOMETRY_TYPE_INSTANCES_KHR; g.geometry.instances = {VK_STRUCTURE_TYPE_ACCELERATION_STRUCTURE_GEOMETRY_INSTANCES_DATA_KHR}; g.geometry.instances.data.deviceAddress = g_instance.at; return g; }
Addr g_beside = 0;  // an ordinary structure that stands in the scene too, half a metre lower
void make_top(const Form& f) {
  VkAccelerationStructureInstanceKHR all[64]; U n = U(f.blas.size()); for (U k = 0; k < n; ++k) { auto& i = all[k] = {}; i.transform.matrix[0][0] = i.transform.matrix[1][1] = i.transform.matrix[2][2] = 1, i.mask = 255, i.flags = VK_GEOMETRY_INSTANCE_TRIANGLE_FACING_CULL_DISABLE_BIT_KHR, i.accelerationStructureReference = f.blas[k]; }
  if (g_beside) all[n] = all[0], all[n].transform.matrix[2][3] = -.5f, all[n++].accelerationStructureReference = g_beside;
  vkCmdUpdateBuffer(c, g_instance.b, 0, n * sizeof all[0], all); barrier(); build(instances(), kTrace, n, nullptr, top, g_top_scratch.at, true);
}

// ---- asking
Buffer g_seen, g_answer[4], g_right[4], g_counts, g_read;
void bind_top() { vkCmdBindDescriptorSets(c, VK_PIPELINE_BIND_POINT_COMPUTE, layout, 0, 1, &set, 0, nullptr); }
void ask(U k, Addr to) { p.seen = g_seen.at, p.to = to; bind_top(); run(kAsk[k], (W + 7) / 8, (H + 7) / 8); }
struct Count { U off, far, other, most; };
Count compare(U k, Addr a, Addr b) { std::memset(g_counts.p, 0, 16); begin(); p.to = a, p.seen = b, p.grid = g_counts.at, p.order = k == 1 || k == 2; run_all(kCompare, W * H); barrier(); end(); Count o; std::memcpy(&o, g_counts.p, 16); return o; }
void read_back(std::initializer_list<const Buffer*> from) { begin(); Bytes to = 0; for (const Buffer* b : from) { const VkBufferCopy all{0, to, b->n}; vkCmdCopyBuffer(c, b->b, g_read.b, 1, &all); to += b->n; } barrier(); end(); }
void frame(const Shape& s, const Form& f, float amount, std::array<std::vector<double>, 8>* t = nullptr) {
  begin(), look(s, amount), pose(s, amount, !(f.kind == Refit24 || (f.shared && f.stride == 24)), f.kind == Refit24 || (f.shared && f.stride == 24)), make(s, f), make_top(f), stamp();
  for (U k = 0; k < 4; ++k) ask(k, g_answer[k].at), stamp();
  const auto ms = end(); if (t) for (std::size_t i = 0; i < ms.size(); ++i) (*t)[i].push_back(ms[i]);
}
// The picture's own rays by the reference's structure, their places, and the right answers to every question.
void reference(const Shape& s, const Form& f, float amount, const char* picture) {
  begin(), look(s, amount), pose(s, amount, true, true), make(s, f), make_top(f), barrier();
  p.points = s.points12.at, p.stride = 3, p.indices = s.indices.at, p.to = g_seen.at; bind_top(); run(kSeen, (W + 7) / 8, (H + 7) / 8), barrier();
  for (U k = 0; k < 4; ++k) ask(k, g_right[k].at);
  barrier(); end(); read_back({&g_seen, &g_right[1], &g_right[2]});
  const float* v = (const float*)g_read.p; const float *sh = v + 6ull * W * H, *sk = sh + W * H; U here = 0, dark = 0, away = 0; double open = 0; std::vector<uint8_t> pic(W * H);
  for (U i = 0; i < W * H; ++i) {
    const float* n = v + 6 * i + 3; if (n[0] == 0 && n[1] == 0 && n[2] == 0) { pic[i] = 40; continue; }
    const float part = (4 - __builtin_popcount(U(sk[i]))) / 4.f, l = std::max(0.f, n[0] * p.sun[0] + n[1] * p.sun[1] + n[2] * p.sun[2]);
    ++here, dark += sh[i] == 1, away += sh[i] == 0, open += part, pic[i] = uint8_t(60 + 40 * part + (sh[i] == 2 ? 150 * l : 0));
  }
  std::printf("  %s at %.2f, %u triangles %s, %u clusters of %u: covers %.0f%% of the picture; of that %.0f%% turned from the sun, %.0f%% in shadow; %.0f%% of the sky open\n", shape_names[s.kind], amount, s.NT, order_names[s.order], s.NC, s.most(), 100. * here / (W * H), 100. * away / std::max(1u, here), 100. * dark / std::max(1u, here), 100. * open / std::max(1u, here));
  if (picture) { std::ofstream o(picture, std::ios::binary); o << "P5\n" << W << " " << H << "\n255\n"; o.write((char*)pic.data(), pic.size()); }
}
double least(const std::vector<double>& v) { return v.empty() ? 0 : *std::min_element(v.begin(), v.end()); }
double middle(std::vector<double> v) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); return v[v.size() / 2]; }
double now() { static const auto t0 = std::chrono::steady_clock::now(); return std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(); }
double g_warm = 0; int g_twice = 2, g_more = 1;  // g_more: so many times the rounds that a suite asks for

// Every form on one shape: right answers first, by the first form, then `rounds` rounds in turn.
void study(Shape& s, std::vector<Form> forms, float rest, const std::vector<float>& amounts, int rounds, const char* picture = nullptr) {
  if (!clusters_here) std::erase_if(forms, [](const Form& f) { return f.kind >= ClusterBuild; });
  for (Form& f : forms) prepare(s, f, rest);
  place(forms);
  for (float amount : amounts) {
    reference(s, forms[0], amount, picture);
    std::vector<std::array<Count, 4>> wrong(forms.size()); std::vector<bool> changes(forms.size());
    for (std::size_t i = 0; i < forms.size(); ++i) {
      Form& f = forms[i]; frame(s, f, amount);
      if (f.kind >= ClusterBuild) { f.used = ((U*)f.blas_info.p)[12]; for (U k = 0; k < f.n; ++k) f.used += ((U*)f.sizes.p)[k]; }
      for (U k = 0; k < 4; ++k) wrong[i][k] = compare(k, g_answer[k].at, g_right[k].at);
      read_back({&g_answer[0], &g_answer[1], &g_answer[2], &g_answer[3]}); const std::vector<char> was((char*)g_read.p, (char*)g_read.p + 16ull * W * H);
      for (int r = 0; r < g_twice; ++r) frame(s, f, amount), read_back({&g_answer[0], &g_answer[1], &g_answer[2], &g_answer[3]}), changes[i] = changes[i] || std::memcmp(was.data(), g_read.p, was.size());
    }
    while (now() < g_warm) for (const Form& f : forms) frame(s, f, amount);
    std::vector<std::array<std::vector<double>, 8>> t(forms.size()); for (int r = 0; r < rounds * g_more; ++r) for (std::size_t i = 0; i < forms.size(); ++i) frame(s, forms[i], amount, &t[i]);
    std::printf("  %-44s %6s %6s %6s | %6s (%6s) %5s | %6s %6s %6s %6s | %6s %6s %6s %6s | %s\n", "ms, the least of the rounds", "ready", "make", "bottom", "all", "middle", "top", asks[0], asks[1], asks[2], asks[3], "MB", "used", "scrat.", "kept", "off: first (hit for miss; far; most, ppm), shadow, sky, fill | words that differ at all");
    for (std::size_t i = 0; i < forms.size(); ++i) {
      const Form& f = forms[i]; const auto& v = t[i]; std::vector<double> sum(v[0].size()); for (std::size_t r = 0; r < sum.size(); ++r) sum[r] = v[0][r] + v[1][r] + v[2][r];
      std::printf("  %-44s %6.3f %6.3f %6.3f | %6.3f (%6.3f) %5.3f | %6.3f %6.3f %6.3f %6.3f | %6.1f %6.1f %6.1f %6.1f |", f.name, least(v[0]), least(v[1]), least(v[2]), least(sum), middle(sum), least(v[3]), least(v[4]), least(v[5]), least(v[6]), least(v[7]), f.structure / 1e6, f.used / 1e6, f.scratch / 1e6, f.kept / 1e6);
      for (U k = 0; k < 4; ++k) if (k == 1 || k == 2) std::printf(" %u", wrong[i][k].other); else std::printf(" %u;%u;%u", wrong[i][k].other, wrong[i][k].far, wrong[i][k].most);
      std::printf(" | %u", wrong[i][0].off + wrong[i][1].off + wrong[i][2].off + wrong[i][3].off);
      std::printf("%s\n", changes[i] ? "  NOT THE SAME TWICE" : "");
    }
    std::fflush(stdout);
  }
  for (auto o : objects) vkDestroyAccelerationStructureKHR(dev, o, nullptr);
  objects.clear();
}

// The core clock now, in MHz; 0 where nobody says.
unsigned clock_now() {
  static int (*get)(void*, int, unsigned*) = nullptr; static void* card = nullptr;
  static const bool there = [] {
    void* l = dlopen("libnvidia-ml.so.1", RTLD_NOW); if (!l) return false;
    const auto init = (int (*)())dlsym(l, "nvmlInit_v2"); const auto by = (int (*)(unsigned, void**))dlsym(l, "nvmlDeviceGetHandleByIndex_v2"); get = (int (*)(void*, int, unsigned*))dlsym(l, "nvmlDeviceGetClockInfo");
    return init && by && get && init() == 0 && by(0, &card) == 0;
  }();
  unsigned mhz = 0; return there && get(card, 0, &mhz) == 0 ? mhz : 0;
}
// One form at a time, `seconds` of making and as many of asking, so that the clock settles to that load alone: in turns
// the forms before one set its clock. The middle of the second half of each.
void steady(Shape& s, std::vector<Form> forms, float rest, float amount, double seconds) {
  for (Form& f : forms) prepare(s, f, rest);
  place(forms); reference(s, forms[0], amount, nullptr);  // the first must not be of clusters: its hits name triangles by themselves
  while (now() < g_warm) for (const Form& f : forms) frame(s, f, amount);
  std::printf("  %-44s %8s at MHz | %8s %8s %8s %8s %8s at MHz\n", "steady, ms", "make", asks[0], asks[1], asks[2], asks[3], "together");
  for (const Form& f : forms) {
    std::vector<double> v[2][5]; double mhz[2] = {}; int seen[2] = {};
    for (int part = 0; part < 2; ++part) {
      frame(s, f, amount);
      for (const double t0 = now(); now() - t0 < seconds;) {
        const bool late = now() - t0 > seconds / 2; begin();
        if (part == 0) look(s, amount), pose(s, amount, !(f.kind == Refit24 || (f.shared && f.stride == 24)), f.kind == Refit24 || (f.shared && f.stride == 24)), make(s, f);
        else { stamp(); for (U k = 0; k < 4; ++k) ask(k, g_answer[k].at), stamp(); }
        const auto ms = end(); if (!late) continue;
        double all = 0; for (std::size_t i = 0; i < ms.size(); ++i) v[part][i].push_back(ms[i]), all += ms[i];
        v[part][4].push_back(all); if (v[part][4].size() % 8 == 1) mhz[part] += clock_now(), ++seen[part];
      }
    }
    std::printf("  %-44s %8.3f %7.0f | %8.3f %8.3f %8.3f %8.3f %8.3f %7.0f\n", f.name, middle(v[0][4]), mhz[0] / seen[0], middle(v[1][0]), middle(v[1][1]), middle(v[1][2]), middle(v[1][3]), middle(v[1][4]), mhz[1] / seen[1]);
  }
  std::fflush(stdout); for (auto o : objects) vkDestroyAccelerationStructureKHR(dev, o, nullptr);
  objects.clear();
}
// Whether a hit names its triangle: the first rays again, and how far the place that the triangle gives is from the ray's.
void which(Shape& s, std::vector<Form> forms, float amount, int rounds) {
  for (Form& f : forms) prepare(s, f, 0);
  place(forms); reference(s, forms[0], amount, nullptr);
  for (int by = 0; by < 2; ++by) for (const Form& f : forms) {
    if (by == 0 ? f.kind >= ClusterBuild && !f.numbered : f.kind < ClusterBuild) continue;  // an ordinary structure's cluster number is not defined
    std::vector<double> ms; U hits = 0, wrong = 0; double most = 0;
    for (int r = 0; r < rounds; ++r) {
      begin(), look(s, amount), pose(s, amount, true, true), make(s, f), make_top(f), stamp();
      p.points = s.points24.at, p.stride = 6, p.indices = f.kind >= ClusterBuild ? s.shared.at : s.indices.at, p.order = f.kind >= ClusterBuild ? s.most() : 0, p.to = g_answer[0].at; bind_top(); run(kWhich[by], (W + 7) / 8, (H + 7) / 8), stamp(); ms.push_back(end().back());
    }
    read_back({&g_answer[0]}); const float* e = (const float*)g_read.p; for (U i = 0; i < W * H; ++i) if (e[i] >= 0) ++hits, wrong += e[i] > 1e-3, most = std::max(most, double(e[i]));
    std::printf("  %-46s triangle by its %s: %.3f ms (%.3f), %u hits, %u with a place over 1 mm off, the most %.6f m; %.1f MB\n", f.name, by ? "cluster" : "geometry", least(ms), middle(ms), hits, wrong, most, f.used / 1e6);
  }
  std::fflush(stdout); for (auto o : objects) vkDestroyAccelerationStructureKHR(dev, o, nullptr);
  objects.clear();
}

// ---- the raster
enum Way { Pull, Indexed, TileMesh };
double draw(const Shape& s, float amount, Way w, U k) {
  begin(), look(s, amount);
  VkImageMemoryBarrier2 im[2]; for (int i = 0; i < 2; ++i) im[i] = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_MEMORY_READ_BIT, VK_IMAGE_LAYOUT_UNDEFINED, i ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, 0, 0, i ? depth[k] : ids[k], {VkImageAspectFlags(i ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_COLOR_BIT), 0, 1, 0, 1}};
  VkDependencyInfo d{VK_STRUCTURE_TYPE_DEPENDENCY_INFO}; d.imageMemoryBarrierCount = 2, d.pImageMemoryBarriers = im; vkCmdPipelineBarrier2(c, &d);
  stamp();
  VkRenderingAttachmentInfo a[2]; for (auto& x : a) x = {VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO};
  a[0].imageView = vids[k], a[0].imageLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, a[1].imageView = vdepth[k], a[1].imageLayout = VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_OPTIMAL;
  a[0].loadOp = a[1].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, a[0].storeOp = a[1].storeOp = VK_ATTACHMENT_STORE_OP_STORE;
  VkRenderingInfo r{VK_STRUCTURE_TYPE_RENDERING_INFO}; r.renderArea = {{0, 0}, {W, H}}, r.layerCount = 1, r.colorAttachmentCount = 1, r.pColorAttachments = a, r.pDepthAttachment = a + 1;
  vkCmdBeginRendering(c, &r); const VkViewport vp{0, float(H), float(W), -float(H), 0, 1}; vkCmdSetViewport(c, 0, 1, &vp); vkCmdSetScissor(c, 0, 1, &r.renderArea);
  p.points = s.points24.at, p.stride = 6, p.grid = s.corner_of.at, p.order = s.most(), p.indices = s.indices.at, p.count = s.NC, p.tiles = s.tiles.at, p.boxes = s.boxes.at, p.bytes = s.bytes_.at;
  vkCmdBindPipeline(c, VK_PIPELINE_BIND_POINT_GRAPHICS, (w == Pull ? gPull : w == Indexed ? gIndexed : gTile)[k]); vkCmdPushConstants(c, layout, kAll, 0, sizeof p, &p);
  if (w == Pull) vkCmdDraw(c, 3 * s.NT, 1, 0, 0); else if (w == Indexed) vkCmdBindIndexBuffer(c, s.indices.b, 0, VK_INDEX_TYPE_UINT32), vkCmdDrawIndexed(c, 3 * s.NT, 1, 0, 0, 0); else vkCmdDrawMeshTasksEXT(c, 1024, (s.NC + 1023) / 1024, 1);
  vkCmdEndRendering(c); stamp(); return end()[0];
}
void raster(const Shape& s, float amount, int rounds) {
  begin(), pose(s, amount, true, true), barrier(), gather(s), barrier(), end();
  const char* names[] = {"corners pulled, three a triangle", "an index buffer", "clusters, a mesh shader that culls to the view"};
  std::vector<double> t[3][2]; for (int r = 0; r < rounds * g_more; ++r) for (U k = 0; k < 2; ++k) for (U w = 0; w < 3; ++w) t[w][k].push_back(draw(s, amount, Way(w), k));
  for (U w = 0; w < 3; ++w) std::printf("  raster, %s at %.2f, %u triangles %s: %-46s 4 samples %.3f (%.3f), 8 samples %.3f (%.3f)\n", shape_names[s.kind], amount, s.NT, order_names[s.order], names[w], least(t[w][0]), middle(t[w][0]), least(t[w][1]), middle(t[w][1]));
  std::fflush(stdout);
}

int main(int argc, char** argv) {
  device(), now();
  g_seen = buffer(24ull * W * H); for (auto* b : {&g_answer, &g_right}) for (Buffer& x : *b) x = buffer(4ull * W * H);
  g_counts = buffer(64, true), g_read = buffer(32ull * W * H, true), g_instance = buffer(64 * 64);
  { const auto z = sizes(instances(), kTrace, 64, true); g_top = buffer(z.accelerationStructureSize), g_top_scratch = scratch_buffer(z.buildScratchSize); top = object(g_top, z.accelerationStructureSize, true); objects.clear(); }
  VkWriteDescriptorSetAccelerationStructureKHR wa{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET_ACCELERATION_STRUCTURE_KHR}; wa.accelerationStructureCount = 1, wa.pAccelerationStructures = &top;
  VkWriteDescriptorSet wr{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, &wa}; wr.dstSet = set, wr.descriptorCount = 1, wr.descriptorType = VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR; vkUpdateDescriptorSets(dev, 1, &wr, 0, nullptr);
  const std::size_t base = held.size();

  const Form fresh{"made anew, to trace fast", Fresh, kTrace}, quick{"made anew, to build fast", Fresh, kBuild};
  const Form today{"refit from loose corners (today)", LooseRefit, kTrace | kUpdate}, r12{"refit, shared points of 12 bytes", Refit12, kTrace | kUpdate}, r24{"refit, shared points of 24 bytes", Refit24, kTrace | kUpdate};
  Form r24q = r24; r24q.name = "... whose rest was built fast", r24q.flags = kBuild | kUpdate;
  Form r24c = r24; r24c.name = "... from a compacted rest", r24c.flags |= kCompact, r24c.compacted = true;
  Form r24p = r24; r24p.name = "... in place", r24p.in_place = true;
  Form cb{"clusters built", ClusterBuild, kBuild}; cb.cluster = kBuild;
  Form cbs = cb; cbs.name = "clusters built, shared points", cbs.shared = true;
  Form ct{"clusters from templates, gathered corners", Instantiate, kBuild}; ct.cluster = kBuild, ct.templ = kTrace;
  Form cs = ct; cs.name = "clusters from templates, shared points", cs.shared = true;
  Form cs12 = cs; cs12.name = "... shared, points of 12 bytes", cs12.stride = 12;
  Form co = ct; co.name = "clusters from one template, gathered", co.one = true;
  Form cbt = cs; cbt.name = "... shared, bottom level to trace fast", cbt.flags = kTrace;
  Form ctt = cbt; ctt.name = "... shared, clusters to trace fast too", ctt.cluster = kTrace;
  Form cqq = cs; cqq.name = "... shared, templates to build fast", cqq.templ = kBuild;
  Form cn = cs; cn.name = "... shared, numbered as geometries", cn.numbered = true;
  Form ci = cs; ci.name = "... shared, the driver places them", ci.implicit = true;
  Form cu = cs; cu.name = "... shared, 4 bits of the places dropped", cu.truncate = 4;
  const auto parted = [](Form f, U n, bool in_turn, const char* name) { f.parts = n, f.in_turn = in_turn, f.name = name; return f; };
  const std::vector<Form> split{fresh, parted(fresh, 4, false, "... 4 parts"), parted(fresh, 16, false, "... 16 parts"), parted(fresh, 16, true, "... 16 parts in turn"), quick, parted(quick, 16, false, "... 16 parts"), r24, parted(r24, 4, false, "... 4 parts"), parted(r24, 16, false, "... 16 parts"), parted(r24, 16, true, "... 16 parts in turn"),
                                r24q, parted(r24q, 4, false, "... 4 parts"), parted(r24q, 16, false, "... 16 parts"), parted(r24q, 16, true, "... 16 parts in turn"), parted(r24q, 64, false, "... 64 parts")};
  const std::vector<Form> every{fresh, quick, today, r12, r24, r24q, r24c, r24p, cb, ct, cs, cs12, co, cbt, ctt, cqq, ci, cu};
  const std::vector<float> seas{0.3f, 1.5f};
  struct Cells { U w, h; }; struct Size { U nx, ny; }; const Size quarter{385, 329}, one{769, 657}, storm{1500, 1270}, eight{2177, 1841};

  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i]; const double t0 = now(); std::printf("== %s\n", a.c_str());
    if (a.rfind("warm=", 0) == 0) { g_warm = now() + std::atof(a.c_str() + 5); continue; }
    if (a.rfind("twice=", 0) == 0) { g_twice = std::atoi(a.c_str() + 6); continue; }
    if (a.rfind("more=", 0) == 0) { g_more = std::atoi(a.c_str() + 5); continue; }
    if (a == "small-old") { Shape s = shape(0, 65, 50, Tiles); study(s, {fresh, quick, today, r12, r24, r24q, r24c, r24p}, 0, {1.5f}, 5); raster(s, 1.5f, 5); }
    if (a == "small-clusters") { Shape s = shape(0, 65, 50, Tiles); study(s, {fresh, cb, ct, cs, co, cbt, ctt, cqq, ci, cu}, 0, {1.5f}, 5); }
    if (a == "looks") for (U k = 0; k < 4; ++k) { Shape s = shape(k, one.nx, one.ny, Tiles); for (float v : k ? std::vector<float>{0.f, .25f, .5f, 1.f} : seas) { char n[64]; std::snprintf(n, sizeof n, "look-%s-%.2f.pgm", shape_names[k], v); study(s, {fresh, r24, cs}, 0, {v}, 3, n); } release(base); }
    if (a == "forms") { Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); study(s, every, 0, {1.5f}, 25); }
    if (a == "counts") for (Cells z : {Cells{4, 4}, Cells{8, 4}, Cells{8, 8}, Cells{16, 8}}) { Shape s = shape(0, storm.nx, storm.ny, Tiles, z.w, z.h); study(s, {fresh, ct, cs, cs12, co, cb}, 0, {1.5f}, 15); if (z.w < 16) raster(s, 1.5f, 15); release(base); }
    if (a == "parts") { Shape s = shape(0, storm.nx, storm.ny, Tiles); study(s, split, 0, {1.5f}, 10); }
    if (a == "orders") for (Order o : {Row, Tiles, Morton, Random}) { Shape s = shape(0, storm.nx, storm.ny, o, 8, 4); study(s, {fresh, quick, today, r12, r24, ct, cs}, 0, seas, 15); raster(s, 1.5f, 15); release(base); }
    if (a == "which") { Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); study(s, {fresh, cs, cn}, 0, {1.5f}, 10); which(s, {fresh, cs, cn}, 1.5f, 10); }
    if (a == "mixed") {  // clusters and an ordinary structure under one top level
      Shape flat = shape(0, quarter.nx, quarter.ny, Tiles); const auto g = geometry(flat, Fresh); const auto z = sizes(g, kTrace, flat.NT); const auto o = object(buffer(z.accelerationStructureSize), z.accelerationStructureSize); const Buffer sc = scratch_buffer(z.buildScratchSize);
      begin(), pose(flat, 0, true, false), barrier(), build(g, kTrace, flat.NT, nullptr, o, sc.at), barrier(), end(); g_beside = address(o);
      Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); study(s, {fresh, r24, cs}, 0, {1.5f}, 10); g_beside = 0;
    }
    if (a == "holes") { g_holes = 1; Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); study(s, {fresh, quick, ct, cs, co}, 0, {1.5f}, 10, "look-holes.pgm"); g_holes = 0; }
    if (a == "one-hole") { g_holes = 2; Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); study(s, {fresh, cs}, 0, {1.5f}, 5); g_holes = 0; }
    if (a == "exact") for (U k = 0; k < 4; ++k) { Shape s = shape(k, storm.nx, storm.ny, Tiles, 8, 4); study(s, {fresh, quick, today, r12, r24, cs}, 0, {k ? 1.f : 1.5f}, 2); release(base); }
    if (a == "holes-by-index") {  // the points stay as they are; a triangle that names one without a place names one point three times
      g_holes = 1; Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); begin(), pose(s, 1.5f, false, true), barrier(), end();
      std::vector<float> at(6ull * s.NP); std::memcpy(at.data(), s.points24.p, 24ull * s.NP); const auto placed = [&](U v) { return at[6ull * v] == at[6ull * v]; };
      U* t = (U*)s.shared.p; std::vector<U> tri(t, t + 3ull * s.most() * s.NC); U any = 0, dropped = 0, empty = 0; while (!placed(any)) ++any;
      for (U k = 0; k < s.NC; ++k) {
        U* of = &tri[3ull * s.most() * k]; U keep = ~0u; for (U i = 0; i < 3 * s.most() && keep == ~0u; ++i) if (placed(of[i])) keep = of[i];
        empty += keep == ~0u; if (keep == ~0u) keep = any;
        for (U i = 0; i < s.most(); ++i) if (U* v = of + 3 * i; !placed(v[0]) || !placed(v[1]) || !placed(v[2])) v[0] = v[1] = v[2] = keep, ++dropped;
      }
      std::memcpy(t, tri.data(), 4 * tri.size()); std::printf("  %u of %u triangles left out, %u clusters of %u whole\n", dropped, s.NT, empty, s.NC);
      study(s, {fresh, cbs, cs}, 0, {1.5f}, 10); g_holes = 0;
    }
    if (a == "steady-counts") for (Cells z : {Cells{4, 4}, Cells{8, 4}, Cells{8, 8}, Cells{16, 8}}) { Shape s = shape(0, storm.nx, storm.ny, Tiles, z.w, z.h); steady(s, {fresh, cs, cs12, cbs}, 0, 1.5f, .8); release(base); }
    if (a == "steady") {
      for (float v : seas) { Shape s = shape(0, storm.nx, storm.ny, Tiles, 8, 4); steady(s, {fresh, quick, today, r12, r24, cs, cs12}, 0, v, .8); release(base); }
      for (Cells z : {Cells{4, 4}, Cells{8, 8}, Cells{16, 8}}) { Shape s = shape(0, storm.nx, storm.ny, Tiles, z.w, z.h); steady(s, {fresh, cs, cs12}, 0, 1.5f, .8); release(base); }
      struct Bent { U kind; float rest, amount; }; for (Bent b : {Bent{1, 0, 1}, Bent{2, 0, 1}, Bent{2, 1, .75f}, Bent{2, 1, .5f}, Bent{3, 0, .1f}, Bent{3, 0, .25f}, Bent{3, 0, .5f}, Bent{3, 0, 1}}) { Shape s = shape(b.kind, storm.nx, storm.ny, Tiles, 8, 4); std::printf("  at rest at %.0f:\n", b.rest); steady(s, {fresh, r24, cs}, b.rest, b.amount, .8); release(base); }
    }
    if (a == "sizes") for (Size z : {quarter, one, eight}) { Shape s = shape(0, z.nx, z.ny, Tiles, 8, 4); study(s, {fresh, quick, today, r24, cs}, 0, {1.5f}, 15); raster(s, 1.5f, 15); release(base); }
    if (a == "deform") for (U k = 1; k < 4; ++k) { Shape s = shape(k, one.nx, one.ny, Tiles, 8, 4); study(s, {fresh, quick, r24, cs}, 0, {0.f, .1f, .25f, .5f, .75f, 1.f}, 10); release(base); }
    if (a == "deform-storm") for (U k = 1; k < 4; ++k) { Shape s = shape(k, storm.nx, storm.ny, Tiles, 8, 4); study(s, {fresh, quick, r24, cs}, 0, {.1f, .25f, 1.f}, 8); release(base); }
    if (a == "unfold") for (Size z : {one, storm}) { Shape s = shape(2, z.nx, z.ny, Tiles, 8, 4); study(s, {fresh, quick, r24, cs}, 1, {1.f, .9f, .75f, .5f, 0.f}, 10); release(base); }  // at rest it is folded
    release(base); std::printf("   %.1f s\n", now() - t0); std::fflush(stdout);
  }
}

void device() {
  void* lib = dlopen("libvulkan.so.1", RTLD_NOW); if (!lib) { std::fprintf(stderr, "%s\n", dlerror()); std::exit(1); }
  auto gipa = (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr"); auto vkCreateInstance = (PFN_vkCreateInstance)gipa(nullptr, "vkCreateInstance");
  VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO}; app.apiVersion = VK_API_VERSION_1_3; VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO}; ici.pApplicationInfo = &app;
  const char* layer = "VK_LAYER_KHRONOS_validation"; if (std::getenv("VALIDATE")) ici.enabledLayerCount = 1, ici.ppEnabledLayerNames = &layer;
  VkInstance inst; OK(vkCreateInstance(&ici, nullptr, &inst));
#define L(f) f = (PFN_##f)gipa(inst, #f);
  FNS(L)
  U n = 1; vkEnumeratePhysicalDevices(inst, &n, &phys); vkGetPhysicalDeviceProperties2(phys, &props); vkGetPhysicalDeviceMemoryProperties(phys, &mem);
  n = 0; vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, nullptr); std::vector<VkExtensionProperties> have(n); vkEnumerateDeviceExtensionProperties(phys, nullptr, &n, have.data());
  bool parts = false; for (const auto& e : have) { if (!std::strcmp(e.extensionName, "VK_NV_cluster_acceleration_structure")) clusters_here = true, std::printf("%s, version %u\n", e.extensionName, e.specVersion); parts |= !std::strcmp(e.extensionName, "VK_NV_partitioned_acceleration_structure"); }
  const U v = props.properties.driverVersion; std::printf("%s, driver %u.%u.%u; partitioned structures: %s\n", props.properties.deviceName, v >> 22, v >> 14 & 255, v >> 6 & 255, parts ? "yes" : "no");
  std::printf("clusters: at most %u corners, %u triangles; aligned: scratch %u, cluster %u, template %u, bottom level %u, bounds %u; an ordinary build's scratch %u\n", cp.maxVerticesPerCluster, cp.maxTrianglesPerCluster, cp.clusterScratchByteAlignment, cp.clusterByteAlignment, cp.clusterTemplateByteAlignment, cp.clusterBottomLevelByteAlignment, cp.clusterTemplateBoundsByteAlignment, ap.minAccelerationStructureScratchOffsetAlignment);
  if (std::getenv("NO_CLUSTERS")) clusters_here = false;
  std::vector<const char*> ext{"VK_EXT_mesh_shader", "VK_KHR_acceleration_structure", "VK_KHR_ray_query", "VK_KHR_deferred_host_operations"}; if (clusters_here) ext.push_back("VK_NV_cluster_acceleration_structure");
  VkPhysicalDeviceClusterAccelerationStructureFeaturesNV cf{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_CLUSTER_ACCELERATION_STRUCTURE_FEATURES_NV}; cf.clusterAccelerationStructure = true;
  VkPhysicalDeviceRayQueryFeaturesKHR rq{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_RAY_QUERY_FEATURES_KHR, clusters_here ? &cf : nullptr}; rq.rayQuery = true;
  VkPhysicalDeviceAccelerationStructureFeaturesKHR as{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ACCELERATION_STRUCTURE_FEATURES_KHR, &rq}; as.accelerationStructure = true;
  VkPhysicalDeviceMeshShaderFeaturesEXT ms{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MESH_SHADER_FEATURES_EXT, &as}; ms.meshShader = true;
  VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &ms}; f13.dynamicRendering = f13.synchronization2 = f13.maintenance4 = true;
  VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13}; f12.bufferDeviceAddress = f12.scalarBlockLayout = f12.shaderInt8 = f12.storageBuffer8BitAccess = f12.descriptorIndexing = true;
  VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12}; f11.shaderDrawParameters = true;
  VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11}; f2.features.shaderInt64 = f2.features.geometryShader = f2.features.fullDrawIndexUint32 = true;
  float prio = 1; VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO}; qi.queueCount = 1, qi.pQueuePriorities = &prio;
  VkDeviceCreateInfo di{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f2}; di.queueCreateInfoCount = 1, di.pQueueCreateInfos = &qi, di.enabledExtensionCount = U(ext.size()), di.ppEnabledExtensionNames = ext.data();
  OK(vkCreateDevice(phys, &di, nullptr, &dev)); vkGetDeviceQueue(dev, 0, 0, &queue);
  const auto image = [&](VkFormat f, VkImageUsageFlags u, VkImageAspectFlags aspect, VkSampleCountFlagBits s, VkImage& im) {
    VkImageCreateInfo ci{VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO}; ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {W, H, 1}, ci.mipLevels = ci.arrayLayers = 1, ci.samples = s, ci.usage = u; OK(vkCreateImage(dev, &ci, nullptr, &im)); VkMemoryRequirements r; vkGetImageMemoryRequirements(dev, im, &r);
    VkMemoryDedicatedAllocateInfo de{VK_STRUCTURE_TYPE_MEMORY_DEDICATED_ALLOCATE_INFO}; de.image = im; VkMemoryAllocateInfo a{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO, &de}; a.allocationSize = r.size, a.memoryTypeIndex = type_of(r.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT); VkDeviceMemory m; OK(vkAllocateMemory(dev, &a, nullptr, &m)); OK(vkBindImageMemory(dev, im, m, 0));
    VkImageViewCreateInfo vi{VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO}; vi.image = im, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = f, vi.subresourceRange = {aspect, 0, 1, 0, 1}; VkImageView o; OK(vkCreateImageView(dev, &vi, nullptr, &o)); return o;
  };
  VkDescriptorSetLayoutBinding sb{0, VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1, VK_SHADER_STAGE_COMPUTE_BIT, nullptr}; VkDescriptorSetLayoutCreateInfo sl{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO}; sl.bindingCount = 1, sl.pBindings = &sb; VkDescriptorSetLayout dsl; OK(vkCreateDescriptorSetLayout(dev, &sl, nullptr, &dsl));
  VkDescriptorPoolSize ps{VK_DESCRIPTOR_TYPE_ACCELERATION_STRUCTURE_KHR, 1}; VkDescriptorPoolCreateInfo pi{VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO}; pi.maxSets = 1, pi.poolSizeCount = 1, pi.pPoolSizes = &ps; VkDescriptorPool pool; OK(vkCreateDescriptorPool(dev, &pi, nullptr, &pool));
  VkDescriptorSetAllocateInfo sa{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO}; sa.descriptorPool = pool, sa.descriptorSetCount = 1, sa.pSetLayouts = &dsl; OK(vkAllocateDescriptorSets(dev, &sa, &set));
  VkPushConstantRange pr{kAll, 0, sizeof(Push)}; VkPipelineLayoutCreateInfo pl{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO}; pl.setLayoutCount = 1, pl.pSetLayouts = &dsl, pl.pushConstantRangeCount = 1, pl.pPushConstantRanges = &pr; OK(vkCreatePipelineLayout(dev, &pl, nullptr, &layout));
  std::ifstream sf("dense.spv", std::ios::binary); std::string code((std::istreambuf_iterator<char>(sf)), {}); VkShaderModuleCreateInfo mi{VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO}; mi.codeSize = code.size(), mi.pCode = (const U*)code.data(); VkShaderModule module; OK(vkCreateShaderModule(dev, &mi, nullptr, &module));
  const auto compute = [&](const char* e) { VkComputePipelineCreateInfo x{VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO}; x.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, module, e, nullptr}, x.layout = layout; VkPipeline o; OK(vkCreateComputePipelines(dev, nullptr, 1, &x, nullptr, &o)); return o; };
  const auto graphics = [&](const char* vs, const char* f, VkSampleCountFlagBits s) {
    const bool mesh = vs[0] == 'm';
    VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, mesh ? VK_SHADER_STAGE_MESH_BIT_EXT : VK_SHADER_STAGE_VERTEX_BIT, module, vs, nullptr}, {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_FRAGMENT_BIT, module, f, nullptr}};
    VkPipelineVertexInputStateCreateInfo vi{VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO}; VkPipelineInputAssemblyStateCreateInfo ia{VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO}; ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    VkPipelineViewportStateCreateInfo vp{VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO}; vp.viewportCount = vp.scissorCount = 1; VkPipelineRasterizationStateCreateInfo rs{VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO}; rs.lineWidth = 1;
    VkPipelineMultisampleStateCreateInfo mu{VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO}; mu.rasterizationSamples = s; VkPipelineDepthStencilStateCreateInfo ds{VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO}; ds.depthTestEnable = ds.depthWriteEnable = true, ds.depthCompareOp = VK_COMPARE_OP_GREATER_OR_EQUAL;
    VkPipelineColorBlendAttachmentState ba{}; ba.colorWriteMask = 15; VkPipelineColorBlendStateCreateInfo cb{VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO}; cb.attachmentCount = 1, cb.pAttachments = &ba; VkDynamicState dy[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR}; VkPipelineDynamicStateCreateInfo dc{VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO}; dc.dynamicStateCount = 2, dc.pDynamicStates = dy;
    const VkFormat form = VK_FORMAT_R32_UINT; VkPipelineRenderingCreateInfo re{VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO}; re.colorAttachmentCount = 1, re.pColorAttachmentFormats = &form, re.depthAttachmentFormat = VK_FORMAT_D32_SFLOAT;
    VkGraphicsPipelineCreateInfo x{VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, &re}; x.stageCount = 2, x.pStages = st, x.pVertexInputState = &vi, x.pInputAssemblyState = &ia, x.pViewportState = &vp, x.pRasterizationState = &rs, x.pMultisampleState = &mu, x.pDepthStencilState = &ds, x.pColorBlendState = &cb, x.pDynamicState = &dc, x.layout = layout;
    VkPipeline o; OK(vkCreateGraphicsPipelines(dev, nullptr, 1, &x, nullptr, &o)); return o;
  };
  kPose = compute("csPose"), kCorners = compute("csCorners"), kGather = compute("csGather"), kSeen = compute("csSeen"), kAsk[0] = compute("csFirst"), kAsk[1] = compute("csShadow"), kAsk[2] = compute("csSky"), kAsk[3] = compute("csFill"), kCompare = compute("csCompare"), kWhich[0] = compute("csByGeometry"), kWhich[1] = compute("csByCluster");
  for (int k = 0; k < 2; ++k) {
    const auto s = k ? VK_SAMPLE_COUNT_8_BIT : VK_SAMPLE_COUNT_4_BIT;
    vids[k] = image(VK_FORMAT_R32_UINT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, VK_IMAGE_ASPECT_COLOR_BIT, s, ids[k]), vdepth[k] = image(VK_FORMAT_D32_SFLOAT, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, VK_IMAGE_ASPECT_DEPTH_BIT, s, depth[k]);
    gPull[k] = graphics("vsPull", "fsPull", s), gIndexed[k] = graphics("vsIndexed", "fsPrimitive", s), gTile[k] = graphics("msTile", "fsMesh", s);
  }
  VkCommandPoolCreateInfo ci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO}; OK(vkCreateCommandPool(dev, &ci, nullptr, &cpool)); VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO}; ca.commandPool = cpool, ca.commandBufferCount = 1; OK(vkAllocateCommandBuffers(dev, &ca, &c));
  VkQueryPoolCreateInfo qp{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO}; qp.queryType = VK_QUERY_TYPE_TIMESTAMP, qp.queryCount = 16; OK(vkCreateQueryPool(dev, &qp, nullptr, &q));
}
