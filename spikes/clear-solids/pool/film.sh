R=$PWD; mkdir -p cs-film run x/bin x/packs; zstd -dqc cs-few/few.tzst | tar xf - -C x/bin; zstd -dqc cs-few/packs.tzst | tar xf - -C x/packs
export LD_LIBRARY_PATH=$R/x/bin:$LD_LIBRARY_PATH PALLADION_RUNTIME_DIR=$R/run PALLADION_REQUIRE_GPU=1 PALLADION_GPU_SHARE_MEMORY=0 PYTHONPATH=$R/python PLD_ROOT=$R
F=$(ls -d ~/.local/share/palladion-deps/linux-x86_64/pkgs/ffmpeg*/bin/ffmpeg | head -1); FL=$(dirname $F)/../lib
mkdir -p x/before; sed -e 's/clear="glass"/color="#dcece6", opacity=.22, roughness=.05/' -e 's/clear="water"/color="#cfe6ee", opacity=.25, roughness=.05/' examples/clear_tumbler/scene.py > examples/clear_tumbler/before.py
(cd examples/clear_tumbler && $R/tools/env python3 -c "
import before
open('$R/x/b.wire','wb').write(before.build().to_wire(for_build=True))") && x/bin/pld-ir build x/b.wire -o x/packs/before.pldn | cut -c1-200; rm examples/clear_tumbler/before.py
film() { local n=$1 last=$2 fps=$3; rm -f x/pipe; mkfifo x/pipe
 LD_LIBRARY_PATH=$FL:$LD_LIBRARY_PATH $F -nostdin -y -v error -f rawvideo -pix_fmt rgba -s 1920x1080 -r $fps -i x/pipe -c:v h264_nvenc -preset p7 -rc constqp -qp 17 -pix_fmt yuv420p -colorspace bt709 -color_primaries bt709 -color_trc bt709 -vf scale=out_color_matrix=bt709 -movflags +faststart cs-film/$n.mp4 & local p=$!
 s=$(date +%s); tools/env x/bin/pld-clear-frames x/packs/$n.pldn x/pipe 1920 1080 8 0-$last > cs-film/$n.log 2>&1; echo "$n exit $? $(($(date +%s)-s)) s"; wait $p; echo "encode $?"; tail -1 cs-film/$n.log | cut -c1-200; }
film clear_tumbler 359 60; film before 359 60; for n in tumbler-moves whisky-moves gems-moves; do film $n 89 30; done
for n in clear_tumbler before all; do tools/env x/bin/pld-clear-frames x/packs/$n.pldn x/$n.rgba 1920 1080 8 60 > /dev/null 2>&1; LD_LIBRARY_PATH=$FL:$LD_LIBRARY_PATH $F -nostdin -y -v error -f rawvideo -pix_fmt rgba -s 1920x1080 -i x/$n.rgba -frames:v 1 -pix_fmt rgb24 cs-film/$n.png; done
ls -la cs-film
