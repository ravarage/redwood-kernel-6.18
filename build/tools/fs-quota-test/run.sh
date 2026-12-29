#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and OPTS=, MKFS= as in fs-lib.sh
# F2FS counts the space of each user in files. Is that count right after a power cut, while blocks are allocated, synced and checkpointed at once (see init.c)?
# REMOUNT=1 changes mount options meanwhile.
set -u; FS=f2fs; TAG=QT; ARGS="remount=${REMOUNT:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
