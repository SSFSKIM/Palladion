cd ~/c1/c7-repeats; FF=linux-tools/bin/ffmpeg; f=files/svt-mixed.rep.mp4
p() { $FF -v error "$@" -map 0:v:0 -fps_mode passthrough -f framecrc - 2>&1 | grep -v "^#" | awk -F, '{t=$3+0; if (t!=NR-1) {n++; if (n<4) s=s" "NR-1"->"t}} END {print NR" frames, wrong pts "n+0 s}'; }
echo default; p -c:v av1_cuvid -i $f
echo low_delay; p -flags low_delay -c:v av1_cuvid -i $f
echo surfaces; p -surfaces 20 -c:v av1_cuvid -i $f
echo ctl low_delay; p -flags low_delay -c:v av1_cuvid -i files/svt-mixed.ctl.mp4
echo transcode-cfr; for v in rep ctl; do $FF -v warning -y -c:v av1_cuvid -i files/svt-mixed.$v.mp4 -map 0:v:0 -c:v hevc_nvenc -preset p1 -qp 10 -b:v 0 tmp/t.$v.mp4 2>&1 | tail -3; $FF -v error -i tmp/t.$v.mp4 -f framecrc - | grep -vc "^#"; $FF -v error -i tmp/t.$v.mp4 -f framecrc - | grep -v "^#" | awk -F, '{if ($3+0!=(NR-1)*256 && $3+0!=NR-1) n++} END {print "pts off " n+0}'; done
echo transcode-passthrough; $FF -v warning -y -c:v av1_cuvid -i $f -map 0:v:0 -fps_mode passthrough -c:v hevc_nvenc -preset p1 tmp/t2.mp4 2>&1 | tail -3 | cut -c1-200;  $FF -v error -i tmp/t2.mp4 -f framecrc - | grep -vc "^#"
