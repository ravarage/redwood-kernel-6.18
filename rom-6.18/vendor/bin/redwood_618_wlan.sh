#!/vendor/bin/sh
# 6.18 only: bind the built-in ath11k (WCN6750) once vendor.nv_mac has written the factory MAC to
# /data/vendor/mac_addr/wlan.mac (6 raw bytes). ath11k's own probe at ~0.8 s finds no WPSS firmware and does not
# retry, and neither DT nor firmware gives a MAC on 6.18; ath11k.redwood_mac (kernel param) is used when set.
# Same steps as the RAM harness (tools/realdata-test.sh radio block), verified with mac-source=factory.
PATH=/vendor/bin:/system/bin
export PATH

grep -q 'androidboot.redwood_618=1' /proc/cmdline || exit 0
[ -d /sys/class/net/wlan0 ] && exit 0
MF=/data/vendor/mac_addr/wlan.mac
P=/sys/module/ath11k/parameters/redwood_mac
for i in $(seq 1 20); do [ -s "$MF" ] && break; sleep 0.5; done
m=$(od -An -tx1 -N6 "$MF" 2>/dev/null | tr -s ' ' ':' | sed 's/^://; s/:$//')
if [ ${#m} = 17 ] && [ "$m" != 00:00:00:00:00:00 ] && [ -w "$P" ]; then
    echo "$m" > "$P"; src=factory
else
    src=none
fi
echo 17a10040.wifi > /sys/bus/platform/drivers/ath11k/bind 2>/dev/null
for j in $(seq 1 40); do [ -d /sys/class/net/wlan0 ] && break; sleep 1; done
echo "redwood-618: wlan0 $( [ -d /sys/class/net/wlan0 ] && echo up || echo missing ) mac-source=$src" > /dev/kmsg
