#!/vendor/bin/sh
# 6.18: netmgrd asks for rmnet_shs/rmnet_offload through persist.vendor.data.{shs,offload}_ko_load (netmgrd.rc modprobes
# them from /vendor/lib/modules, which this ROM does not have). Load the 6.18 builds from the redwood_618 package instead.
# usage: redwood_618_datako.sh <module>   (unload stays with netmgrd.rc's modprobe -r, which works by name)
PKG=/vendor/etc/redwood_618/modules
[ "$(cat "$PKG/KERNEL_RELEASE" 2>/dev/null)" = "$(uname -r)" ] || PKG=/vendor/etc/redwood_618/modules-alt
case "$1" in rmnet_shs|rmnet_offload) ;; *) exit 1 ;; esac
grep -q "^rmnet_core " /proc/modules || exit 0
grep -q "^$1 " /proc/modules || insmod "$PKG/$1.ko" || echo "redwood-618: $1 load failed" > /dev/kmsg
