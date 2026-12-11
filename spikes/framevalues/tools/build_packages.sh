#!/usr/bin/env bash
# Builds the spike's packages into fv-out/pk/ (run from the checkout root inside tools/env):
# the examples through a daemon of this checkout's own (its own runtime directory), the
# static-paths and W-math workloads through pld-ir, and the glyph-tiling packages through
# their test's writer. Usage: build_packages.sh [scene...] (default: all).
set -u
ROOT=$(pwd)
OUT="$ROOT/fv-out/pk"
mkdir -p "$OUT"
export PALLADION_RUNTIME_DIR="$ROOT/fv-out/rt"
mkdir -p "$PALLADION_RUNTIME_DIR" && chmod 700 "$PALLADION_RUNTIME_DIR"
BIN="$ROOT/build/release"
want=("$@")
[ ${#want[@]} -eq 0 ] && want=(vertex_form expr_surface circle_area foundation_seams static_paths w_math glyph_tiling)
for s in "${want[@]}"; do
  case "$s" in
    static_paths)
      python3 perf/workloads/static_paths/static_paths.py "$OUT" 10000 &&
        "$BIN/cpp/ir/pld-ir" build "$OUT/static_paths.wire" -o "$OUT/static_paths.pldn" ;;
    w_math)
      python3 -c "import importlib.util,sys; p='cpp/ir/tests/py/bench_builder.py'; s=importlib.util.spec_from_file_location('bb',p); m=importlib.util.module_from_spec(s); s.loader.exec_module(m); m.scene().write_wire('$OUT/w_math.wire')" &&
        "$BIN/cpp/ir/pld-ir" build "$OUT/w_math.wire" -o "$OUT/w_math.pldn" ;;
    camera_grid)
      python3 spikes/framevalues/scenes/camera_grid.py "$OUT" &&
        "$BIN/cpp/ir/pld-ir" build "$OUT/camera_grid.wire" -o "$OUT/camera_grid.pldn" ;;
    glyph_tiling)
      PLD_GLYPH_WRITE="$OUT" "$BIN/cpp/eval/pld_eval_paths_test" --gtest_also_run_disabled_tests \
        --gtest_filter=GlyphTiling.DISABLED_WritePackages > "$OUT/glyph_tiling.log" 2>&1; echo "glyph_tiling: $?" ;;
    *)
      dir="${s%%:*}"; src="examples/$dir/scene.py"
      [ "$s" != "$dir" ] && src="${s#*:}"   # name:path for an edited copy of a script
      python3 "$src" --build --out "$OUT/$dir.out" > "$OUT/$dir.log" 2>&1; echo "$dir: $?"
      cp "$OUT/$dir.out/"*.pldn "$OUT/$dir.pldn" 2>/dev/null ;;
  esac
done
"$BIN/bin/palladion" daemon stop >/dev/null 2>&1 || true
ls -la "$OUT"/*.pldn
