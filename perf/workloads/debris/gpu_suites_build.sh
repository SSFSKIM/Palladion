# the suites that need a card, built where none is, at a path that every machine can have
set -e; W=$PWD; mkdir -p build
D=/tmp/n3-at-once-gpu; rm -rf /tmp/n3-at-once-gpu; mkdir -p $D; git ls-files -z | xargs -0 cp -d --parents -t $D; cp -r .git $D/.git 2>/dev/null || true
cd $D; tools/bootstrap > boot.log 2>&1 || { tail -5 boot.log; exit 1; }
cmake --preset release > conf.log 2>&1 || { tail conf.log; exit 1; }
cmake --build --preset release > build.log 2>&1 || { grep -A6 "error:" build.log | head -30; tail -5 build.log; exit 1; }
SEL='graph|loop|source|materials|views|lines|sky|shapes'
ctest --preset release -N -L gpu | tail -1; ctest --preset release -N -L gpu -R "$SEL" | sed -n 's/^ *Test *#[0-9]*: //p' | tee gpu.txt | wc -l
ctest --preset release --show-only=json-v1 -L gpu -R "$SEL" | python3 -c "import json,sys; print('\n'.join(sorted({a for t in json.load(sys.stdin)['tests'] for a in t.get('command',[]) if a.startswith('$D/build')})))" > bins.txt; wc -l < bins.txt
xargs -a bins.txt -I{} sh -c 'file {} | grep -q ELF && strip --strip-debug {} || true'
cd build/release; find . \( -name '*.o' -o -name '*.a' -o -name CMakeFiles -prune \) -prune -o -type f -size -40M -print > ../keep.txt; sed "s|^$D/build/release/|./|" ../../bins.txt >> ../keep.txt; sort -u ../keep.txt -o ../keep.txt
tar -czf $W/build/n3gpu.tgz -T ../keep.txt; ls -la $W/build/n3gpu.tgz; rm -rf /tmp/n3-at-once-gpu
