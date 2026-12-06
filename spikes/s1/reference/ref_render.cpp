// ref_render <file.pdl> <frame> <scale> <out_prefix> [--crop x y w h] [--layer <node_index>]
#include "render_main.hpp"
int main(int argc, char** argv) { return render_main(argc, argv, ref::Mode::Sampled, "ref_render"); }
