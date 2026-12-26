#!/system/bin/sh
# the kernel is in the boot partition: this module has nothing left to do, KernelSU removes it on the next restart
touch "${0%/*}/remove"
