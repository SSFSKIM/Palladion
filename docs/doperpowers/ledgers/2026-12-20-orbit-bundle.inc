// Appended inside pixels.cpp's anonymous namespace in a separate test TU.
namespace fs = std::filesystem;
using Bytes8 = std::vector<std::uint8_t>;
using Desc = orbit::Description;
using Arm = orbit::Arm;
constexpr U changed_frame = 51, positions = 120;
constexpr auto patch = orbit::area;
constexpr U full_bytes = count * 4;
constexpr U patch_bytes = patch.width * patch.height * 4;
static_assert(full_bytes == 8294400 && patch_bytes == 208384);
static_assert(patch.x == 1296 && patch.y == 632 && patch.width == 176 && patch.height == 296);

Bytes8 gather(const Result& regional) {
  Bytes8 bytes(patch_bytes);
  for (U j = 0; j < patch.height; ++j) {
    const U start = 4 * ((patch.y + j) * width + patch.x);
    std::memcpy(bytes.data() + 4*j*patch.width, regional.rgba8.data() + start, 4*patch.width);
  }
  return bytes;
}

TEST(OrbitLabelFiles, TightTopFirstAndLastPixel) {
  Result r;
  r.rgba8.resize(full_bytes);
  for (U y = 0; y < height; ++y)
    for (U x = 0; x < width; ++x) {
      auto* p = r.rgba8.data() + 4*(y*width + x);
      p[0] = std::uint8_t(x); p[1] = std::uint8_t(y);
      p[2] = std::uint8_t(x >> 8); p[3] = std::uint8_t(y >> 8);
    }
  auto raw = gather(r);
  ASSERT_EQ(raw.size(), 208384u);
  for (U j = 0; j < 296; ++j) for (U i = 0; i < 176; ++i) {
    const auto* p = raw.data() + j*704 + 4*i;
    ASSERT_EQ(U(p[0]) + 256u*p[2], 1296+i);
    ASSERT_EQ(U(p[1]) + 256u*p[3], 632+j);
  }
}

// The legacy device is used only for Tier 0. Build the same eight overlay
// sections without any legacy mesh/card work. Only the overlay donor uses
// the empty-Tier1 sentinel (ir/src/snapshot.cpp:200-256), never the graph.
void make_donor(const Desc& source, Bytes8& bytes) {
  ASSERT_TRUE(source && source->view && source->scene3);
  scene::DescriptionBuilder b;
  scene::View v;
  v.frame_size = source->view->frame_size;
  v.background = source->view->background;
  scene::CameraStep sentinel;
  sentinel.view_from_world = {1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1};
  v.steps.push_back(sentinel);
  b.view(std::move(v));
  b.environment({});
  for (const auto& step : source->overlay) {
    ASSERT_FALSE(step->header);
    std::vector<scene::Draw2> draws;
    for (auto* d : step->draws) {
      ASSERT_EQ(d->place, scene::Place::Direct);
      draws.push_back(*d);
    }
    b.overlay_step(std::move(draws), step->header);
  }
  bytes = scene::to_snapshot(*b.finish());
  ir::Diagnostics diagnostics;
  auto overlay = scene::describe_snapshot(bytes, diagnostics);
  ASSERT_TRUE(overlay && overlay->view && overlay->scene3);
  ASSERT_FALSE(scene::validate_description(*overlay, steps).has_errors());
  ASSERT_EQ(overlay->view->frame_size, source->view->frame_size);
  ASSERT_TRUE(overlay->scene3->draws.empty() && overlay->scene3->cards.empty());
  ASSERT_EQ(overlay->overlay.size(), steps);
  for (U k = 0; k < steps; ++k) {
    const auto& from = *source->overlay.at(k);
    const auto& to = *overlay->overlay[k];
    ASSERT_EQ(from.hash, to.hash);
    ASSERT_EQ(from.draws.size(), to.draws.size());
    for (U i = 0; i < from.draws.size(); ++i) ASSERT_EQ(from.draws[i]->entity, to.draws[i]->entity);
  }
}

TEST(OrbitLabelFiles, OverlayDonorRetainsSectionsAndIds) {
  const perf::w3d::Workload w;
  ir::Diagnostics diag;
  const auto seed = scene::describe_snapshot(w.snapshot(changed_frame), diag);
  Desc edit;
  ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(seed, edit));
  Bytes8 a, b;
  ASSERT_NO_FATAL_FAILURE(make_donor(seed, a));
  ASSERT_NO_FATAL_FAILURE(make_donor(edit, b));
  ASSERT_EQ(a, b);
}

