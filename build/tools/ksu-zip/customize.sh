SKIPUNZIP=1
# Redwood kernel switch from the KernelSU manager: writes only boot of the running slot, and only over the image it expects.
T=/data/local/tmp/redwood-switch
stop() { rm -rf "$T"; abort "STOPPED: $*"; }
sum() { head -c "$SIZE" "$1" | sha256sum | cut -d' ' -f1; }
put() { dd if="$1" of="$DEV" bs=1048576 conv=notrunc,fsync 2>/dev/null; sync; echo 3 > /proc/sys/vm/drop_caches 2>/dev/null; }

rm -rf "$T"; mkdir -p "$T" || abort "STOPPED: cannot create $T"
unzip -o "$ZIPFILE" boot.img info.sh -d "$T" >/dev/null 2>&1 || stop "cannot read the zip, or no free space. Nothing was written."
. "$T/info.sh"
ui_print "- Redwood kernel switch: $NAME"
[ "$(getprop ro.product.device)" = redwood ] || [ "$(getprop ro.build.product)" = redwood ] || stop "this is not a redwood phone. Nothing was written."
[ "$(getprop ro.build.version.incremental)" = "$BUILD" ] || stop "made for ROM build $BUILD. Nothing was written."
SLOT=$(getprop ro.boot.slot_suffix)
case "$SLOT" in _a|_b) ;; *) stop "unknown slot '$SLOT'. Nothing was written.";; esac
DEV=/dev/block/by-name/boot$SLOT
[ -e "$DEV" ] || stop "$DEV not found. Nothing was written."
ui_print "- Checking the new image"
[ "$(sum "$T/boot.img")" = "$SHA" ] || stop "the image in the zip is damaged. Nothing was written."
ui_print "- Checking the kernel on the phone"
head -c "$SIZE" "$DEV" > "$T/old.img"
OLD=$(sum "$T/old.img")
[ "$OLD" = "$SHA" ] && stop "$NAME is already installed. Nothing was written."
[ "$OLD" = "$FROM" ] || stop "the phone is not on the exact $FROMNAME image. Nothing was written."
ui_print "- Writing boot$SLOT, do not close the app"
put "$T/boot.img"
if [ "$(sum "$DEV")" != "$SHA" ]; then
	ui_print "! The written data does not match, putting $FROMNAME back"
	put "$T/old.img"
	[ "$(sum "$DEV")" = "$FROM" ] && stop "write failed, $FROMNAME is back. You can restart."
	stop "write failed and $FROMNAME could not be put back. DO NOT RESTART OR POWER OFF."
fi
rm -rf "$T"
[ -n "$MODPATH" ] && unzip -o "$ZIPFILE" module.prop service.sh -d "$MODPATH" >/dev/null 2>&1
ui_print "- Done: $NAME is written and checked. Your data was not touched."
ui_print "- Use Restart, not Power off."
