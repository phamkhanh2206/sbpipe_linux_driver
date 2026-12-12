#!/bin/bash
# Dung trong tests/: sudo ./run_all.sh [-s giay_stress] [-c "4096 256 64"] [-o ten_log]
# Thoat 0 khi tat ca deu dat.
cd "$(dirname "$0")" || exit 2
STRESS=60; CAPS="4096 256 64"; NAME=$(date +%Y%m%d-%H%M%S)
while getopts "s:c:o:" o; do
	case $o in s) STRESS=$OPTARG ;; c) CAPS=$OPTARG ;; o) NAME=$OPTARG ;; *) exit 2 ;; esac
done
[ "$(id -u)" = 0 ] || { echo "Can chay bang root: sudo $0"; exit 2; }
[ -f ../src/sbpipe.ko ] || { echo "Chua build module: chay 'make' o thu muc goc"; exit 2; }
make -s || exit 2

LOG=../logs/$NAME; mkdir -p "$LOG"
FAIL=0
BADPAT='Oops|BUG:|WARNING:|Call Trace|KASAN|lockdep|possible circular|possible recursive|inconsistent lock|sleeping function|hung task|blocked for more than'
ok()  { echo "ok - $1"; }
bad() { echo "not ok - $1"; FAIL=1; }

load() {
	insmod ../src/sbpipe.ko capacity="$1" || return 1
	for _ in $(seq 50); do
		[ -c /dev/sbpipe0 ] && [ -c /dev/sbpipe1 ] && return 0
		sleep 0.1
	done
	return 1
}

{
	echo "date:   $(date)"; echo "kernel: $(uname -r) $(uname -m)"; echo "cpus:   $(nproc)"
	echo "gcc:    $(gcc --version | head -1)"
	echo "debug:  $(grep -E 'CONFIG_(PROVE_LOCKING|DEBUG_ATOMIC_SLEEP|KASAN)=' /boot/config-$(uname -r) 2>/dev/null | tr '\n' ' ')"
	[ "$(nproc)" -ge 2 ] || echo "CANH BAO: chi 1 CPU, race condition kho xuat hien"
} | tee "$LOG/env.txt"

lsmod | grep -q '^sbpipe ' && rmmod sbpipe
dmesg -C
echo "# --- capacity khong hop le ---"
./t_lifecycle.sh badparam

for CAP in $CAPS; do
	S=$STRESS; [ "$CAP" != "4096" ] && [ "$S" -gt 20 ] && S=20
	echo "# --- capacity=$CAP, stress=${S}s ---"
	dmesg -C
	load "$CAP" || { bad "insmod capacity=$CAP"; continue; }
	for T in t_basic t_block t_atomic t_fault t_poll t_stress; do
		./$T -s "$S" 2>&1 | tee -a "$LOG/test_cap$CAP.log"
		[ "${PIPESTATUS[0]}" = 0 ] && ok "$T (capacity=$CAP)" || bad "$T (capacity=$CAP)"
	done
	./t_lifecycle.sh unload 2>&1 | tee -a "$LOG/test_cap$CAP.log"
	[ "${PIPESTATUS[0]}" = 0 ] || FAIL=1
	dmesg > "$LOG/dmesg_cap$CAP.txt"
	if grep -E "$BADPAT" "$LOG/dmesg_cap$CAP.txt"; then bad "T16 dmesg co oops/BUG/WARNING (capacity=$CAP)"
	else ok "T16 dmesg sach (capacity=$CAP)"; fi
done

echo "# log luu tai $LOG"
[ $FAIL = 0 ] && echo "# TAT CA DAT" || echo "# CO TEST THAT BAI"
exit $FAIL
