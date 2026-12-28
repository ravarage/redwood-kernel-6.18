#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# After fdatasync(): is the block still only in the cache of the disk, while somebody else syncs the file too?
set -u; FS=${FS:-f2fs}; TAG=RC; ARGS="slow=${SLOW:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
