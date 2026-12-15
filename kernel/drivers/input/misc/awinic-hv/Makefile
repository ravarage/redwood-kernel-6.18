# SPDX-License-Identifier: GPL-2.0
# redwood m4: stock techpack/vibrator/hv_haptics, built like its Kbuild
# (haptic_hv.o + the aw869x and aw8692x chip variants of gki_lahaina.conf).
obj-$(CONFIG_AWINIC_VIBRATOR)	+= awinic_haptic.o

awinic_haptic-y			:= haptic_hv.o
awinic_haptic-$(CONFIG_AW869X_DRIVER_ENABLE)	+= aw869x.o
awinic_haptic-$(CONFIG_AW8692X_DRIVER_ENABLE)	+= aw8692x.o
