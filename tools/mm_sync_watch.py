#!/usr/bin/env python3
"""Watch the sender's counters and the wire at the same time.

The socket side counts what arrives on the wire (both multicast groups); the
HTTP side polls the sending board. A stall shows up as an HTTP timeout.

    python tools/mm_sync_watch.py [--seconds 90] [--host 192.168.6.249]
"""
import argparse
import json
import socket
import struct
import threading
import time
import urllib.request

IFACE = "192.168.6.186"
PORT = 11988


class Wire(threading.Thread):
    def __init__(self, stop):
        super().__init__(daemon=True)
        self.stop = stop
        self.sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.sock.bind(("", PORT))
        for g in ("239.0.0.1", "239.0.0.2"):
            self.sock.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP,
                                 struct.pack("4s4s", socket.inet_aton(g), socket.inet_aton(IFACE)))
        self.sock.settimeout(0.2)
        self.counts = {"momo": 0, "v2": 0}
        self.gaps = {"momo": [], "v2": []}
        self.last = {}

    def run(self):
        while not self.stop.is_set():
            try:
                d, a = self.sock.recvfrom(2048)
            except socket.timeout:
                continue
            except OSError:
                break
            kind = "momo" if d[:2] == b"MM" else "v2"
            now = time.time()
            self.counts[kind] += 1
            if kind in self.last:
                self.gaps[kind].append((now - self.last[kind]) * 1000)
            self.last[kind] = now

    def snapshot(self):
        return dict(self.counts)


def http_json(url, timeout=3):
    with urllib.request.urlopen(url, timeout=timeout) as r:
        return json.loads(r.read().decode("utf-8", "replace"), strict=False)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--seconds", type=float, default=90)
    ap.add_argument("--host", default="192.168.6.249")
    args = ap.parse_args()

    stop = threading.Event()
    wire = Wire(stop)
    wire.start()

    prev = None
    t0 = time.time()
    print(f"{'t':>6} {'momo':>7} {'v2':>7} {'tx_calls':>9} {'tx/s':>7} {'fail':>5} "
          f"{'fps':>4} {'heap':>8} {'http':>10}")
    while time.time() - t0 < args.seconds:
        time.sleep(2)
        now = time.time()
        w = wire.snapshot()
        try:
            info = http_json(f"http://{args.host}/json/info", timeout=2.5)
            ar = http_json(f"http://{args.host}/json/ar", timeout=2.5)
            u = ar["AudioReactive"]["udp_sync"]
            fps = info.get("leds", {}).get("fps")
            heap = info.get("freeheap")
            txs = "      ? "
            if prev:
                txs = f"{(u['tx_calls']-prev[1])/(now-prev[0]):7.1f}"
            print(f"{now-t0:6.1f} {w['momo']:7d} {w['v2']:7d} {u['tx_calls']:9d} {txs} "
                  f"{u['tx_fail']:5d} {str(fps):>4} {str(heap):>8} {'ok':>10}", flush=True)
            prev = (now, u["tx_calls"])
        except Exception as e:
            print(f"{now-t0:6.1f} {w['momo']:7d} {w['v2']:7d} "
                  f"{'no answer: ' + type(e).__name__ + ' ' + str(e)[:40]:>40}", flush=True)
    stop.set()


if __name__ == "__main__":
    main()
