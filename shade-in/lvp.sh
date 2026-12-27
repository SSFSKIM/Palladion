# lvp.sh TEST [FILTER]: a GPU test on the CPU driver
mkdir -p build/release/bin; cp shade-out/pld-shaderc build/release/bin/; export PALLADION_GPU_EXECUTOR=lavapipe; D=$PWD/shade-out; export LD_LIBRARY_PATH=$D:$LD_LIBRARY_PATH; mkdir -p gpu-logs
tools/bootstrap --extra cpu-vulkan > /tmp/lvpb-$$.log 2>&1 || tools/bootstrap --with cpu-vulkan > /tmp/lvpb-$$.log 2>&1 || tail -5 /tmp/lvpb-$$.log
tools/env bash -c "export VK_DRIVER_FILES=\$PALLADION_LAVAPIPE_ICD; ls -la \$VK_DRIVER_FILES; timeout --foreground 2300 $D/$1 --gtest_filter='${2:-*}'" > gpu-logs/lvp.log 2>&1; echo exit $?
grep -E "FAILED|PASSED|Failure|crash report|OK \]|\[shaded|which|xpected|actual" gpu-logs/lvp.log | cut -c1-240 | tail -90; tail -5 gpu-logs/lvp.log | cut -c1-300
