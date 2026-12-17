// Private diagnostic in frame_gpu_test.cpp, reusing its Y10 capture and Y5 read.
// Render the unchanged workload once; every alternate calculation is CPU only.
namespace {

struct Change {
  int peak = 0, before = 0, after = 0;
  size_t count = 0, changed = 0, more = 0, index = 0;

  void see(size_t i, int x, int y) {
    ++count;
    const int d = std::abs(x - y);
    changed += d > 0;
    more += d > 1;
    if (d > peak) {
      peak = d;
      before = x;
      after = y;
      index = i;
    }
  }

  void print(const char* label) const {
    std::printf("%s n=%zu changed=%zu gt1=%zu peak=%d at=%zu,%zu %d->%d\n",
                label, count, changed, more, peak, index % 320, index / 320, before, after);
  }
};

int code(double x) {
  if (!std::isfinite(x)) throw std::runtime_error("nonfinite shutter result");
  return int(std::floor(255 * cf::srgb_encode(std::clamp(x, 0., 1.)) + 0.5));
}

// The capture stores S=W*L. Feed FD10 a sample that reconstructs that product.
// W3d's Y10 already includes exposure; cancel the CPU view's input scale.
cf::Step captured_step(const uint32_t* v, const Y10Capture::Pixel& px) {
  cf::Step t;
  t.overlay = {{lo(v[0]), hi(v[0]), lo(v[1])}, hi(v[1]), {lo(v[2]), hi(v[2]), lo(v[3]), hi(v[3])}};
  t.samples.resize(4);
  for (int j = 0; j < 4; ++j) {
    auto& a = t.samples[size_t(j)];
    a.a = 1 - px.W[j];
    for (int c = 0; c < 3; ++c) {
      a.o[c] = px.O[j][c];
      if (px.W[j] > 0) a.L[c] = px.S[j][c] / px.W[j];
      else if (px.S[j][c] != 0) throw std::runtime_error("cannot invert zero weight");
    }
  }
  return t;
}

// Host analogue of contribution with ordered binary32 products and sums.
// These are predictors of equality, not captured shader temporaries.
struct Input {
  std::array<float, 7> triple{};
  std::array<float, 3> x{};
  bool active = false;
};

Input inputs(const Y10Capture::Pixel& p, const cf::Overlay& o) {
  Input result;
  float q[4], total = 0;
  for (int j = 0; j < 4; ++j) total += (q[j] = 1 - float(o.b[j]));
  for (int j = 0; j < (p.unresolved ? 4 : 1); ++j) {
    const float factor = !p.unresolved ? 1 : total > 0 ? q[j] / total : .25f;
    for (int c = 0; c < 3; ++c) {
      result.triple[c] += factor * float(p.O[j][c]);
      result.triple[4+c] += factor * float(p.S[j][c]);
    }
    result.triple[3] += factor * float(p.W[j]);
  }
  result.active = o.a != 1 && result.triple[3] > 0;
  if (result.active)
    for (int c = 0; c < 3; ++c) result.x[c] = result.triple[4+c] / result.triple[3];
  return result;
}

void survey(unsigned f, const std::vector<uint32_t>& y, const Y10Capture& cap, const fr::CpuFrame& frame) {
  constexpr size_t np = 320 * 180, n = 8;
  ASSERT_EQ(y.size(), np * n * 4);
  ASSERT_EQ(frame.rgba8.size(), np * 4);
  ASSERT_EQ(cap.steps(), n);
  const auto agx = cf::tone_map("AgX", 0);
  const auto view = [&](cf::Rgb x) {
    for (double& a : x) a /= cf::exposure_scale(0);
    return agx(x);
  };
  Change error, all, partial, none, moving, edit, midpoint;
  size_t steps = 0, exact = 0, runs = 0, varying = 0, tiny = 0, same = 0;
  size_t full = 0, pairs = 0, near = 0, flat = 0, active_changes = 0;
  std::array<Input, n> in;
  std::vector<cf::Step> ts(n);
  for (size_t i = 0; i < np; ++i) {
    bool held = true;
    for (size_t k = 0; k < n; ++k) {
      const auto* v = y.data() + 4 * (np * k + i);
      const auto pixel = cap.at(k, i);
      ts[k] = captured_step(v, pixel);
      in[k] = inputs(pixel, ts[k].overlay);
      if (!k) continue;
      const auto* prev = v - np * 4;
      if (std::equal(v, v + 4, prev)) {
        ++same;
        continue;
      }
      held = false;
      ++varying;
      active_changes += in[k].active && in[k-1].active;
      double max_delta = 0;
      int distance = 0;
      for (int h = 0; h < 8; ++h) {
        const auto shift = 16 * (h % 2);
        const auto x = uint16_t(v[h / 2] >> shift), z = uint16_t(prev[h / 2] >> shift);
        distance += std::abs(int(x) - int(z));
        max_delta = std::max(max_delta, std::abs(h2d(x) - h2d(z)));
      }
      tiny += distance == 1;
      near += max_delta <= 1. / 255;
    }
    const auto stock = cf::resolve(ts, view);
    for (size_t c = 0; c < 3; ++c) error.see(i, frame.rgba8[4 * i + c], code(stock[c]));
    bool live = false;
    double per = 0;
    for (size_t k = 0; k < n; ++k) {
      const auto& t = ts[k];
      if (!k || !(ts[k - 1].overlay == t.overlay)) live = false;
      if (in[k].active) {
        ++steps;
        runs += !live;
        live = true;
        if (k && in[k-1].active) {
          ++pairs;
          exact += std::memcmp(in[k].x.data(), in[k-1].x.data(), 3 * sizeof(float)) == 0;
          full += std::memcmp(in[k].triple.data(), in[k-1].triple.data(), 7 * sizeof(float)) == 0;
        }
      }
      per += cf::resolve({t}, view)[1] / n;
    }
    const int g = code(stock[1]);
    all.see(i, g, code(per));
    const auto a = ts[0].overlay.a;
    if (!held) {
      moving.see(i, g, code(per));
      const auto& ref = ts.front().samples.front();
      bool constant = true;
      for (const auto& t : ts)
        for (const auto& sample : t.samples)
          constant &= sample.a == ref.a && sample.o == ref.o && sample.L == ref.L;
      flat += constant;
    } else if (!a) {
      none.see(i, g, code(per));
      // Counterfactual only: force a midpoint boundary *without*
      // changing the picture inputs, to isolate the effect of pooling.
      const auto mid = ts.begin() + n / 2;
      const double left = cf::resolve({ts.begin(), mid}, view)[1];
      const double right = cf::resolve({mid, ts.end()}, view)[1];
      midpoint.see(i, g, code((left + right) / 2));
    } else if (a < 1) {
      partial.see(i, g, code(per));
      // Sensitivity only. Alter red by one adjacent half for the last
      // four steps. Never change G, alpha, the point weights or Y10.
      const uint16_t red = uint16_t(y[4 * i]);
      const double next = h2d(uint16_t(lo(y[4 * i]) < a ? red + 1 : red - 1));
      if (next < 0 || next > a || next == lo(y[4 * i])) throw std::runtime_error("invalid half edit");
      for (size_t k = n / 2; k < n; ++k) ts[k].overlay.o_hat[0] = next;
      edit.see(i, g, code(cf::resolve(ts, view)[1]));
    }
  }
  std::printf("f=%u same=%zu varying=%zu oneHalf=%zu transforms=%zu steps=%zu adjacent=%zu\n",
              f, same, varying, tiny, runs, steps, exact);
  std::printf("pairs=%zu full=%zu\n", pairs, full);
  std::printf("near=%zu activeChanges=%zu movingWithFlatBackdrop=%zu\n", near, active_changes, flat);
  error.print("stockRGB");
  all.print("perGreen");
  none.print("noOverlayGreen");
  partial.print("heldPartialGreen");
  moving.print("movingGreen");
  edit.print("editGreen");
  midpoint.print("forcedMidNoOverlayGreen");
  EXPECT_EQ(same + varying, np * (n - 1));
  EXPECT_GT(partial.count, 0u);
  EXPECT_GT(varying, 0u);
  EXPECT_EQ(error.more, 0u);
}

TEST(StockShutter, DISABLED_W3d) {
  rhi::DeviceOptions d;
  d.adapter = "NVIDIA L4";
  d.validation = true;
  d.onError = [](const char* e) { ADD_FAILURE() << e; };
  auto dev = rhi::createDevice(rhi::Backend::Vulkan, d);
  ASSERT_TRUE(dev);
  ASSERT_TRUE(dev->caps().validation);
  ASSERT_NE(dev->caps().adapter.find("NVIDIA L4"), std::string::npos);
  std::printf("validated %s %s\n", dev->caps().adapter.c_str(), dev->caps().driverVersion.c_str());
  const palladion::perf::w3d::Workload w;
  auto opt = options();
  opt.worker_threads = 1;
  fr::FrameRenderer renderer(*dev, fr::testing::resolve(w.preset(320, 180), dev->caps(),
                                                       palladion::render::tier1::kAbufPxCs), opt);
  for (unsigned f : {17u, 51u, 83u}) {
    SCOPED_TRACE(f);
    const auto snap = w.snapshot(f);
    Y10Capture cap(*dev);
    fr::FrameInput in;
    in.snapshot = snap;
    in.resources = [&](const Hash& h) -> std::span<const uint8_t> { return w.resources().at(h); };
    in.capture = cap.fn();
    const auto out = renderer.render(in);
    const auto pixels = renderer.read(out);
    ASSERT_EQ(out.overlay.steps, 8u);
    ASSERT_EQ(out.stats.steps_3d, 8u);
    ASSERT_EQ(cap.readable(), 8u * 4);
    auto y = read_buffer(*dev, out.overlay.overlay, 8 * 320 * 180 * 16);
    ASSERT_EQ(dev->errorCount(), 0u);
    survey(f, y, cap, pixels);
    if (HasFatalFailure()) return;
  }
  EXPECT_EQ(dev->errorCount(), 0u);
}

}  // namespace
