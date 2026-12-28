// How much of a lamp reaches each place of a flat drawing, past the other drawings (light.py). Rays without number, by the drawings' own alpha.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <thread>
#include <vector>
#include <atomic>

struct V { double x, y, z; };
static V operator+(V a, V b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
static V operator-(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
static V operator*(V a, double s) { return {a.x * s, a.y * s, a.z * s}; }
static double dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V cross(V a, V b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
static V unit(V a) { return a * (1 / std::sqrt(dot(a, a))); }

extern "C" {
struct Pic {
    int32_t kind, w, h, pad;   // 0 floor at a; 1 side at a; 2 card at (a, b) and depth c
    double a, b, c, l, r, bot, top;
    const float* alpha;        // rows from the top
};
struct Lamp { int32_t far, samples; double x, y, z, radius, mx, my, mz; };  // far: a way to it, and the radius is an angle's tangent. m: its way over the shutter
}

static V place(const Pic& p, double u, double v) {
    return p.kind == 0 ? V{u, p.a, v} : p.kind == 1 ? V{p.a, v, u} : V{p.a + u, p.b + v, p.c};
}
// Where a line from o along d meets the plane, as a share of d; and there the alpha.
static bool meets(const Pic& p, V o, V d, double& t, double& u, double& v) {
    const double n = p.kind == 0 ? d.y : p.kind == 1 ? d.x : d.z, at = p.kind == 0 ? p.a - o.y : p.kind == 1 ? p.a - o.x : p.c - o.z;
    if (std::abs(n) < 1e-9) return false;
    t = at / n;
    if (t <= 0 || t * t * dot(d, d) < 1e-10 || t > .99999) return false;  // on its own plane, or past the lamp
    const V q = o + d * t;
    u = p.kind == 0 ? q.x : p.kind == 1 ? q.z : q.x - p.a, v = p.kind == 0 ? q.z : p.kind == 1 ? q.y : q.y - p.b;
    return u > p.l && u < p.r && v > p.bot && v < p.top;
}
static double alphaAt(const Pic& p, double u, double v) {
    const double x = (u - p.l) / (p.r - p.l) * p.w - .5, y = (p.top - v) / (p.top - p.bot) * p.h - .5;
    const int i = int(std::floor(x)), j = int(std::floor(y));
    const double f = x - i, g = y - j;
    const auto at = [&](int a, int b) { return double(p.alpha[size_t(std::clamp(b, 0, p.h - 1)) * p.w + std::clamp(a, 0, p.w - 1)]); };
    return (at(i, j) * (1 - f) + at(i + 1, j) * f) * (1 - g) + (at(i, j + 1) * (1 - f) + at(i + 1, j + 1) * f) * g;
}

// `whole`: the mean over the lamp of what all casters let through. `apart`: the lamp taken in so many `parts`, in each the product of what each caster
// lets through there on the mean, and the mean of that over the parts. One part: the product of what each lets through of the lamp.
extern "C" void shares(const Pic* pics, int n, int self, const Lamp* lamp, int w, int h, float* whole, float* apart, int parts) {
    const Pic& me = pics[self];
    std::atomic<int> next{0};
    const int N = lamp->samples;
    std::vector<double> dx(N), dy(N);
    for (int i = 0; i < N; ++i) {  // Vogel's disc
        const double r = std::sqrt((i + .5) / N), a = i * 2.399963229728653;
        dx[i] = r * std::cos(a), dy[i] = r * std::sin(a);
    }
    std::vector<int> part(N);
    std::vector<double> of(parts);
    for (int i = 0; i < N; ++i) {
        double best = 1e9;
        for (int k = 0; k < parts; ++k) {
            const double r = std::sqrt((k + .5) / parts), a = k * 2.399963229728653, x = r * std::cos(a) - dx[i], y = r * std::sin(a) - dy[i];
            if (x * x + y * y < best) best = x * x + y * y, part[i] = k;
        }
        of[part[i]] += 1;
    }
    const auto work = [&] {
        std::vector<double> took(size_t(n) * parts);
        for (int y; (y = next++) < h;)
            for (int x = 0; x < w; ++x) {
                const double u = me.l + (x + .5) / w * (me.r - me.l), v = me.top - (y + .5) / h * (me.top - me.bot);
                const V o = place(me, u, v), to = lamp->far ? unit({lamp->x, lamp->y, lamp->z}) * 50. : V{lamp->x, lamp->y, lamp->z} - o;
                const V a = unit(to), s = unit(cross(a, std::abs(a.y) < .9 ? V{0, 1, 0} : V{1, 0, 0})), c = cross(a, s);
                const double r = lamp->far ? 50 * lamp->radius : lamp->radius;
                std::fill(took.begin(), took.end(), 0.);
                double sum = 0;
                for (int i = 0; i < N; ++i) {
                    const double when = i * .6180339887 - std::floor(i * .6180339887) - .5;
                    const V d = to + s * (dx[i] * r) + c * (dy[i] * r) + V{lamp->mx, lamp->my, lamp->mz} * when;
                    double through = 1;
                    for (int k = 0; k < n; ++k) {
                        double t, cu, cv;
                        if (k == self || !pics[k].alpha || !meets(pics[k], o, d, t, cu, cv)) continue;
                        const double al = alphaAt(pics[k], cu, cv);
                        took[size_t(part[i]) * n + k] += al, through *= 1 - al;
                    }
                    sum += through;
                }
                double p = 0;
                for (int j = 0; j < parts; ++j) {
                    double q = of[j] / N;
                    for (int k = 0; k < n; ++k) q *= 1 - took[size_t(j) * n + k] / std::max(of[j], 1.);
                    p += q;
                }
                whole[size_t(y) * w + x] = float(sum / N), apart[size_t(y) * w + x] = float(p);
            }
    };
    std::vector<std::thread> t;
    for (unsigned i = 0; i < std::max(2u, std::thread::hardware_concurrency() - 2); ++i) t.emplace_back(work);
    for (auto& x : t) x.join();
}

// The distance of each place inside an outline to the nearest one outside, in pixels (Felzenszwalb and Huttenlocher).
extern "C" void inside(const float* alpha, int w, int h, float* out) {
    const double far = 1e20;
    std::vector<double> d(size_t(w) * h);
    for (size_t i = 0; i < d.size(); ++i) d[i] = alpha[i] > .5f ? far : 0;
    const auto line = [&](double* f, int n, int step) {
        std::vector<double> g(n), z(n + 1);
        std::vector<int> v(n);
        for (int i = 0; i < n; ++i) g[i] = f[size_t(i) * step];
        int k = 0;
        v[0] = 0, z[0] = -far, z[1] = far;
        for (int q = 1; q < n; ++q) {
            double s;
            while (s = ((g[q] + double(q) * q) - (g[v[k]] + double(v[k]) * v[k])) / (2. * q - 2. * v[k]), s <= z[k] && k > 0) --k;
            if (s <= z[k]) { v[0] = q, z[0] = -far, z[1] = far, k = 0; continue; }
            ++k, v[k] = q, z[k] = s, z[k + 1] = far;
        }
        k = 0;
        for (int q = 0; q < n; ++q) {
            while (z[k + 1] < q) ++k;
            f[size_t(q) * step] = double(q - v[k]) * (q - v[k]) + g[v[k]];
        }
    };
    for (int x = 0; x < w; ++x) line(&d[x], h, w);
    for (int y = 0; y < h; ++y) line(&d[size_t(y) * w], w, 1);
    for (size_t i = 0; i < d.size(); ++i) out[i] = float(std::sqrt(std::min(d[i], 1e12)));
}
