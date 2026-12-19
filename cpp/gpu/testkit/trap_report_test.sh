#!/usr/bin/env bash
# The trap reporter (testkit.cpp, PALLADION_GPU_TRAP_REPORT): the probe dies by its trap instruction with the reporter
# armed and without it. Armed, it prints the signal, the probe's own function as the faulting symbol, the instruction
# (brk #0x1 on arm64, ud2 on x86-64), the registers (one holding the block it allocated) and a backtrace, and its
# exit status is the unarmed one: 133 (SIGTRAP) on arm64,
# 132 (SIGILL) on x86-64. Unarmed, it prints no report. A ctest (pld_gpu_trap_report_test), no `gpu` label.
set -uo pipefail
probe="${1:?usage: trap_report_test.sh <pld-gpu-trap-probe>}"
case "$(uname -m)" in
  arm64 | aarch64) want_status=133 want_signal=5 want_instruction='brk #0x1' ;;
  x86_64) want_status=132 want_signal=4 want_instruction='ud2' ;;
  *) echo "trap_report_test.sh: no expectation for $(uname -m)"; exit 1 ;;
esac
fail=0
check() { grep -qE "$2" <<<"$1" || { echo "FAIL: $3"; fail=1; }; }

armed="$(PALLADION_GPU_TRAP_REPORT=1 "$probe" 2>&1)"
armed_status=$?
plain="$(env -u PALLADION_GPU_TRAP_REPORT "$probe" 2>&1)"
plain_status=$?
echo "--- armed (exit $armed_status)"
echo "$armed"
echo "--- unarmed (exit $plain_status)"
echo "$plain"
[ "$plain_status" = "$want_status" ] || { echo "FAIL: unarmed exit $plain_status, expected $want_status"; fail=1; }
[ "$armed_status" = "$plain_status" ] || { echo "FAIL: armed exit $armed_status, unarmed $plain_status"; fail=1; }
check "$armed" '^\[trap-report\] armed for SIGTRAP' "the reporter did not arm"
check "$armed" "^\[trap-report\] signal $want_signal " "no report of signal $want_signal"
check "$armed" '^\[trap-report\] pc in .*pld-gpu-trap-probe \(pld_trap_probe_trap\+0x[0-9a-f]+\)' \
  "the faulting symbol is not the probe's"
block="$(sed -nE 's/^trap probe: block 0x0*([0-9a-f]+), trapping$/\1/p' <<<"$armed")"
[ -n "$block" ] || { echo "FAIL: the probe printed no block"; fail=1; }
check "$armed" "^\[trap-report\] registers .*0x0*${block:-none}( |\$)" "no register holds the probe's block (0x$block)"
check "$armed" "^\[trap-report\] instruction .*$want_instruction" "the instruction is not $want_instruction"
check "$armed" "the faulting thread's backtrace" "no backtrace"
check "$armed" '^\[trap-report\] end' "the report did not end"
if grep -q '\[trap-report\]' <<<"$plain"; then echo "FAIL: a report without PALLADION_GPU_TRAP_REPORT"; fail=1; fi
[ "$fail" = 0 ] && echo "trap_report_test.sh: passed"
exit "$fail"
