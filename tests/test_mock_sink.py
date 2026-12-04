"""Tests for the mock sink's DDP parser and stats, and for ppm2png."""

import os
import struct
import sys
import tempfile
import unittest
import zlib

sys.path.insert(0, os.path.join(os.path.dirname(__file__), "..", "tools"))

import mock_sink  # noqa: E402
import ppm2png  # noqa: E402


def ddp(seq: int, data: bytes, flags: int = 0x41) -> bytes:
    return struct.pack(">BBBBIH", flags, seq, 0x0B, 1, 0, len(data)) + data


class ParseTest(unittest.TestCase):
    def test_parse_rgb(self) -> None:
        data = bytes(range(9)) * 38
        pkt = mock_sink.parse_ddp(ddp(3, data))
        self.assertEqual(pkt.seq, 3)
        self.assertTrue(pkt.push)
        self.assertEqual(pkt.dest, 1)
        self.assertEqual(len(pkt.pixels()), 114)
        self.assertEqual(mock_sink.zones(pkt, 3)[0], (0, 1, 2))
        self.assertEqual(len(mock_sink.zones(pkt, 3)), 38)

    def test_timecode_flag_skips_four_bytes(self) -> None:
        body = (
            struct.pack(">BBBBIH", 0x51, 1, 0x0B, 1, 0, 3) + b"\xde\xad\xbe\xef" + b"\x01\x02\x03"
        )
        self.assertEqual(mock_sink.parse_ddp(body).pixels(), [(1, 2, 3)])

    def test_invalid(self) -> None:
        with self.assertRaises(ValueError):
            mock_sink.parse_ddp(b"\x41\x01")
        with self.assertRaises(ValueError):
            mock_sink.parse_ddp(ddp(1, b"\x00" * 3, flags=0x81))  # version 2
        with self.assertRaises(ValueError):
            mock_sink.parse_ddp(ddp(1, b"\x00" * 6)[:-3])  # truncated


class StatsTest(unittest.TestCase):
    def test_loss_and_wrap(self) -> None:
        s = mock_sink.SinkStats()
        t = 0.0
        # 1..15, wrap to 1, then a gap (3 and 4 missing)
        for seq in list(range(1, 16)) + [1, 2, 5]:
            s.add(mock_sink.parse_ddp(ddp(seq, b"\x00" * 3)), t)
            t += 0.1
        self.assertEqual(s.packets, 18)
        self.assertEqual(s.lost, 2)
        summary = s.summary()
        self.assertAlmostEqual(summary["fps"], 10.0, places=1)
        self.assertAlmostEqual(summary["interval_ms_mean"], 100.0, places=1)

    def test_seq_zero_not_counted(self) -> None:
        s = mock_sink.SinkStats()
        for i in range(5):
            s.add(mock_sink.parse_ddp(ddp(0, b"\x00" * 3)), i * 0.1)
        self.assertEqual(s.lost, 0)


class Ppm2PngTest(unittest.TestCase):
    def test_roundtrip(self) -> None:
        with tempfile.TemporaryDirectory() as d:
            src, dst = os.path.join(d, "a.ppm"), os.path.join(d, "a.png")
            px = bytes([255, 0, 0, 0, 255, 0, 0, 0, 255, 9, 9, 9])
            with open(src, "wb") as f:
                f.write(b"P6\n# comment\n2 2\n255\n" + px)
            w, h, data = ppm2png.read_ppm(src)
            self.assertEqual((w, h, data), (2, 2, px))
            ppm2png.write_png(dst, *ppm2png.scale(w, h, data, 2))
            with open(dst, "rb") as f:
                png = f.read()
            self.assertTrue(png.startswith(b"\x89PNG"))
            self.assertEqual(struct.unpack(">II", png[16:24]), (4, 4))
            idat = png[png.index(b"IDAT") + 4 : png.index(b"IEND") - 8]
            raw = zlib.decompress(idat)
            self.assertEqual(raw[1:4], b"\xff\x00\x00")


if __name__ == "__main__":
    unittest.main()
