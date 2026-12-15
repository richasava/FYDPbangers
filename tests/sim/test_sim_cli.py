"""
Phase 4 Simulator & CLI Tests:
  - CLI `--list` and unknown-scenario exit code
  - All 7 scripted scenarios execute cleanly and pass F1-F8 / N1-N7 checks
  - CSV and JSONL trace export format verification
  - Live `1x` realtime MQTT 3.1.1 streaming (alive/biometrics + alive/biometrics/json
    + inbound alive/haptics QoS 1 -> real STM32 WCL RX) via in-process mock broker
"""
from __future__ import annotations

import csv
import json
import socket
import struct
import sys
import tempfile
import threading
import unittest
from pathlib import Path
from typing import List, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an
from sim import alive_sim
from sim.mqtt_client import _decode_remaining_length, build_publish_packet
from sim.scenarios import SCENARIOS


class _MockMqttBroker:
    """Minimal in-process localhost MQTT 3.1.1 broker for testing `--mode realtime --mqtt`."""

    def __init__(self, haptic_to_inject: bytes) -> None:
        self.haptic_to_inject = haptic_to_inject
        self.server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.server.bind(("127.0.0.1", 0))
        self.port = self.server.getsockname()[1]
        self.server.listen(1)
        self.server.settimeout(5.0)

        self.received_publishes: List[Tuple[str, bytes]] = []
        self.pubacks_received: int = 0
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._serve, daemon=True)

    def start(self) -> None:
        self._thread.start()

    def stop(self) -> None:
        self._stop.set()
        try:
            self.server.close()
        except OSError:
            pass
        self._thread.join(timeout=2.0)

    def _serve(self) -> None:
        try:
            conn, _ = self.server.accept()
        except OSError:
            return
        conn.settimeout(0.2)
        buf = bytearray()
        try:
            while not self._stop.is_set():
                try:
                    chunk = conn.recv(4096)
                    if not chunk:
                        break
                    buf.extend(chunk)
                except socket.timeout:
                    continue

                while len(buf) >= 2:
                    ptype = buf[0] >> 4
                    flags = buf[0] & 0x0F
                    rem = _decode_remaining_length(buf, 1)
                    if rem is None:
                        break
                    rem_len, hdr_end = rem
                    total = hdr_end + rem_len
                    if len(buf) < total:
                        break
                    body = bytes(buf[hdr_end:total])
                    del buf[:total]

                    if ptype == 1:  # CONNECT -> CONNACK
                        conn.sendall(bytes([0x20, 0x02, 0x00, 0x00]))
                    elif ptype == 8:  # SUBSCRIBE -> SUBACK + inject QoS 1 haptic command
                        pid = struct.unpack("!H", body[:2])[0]
                        conn.sendall(bytes([0x90, 0x03]) + struct.pack("!H", pid) + bytes([0x01]))
                        conn.sendall(build_publish_packet("alive/haptics", self.haptic_to_inject, qos=1, packet_id=7))
                    elif ptype == 3:  # PUBLISH
                        qos = (flags >> 1) & 0x03
                        tlen = struct.unpack("!H", body[:2])[0]
                        topic = body[2 : 2 + tlen].decode("utf-8")
                        idx = 2 + tlen + (2 if qos > 0 else 0)
                        self.received_publishes.append((topic, body[idx:]))
                    elif ptype == 4:  # PUBACK
                        self.pubacks_received += 1
                    elif ptype == 12:  # PINGREQ -> PINGRESP
                        conn.sendall(bytes([0xD0, 0x00]))
                    elif ptype == 14:  # DISCONNECT
                        return
        finally:
            conn.close()


class TestAliveCliSimulator(unittest.TestCase):
    def test_cli_list_and_invalid_scenario(self):
        self.assertEqual(alive_sim.main(["--list"]), 0)
        self.assertEqual(alive_sim.main(["--scenario", "nonexistent_scenario"]), 2)

    def test_all_scripted_scenarios_pass_in_virtual_mode(self):
        for name in SCENARIOS:
            with self.subTest(scenario=name):
                res, _ = alive_sim.run_scenario(name, mode="virtual", seed=42, quiet=True)
                failed = [f"{c.name} ({c.detail})" for c in res.checks if not c.passed]
                self.assertTrue(res.passed, f"Scenario '{name}' failed: {failed}")

    def test_trace_export_csv_and_jsonl(self):
        with tempfile.TemporaryDirectory() as tmp:
            csv_path = Path(tmp) / "trace.csv"
            jsonl_path = Path(tmp) / "trace.jsonl"

            res_csv, _ = alive_sim.run_scenario(
                "fps_stall_5hz", mode="virtual", seed=42, trace_path=csv_path, quiet=True
            )
            self.assertTrue(res_csv.passed)
            self.assertTrue(csv_path.exists())
            with csv_path.open("r", encoding="utf-8") as fh:
                rows = list(csv.DictReader(fh))
            self.assertGreater(len(rows), 100)
            self.assertIn("z_composite", rows[0])
            self.assertIn("motion_latency_ms", rows[0])

            res_jsonl, _ = alive_sim.run_scenario(
                "usb_cdc_fallback", mode="virtual", seed=42, trace_path=jsonl_path, quiet=True
            )
            self.assertTrue(res_jsonl.passed)
            lines = jsonl_path.read_text(encoding="utf-8").strip().splitlines()
            self.assertGreater(len(lines), 100)
            first = json.loads(lines[0])
            self.assertIn("est_hr", first)
            self.assertIn("bau_pwm", first)

    def test_realtime_mode_mqtt_bidirectional_loopback(self):
        # Encode a real UE5 HapticCommand to inject from broker -> simulator -> real STM32 WCL RX
        ue5_haptic_pb = an.ue5_encode_haptic(an.HapticCommand(an.HapticEvent.JUMPSCARE_BURST, 255, 150))
        broker = _MockMqttBroker(haptic_to_inject=ue5_haptic_pb)
        broker.start()
        try:
            res, mqtt_stats = alive_sim.run_scenario(
                "fps_stall_5hz",
                mode="realtime",
                seed=42,
                duration_override_ms=600,  # 0.6 s real-time 1x smoke run
                mqtt_target=f"127.0.0.1:{broker.port}",
                json_mirror=True,
                quiet=True,
            )
        finally:
            broker.stop()

        self.assertGreaterEqual(mqtt_stats["pub_bio"], 15)
        self.assertEqual(mqtt_stats["pub_json"], mqtt_stats["pub_bio"])
        self.assertEqual(mqtt_stats["rx_haptics"], 1)
        self.assertGreaterEqual(broker.pubacks_received, 1)

        bio_msgs = [p for t, p in broker.received_publishes if t == "alive/biometrics"]
        json_msgs = [p for t, p in broker.received_publishes if t == "alive/biometrics/json"]
        self.assertGreaterEqual(len(bio_msgs), 15)
        self.assertGreaterEqual(len(json_msgs), 15)

        # Decode MQTT uplink protobuf using REAL UE5 AliveProto::DecodeBiometricFrame
        decoded = an.ue5_decode_biometric(bio_msgs[-1])
        self.assertIsNotNone(decoded)
        self.assertTrue(decoded.imu_valid)

        # Verify JSON mirror parses cleanly and contains all biometric keys (matching wcl_esp32_bridge.ino)
        parsed_json = json.loads(json_msgs[-1].decode("utf-8"))
        for key in ("seq", "roll", "pitch", "yaw", "imu_valid", "hr", "hr_valid", "gsr", "gsr_valid"):
            self.assertIn(key, parsed_json)


if __name__ == "__main__":
    unittest.main()
