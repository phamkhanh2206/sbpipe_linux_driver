#!/bin/bash
# Dung: t_lifecycle.sh badparam | unload
cd "$(dirname "$0")" || exit 2
KO=${KO:-../src/sbpipe.ko}
RC=0
ok()  { echo "ok - $1"; }
bad() { echo "not ok - $1"; RC=1; }
leftovers() {
	! lsmod | grep -q '^sbpipe ' && ! grep -qw sbpipe /proc/devices &&
	! ls /dev/sbpipe* >/dev/null 2>&1 && [ ! -e /sys/class/sbpipe ]
}
case "$1" in
badparam)
	if insmod "$KO" capacity=32 2>/dev/null; then bad "T11a insmod capacity=32 phai that bai"; rmmod sbpipe
	else ok "T11a insmod capacity=32 bi tu choi"; fi
	leftovers && ok "T11b insmod loi khong de lai tai nguyen" || bad "T11b insmod loi con de lai tai nguyen"
	;;
unload)
	exec 3<>/dev/sbpipe0
	if rmmod sbpipe 2>/dev/null; then bad "T11c rmmod phai bi tu choi khi con file mo"
	else ok "T11c rmmod bi tu choi khi con file mo (Module in use)"; fi
	exec 3>&-
	lsmod | grep -q '^sbpipe ' && rmmod sbpipe
	leftovers && ok "T11d sau rmmod khong con module/major/node/sysfs" || bad "T11d con tai nguyen sau rmmod"
	;;
*) echo "usage: $0 badparam|unload"; exit 2 ;;
esac
exit $RC
