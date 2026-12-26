SKIPUNZIP=1
# Swaps one embedded module inside the 6.18 kernel that is on the phone (any build), from the KernelSU manager.
T=/data/local/tmp/redwood-patch
D=/data/media/0/Download
stop() { rm -rf "$T"; abort "STOPPED: $*"; }
sum() { head -c "$SIZE" "$1" | sha256sum | cut -d' ' -f1; }
put() { dd if="$1" of="$DEV" bs=1048576 conv=notrunc,fsync 2>/dev/null; sync; echo 3 > /proc/sys/vm/drop_caches 2>/dev/null; }

rm -rf "$T"; mkdir -p "$T" || abort "STOPPED: cannot create $T"
unzip -o "$ZIPFILE" info.sh SUMS bootpatch old.ko new.ko q6.ko -d "$T" >/dev/null 2>&1 || stop "cannot read the zip, or no free space. Nothing was written."
(cd "$T" && sha256sum -c SUMS >/dev/null 2>&1) || stop "the zip is damaged. Nothing was written."
. "$T/info.sh"
ui_print "- $NAME"
[ "$(getprop ro.product.device)" = redwood ] || [ "$(getprop ro.build.product)" = redwood ] || stop "this is not a redwood phone. Nothing was written."
KV=$(uname -r)
case "$KV" in 6.18.39-*) ;; *) stop "running kernel is $KV, not 6.18.39. Nothing was written.";; esac
SLOT=$(getprop ro.boot.slot_suffix)
case "$SLOT" in _a|_b) ;; *) stop "unknown slot '$SLOT'. Nothing was written.";; esac
DEV=/dev/block/by-name/boot$SLOT
[ -e "$DEV" ] || stop "$DEV not found. Nothing was written."
ui_print "- Kernel: $KV $(uname -v)"
ui_print "- Looking for the audio module in boot$SLOT"
chmod 755 "$T/bootpatch"
WHY=$("$T/bootpatch" "$DEV" "$T/old.ko" "$T/new.ko" "$T/q6.ko" "$T/cur.img" "$T/out.img"); RC=$?
[ $RC = 3 ] && stop "$DONE. Nothing was written."
[ -s "$T/cur.img" ] || stop "$WHY. Nothing was written."
SIZE=$(stat -c %s "$T/cur.img"); FROM=$(sum "$T/cur.img")
B=redwood-boot-backup-$(echo "$FROM" | cut -c1-8).img.gz
ui_print "- Saving your kernel as Download/$B"
mkdir -p "$D"; gzip -c "$T/cur.img" > "$D/$B" && gzip -t "$D/$B" || { rm -f "$D/$B"; stop "cannot save the backup, free some space. Nothing was written."; }
chown 1023:1023 "$D/$B" 2>/dev/null; chmod 664 "$D/$B"
[ $RC = 0 ] || stop "$WHY. Nothing was written. Send the file Download/$B to the developer."
SHA=$(sum "$T/out.img")
[ "$(stat -c %s "$T/out.img")" = "$SIZE" ] && [ "$SHA" != "$FROM" ] || stop "patching failed. Nothing was written."
ui_print "- Writing boot$SLOT, do not close the app"
put "$T/out.img"
if [ "$(sum "$DEV")" != "$SHA" ]; then
	ui_print "! The written data does not match, putting your kernel back"
	put "$T/cur.img"
	[ "$(sum "$DEV")" = "$FROM" ] && stop "write failed, your old kernel is back. You can restart."
	stop "write failed and the old kernel could not be put back. DO NOT RESTART OR POWER OFF."
fi
rm -rf "$T"
[ -n "$MODPATH" ] && unzip -o "$ZIPFILE" module.prop service.sh -d "$MODPATH" >/dev/null 2>&1
ui_print "- Done, written and checked. Only the audio module changed, the build number stays."
ui_print "- Use Restart, not Power off."
