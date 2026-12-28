B=$PWD/build/release/bin; R=$PWD/build/n3out; mkdir -p $R; O=$PWD/a7walk/keep; ls $O | wc -l; uptime
export EVERY=${EVERY:-4}
for c in vulkan_core apple_tile; do for s in 1 8 film; do echo $c $s; done; done | xargs -P 6 -L1 bash -c "timeout 3000 $B/pld-frame-stages plans \$0 1920 1080 \$1 $O/*.pldn > $R/wide.\$0.\$1.txt 2>&1; echo \"\$0 \$1 exit \$?\"; tail -2 $R/wide.\$0.\$1.txt"
grep -h "^ALL\|^STALE" $R/wide.*.txt | sort | uniq -c; uptime
