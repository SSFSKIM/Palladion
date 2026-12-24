# The card's clock, power and load twice a second into out/clocked, until the pid in out/clocked.pid is stopped.
nvidia-smi --query-gpu=clocks.sm,power.draw,utilization.gpu --format=csv,noheader,nounits -lms 500 > out/clocked 2>/dev/null & echo $! > out/clocked.pid
