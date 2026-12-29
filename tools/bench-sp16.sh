#!/bin/sh
# Necronomicon's cost on the SP-16: the guest instructions of each 64-frame process call at 44.1 kHz, counted under
# qemu-arm as a Cortex-A9 by a QEMU 7.x plug-in (tools/qemu-callback-count.c) between the bench's markers, for each
# bench mode (tests/bench.cpp: worst, typical, stopped, even, accented, swung). Counts of instructions in an emulator, not times on a unit.
# Run from the repository's root inside the SP-16 toolchain image, with QEMU 7.x's qemu-plugin.h (from QEMU's source,
# GPL-2.0-or-later; not kept in this repository) in QEMU_PLUGIN_INCLUDE (default build/qemu), for example
#   docker run --rm --platform linux/arm64 -v "$PWD:/work" -w /work sp16-toolchain:gcc11-egl tools/bench-sp16.sh [SECONDS]
set -eu
cd "$(dirname "$0")/.."
include=${QEMU_PLUGIN_INCLUDE:-build/qemu}
seconds=${1:-4}
make -s build/sp16/bench
cc -O2 -Wall -Wextra -Werror -fPIC -shared -I"$include" tools/qemu-callback-count.c -o build/sp16/count.so
markers=$(arm-linux-gnueabi-nm build/sp16/bench | awk '$3 == "bench_begin" {b = $1} $3 == "bench_end" {e = $1}
    END {if (! b || ! e) exit 1; print "begin=" b ",end=" e}')
for mode in worst typical stopped even accented swung; do
    report=$(qemu-arm -cpu cortex-a9 -L /opt/sp16/sysroot -plugin "build/sp16/count.so,$markers" build/sp16/bench "$mode" "$seconds" 2>&1)
    count=$(printf '%s\n' "$report" | sed -n 's/^Guest instructions per process call: //p')
    [ -n "$count" ] || { printf '%s\n' "$report" >&2; exit 1; }
    printf '%-8s %s\n' "$mode" "$count"
done
