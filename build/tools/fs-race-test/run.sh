#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# After a sync: is the block still only in the cache of the disk, while somebody else syncs the file too?
# HOW=0 fdatasync(), 1 fsync(), 2 syncfs(), 3 msync() of a mapping, 4 O_DSYNC, 5 a direct write and fdatasync(), 6 the same with io_submit(), 7 a direct write with RWF_DSYNC, 8 the same with io_submit(). ALONE=1: nobody else syncs.
set -u; FS=${FS:-f2fs}; TAG=RC; ARGS="slow=${SLOW:-0} how=${HOW:-0} alone=${ALONE:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
