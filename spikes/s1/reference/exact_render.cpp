// exact_render <file.pdl> <frame> <scale> <out_prefix> [--crop x y w h]
// Conflation-free exact image, no sampling: the ground truth on F-axis (axis-aligned rectangles,
// where it is the split-each-pixel-into-sub-cells definition) and on any other fixture too
// (crossing-free trapezoids over all edges; paint at pixel centres; layers in the pixel domain).
#include "render_main.hpp"
int main(int argc, char** argv) { return render_main(argc, argv, ref::Mode::Exact, "exact_render"); }
