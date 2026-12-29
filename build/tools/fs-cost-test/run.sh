#!/bin/bash
# run.sh <kernel source> <out dir of the build> <work dir> [seconds] [seed] [other Image], and FS=, OPTS=, MKFS= as in fs-lib.sh
# What it costs to save a file in the ways apps do it: flushes, writes and time for each. Run it with two images and compare;
# the time is that of a slow emulated disk and says little, the counts are the same on a phone.
set -u; FS=${FS:-f2fs}; TAG=CT; ARGS=
H=$(cd "$(dirname "$0")" && pwd); . "$H/../fs-lib.sh"
