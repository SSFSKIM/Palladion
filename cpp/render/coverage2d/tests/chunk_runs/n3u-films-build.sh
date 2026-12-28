set -e
B=fc814012c100165d35769c7d6f41f364ff12072a
rm -rf before && git clone -q --shared . before && git -C before checkout -q $B
for t in "$PWD" "$PWD/before"; do cd $t
  grep -qF "$t/build" build/release/CMakeCache.txt 2>/dev/null || rm -rf build/release
  tools/env cmake --preset release > /dev/null
  tools/env cmake --build --preset release --target palladion palladiond pld-ir pld-frame-stages > b.log 2>&1 || { grep -E "error:|FAILED|unknown target" -A8 b.log | cut -c1-240 | head -40; exit 1; }
  echo "$(git rev-parse HEAD) $(tail -1 b.log)"
done
