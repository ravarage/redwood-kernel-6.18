#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# Does everything come back when the disk is nearly full? Tasks save files in the ways that apps do, others clean up, sync and fill the disk. Good: no operation takes longer than LIMIT= seconds, and most of them work.
# ENC=1: the folder is encrypted. HOG=8: another task takes the memory until about 8 MB are free.
set -u; FS=${FS:-f2fs}; TAG=ST; ARGS="limit=${LIMIT:-25} enc=${ENC:-0} hog=${HOG:-0}"
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
