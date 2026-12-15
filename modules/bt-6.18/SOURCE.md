# Bluetooth power port

Copied from `android_kernel_xiaomi_redwood-6.12/techpack/bt/{pwr/btpower.c,include/btpower.h}` on 2026-11-11.
Original Qualcomm license/copyright retained. Forward port to the current 6.18 kernel as an out-of-tree module.
Stock HAL obligations verified in existing raw decompilation: `/dev/btpower` and UART `/dev/ttyHS0`, including
vendor UART clock ioctls. Compiling btpower alone does not establish working Bluetooth transport or audio.

## Optional SLIMbus audio port (2026-11-13)

`slimbus/*.[ch]` copied from the same Neo tree, `techpack/bt/slimbus`.
`BTSLIM=1 tools/build-bt-6.18.sh` builds `bt_fm_slim.ko` alongside `btpower.ko`.
The normal build defaults to btpower only. The full image builder also accepts
`BTSLIM=1` with its existing AUDIO_DL/FASTRPC_DL/DATA_DL/DATA_IOVA=0/BT_DL recipe.

6.18 already provides `slim_device.is_laddr_valid`. The kernel patch adds the
split disconnect/free API and controller stream-callback serialization. Mainline
NGD, address allocation, and presence-rate encoding remain in use. Neo's broader
SLIMbus core replacement and ipc_logging dependency were not imported.

Driver fixes: handle ERR_PTR stream allocation, unwind failed setup, release
stream runtimes, retain the base channel pointer during teardown, preserve bus
errors, and clean up the character device/class on driver removal. Original
Qualcomm copyrights/licenses retained. This is build acceptance only; Bluetooth
A2DP offload, SCO, FM and suspend require separate hardware acceptance.

Review patches: `patches/20261113-btfm-slim-{core,codec}.patch`.
