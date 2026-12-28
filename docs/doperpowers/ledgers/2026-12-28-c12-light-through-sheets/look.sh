# look.sh: after build.sh, on a card, the test and each shot three ways: as a film has it, with 1,024 rays, and by paths.
#   devcloud run --after JOB:ts-few --gpu --gpu-gb 4 --cores 6 --gb 16 --limit 55m --out ts-gpu -- "$(cat THIS)"
R=$PWD; mkdir -p ts-gpu run; export LD_LIBRARY_PATH=$R/ts-few/bin:$LD_LIBRARY_PATH PALLADION_RUNTIME_DIR=$R/run PALLADION_REQUIRE_GPU=1 PALLADION_GPU_SHARE_MEMORY=0
B=ts-few/bin
mkdir -p ts-gpu/tests; PLD_SHEETS_PICTURES=$R/ts-gpu/tests timeout 900 tools/env $B/pld_render_sheets_gpu_test > ts-gpu/tests.log 2>&1; echo "tests $?"; grep "sheets\]\|FAILED\|OK \]\|Failure\|rror" ts-gpu/tests.log | cut -c1-220 | head -90
for n in window bare shade leaves curtain cloth cloth4; do
 for q in 4.4 1024.0; do s=$(date +%s); PASSED=$q timeout 500 tools/env $B/pld-clear-frames ts-few/packs/$n.pldn ts-gpu/$n.$q.rgba 960 540 1 8 > ts-gpu/$n.$q.log 2>&1; echo "$n $q $? $(($(date +%s)-s)) s"; done
 s=$(date +%s); timeout 600 tools/env $B/pld-traced-frames ts-few/packs/$n.pldn ts-gpu/$n.traced.rgba 960 540 ${GOOD:-2048} 8 1 > ts-gpu/$n.traced.log 2>&1; echo "$n traced $? $(($(date +%s)-s)) s"; tail -2 ts-gpu/$n.traced.log | cut -c1-300
done
ls -la ts-gpu | cut -c20-100
