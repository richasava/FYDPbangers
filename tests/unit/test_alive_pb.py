"""Unit tests for REAL alive.pb.c (Nanopb) + cross-codec check against REAL AliveProto.cpp (UE5)."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an


class TestAliveProtobuf(unittest.TestCase):
    def test_nanopb_biometric_roundtrip(self):
        frame = an.BiometricFrame(
            seq=123456,
            timestamp_ms=987654321,
            imu_roll=-21.35,
            imu_pitch=45.75,
            imu_yaw=-179.5,
            hr_bpm=134.25,
            gsr_conductance=1.875,
            imu_valid=True,
            hr_valid=True,
            gsr_valid=True,
        )
        wire = an.nanopb_encode_biometric(frame)
        self.assertGreater(len(wire), 0)
        self.assertLessEqual(len(wire), an.BIOMETRIC_MAX_SIZE)

        decoded = an.nanopb_decode_biometric(wire)
        self.assertIsNotNone(decoded)
        self.assertEqual(decoded.seq, frame.seq)
        self.assertEqual(decoded.timestamp_ms, frame.timestamp_ms)
        self.assertAlmostEqual(decoded.imu_roll, frame.imu_roll, places=5)
        self.assertAlmostEqual(decoded.imu_pitch, frame.imu_pitch, places=5)
        self.assertAlmostEqual(decoded.imu_yaw, frame.imu_yaw, places=5)
        self.assertAlmostEqual(decoded.hr_bpm, frame.hr_bpm, places=5)
        self.assertAlmostEqual(decoded.gsr_conductance, frame.gsr_conductance, places=5)
        self.assertTrue(decoded.imu_valid)
        self.assertTrue(decoded.hr_valid)
        self.assertTrue(decoded.gsr_valid)

    def test_nanopb_extremes_fit_max_size(self):
        frame = an.BiometricFrame(
            seq=0xFFFFFFFF,
            timestamp_ms=0xFFFFFFFF,
            imu_roll=-180.0,
            imu_pitch=-90.0,
            imu_yaw=360.0,
            hr_bpm=200.0,
            gsr_conductance=99.99,
            imu_valid=True,
            hr_valid=True,
            gsr_valid=True,
        )
        wire = an.nanopb_encode_biometric(frame)
        self.assertEqual(len(wire), an.BIOMETRIC_MAX_SIZE)
        decoded = an.nanopb_decode_biometric(wire)
        self.assertIsNotNone(decoded)
        self.assertEqual(decoded.seq, 0xFFFFFFFF)
        self.assertEqual(decoded.timestamp_ms, 0xFFFFFFFF)

    def test_cross_codec_stm32_nanopb_to_ue5_aliveproto(self):
        tx = an.BiometricFrame(
            seq=4201,
            timestamp_ms=55020,
            imu_roll=12.5,
            imu_pitch=-8.25,
            imu_yaw=91.75,
            hr_bpm=118.4,
            gsr_conductance=2.34,
            imu_valid=True,
            hr_valid=True,
            gsr_valid=False,
        )
        wire = an.nanopb_encode_biometric(tx)
        rx = an.ue5_decode_biometric(wire)
        self.assertIsNotNone(rx)
        self.assertEqual(rx.seq, 4201)
        self.assertEqual(rx.timestamp_ms, 55020)
        self.assertAlmostEqual(rx.imu_roll, 12.5, places=5)
        self.assertAlmostEqual(rx.imu_pitch, -8.25, places=5)
        self.assertAlmostEqual(rx.imu_yaw, 91.75, places=5)
        self.assertAlmostEqual(rx.hr_bpm, 118.4, places=5)
        self.assertAlmostEqual(rx.gsr_conductance, 2.34, places=5)
        self.assertTrue(rx.imu_valid)
        self.assertTrue(rx.hr_valid)
        self.assertFalse(rx.gsr_valid)

    def test_cross_codec_ue5_haptic_to_stm32_nanopb(self):
        wire = an.ue5_encode_haptic(an.HapticCommand(4, 230, 350))
        self.assertGreater(len(wire), 0)
        self.assertLessEqual(len(wire), an.HAPTIC_MAX_SIZE)
        rx = an.nanopb_decode_haptic(wire)
        self.assertEqual(rx, an.HapticCommand(4, 230, 350))

        # Zero-valued stop command also round-trips cleanly
        wire0 = an.ue5_encode_haptic(an.HapticCommand(0, 0, 0))
        rx0 = an.nanopb_decode_haptic(wire0)
        self.assertEqual(rx0, an.HapticCommand(0, 0, 0))

    def test_malformed_protobuf_rejected(self):
        self.assertIsNone(an.ue5_decode_biometric(bytes([0x08, 0x80])))        # truncated varint
        self.assertIsNone(an.ue5_decode_biometric(bytes([0x1D, 0x00, 0x00])))  # truncated fixed32
        self.assertIsNone(an.ue5_decode_biometric(bytes([0x0A, 0x01, 0x41])))  # unsupported wire type
        self.assertIsNone(an.nanopb_decode_biometric(bytes([0x1D, 0x00, 0x00])))


if __name__ == "__main__":
    unittest.main()
