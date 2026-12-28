#!/bin/bash
# films.sh STAGES PACKAGES FILM:FIRST:COUNT:WIDTH…: on a GPU alone, a film's frames a second from two views and from one, twice in turns.
# STAGES: a build's pld-frame-stages; PACKAGES: a directory of FILM.pldn, built by `python3 scene.py --build --out DIR` of the same version.
# The films of 28 December: hub_gear:0:3359 container_port:0:3599 (perf/c11/unseen/1-again), history animals_and_people
# buildings_and_cities medicine, each :0:479 (perf/c11/wide/1); at 1920, and hub_gear:2000:24:3840.
S=$1 P=$2; shift 2
D=$HOME/.local/share/palladion-deps/linux-x86_64/pkgs
export LD_LIBRARY_PATH=$(ls -d $D/opencolorio-2.6.0-*/lib | tail -1):$(ls -d $D/vulkan-sdk-*/lib/VulkanLoader/lib | tail -1):$LD_LIBRARY_PATH
export PALLADION_GPU_NO_VALIDATION=1 PALLADION_SELF_CHECK=0 VK_LOADER_LAYERS_DISABLE='~implicit~'
for row in "$@"; do
  IFS=: read f a n w <<< "$row"
  for v in 8v 8m 8m 8v; do  # eight moments from two views, and from one where the frame has it
    echo "$f $a $n $w $v $("$S" rate "$P/$f.pldn" "$a" "$n" "$w" $((w * 9 / 16)) $v 2>&1 | tail -1)" | cut -c1-500
  done
done
