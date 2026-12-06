// pdl_blend2d: renders a PDL v1 display list with Blend2D (S1 baseline). See ../README.md.
//
// Native Blend2D: path flattening + analytic-coverage rasterization, nonzero / even-odd fills,
// solid / linear / two-point-radial gradients with pad / reflect / repeat, global (draw) alpha,
// SRC_OVER / DST_IN compositing, image blits, multithreaded async rendering (thread_count).
// Ours: isolated layers (Blend2D has no layer API: offscreen PRGB32 image per layer sized to the
// layer's device extent), clip paths (no clip-to-path in Blend2D: the clip path is filled into a
// mask image and applied with DST_IN), filters (s1util: exact Gaussian / drop shadow), premultiplied
// gradient interpolation (Blend2D interpolates straight colour: stops are subdivided), the k x k
// downsample.
#include <blend2d/blend2d.h>

#include <cstring>
#include <memory>
#include <thread>

#include "../common/harness.h"

using namespace s1;

namespace {

BLMatrix2D bl(const pdl::Affine& m) { return BLMatrix2D(m.a, m.b, m.c, m.d, m.e, m.f); }

struct Renderer {
  const pdl::DisplayList& d;
  Scene scene;
  std::vector<BLPath> paths;
  std::vector<BLGradient> grads;  // per paint (unused for solids)
  BLContextCreateInfo cci{};
  double filter_ms = 0;
  double flatten_tol = 0;  // 0: Blend2D default (0.20 px)

  Renderer(const pdl::DisplayList& dl, float s, int k, int threads) : d(dl), scene(dl, s, k) {
    cci.reset();
    cci.thread_count = threads < 0 ? std::thread::hardware_concurrency() : uint32_t(threads);
    build_paths();
    build_paints();
  }

  void build_paths() {
    paths.resize(d.paths.size());
    for (size_t i = 0; i < d.paths.size(); i++) {
      const auto& p = d.paths[i];
      BLPath& bp = paths[i];
      const float* pt = &d.points[size_t(p.point_start) * 2];
      for (uint32_t v = 0; v < p.verb_count; v++) {
        switch (d.verbs[p.verb_start + v]) {
          case pdl::MoveTo: bp.move_to(pt[0], pt[1]); pt += 2; break;
          case pdl::LineTo: bp.line_to(pt[0], pt[1]); pt += 2; break;
          case pdl::QuadTo: bp.quad_to(pt[0], pt[1], pt[2], pt[3]); pt += 4; break;
          case pdl::CubicTo: bp.cubic_to(pt[0], pt[1], pt[2], pt[3], pt[4], pt[5]); pt += 6; break;
          case pdl::Close: bp.close(); break;
        }
      }
    }
  }

  void build_paints() {
    grads.resize(d.paints.size());
    for (size_t i = 0; i < d.paints.size(); i++) {
      const auto& p = d.paints[i];
      if (p.kind == pdl::Solid) continue;
      BLExtendMode ext = p.spread == 1 ? BL_EXTEND_MODE_REFLECT : p.spread == 2 ? BL_EXTEND_MODE_REPEAT : BL_EXTEND_MODE_PAD;
      BLGradient g;
      if (p.kind == pdl::Linear)
        g = BLGradient(BLLinearGradientValues(p.geom[0], p.geom[1], p.geom[2], p.geom[3]), ext);
      else  // SVG two-point conical: end circle (cx cy r), focal circle (fx fy fr)
        g = BLGradient(BLRadialGradientValues(p.geom[0], p.geom[1], p.geom[3], p.geom[4], p.geom[2], p.geom[5]), ext);
      // Stops. Blend2D interpolates straight colour; PDL wants premultiplied. Where alpha changes
      // across a segment, subdivide it (32 sub-stops, straight colour = premul lerp / alpha).
      const pdl::Stop* st = &d.stops[p.stop_start];
      for (uint32_t s = 0; s < p.stop_count; s++) {
        const auto& a = st[s];
        g.add_stop(a.offset, BLRgba32(a.rgba[0], a.rgba[1], a.rgba[2], a.rgba[3]));
        if (s + 1 < p.stop_count && st[s + 1].rgba[3] != a.rgba[3] && st[s + 1].offset > a.offset) {
          const auto& b = st[s + 1];
          const int N = 32;
          for (int j = 1; j < N; j++) {
            float t = float(j) / N, al = a.rgba[3] * (1 - t) + b.rgba[3] * t;
            float c[3];
            for (int ch = 0; ch < 3; ch++) {
              float pm = a.rgba[ch] * a.rgba[3] * (1 - t) + b.rgba[ch] * b.rgba[3] * t;
              c[ch] = al > 0 ? pm / al : 0;
            }
            g.add_stop(a.offset + (b.offset - a.offset) * t, BLRgba64(uint32_t(c[0] * 257 + 0.5f), uint32_t(c[1] * 257 + 0.5f), uint32_t(c[2] * 257 + 0.5f), uint32_t(al * 257 + 0.5f)));
          }
        }
      }
      g.set_transform(bl(p.xform));
      grads[i] = g;
    }
  }

