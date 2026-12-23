#!/usr/bin/env bash
cd "$(dirname "$0")/.." || exit 2
for V in nolock sleep; do
	echo "===== ban loi: $V ====="
	make "bug-$V" || exit 2
	(cd tests && ./run_all.sh -s 20 -c 4096 -o "bug_$V")
done
make
