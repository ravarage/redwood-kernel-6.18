#!/bin/bash
# build.sh <work dir>
# Get syzkaller from the Go module proxy, add the guided mode of syz-execprog and the /dev/ion calls (syzkaller.patch),
# and build syz-execprog and syz-executor for arm64. Needs go and g++-aarch64-linux-gnu.
set -eu
V=v0.0.0-20261224115356-95f4c39757a1
H=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; W=$(realpath "$1")
export GOPATH=$W/gopath GOCACHE=$W/gocache
cd "$W"; go mod download github.com/google/syzkaller@$V
rm -rf src; cp -r "$GOPATH/pkg/mod/github.com/google/syzkaller@$V" src; chmod -R u+w src; cd src
patch -s -p1 < "$H/syzkaller.patch"
git init -q .; git -c user.name=fuzz -c user.email=fuzz@localhost commit -q --allow-empty -m "$V"	# both programs must carry one revision
make TARGETOS=linux TARGETARCH=arm64 execprog executor
cp bin/linux_arm64/syz-exec* "$W/"
