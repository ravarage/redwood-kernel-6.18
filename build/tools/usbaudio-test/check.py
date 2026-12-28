#!/usr/bin/env python3
"""check.py <log> <pcap>: every frame of every finished round has to be on the USB bus once, in order, without a hole.

The driver reports the end of a drain while it prepares the last URB and then does not send it, also in mainline:
up to 6 ms may be missing at the very end. Silence is allowed only in a round with a pause."""
import re
import struct
import sys

LAST_URB = 48 * 6
log = open(sys.argv[1], errors="replace").read()
rounds = {int(r): (int(n), "pause" in rest) for r, n, rest in re.findall(r"UA ROUND (\d+) (\d+)(.*)", log)}
data = open(sys.argv[2], "rb").read()
pos, stream, resets = 24, bytearray(), 0
while pos + 16 <= len(data):
    size = struct.unpack_from("<I", data, pos + 8)[0]
    p = data[pos + 16:pos + 16 + size]
    pos += 16 + size
    if p[8:9] == b"S" and p[9] == 0 and not p[10] & 0x80:    # isochronous, to the card
        stream += p[64:]
    if p[8:9] == b"S" and p[9] == 2 and p[40:43] == b"\x01\x0b\0":    # SET_INTERFACE to the silent setting
        resets += 1
frames = struct.unpack("<%dH" % (len(stream) // 4 * 2), stream[:len(stream) // 4 * 4])
sent, wrong, holes, silent = dict.fromkeys(rounds, 0), 0, 0, 0
for left, right in zip(frames[::2], frames[1::2]):
    r, n = right >> 4, (right & 15) << 16 | left
    if not left and not right:
        silent += 1
        continue
    # behind the last frame the driver plays the rest of the ring buffer
    if r in rounds and sent[r] < rounds[r][0]:
        if n != sent[r]:
            wrong += 1
        elif n and silent and not rounds[r][1]:
            holes += 1
        sent[r] = n + 1
    silent = 0
short = 0
for r, (n, _) in rounds.items():
    short += sent[r] < n - LAST_URB
    print("UA round %d: %d of %d frames on the bus" % (r, sent[r], n))
bad = wrong + holes + short + (len(rounds) < 4)
print("UA CHECK bad=%d out of order=%d holes=%d cut short=%d rounds=%d interface resets=%d" % (bad, wrong, holes, short, len(rounds), resets))
sys.exit(bool(bad))
