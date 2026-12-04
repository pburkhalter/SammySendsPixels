#!/usr/bin/env python3
"""Mock LED receiver: accepts DDP packets (UDP 4048) and logs the zone colors.

Replaces the WLED controller during development. Parses the DDP header of each packet,
checks the sequence number (packet loss), measures rate and packet intervals, and prints
the zone colors (every ``--leds-per-zone``-th LED).

    tools/mock_sink.py [--port 4048] [--count N] [--json OUT] [--quiet]
"""

from __future__ import annotations

import argparse
import json
import socket
import statistics
import struct
import sys
import time
from dataclasses import dataclass, field

DDP_HEADER_LEN = 10
DDP_FLAG_VER_MASK = 0xC0
DDP_FLAG_VER1 = 0x40
DDP_FLAG_TIMECODE = 0x10
DDP_FLAG_PUSH = 0x01


@dataclass
class DdpPacket:
    flags: int
    seq: int
    data_type: int
    dest: int
    offset: int
    data: bytes

    @property
    def push(self) -> bool:
        return bool(self.flags & DDP_FLAG_PUSH)

    def pixels(self) -> list[tuple[int, int, int]]:
        d = self.data
        return [(d[i], d[i + 1], d[i + 2]) for i in range(0, len(d) - 2, 3)]


def parse_ddp(buf: bytes) -> DdpPacket:
    """Parses a DDP packet; raises ValueError on invalid content."""
    if len(buf) < DDP_HEADER_LEN:
        raise ValueError(f"packet too short ({len(buf)} bytes)")
    flags, seq, dtype, dest, offset, length = struct.unpack(">BBBBIH", buf[:DDP_HEADER_LEN])
    if flags & DDP_FLAG_VER_MASK != DDP_FLAG_VER1:
        raise ValueError(f"DDP version {flags >> 6} not supported")
    start = DDP_HEADER_LEN + (4 if flags & DDP_FLAG_TIMECODE else 0)
    data = buf[start : start + length]
    if len(data) != length:
        raise ValueError(f"length {length} declared, {len(data)} bytes present")
    return DdpPacket(flags, seq & 0x0F, dtype, dest, offset, data)


@dataclass
class SinkStats:
    """Counts packets, sequence gaps (1..15, cyclic) and packet intervals."""

    packets: int = 0
    lost: int = 0
    invalid: int = 0
    last_seq: int | None = None
    intervals_ms: list[float] = field(default_factory=list)
    last_t: float | None = None

    def add(self, pkt: DdpPacket, t: float) -> None:
        self.packets += 1
        if pkt.seq and self.last_seq is not None:
            expected = self.last_seq % 15 + 1
            self.lost += (pkt.seq - expected) % 15
        if pkt.seq:
            self.last_seq = pkt.seq
        if self.last_t is not None:
            self.intervals_ms.append((t - self.last_t) * 1000.0)
        self.last_t = t

    def summary(self) -> dict:
        iv = self.intervals_ms
        span = sum(iv) / 1000.0
        return {
            "packets": self.packets,
            "lost": self.lost,
            "invalid": self.invalid,
            "loss_percent": round(100.0 * self.lost / max(1, self.packets + self.lost), 2),
            "fps": round(len(iv) / span, 2) if span > 0 else 0.0,
            "interval_ms_mean": round(statistics.fmean(iv), 1) if iv else 0.0,
            "interval_ms_max": round(max(iv), 1) if iv else 0.0,
            "jitter_ms": round(statistics.pstdev(iv), 1) if len(iv) > 1 else 0.0,
        }


def zones(pkt: DdpPacket, leds_per_zone: int) -> list[tuple[int, int, int]]:
    return pkt.pixels()[::leds_per_zone]


def main(argv: list[str] | None = None) -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--bind", default="0.0.0.0")
    ap.add_argument("--port", type=int, default=4048)
    ap.add_argument("--leds-per-zone", type=int, default=3)
    ap.add_argument("--count", type=int, default=0, help="exit after N packets")
    ap.add_argument("--timeout", type=float, default=0, help="abort after N s without a packet")
    ap.add_argument("--stats-every", type=float, default=5.0, help="stats every N s")
    ap.add_argument("--json", help="write last packet + stats as JSON")
    ap.add_argument("--quiet", action="store_true", help="no line per packet")
    a = ap.parse_args(argv)

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    sock.bind((a.bind, a.port))
    if a.timeout:
        sock.settimeout(a.timeout)
    print(f"mock_sink: DDP on {a.bind}:{a.port}", file=sys.stderr, flush=True)

    stats = SinkStats()
    last: DdpPacket | None = None
    last_lit: DdpPacket | None = None  # last packet with at least one lit LED
    next_stats = time.monotonic() + a.stats_every
    try:
        while not a.count or stats.packets < a.count:
            try:
                buf, peer = sock.recvfrom(2048)
            except TimeoutError:
                print("mock_sink: timeout without packets", file=sys.stderr)
                break
            t = time.monotonic()
            try:
                pkt = parse_ddp(buf)
            except ValueError as e:
                stats.invalid += 1
                print(f"invalid packet from {peer[0]}: {e}", file=sys.stderr)
                continue
            stats.add(pkt, t)
            last = pkt
            if any(pkt.data):
                last_lit = pkt
            if not a.quiet:
                z = zones(pkt, a.leds_per_zone)
                colors = " ".join(f"{r:02x}{g:02x}{b:02x}" for r, g, b in z)
                print(f"seq={pkt.seq:2d} leds={len(pkt.data) // 3} zones={len(z)}: {colors}")
            if t >= next_stats:
                print(f"stats {json.dumps(stats.summary())}", file=sys.stderr, flush=True)
                next_stats = t + a.stats_every
    except KeyboardInterrupt:
        pass
    finally:
        summary = stats.summary()
        print(f"stats {json.dumps(summary)}", file=sys.stderr, flush=True)
        if a.json:
            out = {
                "stats": summary,
                "zones": zones(last, a.leds_per_zone) if last else [],
                "last_lit_zones": zones(last_lit, a.leds_per_zone) if last_lit else [],
                "leds": len(last.data) // 3 if last else 0,
            }
            with open(a.json, "w") as f:
                json.dump(out, f)
    return 0


if __name__ == "__main__":
    sys.exit(main())
