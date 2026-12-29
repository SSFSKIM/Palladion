#!/bin/bash
# DIR=<worktree> gpu.sh JOB NAME "BINS" LIMIT: GPU tests out of JOB's sc-out (suites.sh) on a card of the pool, one after another, the failures printed whole; detached.
# pld_view3d_cards_gpu_test has to be alone on its card.
cd "$DIR"
exec devcloud run --name $2 --gpu --cores 4 --gb 14 --gpu-gb 5 --limit ${4:-40m} --detach --out sc-gpu --after $1:sc-out -- "export LD_LIBRARY_PATH=\$PWD/sc-out PALLADION_REQUIRE_GPU=1; [ -d \$HOME/.local/share/palladion-deps ] || tools/bootstrap > /dev/null 2>&1; mkdir -p sc-gpu build/release/bin; cp sc-out/pld-shaderc build/release/bin/; r=0; for b in $3; do d=\$(mktemp -d); chmod 700 \$d; PALLADION_RUNTIME_DIR=\$d tools/env sc-out/\$b > sc-gpu/\$b.log 2>&1; s=\$?; echo \"== \$b: \$s\"; grep -a 'FAILED\|PASSED\|Failure\|actual\|error while' -A3 sc-gpu/\$b.log | cut -c1-420 | tail -80; [ \$s = 0 ] || r=1; rm -rf \$d; done; exit \$r"
