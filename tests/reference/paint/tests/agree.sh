# usage: agree.sh COUNT FAMILY...   (each family its own process, side by side; run from the checkout there)
n=$1; shift; d=$PWD/build/release/tests/reference/paint; l=$PWD/build/agree; mkdir -p $l
pids=()
for f in "$@"; do PALLADION_EXACT_CASES=$n nice -n 10 timeout 110 $d/pld_reference_paint_test --gtest_filter="*.$f" >$l/$f.log 2>&1 & pids+=($!); done
wait "${pids[@]}"
for f in "$@"; do echo "== $f"; grep -E "^seed|^  [gd]|spread|sigma|at most|took|OK|FAILED  \] [A-Z]|LE\(|rror" $l/$f.log | cut -c1-230 | head -30; done
