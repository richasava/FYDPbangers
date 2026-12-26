"""Unit tests for REAL firmware/Core/Src/wcl.c compiled against thin STM32 HAL mock."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an


def _decode_cobs_biometric(wire: bytes) -> an.BiometricFrame:
    assert len(wire) >= 2 and wire[-1] == 0x00
    body = wire[:-1]
    if body == b"\x01":
        raw = b""
    else:
        dlen, buf = an.cobs_decode_max(body, an.BIOMETRIC_MAX_SIZE)
        assert dlen > 0
        raw = bytes(buf[:dlen])
    frame = an.nanopb_decode_biometric(raw)
    assert frame is not None
    return frame


def _frame_haptic(event_id: int, intensity: int, duration_ms: int) -> bytes:
    pb = an.nanopb_encode_haptic(an.HapticCommand(event_id, intensity, duration_ms))
    return an.cobs_encode(pb) + b"\x00"


class TestWcl(unittest.TestCase):
    def setUp(self):
        an.HalMock.reset()

    def test_init_and_uart_failure(self):
        self.assertTrue(an.Wcl.init())
        self.assertTrue(an.HalMock.uart_inited())
        self.assertEqual(an.HalMock.uart_baud(), 115200)
        self.assertEqual(an.HalMock.gpio_pins(), 0x0200 | 0x0400)  # PA9 | PA10
        self.assertEqual(an.HalMock.gpio_alt(), 7)                 # AF7_USART1
        self.assertEqual(an.Wcl.get_transport(), an.WclTransport.UART)
        self.assertEqual(an.Wcl.stats().rx_restarts, 1)

        an.HalMock.reset()
        an.HalMock.set_uart_init_status(an.HalStatus.ERROR)
        self.assertFalse(an.Wcl.init())

    def test_send_biometric_seq_timestamp_and_framing(self):
        self.assertTrue(an.Wcl.init())
        an.HalMock.set_tick(1250)
        self.assertTrue(an.Wcl.send_biometric(-5.5, 12.25, 33.0, True, 78.5, True, 1.15, True))

        f0 = _decode_cobs_biometric(an.HalMock.tx_bytes())
        self.assertEqual(f0.seq, 0)
        self.assertEqual(f0.timestamp_ms, 1250)
        self.assertAlmostEqual(f0.imu_roll, -5.5, places=5)
        self.assertAlmostEqual(f0.imu_pitch, 12.25, places=5)
        self.assertAlmostEqual(f0.imu_yaw, 33.0, places=5)
        self.assertAlmostEqual(f0.hr_bpm, 78.5, places=5)
        self.assertAlmostEqual(f0.gsr_conductance, 1.15, places=5)
        self.assertTrue(f0.imu_valid and f0.hr_valid and f0.gsr_valid)

        an.HalMock.tx_clear()
        an.HalMock.advance_tick(10)
        self.assertTrue(an.Wcl.send_biometric(1.0, 2.0, 3.0, True, 0.0, False, 0.0, False))
        f1 = _decode_cobs_biometric(an.HalMock.tx_bytes())
        self.assertEqual(f1.seq, 1)
        self.assertEqual(f1.timestamp_ms, 1260)
        self.assertFalse(f1.hr_valid)
        self.assertFalse(f1.gsr_valid)

        st = an.Wcl.stats()
        self.assertEqual(st.tx_ok, 2)
        self.assertEqual(st.tx_fail, 0)

    def test_uart_tx_failure_tracked(self):
        self.assertTrue(an.Wcl.init())
        an.HalMock.set_uart_tx_status(an.HalStatus.TIMEOUT)
        self.assertFalse(an.Wcl.send_biometric(0, 0, 0, True, 0, False, 0, False))
        st = an.Wcl.stats()
        self.assertEqual(st.tx_ok, 0)
        self.assertEqual(st.tx_fail, 1)

    def test_usb_cdc_fallback_transport(self):
        self.assertTrue(an.Wcl.init())
        an.Wcl.set_transport(an.WclTransport.USB_CDC)
        self.assertEqual(an.Wcl.get_transport(), an.WclTransport.USB_CDC)

        an.HalMock.set_tick(500)
        self.assertTrue(an.Wcl.send_biometric(3.0, -4.0, 5.0, True, 90.0, True, 1.5, True))
        self.assertEqual(an.HalMock.tx_calls(), 0)
        self.assertEqual(an.HalMock.cdc_calls(), 1)

        f = _decode_cobs_biometric(an.HalMock.cdc_bytes())
        self.assertEqual(f.seq, 0)
        self.assertAlmostEqual(f.hr_bpm, 90.0, places=5)

        an.Wcl.set_transport(an.WclTransport.UART)
        self.assertEqual(an.Wcl.get_transport(), an.WclTransport.UART)
        self.assertTrue(an.Wcl.send_biometric(0, 0, 0, True, 0, False, 0, False))
        self.assertEqual(an.HalMock.tx_calls(), 1)

    def test_rx_haptics_resync_and_zero_proto_and_overflow(self):
        self.assertTrue(an.Wcl.init())
        self.assertIsNone(an.Wcl.poll_haptic())

        # Valid single haptic frame
        an.Wcl.rx_bytes(_frame_haptic(4, 255, 300))
        self.assertEqual(an.Wcl.poll_haptic(), an.HapticCommand(4, 255, 300))
        self.assertIsNone(an.Wcl.poll_haptic())

        # Corrupted COBS block followed by valid frame -> resyncs on 0x00
        an.Wcl.rx_bytes(bytes([0x09, 0xAA, 0x00]) + _frame_haptic(2, 180, 120))
        self.assertEqual(an.Wcl.poll_haptic(), an.HapticCommand(2, 180, 120))

        # Oversized burst (> rx_cobs_buf) followed by delimiter + valid frame
        an.Wcl.rx_bytes(bytes([0x55] * 64) + b"\x00" + _frame_haptic(1, 100, 80))
        self.assertEqual(an.Wcl.poll_haptic(), an.HapticCommand(1, 100, 80))

        # Valid 0-byte proto3 stop command: HapticCommand(0, 0, 0) -> COBS {0x01, 0x00}
        an.Wcl.rx_bytes(bytes([0x01, 0x00]))
        self.assertEqual(an.Wcl.poll_haptic(), an.HapticCommand(0, 0, 0))

        # Valid COBS wrapping malformed protobuf (truncated varint)
        an.Wcl.rx_bytes(an.cobs_encode(bytes([0x08, 0x80])) + b"\x00")
        self.assertIsNone(an.Wcl.poll_haptic())

        # Fill lock-free 8-slot SPSC RX queue + 2 overflow drops (drop-newest)
        for i in range(1, 11):
            an.Wcl.rx_bytes(_frame_haptic(i, 100 + i, 50))
        for i in range(1, 9):
            self.assertEqual(an.Wcl.poll_haptic(), an.HapticCommand(i, 100 + i, 50))
        self.assertIsNone(an.Wcl.poll_haptic())

        st = an.Wcl.stats()
        self.assertEqual(st.rx_ok, 12)      # 3 + 1 stop + 8 queued
        self.assertEqual(st.rx_cobs_err, 1)
        self.assertEqual(st.rx_pb_err, 1)
        self.assertEqual(st.rx_overflow, 3) # 1 oversized burst + 2 full-queue drops


if __name__ == "__main__":
    unittest.main()
