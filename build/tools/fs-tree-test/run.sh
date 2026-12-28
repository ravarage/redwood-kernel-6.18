#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# Are the names right? Files and folders are made, linked, renamed and deleted at random (see init.c) in QEMU.
# CUT=1 looks at what a power cut would leave, SLOW=1 as in fs-power-test.
set -u; FS=${FS:-f2fs}; TAG=TR; ARGS="cut=${CUT:-0} slow=${SLOW:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
