#!/vendor/bin/sh
# Opt-in Android loader for the separately packaged Redwood 6.18 module set.
PATH=/vendor/bin:/system/bin
export PATH

fail() {
    echo "redwood-618: $*" > /dev/kmsg
    exit 1
}

# /proc/cmdline (vendor_modprobe: proc_cmdline r_file_perms) instead of getprop from a vendor domain
grep -q 'androidboot.redwood_618=1' /proc/cmdline || exit 0
PKG=/vendor/etc/redwood_618/modules
# two packaged releases: use the one built for the running kernel
[ "$(cat "$PKG/KERNEL_RELEASE" 2>/dev/null)" = "$(uname -r)" ] || PKG=/vendor/etc/redwood_618/modules-alt
[ -r "$PKG/KERNEL_RELEASE" ] && [ -r "$PKG/SHA256SUMS" ] || fail "module package is missing"
release=$(cat "$PKG/KERNEL_RELEASE")
[ "$release" = "$(uname -r)" ] || fail "kernel release $release does not match $(uname -r)"
(cd "$PKG" && sha256sum -c SHA256SUMS) || fail "module package checksum failed"

export MOD_DIR="$PKG"
for script in load-display.sh load-sde.sh load-gpu.sh; do
    [ -r "$MOD_DIR/$script" ] || fail "missing $script"
done

# Firmware mounts are established by mount_all --early before the post-fs trigger.
# /proc/mounts, not a stat of the mount point (firmware_file: no getattr for vendor_modprobe)
grep -q ' /vendor/firmware_mnt ' /proc/mounts || fail "firmware mount is unavailable"

# Start only the two DSPs required by the current full-profile module set.
start_remoteproc() {
    wanted=$1
    # explicit device dirs (labelled redwood_618_remoteproc_state); /sys/class/remoteproc would need generic sysfs reads
    for name in /sys/devices/platform/soc/4080000.remoteproc/remoteproc/remoteproc*/name \
                /sys/devices/platform/soc/3700000.remoteproc/remoteproc/remoteproc*/name \
                /sys/devices/platform/soc/a300000.remoteproc/remoteproc/remoteproc*/name; do
        [ -r "$name" ] || continue
        [ "$(cat "$name")" = "$wanted" ] || continue
        state=${name%/name}/state
        [ -w "$state" ] || fail "$wanted state is not writable"
        current=$(cat "$state")
        [ "$current" = "running" ] || echo start > "$state" || fail "could not start $wanted"
        return 0
    done
    fail "remote processor $wanted was not enumerated"
}
start_remoteproc adsp
start_remoteproc cdsp
# modem (SIM, mobile data, Wi-Fi MAC from NV): the RAM harness started it itself (realdata-test.sh radio block)
start_remoteproc modem

echo "redwood-618: load display and audio modules from $MOD_DIR" > /dev/kmsg
sh "$MOD_DIR/load-display.sh" || fail "display/audio module sequence failed"
for i in $(seq 1 150); do
    grep -q '^qti_qmi_sensor ' /proc/modules && break
    sleep 1
done
grep -q '^qti_qmi_sensor ' /proc/modules || fail "audio/data module chain did not finish"
grep -q '^msm_drm ' /proc/modules || sh "$MOD_DIR/load-sde.sh" || fail "SDE module load failed"
grep -q '^msm_drm ' /proc/modules || fail "SDE module did not register"
sh "$MOD_DIR/load-gpu.sh" || fail "GPU module load failed"
# normally already loaded at early-init by vendor_modprobe.sh (Keymaster needs them before post-fs)
grep -q '^qtee_shmbridge_redwood ' /proc/modules || insmod "$MOD_DIR/qtee_shmbridge_redwood.ko" || fail "QTEE bridge load failed"
grep -q '^qseecom_dlkm ' /proc/modules || insmod "$MOD_DIR/qseecom_dlkm.ko" || fail "QSEECom load failed"
# Optional Widevine L1 transport and CE SMMU mapping modules.
if [ -r "$MOD_DIR/smcinvoke_dlkm.ko" ] && ! grep -q '^smcinvoke_dlkm ' /proc/modules; then
    insmod "$MOD_DIR/smcinvoke_dlkm.ko" ||
        echo "redwood-618: SMCInvoke module load failed" > /dev/kmsg
fi
if [ -r "$MOD_DIR/qce50_dlkm.ko" ] && ! grep -q '^qce50_dlkm ' /proc/modules; then
    insmod "$MOD_DIR/qce50_dlkm.ko" || echo "redwood-618: qce50 module load failed" > /dev/kmsg
fi
if [ -r "$MOD_DIR/qcedev-mod_dlkm.ko" ] && ! grep -q '^qcedev_mod_dlkm ' /proc/modules; then
    insmod "$MOD_DIR/qcedev-mod_dlkm.ko" || echo "redwood-618: qcedev module load failed" > /dev/kmsg
fi
echo "redwood-618: module sequence complete" > /dev/kmsg
