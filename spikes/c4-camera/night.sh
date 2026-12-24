cd ~/c4-camera; export LD_LIBRARY_PATH=$HOME/cin2d/syslib/usr/lib/x86_64-linux-gnu
while pgrep -f "^bash all.sh" > /dev/null; do sleep 3; done
rm -rf r3/lamp; nice -n 5 ~/cin2d/venv/bin/python lamp.py r3/lamp --hdr --jobs 24 2>&1 | tail -1; unset LD_LIBRARY_PATH
v/bin/python compare.py r3/lamp-side.mp4 r3/lamp/bare r3/lamp/finish "cut off at white" "its light kept, then finished"; v/bin/python compare.py r3/lamp.mp4 --one r3/lamp/finish; v/bin/python compare.py r3/lamp-hdr.mp4 --hdr r3/lamp/hdr; rm -r r3/lamp/hdr
v/bin/python crops.py r3 r3/lamp r3/sheet.jpg && echo NIGHT DONE
