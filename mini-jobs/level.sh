D=~/c1/n2-queue-arms.d; : > $D/level.txt
for i in $(seq 1 30000); do echo "$(date +%s) $(sysctl -n kern.memorystatus_vm_pressure_level) $(sysctl -n vm.swapusage | awk '{print $6}') $(vm_stat | awk '/Pages free|Swapins|Swapouts|occupied by compressor|purgeable|inactive|speculative/{gsub("\\.","",$NF); printf "%s ",$NF}') $(sysctl -n kern.memorystatus_level)" >> $D/level.txt; sleep 2; done
