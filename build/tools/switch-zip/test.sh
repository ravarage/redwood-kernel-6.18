#!/bin/bash
# test.sh <switch zip>: run its update-binary against fake partitions and check every refusal writes nothing
set -u; Z=$(realpath "$1"); D=$(mktemp -d); trap 'rm -rf "$D"' EXIT; mkdir $D/bin $D/dev; n=0
eval "$(unzip -p "$Z" info.sh)"
unzip -p "$Z" META-INF/com/google/android/update-binary | sed "s#/dev/block/by-name#$D/dev#; s#T=/tmp/redwood-switch#T=$D/t#; s#echo 3 > /proc/sys/vm/drop_caches#true#" > $D/ub
cat > $D/bin/getprop <<'G'
#!/bin/bash
case $1 in ro.product.device) echo $P_DEV;; ro.build.product) echo $P_DEV;; ro.build.version.incremental) echo $P_INC;; ro.boot.slot_suffix) echo $P_SLOT;; esac
G
chmod +x $D/bin/getprop
t() { # name, want rc, dev, build, slot, zip
	for s in a b; do head -c 201326592 /dev/zero | tr '\0' x > $D/dev/boot_$s; done; x=$(sha256sum < $D/dev/boot_a)
	P_DEV=$3 P_INC=$4 P_SLOT=$5 PATH=$D/bin:$PATH bash $D/ub 3 4 "$6" 4>$D/log; rc=$?
	a=$(head -c $SIZE $D/dev/boot_a | sha256sum | cut -d' ' -f1); b=$(sha256sum < $D/dev/boot_b); af=$(sha256sum < $D/dev/boot_a)
	if [ $2 = 0 ]; then [ $rc = 0 ] && [ $a = $SHA ] && [ "$b" = "$x" ]; else [ $rc != 0 ] && [ "$af" = "$x" ] && [ "$b" = "$x" ]; fi && echo "ok   $1" || { echo "FAIL $1 rc=$rc"; cat $D/log; n=1; }
	[ $(stat -c %s $D/dev/boot_a) = 201326592 ] || { echo "FAIL size"; n=1; }; }
t good 0 redwood $BUILD _a "$Z"; t wrong-device 1 sweet $BUILD _a "$Z"; t wrong-build 1 redwood 1 _a "$Z"; t no-build 1 redwood "" _a "$Z"; t no-slot 1 redwood $BUILD "" "$Z"
mkdir $D/bad; (cd $D/bad && unzip -q "$Z" && printf X | dd of=boot.img bs=1 seek=5000 conv=notrunc 2>/dev/null && zip -q1r $D/bad.zip .); t damaged 1 redwood $BUILD _a $D/bad.zip
exit $n
