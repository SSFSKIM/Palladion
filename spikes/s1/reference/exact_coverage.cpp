// exact_coverage <file.pdl> <frame> <scale> <out_prefix>
// Per pixel, the exact area coverage of the draws touching it: the finely flattened path
// (kTolPx) is integrated against each pixel square (exact signed area, winding_integral), the
// sign normalised per path. Valid for paths whose winding stays in {0, +-1}; others are reported.
// Outputs: <prefix>.f32   float32 W*H, sum of the coverages of all draws touching the pixel
//                         (= union coverage when draws do not overlap)
//          <prefix>.idx.u32  uint32 W*H: node index of the single draw touching the pixel,
//                         0xFFFFFFFE if several draws touch it, 0xFFFFFFFF if none
//          <prefix>.json  per-draw area, invalid-winding draws, timing
#include "engine.hpp"
using namespace ref;

int main(int argc, char** argv) {
  if (argc != 5) { fprintf(stderr, "usage: exact_coverage <file.pdl> <frame> <scale> <out_prefix>\n"); return 2; }
  try {
    double t0 = now_s();
    std::string file = argv[1], prefix = argv[4];
    uint32_t frame = uint32_t(atoi(argv[2]));
    double scale = atof(argv[3]);
    pdl::DisplayList dl = pdl::load(file);
    Scene sc(dl);
    Frame F(dl, sc, frame, scale, Mode::Exact);
    IRect FR = F.frame_rect();
    std::vector<int> draws;
    for (size_t n = 0; n < dl.nodes.size(); ++n) if (dl.nodes[n].type == pdl::Draw) draws.push_back(int(n));
    struct Res { IRect r; std::vector<double> c; double area = 0, area_in_frame = 0; bool valid = true; int bad_w = 0; };
    std::vector<Res> res(draws.size());
    parallel_for(int(draws.size()), [&](int q, int) {
      const DevPath& D = F.dp[draws[q]];
      Res& r = res[q];
      if (D.empty) return;
      IRect all = D.pix();
      std::vector<double> tmp;
      winding_integral(D, all, tmp);  // whole path, for its total area
      double tot = 0; for (double v : tmp) tot += v;
      double sg = tot < 0 ? -1 : 1;
      r.area = tot * sg;
      r.r = all & FR;
      if (!r.r.empty()) {
        winding_integral(D, r.r, r.c);
        for (double& v : r.c) { v *= sg; r.area_in_frame += v; }
      }
      // Winding validity: at every sample row of the path's rows, every crossing interval that
      // meets the path's pixel span must have winding 0 or sg.
      Xings xs;
      for (int j = std::max(D.row0, FR.y0); j < std::min(D.row1, FR.y1) && r.valid; ++j)
        for (int k = 0; k < NS && r.valid; ++k) {
          crossings(D, j, j + double(SY[k]), xs);
          int w = 0;
          for (size_t n = 0; n + 1 < xs.size(); ++n) {
            w += xs[n].second;
            if (w != 0 && w != int(sg) && xs[n + 1].first > xs[n].first) { r.valid = false; r.bad_w = w; break; }
          }
        }
    });
    int W = F.W, H = F.H;
    std::vector<float> cov(size_t(W) * H, 0.f);
    std::vector<double> covd(size_t(W) * H, 0.0);
    std::vector<uint32_t> idx(size_t(W) * H, 0xFFFFFFFFu);
    size_t multi = 0;
    for (size_t q = 0; q < draws.size(); ++q) {
      const Res& r = res[q];
      for (int j = r.r.y0; j < r.r.y1; ++j)
        for (int i = r.r.x0; i < r.r.x1; ++i) {
          double v = r.c[size_t(j - r.r.y0) * r.r.w() + (i - r.r.x0)];
          if (std::fabs(v) <= 1e-12) continue;
          size_t p = size_t(j) * W + i;
          covd[p] += v;
          if (idx[p] == 0xFFFFFFFFu) idx[p] = uint32_t(draws[q]);
          else if (idx[p] != 0xFFFFFFFEu) { idx[p] = 0xFFFFFFFEu; multi++; }
        }
    }
    double over1 = 0;
    for (size_t p = 0; p < cov.size(); ++p) { cov[p] = float(covd[p]); over1 = std::max(over1, covd[p] - 1); }
    write_f32(prefix + ".f32", cov);
    FILE* f = fopen((prefix + ".idx.u32").c_str(), "wb"); fwrite(idx.data(), 4, idx.size(), f); fclose(f);
    FILE* j = fopen((prefix + ".json").c_str(), "w");
    fprintf(j, "{\n  \"tool\": \"exact_coverage\",\n  \"file\": %s,\n  \"frame\": %u,\n  \"scale\": %g,\n  \"frame_size\": [%d, %d],\n",
            jstr(file).c_str(), frame, scale, W, H);
    fprintf(j, "  \"flatten_tolerance_px\": %g,\n  \"pixels_touched_by_several_draws\": %zu,\n  \"max_coverage_minus_1\": %.3e,\n", kTolPx, multi, over1);
    fprintf(j, "  \"invalid_winding_draws\": [");
    bool first = true;
    for (size_t q = 0; q < draws.size(); ++q) if (!res[q].valid) { fprintf(j, "%s{\"node\": %d, \"winding\": %d}", first ? "" : ", ", draws[q], res[q].bad_w); first = false; }
    fprintf(j, "],\n  \"draws\": [\n");
    for (size_t q = 0; q < draws.size(); ++q)
      fprintf(j, "    {\"node\": %d, \"area_px\": %.9f, \"area_in_frame_px\": %.9f, \"valid\": %s}%s\n", draws[q], res[q].area,
              res[q].area_in_frame, res[q].valid ? "true" : "false", q + 1 < draws.size() ? "," : "");
    fprintf(j, "  ],\n  \"time_total_s\": %.4f\n}\n", now_s() - t0);
    fclose(j);
    fprintf(stderr, "exact_coverage: %zu draws, %zu multi-draw pixels, %.3fs\n", draws.size(), multi, now_s() - t0);
  } catch (std::exception& e) { fprintf(stderr, "exact_coverage: error: %s\n", e.what()); return 1; }
  return 0;
}
