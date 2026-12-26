ui_print "- Redwood #128: touch and playback fixes"
[ "$(getprop ro.product.device)" = redwood ] || [ "$(getprop ro.build.product)" = redwood ] || abort "STOPPED: this is not a redwood phone. Nothing was changed."
[ "$(uname -r)" = 6.18.39-4k-g0ad52ee4b5df ] || abort "STOPPED: this module is for kernel 6.18.39-4k-g0ad52ee4b5df, the phone runs $(uname -r). Nothing was changed."
(cd "$MODPATH" && sha256sum -c SUMS >/dev/null 2>&1) || abort "STOPPED: the zip is damaged. Nothing was changed."
ui_print "- Kernel: $(uname -v)"
if ls -d /sys/bus/spi/drivers/goodix-berlin-spi/spi* >/dev/null 2>&1; then
	ui_print "- Goodix touch panel found"
else
	ui_print "- No Goodix touch panel: only the playback fix will be used"
fi
ui_print "- The boot partition is NOT written"
ui_print "- Restart the phone. About 20 s after it starts, touch stops for a second while the driver is changed."
