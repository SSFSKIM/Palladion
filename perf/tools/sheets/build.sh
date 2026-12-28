#!/bin/bash
# build.sh OUT: programs and GPU tests into OUT, scenes packed into OUT/b
O=$1; tools/env cmake --preset release > /dev/null; T=$(grep -oE "phony cpp/render/[^ ]*gpu_test\b" build/release/build.ninja | sed "s/.*\///" | sort -u | grep -v "coverage2d\|world2d\|overlay")
tools/env ninja -C build/release -k 0 -j ${J:-16} pld_ir_test pld_scene_test palladion palladiond pld-sky-times pld-ir pld-shaderc palladion_expr palladion_wire palladion_solve pld_typeset_shared $T > a.log 2>&1; r=$?
[ $r = 0 ] || { grep -A12 FAILED: a.log | grep "error\|FAILED\|undefined" | cut -c1-400 | head -80; exit $r; }
find build/release/cpp/ir -name pld_ir_test -type f -exec tools/env {} --gtest_filter="*Fingerprint*:*Version*" \; | grep "set fingerprint"
find build/release/cpp/scene -name pld_scene_test -type f -exec tools/env {} --gtest_filter="*irror*" \; | grep "recorded\|FAILED" | head
rm -rf $O; mkdir -p $O/b; cp build/release/bin/{palladion,palladiond,pld-sky-times,pld-shaderc} build/release/cpp/ir/pld-ir $O/; for t in $T; do find build/release/cpp/render -name $t -type f -exec cp {} $O/ \;; done
bash perf/tools/sheets/pack.sh build/release/cpp/ir/pld-ir | tail -3; for n in wall wallw; do mkdir -p w/$n; tools/env python3 perf/tools/sheets/plain.py $n w/$n && tools/env $O/pld-ir build w/$n/$n.pldn -o b/$n.pldn > /dev/null; done; cp b/* $O/b/; git rev-parse --short HEAD > $O/head; ls $O/b | wc -l
