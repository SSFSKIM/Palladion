// exact_render <file.pdl> <frame> <scale> <out_prefix> [--crop x y w h]
// Conflation-free exact image for rectilinear (axis-aligned) fixtures such as F-axis.
#include "render_main.hpp"
int main(int argc, char** argv) { return render_main(argc, argv, ref::Mode::Exact, "exact_render"); }
