#!/bin/bash
# What a head with light through sheets is judged by, in the devcloud pool, from this worktree as it stands:
#   perf/tools/sheets/queue.sh NOTE [BASE]
# NOTE gets a line a job, its name and its number. BASE: a worktree of the same tree without the sheets, that has this directory too;
# without one the jobs that compare (pair, ms) are left out. Each script says at its top what it does and where it leaves it.
#   build  programs, GPU tests, packed scenes (run/)      cpu, py  the two suites without a card (c3/, c4/)
#   s1-s4  the GPU suites that light, shadows, sky, mirrors, images and clear solids are in (log/)
#   look   every scene near and far, and five by all the light (pics/)      films  24 frames, 8 shutter steps (fl/)
#   pair   scenes without a sheet by BASE and by this, and all twice: same bytes (pair/)      ms  times, alone on a card (ms/)
L=$(realpath -m "$1"); W=${2:+$(realpath "$2")}; cd "$(git rev-parse --show-toplevel)" || exit 1; : > "$L"; S=perf/tools/sheets
q() { n=$1; shift; echo "$n $(devcloud run --name "sheets-$n" --detach "$@" 2>/dev/null | head -1)" >> "$L"; }
of() { awk -v n="$1" '$1 == n {print $2}' "$L"; }
q build --cores 16 --gb 24 --limit 58m --out a.log --out run -- "bash $S/build.sh run"
q cpu --cores 16 --gb 30 --limit 58m --out c3 -- "bash $S/cpu.sh"
q py --cores 16 --gb 40 --limit 100m --out c4 -- "bash $S/py.sh"
g() { n=$1; shift; q "$n" --gpu --cores 3 --gb 14 --gpu-gb 6 --after "$(of build):run" "$@"; }
s() { n=$1; shift; g "$n" --limit 50m --out log -- "bash $S/suites.sh '*' $*"; }
s s1 pld_view3d_lit_gpu_test pld_view3d_surfaces_gpu_test pld_render_sky_gpu_test pld_render_shadows_frames_gpu_test pld_render_mirror_gpu_test pld_materials_gpu_test pld_view3d_raster_gpu_test pld_light_gpu_test pld_light_layers_gpu_test pld_looks_gpu_test pld_view3d_edges_gpu_test
s s2 pld_view3d_shutter_gpu_test pld_view3d_images_gpu_test pld_view3d_marks_gpu_test pld_view3d_painted_gpu_test pld_view3d_copies_gpu_test pld_view3d_glass_gpu_test pld_view3d_shapes_gpu_test pld_view3d_air_gpu_test pld_view3d_cuts_gpu_test
s s3 pld_render_shadows_gpu_test pld_render_sky_frames_gpu_test pld_render_copies_frames_gpu_test pld_render_shapes_frames_gpu_test pld_render_traced_frames_gpu_test pld_render_rays_gpu_test pld_render_shadows_clouds_gpu_test
s s4 pld_render_clear_gpu_test pld_view3d_arrived_gpu_test pld_view3d_way_of_gpu_test pld_view3d_glow_gpu_test
g look --limit 40m --out pics -- "bash $S/look.sh"
g films --limit 50m --out fl -- "bash $S/filmset.sh"
[ -z "$W" ] && { cat "$L"; exit; }
(cd "$W" && q base --cores 8 --gb 16 --limit 58m --out a.log --out base -- "bash $S/base.sh")
g pair --after "$(of base):base" --limit 40m --out pair -- "bash $S/pair.sh"
g ms --alone --after "$(of base):base" --limit 40m --out ms -- "bash $S/ms.sh"
cat "$L"
