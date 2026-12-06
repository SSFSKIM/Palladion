// Shared CLI for ref_render (Mode::Sampled) and exact_render (Mode::Exact).
#pragma once
#include "engine.hpp"

inline int render_main(int argc, char** argv, ref::Mode mode, const char* name) {
  using namespace ref;
  if (argc < 5) {
    fprintf(stderr, "usage: %s <file.pdl> <frame> <scale> <out_prefix>%s\n", name,
            mode == Mode::Sampled ? " [--crop x y w h] [--layer <node_index>]" : " [--crop x y w h]");
    return 2;
  }
  std::string file = argv[1], prefix = argv[4];
  uint32_t frame = uint32_t(atoi(argv[2]));
  double scale = atof(argv[3]);
  bool crop_set = false; IRect crop; int layer_node = -1;
  for (int a = 5; a < argc; ++a) {
    std::string s = argv[a];
    if (s == "--crop" && a + 4 < argc) {
      int x = atoi(argv[a + 1]), y = atoi(argv[a + 2]), w = atoi(argv[a + 3]), h = atoi(argv[a + 4]);
      crop = {x, y, x + w, y + h}; crop_set = true; a += 4;
    } else if (s == "--layer" && a + 1 < argc && mode == Mode::Sampled) layer_node = atoi(argv[++a]);
    else { fprintf(stderr, "%s: bad argument %s\n", name, s.c_str()); return 2; }
  }
  try {
    double t0 = now_s();
    pdl::DisplayList dl = pdl::load(file);
    Scene sc(dl);
    double t1 = now_s();
    Frame F(dl, sc, frame, scale, mode);
    if (!crop_set) crop = F.frame_rect();
    if ((crop & F.frame_rect()).w() != crop.w() || (crop & F.frame_rect()).h() != crop.h())
      throw std::runtime_error("crop outside the frame");
    Renderer R{F, false, {}};
    int L = 0;
    if (layer_node >= 0) {
      if (layer_node >= int(dl.nodes.size()) || sc.layer_of_node[layer_node] < 0) throw std::runtime_error("--layer: node is not a PUSH_LAYER");
      L = sc.layer_of_node[layer_node];
      R.want_pt = true;
    }
    double t2 = now_s();
    auto img = R.resolve(L, crop);
    double t3 = now_s();
    std::vector<float> px = to_rect(img.get(), crop);
    write_f32(prefix + ".f32", px);
    write_png(prefix + ".png", px, crop.w(), crop.h());
    if (layer_node >= 0) write_f32(prefix + ".b4.f32", to_rect(img.get(), crop, 4, true));
    size_t nseg = 0, ndraw = 0;
    for (size_t n = 0; n < dl.nodes.size(); ++n) if (dl.nodes[n].type == pdl::Draw) { ndraw++; nseg += F.dp[n].n_segments; }
    std::vector<std::string> notes = R.notes;
    std::sort(notes.begin(), notes.end()); notes.erase(std::unique(notes.begin(), notes.end()), notes.end());
    FILE* j = fopen((prefix + ".json").c_str(), "w");
    fprintf(j, "{\n  \"tool\": %s,\n  \"file\": %s,\n  \"frame\": %u,\n  \"scale\": %g,\n", jstr(name).c_str(), jstr(file).c_str(), frame, scale);
    fprintf(j, "  \"frame_size\": [%d, %d],\n  \"crop\": [%d, %d, %d, %d],\n  \"layer_node\": %d,\n", F.W, F.H, crop.x0, crop.y0, crop.w(), crop.h(), layer_node);
    fprintf(j, "  \"samples_per_pixel\": %s,\n  \"flatten_tolerance_px\": %g,\n", mode == Mode::Sampled ? "256" : "\"exact\"", kTolPx);
    fprintf(j, "  \"draws\": %zu,\n  \"flattened_segments\": %zu,\n  \"threads\": %d,\n", ndraw, nseg, nthreads());
    fprintf(j, "  \"time_load_s\": %.4f,\n  \"time_flatten_s\": %.4f,\n  \"time_render_s\": %.4f,\n  \"time_total_s\": %.4f,\n",
            t1 - t0, F.build_s, t3 - t2, now_s() - t0);
    fprintf(j, "  \"notes\": [");
    for (size_t i = 0; i < notes.size(); ++i) fprintf(j, "%s%s", i ? ", " : "", jstr(notes[i]).c_str());
    fprintf(j, "]\n}\n");
    fclose(j);
    fprintf(stderr, "%s: %s f%u s%g %dx%d render %.3fs total %.3fs\n", name, file.c_str(), frame, scale, crop.w(), crop.h(), t3 - t2, now_s() - t0);
  } catch (std::exception& e) {
    fprintf(stderr, "%s: error: %s\n", name, e.what());
    return 1;
  }
  return 0;
}
