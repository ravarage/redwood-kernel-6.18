D=/data/local/tmp/hw; rm -rf $D; mkdir -p $D
G=/sys/kernel/debug; mountpoint -q $G || mount -t debugfs debugfs $G
cat $G/gpio > $D/gpio.txt 2>&1
for p in $G/pinctrl/*/; do n=$(basename $p); cat $p/pinmux-pins > $D/pinmux-$n.txt 2>/dev/null; cat $p/pingroups > /dev/null 2>&1; done
ls $G/pinctrl > $D/pinctrl-list.txt
for r in /sys/class/regulator/regulator.*; do echo "$(basename $r)|$(cat $r/name)|$(cat $r/type 2>/dev/null)|$(cat $r/microvolts 2>/dev/null)|$(cat $r/min_microvolts 2>/dev/null)|$(cat $r/max_microvolts 2>/dev/null)|$(cat $r/state 2>/dev/null)|$(cat $r/num_users 2>/dev/null)|$(cat $r/opmode 2>/dev/null)|$(ls $r | grep -v -E '^(device|power|subsystem|uevent|of_node|name|type|microvolts|min_microvolts|max_microvolts|state|num_users|opmode|requested_microamps|suspend_.*|status|bypass)$' | tr '\n' ' ')|$(readlink $r/of_node | sed 's|.*/base||')"; done > $D/regulators.txt
for b in i2c spi i3c platform spmi slimbus soundwire usb mhi; do [ -d /sys/bus/$b ] && for d in /sys/bus/$b/devices/*; do echo "$b|$(basename $d)|$(basename $(readlink $d/driver) 2>/dev/null)|$(cat $d/of_node/compatible 2>/dev/null | tr '\0' ' ')|$(cat $d/name 2>/dev/null)|$(readlink -f $d | sed 's|/sys/devices/||')"; done; done > $D/devices.txt
cat /proc/interrupts > $D/interrupts.txt
cat /proc/modules > $D/modules.txt
for t in /sys/class/thermal/thermal_zone*; do echo "$(basename $t)|$(cat $t/type)|$(cat $t/temp 2>/dev/null)"; done > $D/thermal.txt
for p in /sys/class/power_supply/*; do echo "== $p"; cat $p/uevent; done > $D/power_supply.txt 2>/dev/null
ls -l /sys/class/input/ > $D/input.txt; cat /proc/bus/input/devices >> $D/input.txt
cat /proc/cpuinfo > $D/cpuinfo.txt; cat /proc/meminfo > $D/meminfo.txt
for c in /sys/devices/system/cpu/cpufreq/policy*; do echo "$c $(cat $c/related_cpus) $(cat $c/scaling_available_frequencies 2>/dev/null)"; done > $D/cpufreq.txt
cat /sys/class/remoteproc/*/name > $D/remoteproc.txt; ls /sys/class/remoteproc >> $D/remoteproc.txt
ls -la /dev/block/by-name/ > $D/partitions.txt 2>/dev/null
cat /proc/partitions >> $D/partitions.txt
for s in /sys/class/sound/*; do echo "$s $(cat $s/id 2>/dev/null)"; done > $D/sound.txt; cat /proc/asound/cards >> $D/sound.txt
ls /sys/class/video4linux/ > $D/v4l.txt; for v in /sys/class/video4linux/*; do echo "$v $(cat $v/name)"; done >> $D/v4l.txt
cat /sys/kernel/debug/clk/clk_summary > $D/clk_summary.txt 2>/dev/null
cat /sys/kernel/debug/regulator/supply_map > $D/supply_map.txt 2>/dev/null
cat /sys/kernel/debug/regulator/regulator_summary > $D/regulator_summary.txt 2>/dev/null
cat /sys/kernel/debug/interconnect/interconnect_summary > /dev/null 2>&1
uname -a > $D/uname.txt
cp /sys/firmware/fdt $D/fdt.dtb 2>/dev/null
chmod -R a+r $D; echo DONE
