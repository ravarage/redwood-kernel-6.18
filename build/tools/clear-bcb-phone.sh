# Clear the 32-byte bootloader command at the start of misc, only if it is exactly bootonce-bootloader. Nothing else in misc is touched.
M=/dev/block/by-name/misc
c=$(dd if=$M bs=32 count=1 2>/dev/null | tr -d '\0')
[ "$c" = bootonce-bootloader ] || { echo "command is '$c', not touched"; exit 1; }
dd if=/dev/zero of=$M bs=32 count=1 conv=notrunc 2>/dev/null; sync
echo "now: '$(dd if=$M bs=32 count=1 2>/dev/null | tr -d '\0')'"
