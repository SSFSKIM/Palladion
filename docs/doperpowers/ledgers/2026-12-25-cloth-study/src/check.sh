# compiles every kernel at once, the first errors of each file only
cd "$(dirname "$0")"; . ~/p3/env.sh; O=$(mktemp -d)
for f in *.slang; do for e in $(grep -A2 '^\[shader' $f | grep -o 'void [a-zA-Z]*(' | sed 's/void //; s/(//'); do ( timeout 60 $SLANGC $f -entry $e -stage compute -target spirv -profile spirv_1_6 -fvk-use-scalar-layout -fp-mode precise -O3 -I . -o $O/$e.spv > $O/$e.log 2>&1 || { echo "== $f $e"; grep -A4 'error' $O/$e.log | head -14; } ) & done; done; wait; ls $O/*.spv | wc -l; rm -r $O
