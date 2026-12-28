# in the sound folder on the build machine: the film's sound, and it in parts of two minutes for a listener
rm -rf sounds/fx; py tools/sound.py && cd back && rm -rf raw parts *.png && mkdir parts && ffmpeg -v error -y -i mix.wav -f segment -segment_time 120 -c:a libmp3lame -b:a 192k parts/part%d.mp3 && rm mix.wav && rm -rf fx && cp -r ../sounds/fx fx && ls -la parts
