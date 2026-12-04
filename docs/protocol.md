# Wire format: DDP over UDP 4048

For each frame, the TV agent sends **one** UDP packet using the
[Distributed Display Protocol](http://www.3waylabs.com/ddp/) to the WLED controller
(or to `tools/mock_sink.py`). There is no custom format.

## Packet

```
Byte  0     Flags      0x41 = version 1 (0x40) | PUSH (0x01)
Byte  1     Sequence   1..15 cyclic (lower 4 bits; 0 = "not used")
Byte  2     Data type  0x0B = RGB (type 001), 8 bits per channel (size 011)
Byte  3     Dest. ID   1 = "default output device"
Byte  4–7   Offset     byte offset into the pixel data, big endian (always 0)
Byte  8–9   Length     number of data bytes, big endian (342 = 0x0156)
Byte 10…    Data       114 × RGB (R, G, B, 1 byte each), LED 0 first
```

Total: **352 bytes** per frame (10 header + 114 × 3 data).

- **PUSH** is set in every packet because a frame always fits completely into one
  packet (max. 480 RGB LEDs = 1440 bytes, limit enforced in `config_validate`).
- **Zones → LEDs:** the agent computes 38 zone colors and repeats each one
  `leds_per_zone` = 3 times, because on the H6199 3 LEDs share one IC. So 114
  pixels are sent; WLED needs no grouping for this.
- **Order:** pixel 0 is the first LED at the strip's feed point
  (`topology.start`, `topology.direction`), see [zones-and-colors.md](zones-and-colors.md).
- **Color order** on the wire is always RGB; WLED maps it to the strip's order
  (WS2811 of the H6199: GRB) via the LED setting "Color Order".
- **Timecode** (flag 0x10) is not sent; `mock_sink.py` understands it anyway.

## Example (hex dump of the header)

```
41 07 0b 01 00 00 00 00 01 56 | ff 00 00 ff 00 00 ff 00 00 …
```

Sequence 7, 342 data bytes, first zone red (repeated three times).

## Measuring loss and latency

`tools/mock_sink.py` checks the sequence numbers (gaps = lost packets,
wraparound 15 → 1 taken into account) and measures packet rate, interval and jitter.
The agent measures latency from capture start to `sendto()`; the network path on
the LAN takes ~1–3 ms.

Implementation: `agent/output.c` (`ddp_build`, `ddp_send`), tests:
`tests/test_ddp.c`, `tests/test_mock_sink.py`.
