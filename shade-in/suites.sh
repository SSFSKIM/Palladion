# suites.sh NAME...: each GPU suite of shade-out, a line for each
mkdir -p build/release/bin; cp shade-out/pld-shaderc build/release/bin/; D=$PWD/shade-out; mkdir -p gpu-logs; nvidia-smi --query-gpu=name,driver_version --format=csv,noheader; s=$(dirname "$(find ~/.local/share/palladion-deps/ -name 'libslang-compiler.so.0.2026.23.1' 2>/dev/null | head -1)"); export LD_LIBRARY_PATH=$D:$s:$LD_LIBRARY_PATH
for n in "$@"; do L=gpu-logs/$n.log; s=$SECONDS; timeout --foreground 1500 tools/env $D/$n > $L 2>&1
 echo "$n exit $?: $(grep -ac "^\[       OK" $L) ok, $(grep -ac "^\[  SKIPPED" $L) skipped, $((SECONDS-s)) s; $(grep -a "^\[  FAILED  \]" $L | sort -u | grep -v listed | cut -c14-130 | tr "\n" ";")"; done
sudo -n dmesg 2>/dev/null | grep -i xid | tail -3; true
grep -ahE "Failure|\[shaded\]|exceeded|error" gpu-logs/*.log | sort | uniq -c | sort -rn | head -70 | cut -c1-240; grep -a -A8 Failure gpu-logs/pld_render_shaded*.log | head -60 | cut -c1-300
