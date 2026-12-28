cd "$(dirname "$0")"; mkdir -p out; S=$(ls -d ~/.local/share/palladion-deps/*/pkgs/slang-*/bin/slangc 2>/dev/null | head -1); [ -n "$S" ] || { echo "no slangc here"; exit 3; }
I=; for d in . view3d tier1 common gpu package graph regions; do I="$I -I shaders/$d"; done; r=0
one() { local m=$1; $S shaders/view3d/$m.slang -O2 -matrix-layout-column-major -fvk-use-entrypoint-name $I -I gen/regions/generated -I gen/view3d/kernels -target spirv -o out/$m.spv > out/$m.err 2>&1; grep -A6 error out/$m.err | head -40; [ -s out/$m.spv ] || return 1
python3 -c "import sys,struct; sys.path.insert(0,'tools/shaders'); import pld_shaderc as p; f=sys.argv[1]; w,_=p.no_contraction(p.spirv_words(open(f,'rb').read())); open(f,'wb').write(struct.pack('<%dI'%len(w),*w))" out/$m.spv; ls -la out/$m.spv; }
for m in "$@"; do one $m & done; for j in $(jobs -p); do wait $j || r=1; done; exit $r
