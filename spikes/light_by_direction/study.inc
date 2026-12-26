
// ---- a study: what of a place's light a rough mirror needs, by direction ----
/// What comes along `way` to `o`, over every bounce, of all lights together; `mirrored`: a lobe as rough as `dull` sent the ray.
V3 come_along(const Tracer& tracer, const Instant& in, V3 o, V3 n, V3 way, bool mirrored, float dull, Random& r, float* far_ = nullptr, const std::function<V3(V3, V3)>* here = nullptr) {
  V3 extra{0, 0, 0};
  const std::size_t L = in.lamps.size(), lights = in.much.size();
  std::vector<V3> sums(lights);
  V3* e = sums.data();
  V3 left{1, 1, 1};
  std::array<float, 1> free{};
  std::array<V3, 1> ways{};
  const std::size_t i = 0, rays = 1, k = 0;
  const auto off = [](V3 at) { return 2e-5f + 5e-6f * std::max({std::fabs(at.x), std::fabs(at.y), std::fabs(at.z)}); };
  const auto evenly_about = [](V3 to, float u, float v) {
    const float z = 2 * u - 1, a = 2 * std::numbers::pi_v<float> * v, s = std::sqrt(std::max(0.f, 1 - z * z));
    return unit(to + V3{s * std::cos(a), s * std::sin(a), z} * .9999f);
  };
  const auto turned = [&](V3 to) {
    const float u = r();
    return evenly_about(to, u, r());
  };
@GIVEN@
@PATH@
  V3 all{0, 0, 0};
  if (far_) *far_ = free[0];
  for (std::size_t l = 0; l < lights; ++l) all = all + sums[l] * in.much[l];
  return all + extra;
}

struct Basis {
  const char* name;
  int size;
  void (*of)(V3 d, float* out);
};
template <int N>
void squares(V3 d, float* out) {  // the sphere on a square of N by N, bilinear
  const float a = 1 / (std::fabs(d.x) + std::fabs(d.y) + std::fabs(d.z));
  float u = d.x * a, v = d.y * a;
  if (d.z < 0) {
    const float x = (1 - std::fabs(v)) * (u < 0 ? -1.f : 1.f), y = (1 - std::fabs(u)) * (v < 0 ? -1.f : 1.f);
    u = x, v = y;
  }
  const float x = std::clamp((u * .5f + .5f) * float(N) - .5f, 0.f, float(N) - 1.f), y = std::clamp((v * .5f + .5f) * float(N) - .5f, 0.f, float(N) - 1.f);
  for (int k = 0; k < N * N; ++k) out[k] = 0;
  const int i = std::min(int(x), N - 2), j = std::min(int(y), N - 2);
  const float s = x - float(i), t = y - float(j);
  out[j * N + i] += (1 - s) * (1 - t), out[j * N + i + 1] += s * (1 - t), out[(j + 1) * N + i] += (1 - s) * t, out[(j + 1) * N + i + 1] += s * t;
}
constexpr Basis kBases[] = {
    {"mean", 1, [](V3, float* o) { o[0] = 1; }},
    {"slope", 4, [](V3 d, float* o) { o[0] = 1, o[1] = d.x, o[2] = d.y, o[3] = d.z; }},
    {"six", 6, [](V3 d, float* o) { for (int a = 0; a < 3; ++a) o[2 * a] = d[a] > 0 ? d[a] * d[a] : 0, o[2 * a + 1] = d[a] < 0 ? d[a] * d[a] : 0; }},
    {"nine", 9, [](V3 d, float* o) { o[0] = 1, o[1] = d.x, o[2] = d.y, o[3] = d.z, o[4] = d.x * d.y, o[5] = d.y * d.z, o[6] = d.x * d.z, o[7] = d.x * d.x - d.y * d.y, o[8] = 3 * d.z * d.z - 1; }},
    {"4x4", 16, squares<4>},
    {"8x8", 64, squares<8>},
};
constexpr int kMostNumbers = 64;

