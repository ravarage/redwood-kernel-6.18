#!/bin/bash
# run.sh <out dir of a debug build> <dir with syz-execprog and syz-executor, see build.sh> <work dir> [seconds] [corpus file]
# Coverage-guided fuzzing of the system calls in QEMU (see init.c). The kernel needs KCOV, KCOV_INSTRUMENT_ALL and
# KCOV_ENABLE_COMPARISONS next to KASAN and lockdep. Programs that reached new code are collected in <work dir>/corpus.
# CALLS="openat$binder*,ioctl$BINDER*" limits it to these calls. Good: no kernel report. The program before a report is in the log.
set -u
H=$(cd "$(dirname "$0")" && pwd); O=$(realpath "$1"); B=$(realpath "$2"); mkdir -p "$3"; W=$(realpath "$3"); N=${4:-1800}; C=${5:-}
aarch64-linux-gnu-gcc -O2 -static -o "$W/init" "$H/init.c" || exit 1
printf '%s\n' /syz-execprog -executor=/syz-executor -stress -cover -repeat=0 -procs=2 -slowdown=3 -sandbox=none -output ${CALLS:+"-syscalls=$CALLS"} ${C:+/corpus} > "$W/args"
{ printf '%s\n' "dir /dev 0755 0 0" "nod /dev/console 0600 0 0 c 5 1" "file /init $W/init 0755 0 0" "file /args $W/args 0644 0 0" \
  "file /syz-execprog $B/syz-execprog 0755 0 0" "file /syz-executor $B/syz-executor 0755 0 0"
  [ -z "$C" ] || echo "file /corpus $(realpath "$C") 0644 0 0"; } > "$W/list"
"$O/usr/gen_init_cpio" "$W/list" > "$W/rd"
timeout -k 2 "$N" qemu-system-aarch64 -M virt,gic-version=3 -cpu cortex-a76 -smp 2 -m "${MEM:-3G}" -nographic -no-reboot -kernel "$O/arch/arm64/boot/Image" \
  -initrd "$W/rd" -append "console=ttyAMA0 rdinit=/init loglevel=7 panic=-1 kasan_multi_shot cgroup_disable=memory" > "$W/log" 2>&1
rm -f "$W/rd"
tr -d '\r' < "$W/log" | awk '/CORPUS<</{p=1;print "executing program 0:";next} />>$/{if(p){sub(/>>$/,"");if($0!="")print;print "";p=0;next}} p' > "$W/corpus"
grep -a "guided: execs" "$W/log" | tail -1
E1=$(grep -anE "BUG:|BUG at|Oops|WARNING: |INFO: (task|rcu|possible)|Unable to handle|detected stall|Kernel panic" "$W/log" | grep -v "mount option"); [ -z "$E1" ] || { echo "$E1" | cut -c1-200 | head -20; exit 1; }
