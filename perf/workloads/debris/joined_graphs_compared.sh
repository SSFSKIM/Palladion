R=$PWD/build/n3out; mkdir -p $R; B=$PWD/build/release/bin; O=$PWD/a7walk/keep
# a7's packages: kept plans compared, and joined graphs with a builder's; then the joined graph's time
export PLD_COMPARE_BESIDE=1
for c in vulkan_core apple_tile; do for s in 1 film; do for p in $O/*.pldn; do echo "$c $s $p"; done; done; done | xargs -P 6 -L1 bash -c 'r=$('$B'/pld-frame-stages described $0 1920 1080 $1 $2 0 200 2>&1 | grep "^==\|refused\|pld-frame\|BUILDER"); echo "COMPARED $0 $1 $(basename $2) $r"' > $R/wide_beside.txt
wc -l $R/wide_beside.txt; grep -c "ms a frame" $R/wide_beside.txt; grep "BUILDER\|differ\|not what" $R/wide_beside.txt | cut -c1-250; grep -c " [1-9][0-9.]* of other frames" $R/wide_beside.txt; uptime
