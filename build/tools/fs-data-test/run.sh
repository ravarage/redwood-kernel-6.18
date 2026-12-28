#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# Does a file hold what was written to it? Random changes compared with a copy in memory (see init.c) in QEMU.
# ENC=1 encrypts the files. FS=tmpfs is swapped out to zram, with MTHP=1 in large folios. The same seed gives the same order of changes.
# CLEAN=1 trims, cleans and defragments meanwhile; with OPTS=discard blocks that were given back turn to zeros on the disk.
set -u; FS=${FS:-ext4}; TAG=FX; ARGS="enc=${ENC:-0} clean=${CLEAN:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
