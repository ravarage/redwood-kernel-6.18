# SPDX-License-Identifier: GPL-2.0-only
ccflags-y += -I$(src)/include

ifeq ($(BTCOMBO),1)
# One btpower.ko with the whole BT audio path (see include/redwood_bt_combo.h).
obj-m += btpower.o
btpower-y := pwr/btpower.o \
	slimbus/btfm_slim.o slimbus/btfm_slim_codec.o slimbus/btfm_slim_slave.o \
	combo/core.o combo/messaging.o combo/sched.o combo/stream.o \
	combo/qcom-ngd-ctrl.o combo/bam_dma.o combo/combo.o
ccflags-y += -DREDWOOD_BT_COMBO -I$(srctree)/drivers/dma -I$(src)/combo
else
obj-m += btpower.o
btpower-y := pwr/btpower.o

# Optional Bluetooth/FM audio offload codec.
ifeq ($(BTSLIM),1)
obj-m += bt_fm_slim.o
bt_fm_slim-y := slimbus/btfm_slim.o slimbus/btfm_slim_codec.o slimbus/btfm_slim_slave.o
endif
endif
