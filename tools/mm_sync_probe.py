#!/usr/bin/env python3
"""Watch the two audio-sync multicast groups on the wire.

Joins 239.0.0.1 (the WLED v2 format) and 239.0.0.2 (the MoonModules format)
and counts what arrives on each, with the gaps between the packets of each
format. It is a passive probe: it changes nothing on the boards.

    python tools/mm_sync_probe.py [--port 11988] [--seconds 10]
"""
import argparse
import socket
import struct
import sys
import time

V2_MAGIC = b"WLED\x00"


def join(sock, group, iface):
    mreq = struct.pack("4s4s", socket.inet_aton(group), socket.inet_aton(iface))
    sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, mreq)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=11988)
    ap.add_argument("--iface", default="192.168.6.186")
    ap.add_argument("--seconds", type=float, default=10.0)
    args = ap.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind(("", args.port))
    for group in ("239.0.0.1", "239.0.0.2"):
        try:
            join(sock, group, args.iface)
        except OSError as e:
            print("cannot join", group, e)
    sock.settimeout(0.5)

    t0 = time.time()
    seen = {"v2": [], "momo": [], "other": []}
    sizes = {"v2": 0, "momo": 0, "other": 0}
    while time.time() - t0 < args.seconds:
        try:
            data, addr = sock.recvfrom(2048)
        except socket.timeout:
            continue
        now = time.time()
        if data[:2] == b"MM":
            kind = "momo"
        elif data[:5] == V2_MAGIC:
            kind = "v2"
        else:
            kind = "other"
        seen[kind].append(now)
        sizes[kind] += len(data)

    total = time.time() - t0
    print(f"port {args.port}  over {total:.1f}s")
    for kind in ("v2", "momo", "other"):
        ts = seen[kind]
        if not ts:
            print(f"  {kind:6s} 0 packets")
            continue
        gaps = [round((b - a) * 1000, 1) for a, b in zip(ts, ts[1:])]
        gaps_sorted = sorted(gaps)
        med = gaps_sorted[len(gaps_sorted) // 2] if gaps_sorted else 0
        worst = gaps_sorted[-1] if gaps_sorted else 0
        print(f"  {kind:6s} {len(ts):5d} packets  {len(ts)/total:6.1f}/s  "
              f"{sizes[kind]/len(ts):5.1f} B avg  gap median {med:5.1f} ms  worst {worst:6.1f} ms")
        if gaps:
            print(f"          first 20 gaps: {gaps[:20]}")


if __name__ == "__main__":
    main()
