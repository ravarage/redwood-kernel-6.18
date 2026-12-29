#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# A synced write while writeback changes the size on disk
set -u; FS=${FS:-f2fs}; TAG=RC; ARGS="slow=${SLOW:-0} how=${HOW:-0} alone=${ALONE:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
