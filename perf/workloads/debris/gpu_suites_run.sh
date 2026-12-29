W=$PWD; D=/tmp/n3-at-once-gpu; rm -rf /tmp/n3-at-once-gpu; mkdir -p $D/build/release; git ls-files -z | xargs -0 cp -d --parents -t $D; tar -xzf build/n3gpu.tgz -C $D/build/release; cd $D
nvidia-smi --query-gpu=name,driver_version --format=csv,noheader
PALLADION_REQUIRE_GPU=1 ctest --preset release -j 2 -L gpu -R 'graph|loop|source|materials|views|lines|sky|shapes' > ctest.log 2>&1
grep -A40 "tests passed" ctest.log | head -40; grep "Not Run\|Skipped" ctest.log | head; for t in $(sed -n 's/^.* - \([a-zA-Z0-9_]*\) (.*$/\1/p' ctest.log | head -4); do echo "=== $t"; PALLADION_REQUIRE_GPU=1 ctest --preset release -R "^$t\$" --output-on-failure 2>&1 | tail -25 | cut -c1-300; done
rm -rf /tmp/n3-at-once-gpu