void overlay_for(rhi::Device& dev, frame::FrameRenderer& legacy, const Desc& source,
                 const ResourceFn& resources, Overlay& y) {
  Bytes8 bytes;
  ASSERT_NO_FATAL_FAILURE(make_donor(source, bytes));
  Capture capture{dev};
  frame::FrameInput input{bytes, resources, true, [&](auto& e, const auto& c) {
    if (c.backdrop) throw std::runtime_error("unexpected legacy 3D");
    capture.copy(e, c);
  }};
  (void)legacy.read(legacy.render(input));
  ASSERT_NO_FATAL_FAILURE(capture.read(y));
  ASSERT_EQ(y.records.size(), A(count)*steps*4);
  ASSERT_EQ(y.ids.size(), count);
  ASSERT_EQ(dev.errorCount(), 0u);
}

// Each file is staged in a newly-created private directory. The output
// names are exposed only after a full independent read-back of all bytes.
struct RawFile {
  fs::path name;
  std::ofstream stream;
  std::vector<ir::Hash> digests;

  explicit RawFile(fs::path path) : name(std::move(path)) {
    stream.exceptions(std::ios::failbit | std::ios::badbit);
    stream.open(name.string() + ".part", std::ios::binary);
  }
  void append(const Bytes8& bytes) {
    digests.push_back(ir::blake3(bytes));
    stream.write(reinterpret_cast<const char*>(bytes.data()), std::streamsize(bytes.size()));
  }
  void verify(U frames, U size) {
    stream.close();
    const auto part = name.string() + ".part";
    ASSERT_EQ(digests.size(), frames);
    ASSERT_EQ(fs::file_size(part), A(frames)*size);
    std::ifstream in(part, std::ios::binary);
    Bytes8 bytes(size);
    for (U i = 0; i < frames; ++i) {
      ASSERT_TRUE(in.read(reinterpret_cast<char*>(bytes.data()), size));
      ASSERT_EQ(ir::blake3(bytes), digests[i]) << i;
      std::cout << name.filename() << " frame=" << i << " blake3=" << digests[i].hex() << '\n';
    }
  }
  void finish() { fs::rename(name.string() + ".part", name); }
};