  // Render nodes [i0, i1) into ctx whose pixel (0,0) is device pixel (ox, oy).
  void render_range(BLContext& ctx, uint32_t f, int ox, int oy, uint32_t i0, uint32_t i1) {
    const pdl::Affine off{1, 0, 0, 1, float(-ox), float(-oy)};
    for (uint32_t i = i0; i < i1; i++) {
      const auto& n = d.nodes[i];
      if (n.type == pdl::Draw) {
        float op = n.opacity * d.group(f, n.group).opacity;
        if (op <= 0) continue;
        const auto& p = d.paints[n.paint];
        ctx.set_transform(bl(off * scene.device(f, n.group, n.local)));
        ctx.set_fill_rule(n.fill_rule ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO);
        ctx.set_fill_alpha(op);
        if (p.kind == pdl::Solid) ctx.set_fill_style(BLRgba32(p.rgba[0], p.rgba[1], p.rgba[2], p.rgba[3]));
        else ctx.set_fill_style(grads[n.paint]);
        ctx.fill_path(paths[n.path]);
      } else if (n.type == pdl::PushLayer) {
        render_layer(ctx, f, ox, oy, i);
        i = scene.pop[i];
      }
    }
    ctx.set_fill_alpha(1.0);
  }

  void render_layer(BLContext& parent, uint32_t f, int pox, int poy, uint32_t i) {
    const auto& L = d.nodes[i];
    float op = L.layer_opacity * d.group(f, L.group).opacity;
    if (op <= 0) return;
    LayerBox lb = scene.layer_box(f, i);
    if (lb.extent.empty()) return;
    const IRect& W = lb.work;
    BLImage img(W.w(), W.h(), BL_FORMAT_PRGB32);
    {
      BLContext c(img, cci);
      if (flatten_tol > 0) c.set_flatten_tolerance(flatten_tol);
      c.clear_all();
      render_range(c, f, W.x0, W.y0, i + 1, scene.pop[i]);
      c.end();
    }
    if (L.filter != pdl::None) {
      double t0 = s1_now_ms();
      BLImageData id;
      img.make_mutable(&id);
      if (L.filter == pdl::Blur) {
        s1_blur((uint8_t*)id.pixel_data, W.w(), W.h(), size_t(id.stride), L.sigma * scene.sc);
      } else {
        // shadow colour premultiplied, in PRGB32 memory order (B, G, R, A)
        float a = L.shadow_rgba[3];
        float col[4] = {L.shadow_rgba[2] * a / 255.f, L.shadow_rgba[1] * a / 255.f, L.shadow_rgba[0] * a / 255.f, a};
        s1_drop_shadow((uint8_t*)id.pixel_data, W.w(), W.h(), size_t(id.stride), L.sigma * scene.sc,
                       L.dx * scene.sc, L.dy * scene.sc, col);
      }
      filter_ms += s1_now_ms() - t0;
    }
    if (L.clip_path != pdl::kNoClip) {
      BLImage mask(W.w(), W.h(), BL_FORMAT_PRGB32);
      {
        BLContext c(mask, cci);
        if (flatten_tol > 0) c.set_flatten_tolerance(flatten_tol);
        c.clear_all();
        const pdl::Affine off{1, 0, 0, 1, float(-W.x0), float(-W.y0)};
        c.set_transform(bl(off * scene.device(f, L.group, L.clip_local)));
        c.set_fill_rule(L.clip_rule ? BL_FILL_RULE_EVEN_ODD : BL_FILL_RULE_NON_ZERO);
        c.set_fill_style(BLRgba32(0xFFFFFFFFu));
        c.fill_path(paths[L.clip_path]);
        c.end();
      }
      BLContext c(img, cci);
      c.set_comp_op(BL_COMP_OP_DST_IN);
      c.blit_image(BLPointI(0, 0), mask);
      c.end();
    }
    parent.reset_transform();
    parent.set_global_alpha(op);
    // blit only the extent (outside it the clipped/filtered layer is transparent)
    BLRectI src(lb.extent.x0 - W.x0, lb.extent.y0 - W.y0, lb.extent.w(), lb.extent.h());
    parent.blit_image(BLPointI(lb.extent.x0 - pox, lb.extent.y0 - poy), img, src);
    parent.set_global_alpha(1.0);
  }
};

}  // namespace