void study(const Instant& in, const Seen& all, const std::vector<float>& tones, std::span<const Eye> eyes, const Places& now, const Numbers& numbers, unsigned threads) {
  const Tracer tracer(in);
  const std::size_t lights = in.much.size();
  constexpr std::size_t kRays = 16;
  std::vector<V3> d(all.size() * kRays), light(all.size() * kRays);
  each((all.size() + 31) / 32, threads, [&](std::size_t b) {
    for (std::size_t i = b * 32; i < std::min(all.size(), (b + 1) * 32); ++i) {
      Random r(77000 + i);
      const V3 n = all.n[i], o = all.x[i] + n * 7e-5f;
      const float u0 = r(), v0 = r();
      for (std::size_t k = 0; k < kRays; ++k) {
        float u = u0 + float(k) * .75487767f, v = v0 + float(k) * .56984029f;
        u -= std::floor(u), v -= std::floor(v);
        const float z = 2 * u - 1, a = 2 * std::numbers::pi_v<float> * v, s = std::sqrt(std::max(0.f, 1 - z * z));
        const V3 way = unit(n + V3{s * std::cos(a), s * std::sin(a), z} * .9999f);
        d[i * kRays + k] = way, light[i * kRays + k] = come_along(tracer, in, o, n, way, true, .3f, r);
      }
    }
  });
  struct Point {
    V3 x, n, v, own;
    float exposure;
    bool metal;
  };
  std::vector<Point> points;
  for (const Eye& eye : eyes) {
    const Seen other = look_about(in, eye, 1u << 22, std::uint32_t(4096 / eyes.size()), 1, threads);
    for (std::size_t i = 0; i < other.size(); ++i) points.push_back({other.x[i], other.n[i], unit(eye.from - other.x[i]), other.mirror[i], other.exposure[i], luminance(other.mirror[i]) > .15f});
  }
  constexpr std::array kRough{.15f, .3f, .5f, .8f};
  const char* const asked = std::getenv("TRUTH");
  const std::size_t many = asked ? std::size_t(std::atoi(asked)) : 256;
  constexpr int kB = int(std::size(kBases));
  struct Mirrored {
    V3 is{0, 0, 0};
    float w = 0;
    std::array<std::array<float, kMostNumbers>, std::size(kBases)> by{};
    std::array<V3, 32> way{}, sent{};
    std::array<float, 32> weight{}, far{};
    int kept = 0;
  };
  std::vector<Mirrored> truth(points.size() * kRough.size());
  each(points.size(), threads, [&](std::size_t i) {
    const Point& p = points[i];
    Random r(990000 + i);
    const V3 n = dot(p.n, p.v) < 0 ? p.n * -1.f : p.n, side = unit(cross(n, std::fabs(n.x) < .7f ? V3{1, 0, 0} : V3{0, 1, 0})), other = cross(n, side), o = p.x + n * 7e-5f;
    const V3 v{dot(p.v, side), dot(p.v, other), std::max(dot(p.v, n), 1e-3f)};
    for (std::size_t q = 0; q < kRough.size(); ++q) {
      Mirrored& m = truth[i * kRough.size() + q];
      const float a = kRough[q] * kRough[q];
      for (std::size_t k = 0; k < many; ++k) {
        const V3 vh = unit({a * v.x, a * v.y, v.z});
        const float l2 = vh.x * vh.x + vh.y * vh.y;
        const V3 t1 = l2 > 0 ? V3{-vh.y, vh.x, 0} * (1 / std::sqrt(l2)) : V3{1, 0, 0}, t2 = cross(vh, t1);
        const float rr = std::sqrt(r()), phi = 2 * std::numbers::pi_v<float> * r(), s1 = rr * std::cos(phi), s = .5f * (1 + vh.z);
        const float s2 = (1 - s) * std::sqrt(std::max(0.f, 1 - s1 * s1)) + s * rr * std::sin(phi);
        const V3 nh = t1 * s1 + t2 * s2 + vh * std::sqrt(std::max(0.f, 1 - s1 * s1 - s2 * s2)), h = unit({a * nh.x, a * nh.y, std::max(0.f, nh.z)});
        const V3 l = h * (2 * dot(v, h)) - v;
        if (l.z <= 0) continue;
        const auto lam = [&](float z) { return std::sqrt(a * a + (1 - a * a) * z * z); };
        const float w = l.z * (v.z + lam(v.z)) / (l.z * lam(v.z) + v.z * lam(l.z));  // G2 / G1
        const V3 way = unit(side * l.x + other * l.y + n * l.z);
        float far_off = 0;
        const V3 came = come_along(tracer, in, o, n, way, true, kRough[q], r, &far_off);
        m.is = m.is + came * w, m.w += w;
        if (m.kept < 32) m.way[std::size_t(m.kept)] = way, m.sent[std::size_t(m.kept)] = came, m.weight[std::size_t(m.kept)] = w, m.far[std::size_t(m.kept)] = far_off, ++m.kept;
        float b[kMostNumbers];
        for (int j = 0; j < kB; ++j) {
          kBases[j].of(way, b);
          for (int c = 0; c < kBases[j].size; ++c) m.by[std::size_t(j)][std::size_t(c)] += b[c] * w;
        }
      }
    }
  });
  const auto codes = [&](const char* name, auto&& from) {
    for (const bool metals : {false, true}) {
      std::printf("  %-18s %s", name, metals ? "metals" : "all .9");
      for (std::size_t q = 0; q < kRough.size(); ++q) {
        double sum = 0, off = 0;
        std::vector<float> one;
        for (std::size_t i = 0; i < points.size(); ++i) {
          const Point& p = points[i];
          const Mirrored& m = truth[i * kRough.size() + q];
          if ((metals && !p.metal) || !(m.w > 0)) continue;
          const V3 f = (metals ? p.own : V3{.9f, .9f, .9f}) * (1 / float(many)), l = from(p, m, i, q);
          const float a = shown(luminance(m.is * f) * p.exposure), b = shown(luminance(V3{std::max(l.x, 0.f), std::max(l.y, 0.f), std::max(l.z, 0.f)} * f * m.w) * p.exposure);
          sum += double((a - b) * (a - b)), off += double(b - a), one.push_back(std::fabs(a - b));
        }
        if (one.empty()) continue;
        std::ranges::sort(one);
        std::printf(" | %5.1f half %5.1f 9/10 %5.1f mean %+5.1f", std::sqrt(sum / double(one.size())), double(one[one.size() / 2]), double(one[one.size() * 9 / 10]), off / double(one.size()));
      }
      std::printf("\n");
    }
  };
  std::size_t metal = 0;
  for (const Point& p : points) metal += p.metal;
  std::printf("%zu points judged, %zu of them metal; codes of 255: rms, middle, nine of ten, mean; roughness .15 | .3 | .5 | .8\n", points.size(), metal);
  codes("nothing", [&](const Point&, const Mirrored&, std::size_t, std::size_t) { return V3{0, 0, 0}; });
  codes("as it is", [&](const Point& p, const Mirrored&, std::size_t, std::size_t) {
    std::vector<float> w(now.at.size());
    now.weigh(p.x, w);
    const V3 n = dot(p.n, p.v) < 0 ? p.n * -1.f : p.n, to = n * (2 * dot(n, p.v)) - p.v;
    float even[3] = {0, 0, 0}, got[3] = {0, 0, 0};
    for (std::size_t l = 0; l < lights; ++l)
      for (std::size_t k = 0; k < now.at.size(); ++k)
        for (std::size_t c = 0; c < 3; ++c) {
          const auto& f = numbers[l * now.at.size() + k][c];
          even[c] += f[0] * w[k] * in.much[l][int(c)], got[c] += (f[0] + f[1] * to.x + f[2] * to.y + f[3] * to.z) * w[k] * in.much[l][int(c)];
        }
    return V3{std::max(got[0], .3f * even[0]), std::max(got[1], .3f * even[1]), std::max(got[2], .3f * even[2])};
  });
  for (const int few : {1, 4, 16, 32}) {
    char name[64];
    std::snprintf(name, sizeof name, "%d rays", few);
    codes(name, [&](const Point&, const Mirrored& m, std::size_t, std::size_t) {
      V3 out{0, 0, 0};
      float all_ = 0;
      for (int k = 0; k < std::min(few, m.kept); ++k) out = out + m.sent[std::size_t(k)] * m.weight[std::size_t(k)], all_ += m.weight[std::size_t(k)];
      return out * (1 / std::max(all_, 1e-6f));
    });
  }
  // As the engine's rays have it: what a ray meets is lit by the lamps there and by the places.
  const std::function<V3(V3, V3)> facing = [&](V3 x, V3 n) {
    std::vector<float> w(now.at.size());
    now.weigh(x, w);
    float even[3] = {0, 0, 0}, got[3] = {0, 0, 0};
    for (std::size_t l = 0; l < lights; ++l)
      for (std::size_t k = 0; k < now.at.size(); ++k)
        for (std::size_t c = 0; c < 3; ++c) {
          const auto& f = numbers[l * now.at.size() + k][c];
          even[c] += f[0] * w[k] * in.much[l][int(c)], got[c] += (f[0] + f[1] * n.x + f[2] * n.y + f[3] * n.z) * w[k] * in.much[l][int(c)];
        }
    return V3{std::max(got[0], .1f * even[0]), std::max(got[1], .1f * even[1]), std::max(got[2], .1f * even[2])};
  };
  std::vector<std::array<V3, 32>> by_rays(truth.size());
  each(points.size(), threads, [&](std::size_t i) {
    const Point& p = points[i];
    Random r(5550000 + i);
    const V3 n = dot(p.n, p.v) < 0 ? p.n * -1.f : p.n;
    for (std::size_t q = 0; q < kRough.size(); ++q)
      for (int k = 0; k < truth[i * kRough.size() + q].kept; ++k)
        by_rays[i * kRough.size() + q][std::size_t(k)] = come_along(tracer, in, p.x + n * 7e-5f, n, truth[i * kRough.size() + q].way[std::size_t(k)], true, kRough[q], r, nullptr, &facing);
  });
  for (const int few : {1, 4, 32}) {
    char name[64];
    std::snprintf(name, sizeof name, "%d rays, by places", few);
    codes(name, [&](const Point&, const Mirrored& m, std::size_t i, std::size_t q) {
      V3 out{0, 0, 0};
      float whole = 0;
      for (int k = 0; k < std::min(few, m.kept); ++k) out = out + by_rays[i * kRough.size() + q][std::size_t(k)] * m.weight[std::size_t(k)], whole += m.weight[std::size_t(k)];
      return out * (1 / std::max(whole, 1e-6f));
    });
  }
  for (const std::size_t K : {std::size_t(64), std::size_t(256)}) {
    const Places places = Places::among(all, tones, K, threads);
    const std::size_t have = places.at.size();
    std::vector<std::vector<float>> near(all.size()), there(points.size());
    each(all.size(), threads, [&](std::size_t i) { near[i].resize(have), places.weigh(all.x[i], near[i]); });
    each(points.size(), threads, [&](std::size_t i) { there[i].resize(have), places.weigh(points[i].x, there[i]); });
    for (int j = 0; j < kB; ++j) {
      const std::size_t B = std::size_t(kBases[j].size);
      std::vector<double> held(have * B * 3);
      each(have, threads, [&](std::size_t k) {
        std::vector<double> a(B * B, 0), b(B * 3, 0);
        double weight = 0, mean[3] = {0, 0, 0};
        for (std::size_t i = 0; i < all.size(); ++i) {
          const double w = double(near[i][k]);
          if (w < 1e-4) continue;
          for (std::size_t q = 0; q < kRays; ++q) {
            float f[kMostNumbers];
            kBases[j].of(d[i * kRays + q], f);
            const V3 L = light[i * kRays + q];
            weight += w;
            for (int c = 0; c < 3; ++c) mean[c] += w * double(L[c]);
            for (std::size_t x = 0; x < B; ++x) {
              if (f[x] == 0) continue;
              for (std::size_t y = 0; y < B; ++y) a[x * B + y] += w * double(f[x] * f[y]);
              for (int c = 0; c < 3; ++c) b[x * 3 + std::size_t(c)] += w * double(f[x] * L[c]);
            }
          }
        }
        const bool parts = j == 0 || j == 2 || j >= 4;  // whose numbers are each a radiance
        for (std::size_t x = 0; x < B; ++x) {           // towards the mean where few rays went
          const double pull = .01 * weight / double(B) + 1e-9;
          a[x * B + x] += pull;
          for (std::size_t c = 0; c < 3; ++c) b[x * 3 + c] += pull * (parts || x == 0 ? mean[c] / std::max(weight, 1e-9) : 0);
        }
        solve(a, b, B, 3);
        for (std::size_t x = 0; x < B * 3; ++x) held[k * B * 3 + x] = parts ? std::max(b[x], 0.) : b[x];
      });
      char name[64];
      std::snprintf(name, sizeof name, "%zu places, %s", have, kBases[j].name);
      codes(name, [&](const Point&, const Mirrored& m, std::size_t i, std::size_t) {
        V3 out{0, 0, 0};
        for (std::size_t k = 0; k < have; ++k)
          if (there[i][k] > 0)
            for (std::size_t x = 0; x < B; ++x) {
              const float w = there[i][k] * m.by[std::size_t(j)][x] / m.w;
              out = out + V3{float(held[(k * B + x) * 3]), float(held[(k * B + x) * 3 + 1]), float(held[(k * B + x) * 3 + 2])} * w;
            }
        return out;
      });
      if (j != 4) continue;
      for (const float reach : {.15f, .3f, 1.f}) {  // what is nearer than so much of the middle of all ways by the rays that meet it, the rest by the place
        std::vector<float> ways;
        for (const float t : all.free) if (t < 1e6f) ways.push_back(t);
        std::ranges::nth_element(ways, ways.begin() + std::ptrdiff_t(ways.size() / 2));
        const float until = reach * ways[ways.size() / 2];
        std::snprintf(name, sizeof name, "  rays within %.2f", double(reach));
        codes(name, [&](const Point&, const Mirrored& m, std::size_t i, std::size_t q) {
          V3 out{0, 0, 0};
          float whole = 0, f[kMostNumbers];
          for (int h = 0; h < m.kept; ++h) {
            const float w = m.weight[std::size_t(h)];
            whole += w;
            const float t = std::clamp((m.far[std::size_t(h)] / until - .5f) * 2, 0.f, 1.f);
            out = out + by_rays[i * kRough.size() + q][std::size_t(h)] * (w * (1 - t));
            if (t == 0) continue;
            kBases[j].of(m.way[std::size_t(h)], f);
            for (std::size_t k = 0; k < have; ++k)
              if (there[i][k] > 0)
                for (std::size_t x = 0; x < B; ++x)
                  if (f[x] != 0) out = out + V3{float(held[(k * B + x) * 3]), float(held[(k * B + x) * 3 + 1]), float(held[(k * B + x) * 3 + 2])} * (w * t * there[i][k] * f[x]);
          }
          return out * (1 / std::max(whole, 1e-6f));
        });
      }
    }
  }
}
