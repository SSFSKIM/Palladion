# The films' packages by the engine under test: n2bin/ has its programs, n2p/ gets the packages.
tools/bootstrap --require-extra cpu-vulkan >/dev/null 2>&1 || tools/bootstrap >/dev/null; eval "$(tools/env --print)"; N=$PWD/n2t; O=$PWD/n2p; R=$PWD/n2b-pool; mkdir -p $O/edits $N/s; chmod +x $R/*;
export VK_DRIVER_FILES=$PALLADION_LAVAPIPE_ICD PALLADION_GPU_ADAPTER=llvmpipe PALLADION_SHADERC=$R/pld-shaderc PALLADION_DAEMON=$R/palladiond PALLADION_PLD_IR=$R/pld-ir ART=$N/c4/lay PATH=$R:$PATH PYTHONPATH=$PWD/python:$PWD/python/palladion_materializer/src
export PALLADION_RUNTIME_DIR=/tmp/n2pk-$$; mkdir -p -m 700 $PALLADION_RUNTIME_DIR
export LD_LIBRARY_PATH=$(find ~/.local/share/palladion-deps -name 'libslang-compiler*.so*' -exec dirname {} \; -o -name 'libvulkan.so*' -exec dirname {} \; 2>/dev/null | sort -u | tr '\n' ':')
keep() { p=$(find $1 -name '*.pldn' 2>/dev/null | head -1); if [ -n "$p" ]; then cp $p $O/$2.pldn; else echo "NO PACKAGE $2"; tail -6 $O/build-$2.txt | cut -c1-500; fi; }
b() { n=$1; s=$2; shift 2; (cd $N/c4; env "$@" python3 $s.py --build --out $N/$n.d) > $O/build-$n.txt 2>&1; keep $N/$n.d $n; }
u() { n=$1; cp -R $2 $N/s/$n; echo '{"format": "palladion.project/1", "project": "palladion-examples"}' > $N/s/$n/palladion.json; (cd $N/s/$n && timeout 1500 python3 scene.py --build --out $N/s/$n/o) > $O/build-$n.txt 2>&1; keep $N/s/$n/o $n; }
u saddle perf/c11/unseen/1-again/saddle; u kirchhoff perf/c11/unseen/1/kirchhoff; u before_play perf/c11/unseen/2/before_play; u wide2 perf/c11/wide/2/buildings_and_cities
$R/palladion daemon stop > /dev/null 2>&1; ls -la $O $O/edits