int main(int argc, char** argv) {
  Options o = parse_args(argc, argv);
  double ts = s1_now_ms();
  pdl::DisplayList d = pdl::load(o.input);
  if (o.f1 < 0 || o.f1 > int(d.frame_count)) o.f1 = int(d.frame_count);
  const int threads = o.threads < 0 ? int(std::thread::hardware_concurrency()) : o.threads;
  s1_pool_init(std::max(1, threads));
  Renderer R(d, o.scale, o.k, threads);
  if (const char* t = getenv("S1_BL_FLATTEN_TOL")) R.flatten_tol = atof(t);
  const int RW = R.scene.canvas.x1, RH = R.scene.canvas.y1;
  const int W = RW / o.k, H = RH / o.k;
  BLImage frame(RW, RH, BL_FORMAT_PRGB32);
  std::vector<float> out(size_t(W) * H * 4), b4;
  uint32_t r0 = 0, r1 = uint32_t(d.nodes.size());
  if (o.layer >= 0) {
    if (o.layer >= int(d.nodes.size()) || d.nodes[o.layer].type != pdl::PushLayer) { fprintf(stderr, "--layer: not a PUSH_LAYER\n"); return 2; }
    r0 = uint32_t(o.layer); r1 = R.scene.pop[r0] + 1;
    b4.resize(out.size());
  }
  double setup_ms = s1_now_ms() - ts;
  const uint8_t* bg = d.background;

  auto render = [&](uint32_t f, FrameTime& ft) {
    R.filter_ms = 0;
    double t0 = s1_now_ms();
    {
      BLContext ctx(frame, R.cci);
      if (R.flatten_tol > 0) ctx.set_flatten_tolerance(R.flatten_tol);
      if (o.layer >= 0) ctx.clear_all();
      else ctx.fill_all(BLRgba32(bg[0], bg[1], bg[2], 255));
      R.render_range(ctx, f, 0, 0, r0, r1);
      ctx.end();
    }
    double t1 = s1_now_ms();
    BLImageData id;
    frame.get_data(&id);
    s1_downsample((const uint8_t*)id.pixel_data, RW, RH, size_t(id.stride), o.k, 1, out.data());
    double t2 = s1_now_ms();
    ft = {int(f), t2 - t0, (t1 - t0) - R.filter_ms, R.filter_ms, t2 - t1};
  };

  FrameTime warm;
  render(uint32_t(o.f0), warm);  // warm-up: JIT pipelines, thread pool
  std::vector<FrameTime> times;
  for (int r = 0; r < o.repeat; r++) {
    for (int f = o.f0; f < o.f1; f += o.step) {
      FrameTime ft;
      render(uint32_t(f), ft);
      times.push_back(ft);
      if (!o.out_dir.empty() && r == 0) {
        char p[4096];
        snprintf(p, sizeof p, "%s/%s_%04d.f32", o.out_dir.c_str(), o.prefix.c_str(), f);
        s1_write_f32(p, out.data(), W, H);
        snprintf(p, sizeof p, "%s/%s_%04d.png", o.out_dir.c_str(), o.prefix.c_str(), f);
        s1_write_png(p, out.data(), W, H);
        if (o.layer >= 0) {
          BLImageData id;
          frame.get_data(&id);
          s1_sample_alpha4((const uint8_t*)id.pixel_data, RW, RH, size_t(id.stride), o.k, b4.data());
          snprintf(p, sizeof p, "%s/%s_%04d.b4.f32", o.out_dir.c_str(), o.prefix.c_str(), f);
          s1_write_f32(p, b4.data(), W, H);
        }
      }
    }
  }
  BLRuntimeBuildInfo bi;
  BLRuntime::query_build_info(&bi);
  char ver[64];
  snprintf(ver, sizeof ver, "%u.%u.%u", bi.major_version, bi.minor_version, bi.patch_version);
  if (!o.quiet) summary_line("blend2d", o, threads, times);
  write_json(o, "blend2d", ver, threads, W, H, times, setup_ms,
             std::string("\"flatten_tolerance_px\": ") + std::to_string(R.flatten_tol > 0 ? R.flatten_tol : 0.20) +
                 ", \"notes\": \"layers/clips/filters emulated (see README); raster_ms includes layer emulation\"");
  return 0;
}
