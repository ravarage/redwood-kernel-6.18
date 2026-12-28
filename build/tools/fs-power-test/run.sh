#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# Do files survive a power cut? Files are written and synced on a disk that can be cut off at any time (see init.c) in QEMU.
# ENC=1 encrypts the files, FULL=1 keeps the disk nearly full, UNDO=1 turns the checkpoints of F2FS off and on (not both: F2FS refuses that without space).
# USERS=1 to 4 processes write at the same time. CHURN=1 frees and reuses metadata blocks all the time.
# SYNCER=1 calls fsync() on the same files all the time.
# CLEAN=1 trims, cleans and defragments meanwhile.
# SLOW=1: the disk works on eight requests at once and some writes take long, so that a missing wait shows.
set -u; FS=${FS:-f2fs}; TAG=PC; ARGS="enc=${ENC:-0} full=${FULL:-0} undo=${UNDO:-0} churn=${CHURN:-0} users=${USERS:-1} clean=${CLEAN:-0} slow=${SLOW:-0} syncer=${SYNCER:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