void produce_label(bool movie) {
  // INSERT_NATIVE_SETUP
  ASSERT_EQ(workload.options().frames, positions);
  ASSERT_EQ(workload.options().fps, 60u);
  ASSERT_EQ(workload.options().steps, steps);
  ASSERT_EQ(workload.options().shutter, .5);
  const auto preset = workload.preset(width, height, "AgX");
  std::cout << "orbit overlay_preset=" << ir::blake3(preset).hex() << " positions=" << positions
            << " adapter=" << d->facts().adapter << '\n';
  frame::FrameRenderer legacy(*dev, settings, {.slots = 1, .worker_threads = 1});

  auto render = [&](U pos, const Desc& source, const Overlay& y, bool lower, Arm arm, Result& out) {
    SCOPED_TRACE(pos);
    SCOPED_TRACE(U(arm));
    ASSERT_TRUE(pos == changed_frame || (!lower && arm == Arm::Full));
    ASSERT_EQ(source->overlay.size(), steps);
    LocalCapacityTable table;
    Cycle c{.enabled = true, .history = &table, .position = pos, .compare_policy = true,
            .candidate = true, .requested = true};
    if (pos == changed_frame) c.revision = arm;
    c.lowered = lower;
    ASSERT_NO_FATAL_FAILURE(run_graph(*d, nullptr, source, resources, cache, shapes, y, out,
                                      Fold::Whole, Arithmetic::Pinned, false, false, c));
    ASSERT_FALSE(::testing::Test::HasFailure());
    ASSERT_EQ(out.fitted, 255u);
    ASSERT_EQ(out.width, width);
    ASSERT_EQ(out.height, height);
    ASSERT_EQ(out.rgba8.size(), full_bytes);
    ASSERT_EQ(out.linear.size(), count*4);
    ASSERT_EQ(out.entity.size(), count);
    for (U i = 3; i < full_bytes; i += 4)
      if (out.rgba8[i] != 255) FAIL() << "missing packed pixel " << i / 4;
    std::cout << "native frame=" << pos << " edit=" << lower << " arm=" << U(arm)
              << " sections=" << source->digest.hex() << " attempts=" << out.attempts
              << " peak=" << out.charge << " draws=" << out.work.view_draws
              << " triangles=" << out.work.view_triangles << '\n';
  };

  // Run the one changing position first. Gather only from the independent
  // Strips readback, BEFORE splicing and before rendering the fresh oracle.
  Bytes8 old51, new51, region;
  {
    ir::Diagnostics diag;
    const auto seed = scene::describe_snapshot(workload.snapshot(changed_frame), diag);
    Desc edit;
    ASSERT_NO_FATAL_FAILURE(orbit_label::make_edit(seed, edit));
    ASSERT_FALSE(::testing::Test::HasFailure());
    Bytes8 a, b;
    ASSERT_NO_FATAL_FAILURE(make_donor(seed, a));
    ASSERT_NO_FATAL_FAILURE(make_donor(edit, b));
    ASSERT_EQ(a, b);
    Overlay y;
    ASSERT_NO_FATAL_FAILURE(overlay_for(*dev, legacy, seed, resources, y));
    Result old, regional, fresh;
    ASSERT_NO_FATAL_FAILURE(render(changed_frame, seed, y, false, Arm::Full, old));
    ASSERT_NO_FATAL_FAILURE(render(changed_frame, edit, y, true, Arm::Strips, regional));
    region = gather(regional);
    ASSERT_NO_FATAL_FAILURE(splice(old, regional, patch));
    ASSERT_NO_FATAL_FAILURE(render(changed_frame, edit, y, true, Arm::Full, fresh));
    ASSERT_NE(old.rgba8, fresh.rgba8);
    ASSERT_NO_FATAL_FAILURE(exact(fresh, regional));
    {
      Result scissor;
      ASSERT_NO_FATAL_FAILURE(render(changed_frame, edit, y, true, Arm::Scissor, scissor));
      ASSERT_EQ(scissor.accepted, regional.accepted);
      for (U k = 0; k < steps; ++k) {
        ASSERT_GT(regional.accepted[k][0], 0u);
        ASSERT_LT(regional.accepted[k][0], fresh.accepted[k][0]);
      }
      ASSERT_NO_FATAL_FAILURE(splice(old, scissor, patch));
      ASSERT_NO_FATAL_FAILURE(exact(fresh, scissor));
    }
    // Leaving the label band stale must be detectable. Entity equality
    // alone is insufficient: the label can be concealed at the opening.
    ASSERT_NO_FATAL_FAILURE(splice(old, regional, {1296,704,176,224}));
    ASSERT_NE(regional.rgba8, fresh.rgba8);
    ASSERT_NE(regional.linear, fresh.linear);
    old51 = std::move(old.rgba8);
    new51 = std::move(fresh.rgba8);
  }
  ASSERT_TRUE(tk::noErrors(*d));
  ASSERT_EQ(dev->errorCount(), 0u);
  ASSERT_FALSE(::testing::Test::HasFailure());
  std::cout << "orbit regional preflight bytes=" << region.size() << " blake3="
            << ir::blake3(region).hex() << '\n';
  if (!movie) return;

  const char* path = std::getenv("PLD_ORBIT_BUNDLE");
  ASSERT_TRUE(path && *path);
  const fs::path dir(path);
  ASSERT_TRUE(dir.is_absolute() && !dir.filename().empty());
  ASSERT_GT(fs::space(dir.parent_path()).available, 2ull*full_bytes*positions + patch_bytes);
  ASSERT_TRUE(fs::create_directory(dir)) << "destination must be new";
  RawFile old(dir/"OLD.rgba"), fresh(dir/"FRESH.rgba"), regional(dir/"REGIONAL.rgba");
  regional.append(region);
  for (U i = 0; i < positions; ++i) {
    if (i == changed_frame) {
      old.append(old51);
      fresh.append(new51);
      continue;
    }
    ir::Diagnostics diag;
    const auto desc = scene::describe_snapshot(workload.snapshot(i), diag);
    ASSERT_TRUE(desc && desc->view && desc->scene3);
    ASSERT_FALSE(scene::validate_description(*desc, steps).has_errors());
    Overlay y;
    ASSERT_NO_FATAL_FAILURE(overlay_for(*dev, legacy, desc, resources, y));
    Result a, b;
    ASSERT_NO_FATAL_FAILURE(render(i, desc, y, false, Arm::Full, a));
    ASSERT_NO_FATAL_FAILURE(render(i, desc, y, false, Arm::Full, b));
    ASSERT_NO_FATAL_FAILURE(exact(a, b));
    old.append(a.rgba8);
    fresh.append(b.rgba8);
  }
  ASSERT_NO_FATAL_FAILURE(old.verify(positions, full_bytes));
  ASSERT_NO_FATAL_FAILURE(fresh.verify(positions, full_bytes));
  ASSERT_NO_FATAL_FAILURE(regional.verify(1, patch_bytes));
  for (U i = 0; i < positions; ++i)
    ASSERT_EQ(old.digests[i] != fresh.digests[i], i == changed_frame);
  ASSERT_TRUE(tk::noErrors(*d));
  ASSERT_EQ(dev->errorCount(), 0u);
  ASSERT_FALSE(::testing::Test::HasFailure());
  old.finish();
  fresh.finish();
  regional.finish();
}

TEST(OrbitLabelNative, Preflight) { produce_label(false); }
TEST(OrbitLabelNative, DISABLED_Delivery) { produce_label(true); }
}  // namespace
}  // namespace palladion::render::view3d
