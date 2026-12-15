# 2026-11-20 standalone 6.18 boot: everything the RAM harness loads before Android, in the same order, and WAITED
# for, because Android's first stage deletes the initramfs right after init hands over.
MOD_DIR=${MOD_DIR:-/lib/modules}
export MOD_DIR
echo "redwood-sa: load-display.sh from $MOD_DIR" > /dev/kmsg
sh "$MOD_DIR/load-display.sh"
for i in $(seq 1 150); do grep -q '^qti_qmi_sensor ' /proc/modules && break; sleep 1; done
echo "redwood-sa: audio/data/camera chain done after ${i}s" > /dev/kmsg
grep -q '^msm_drm ' /proc/modules || sh "$MOD_DIR/load-sde.sh"
sh "$MOD_DIR/load-gpu.sh"
insmod "$MOD_DIR/qtee_shmbridge_redwood.ko" || echo "redwood-sa: insmod qtee_shmbridge failed" > /dev/kmsg
insmod "$MOD_DIR/qseecom_dlkm.ko" || echo "redwood-sa: insmod qseecom_dlkm failed" > /dev/kmsg
if ! grep -qi 'Name=.*goodix' /proc/bus/input/devices; then
  for d in /sys/bus/spi/devices/*; do
    grep -q 'goodix,gt9916' "$d/of_node/compatible" 2>/dev/null || continue
    [ -L "$d/driver" ] || echo "${d##*/}" > /sys/bus/spi/drivers/goodix-berlin-spi/bind
  done
fi
# 2026-11-21: modem + Wi-Fi. The RAM harness (tools/m4-android-test.sh:94-104) did both by hand; the realdata and
# standalone paths did neither ("modem offline", no wlan0 in logs/realdata-20261121-092018-live.txt). Done here,
# before the handover, while firmware_class.path (/mnt/firmware/image) and /lib/firmware (board data) still exist.
for r in /sys/class/remoteproc/remoteproc*; do
  n=$(cat $r/name 2>/dev/null)
  if [ "$n" = modem ] || [ "$n" = mpss ]; then
    [ "$(cat $r/state)" = running ] || echo start > $r/state
    echo "redwood-sa: $n $(cat $r/state)" > /dev/kmsg
  fi
done
# ath11k probed at ~0.8 s without firmware (-2, no retry); bind again: its probe boots WPSS (sole owner, no sysfs start)
if [ ! -d /sys/class/net/wlan0 ] && [ -e /sys/bus/platform/drivers/ath11k/bind ]; then
  echo 17a10040.wifi > /sys/bus/platform/drivers/ath11k/bind 2>/dev/null
  for i in $(seq 1 25); do [ -d /sys/class/net/wlan0 ] && break; sleep 1; done
  # firmware reports 00:00:00:00:00:00; the QTI stack takes it from persist (nv_mac), which is not mounted here.
  # Stable locally administered MAC from the serial number (Android still randomizes per network by default).
  if [ -d /sys/class/net/wlan0 ] && [ "$(cat /sys/class/net/wlan0/address)" = 00:00:00:00:00:00 ]; then
    sn=$(tr ' ' '\n' < /proc/cmdline | sed -n 's/^androidboot.serialno=//p' | head -1)
    h=$(printf 'redwood-wlan0-%s' "$sn" | sha256sum | cut -c1-10)
    mac=$(printf '02:%s:%s:%s:%s:%s' $(echo "$h" | sed 's/../& /g'))
    ifconfig wlan0 hw ether "$mac" 2>/dev/null
  fi
  echo "redwood-sa: wlan0 after ${i}s: $(cat /sys/class/net/wlan0/address 2>/dev/null || echo missing)" > /dev/kmsg
fi
# release DRM master: SurfaceFlinger's first HWC commit needs the splash plane gone (boot148)
for p in $(pidof rwbootsplash rwbootlogo); do kill "$p"; done
echo "redwood-sa: all modules loaded ($(grep -c . /proc/modules) modules), touch=$(grep -ciE 'Name=.*(goodix|fts)' /proc/bus/input/devices)" > /dev/kmsg
