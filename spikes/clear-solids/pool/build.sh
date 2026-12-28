set -o pipefail
mkdir -p cs-out/bin
tools/env cmake --preset release > cs-out/configure.log 2>&1 || { tail -30 cs-out/configure.log; exit 1; }
tools/env ninja -C build/release -j "$DEVCLOUD_CORES" -k 0 > cs-out/ninja.log 2>&1; built=$?
grep -A7 -E '(error:|FAILED|fatal|undefined|multiple def|error[ \[(])' cs-out/ninja.log | grep -v 'clang++\|^: &&\|warning' | cut -c1-400 | head -150; tail -1 cs-out/ninja.log
echo "built $built"
for n in $(find build/release -type f -perm -u+x -name '*_gpu_test' ) $(find build/release -type f -name pld-exact-frame) build/release/bin/pld-clear-frames build/release/bin/pld-clear-times build/release/bin/pld-sky-frames build/release/bin/pld-sky-times build/release/bin/pld-source-warm build/release/cpp/ir/pld-ir; do [ -f $n ] && cp $n cs-out/bin/; done
tools/env llvm-strip -g cs-out/bin/* 2>/dev/null || strip -g cs-out/bin/*; ls cs-out/bin | wc -l; du -sh cs-out
exit $built
