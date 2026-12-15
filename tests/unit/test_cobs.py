"""Unit tests for REAL firmware/Core/Src/cobs.c via libalive_native.dll."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an


class TestCobs(unittest.TestCase):
    def _assert_roundtrip(self, payload: bytes) -> None:
        enc = an.cobs_encode(payload)
        self.assertLessEqual(len(enc), an.cobs_encode_bufsize(len(payload)))
        self.assertGreaterEqual(len(enc), 1)
        self.assertNotIn(0x00, enc, "COBS output must never contain 0x00")

        dec = an.cobs_decode(enc)
        self.assertEqual(dec, payload)

        dlen, buf = an.cobs_decode_max(enc, max(len(payload), 1))
        self.assertEqual(dlen, len(payload))
        self.assertEqual(bytes(buf[:dlen]), payload)

    def test_empty_and_zeros(self):
        self._assert_roundtrip(b"")
        self._assert_roundtrip(b"\x00")
        self._assert_roundtrip(b"\x00" * 16)

    def test_mixed_and_no_zeros(self):
        self._assert_roundtrip(bytes([0x11, 0x22, 0x33, 0x44, 0x55]))
        self._assert_roundtrip(bytes([0x00, 0x11, 0x00, 0x00, 0x22, 0x33, 0x00, 0x44, 0x55, 0x00]))

    def test_254_255_and_600_byte_runs(self):
        self._assert_roundtrip(bytes((i % 253) + 1 for i in range(254)))
        self._assert_roundtrip(bytes((i % 253) + 1 for i in range(255)))
        self._assert_roundtrip(
            bytes(0x00 if i % 73 == 0 else (i % 250) + 1 for i in range(600))
        )

    def test_corrupted_and_truncated_frames_rejected(self):
        bad_blocks = [
            bytes([0x03, 0x11, 0x00, 0x22]),  # embedded 0x00
            bytes([0x00, 0x01]),              # leading 0x00
            bytes([0x05, 0xAA, 0xBB]),        # code byte overruns block
            bytes([0x02]),                    # off-by-one truncated block
            bytes([0x03, 0xAA]),              # off-by-one truncated block
        ]
        for blk in bad_blocks:
            self.assertEqual(an.cobs_decode(blk), b"", f"should reject {blk.hex()}")
            dlen, _ = an.cobs_decode_max(blk, 64)
            self.assertEqual(dlen, 0, f"cobs_decode_max should reject {blk.hex()}")

    def test_decode_max_prevents_buffer_overflow(self):
        # Simulates corrupted 48-byte ESP32 UART burst into a 43-byte BiometricFrame buffer
        payload = bytes(range(1, 48))  # 47 bytes
        enc = an.cobs_encode(payload)

        # Exact capacity 47 succeeds and preserves canary tail
        dlen, buf = an.cobs_decode_max(enc, 47, guard_fill=0xCC)
        self.assertEqual(dlen, 47)
        self.assertEqual(bytes(buf[:47]), payload)
        self.assertEqual(bytes(buf[47:]), bytes([0xCC] * 16))

        # Capacity 43 rejects without writing past index 43
        dlen, buf = an.cobs_decode_max(enc, 43, guard_fill=0xAA)
        self.assertEqual(dlen, 0)
        self.assertEqual(bytes(buf[43:]), bytes([0xAA] * 16))

        # Elided-zero overflow boundary
        enc2 = an.cobs_encode(bytes([0x11, 0x22, 0x33, 0x00]))
        dlen2, buf2 = an.cobs_decode_max(enc2, 3, guard_fill=0x55)
        self.assertEqual(dlen2, 0)
        self.assertEqual(bytes(buf2[3:]), bytes([0x55] * 16))


if __name__ == "__main__":
    unittest.main()
