# SPDX-License-Identifier: GPL-2.0
# Awinic high voltage haptic driver: the core and the AW869x and AW8692x chips
obj-$(CONFIG_AWINIC_VIBRATOR)	+= awinic_haptic.o

awinic_haptic-y			:= haptic_hv.o
awinic_haptic-$(CONFIG_AW869X_DRIVER_ENABLE)	+= aw869x.o
awinic_haptic-$(CONFIG_AW8692X_DRIVER_ENABLE)	+= aw8692x.o
