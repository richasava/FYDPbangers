"""
Virtual WCL channel simulator modeling:
  Uplink:   STM32 UART/CDC COBS+Nanopb -> ESP32 bridge -> M/M/1 Wi-Fi/MQTT (QoS 0) -> AGE
  Downlink: AGE AliveProto HapticCommand -> M/M/1 Wi-Fi/MQTT (QoS 1 w/ retry) -> ESP32 -> STM32 RX

All wire framing/decoding delegates to the REAL compiled C/C++ codec functions in
alive_native (cobs_decode_max, nanopb_decode/encode, cobs_encode).
"""
from __future__ import annotations

import heapq
import math
import random
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import List, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an


@dataclass
class ChannelConfig:
    uart_baud: int = 115200          # Matches wcl.c breadboard setting (921600 PCB target)
    wifi_base_ms: float = 4.0        # Base radio + broker processing latency
    wifi_service_ms: float = 3.0     # M/M/1 mean service time per packet
    wifi_contention_ms: float = 0.0  # Extra mean queuing/contention delay under congestion
    wifi_drop_prob: float = 0.0      # Wireless packet drop probability (QoS 0 drops; QoS 1 retries)
    qos1_retry_ms: float = 20.0      # MQTT QoS 1 retransmit delay on wireless drop
    usb_cdc_delay_ms: float = 1.0    # Deterministic USB CDC fallback latency (0% drop)
    uart_bit_error_prob: float = 0.0 # Optional UART byte corruption injection


@dataclass
class ChannelStats:
    uplink_uart_frames: int = 0
    uplink_cdc_frames: int = 0
    uplink_cobs_errors: int = 0
    uplink_pb_errors: int = 0
    uplink_wifi_dropped: int = 0
    uplink_delivered: int = 0
    downlink_submitted: int = 0
    downlink_retries: int = 0
    downlink_delivered: int = 0


class WclChannelSim:
    """Deterministic virtual-time WCL channel with M/M/1 Wi-Fi queue & USB CDC fallback."""

    def __init__(self, cfg: ChannelConfig | None = None, seed: int = 101) -> None:
        self.cfg = cfg or ChannelConfig()
        self.rng = random.Random(seed)
        self.stats = ChannelStats()

        # ESP32 UART COBS byte reassembler (mirrors wcl_esp32_bridge.ino pumpUart)
        self._rx_buf = bytearray()
        self._rx_max = an.cobs_encode_bufsize(an.BIOMETRIC_MAX_SIZE) + 4

        # M/M/1 FIFO server availability times (virtual ms)
        self._wifi_up_free_ms: float = 0.0
        self._wifi_dn_free_ms: float = 0.0

        # Priority queues of in-flight packets: (deliver_ms, tie_seq, payload_bytes)
        self._seq_counter: int = 0
        self._uplink_q: List[Tuple[int, int, bytes]] = []
        self._downlink_q: List[Tuple[int, int, bytes]] = []

    def _uart_wire_ms(self, n_bytes: int) -> float:
        # 10 bits/byte (8N1)
        return (n_bytes * 10.0 * 1000.0) / float(self.cfg.uart_baud)

    def _mm1_wifi_delay(self, arrival_ms: float, is_uplink: bool) -> float:
        mean_svc = max(0.1, self.cfg.wifi_service_ms + self.cfg.wifi_contention_ms)
        svc = self.rng.expovariate(1.0 / mean_svc)
        free_t = self._wifi_up_free_ms if is_uplink else self._wifi_dn_free_ms
        start_t = max(arrival_ms, free_t)
        finish_t = start_t + svc
        if is_uplink:
            self._wifi_up_free_ms = finish_t
        else:
            self._wifi_dn_free_ms = finish_t
        return (finish_t - arrival_ms) + self.cfg.wifi_base_ms

    def _decode_cobs_biometric_block(self, block: bytes) -> bytes | None:
        """Exact mirror of wcl_esp32_bridge.ino handleFrame()."""
        if len(block) == 1 and block[0] == 0x01:
            return b""  # Valid 0-byte proto3 message
        dlen, buf = an.cobs_decode_max(block, an.BIOMETRIC_MAX_SIZE)
        if dlen == 0:
            self.stats.uplink_cobs_errors += 1
            return None
        raw_pb = bytes(buf[:dlen])
        if an.nanopb_decode_biometric(raw_pb) is None:
            self.stats.uplink_pb_errors += 1
            return None
        return raw_pb

    def ingest_bau_tx(self, wire_bytes: bytes, now_ms: int, via_usb_cdc: bool = False) -> None:
        """Consume raw COBS+0x00 bytes emitted by real wcl.c at virtual time now_ms."""
        for b in wire_bytes:
            if not via_usb_cdc and self.cfg.uart_bit_error_prob > 0.0:
                if self.rng.random() < self.cfg.uart_bit_error_prob:
                    b ^= 0xFF

            if b == 0x00:
                if len(self._rx_buf) > 0:
                    block = bytes(self._rx_buf)
                    self._rx_buf.clear()
                    raw_pb = self._decode_cobs_biometric_block(block)
                    if raw_pb is None:
                        continue

                    if via_usb_cdc:
                        self.stats.uplink_cdc_frames += 1
                        deliver_ms = now_ms + int(math.ceil(self.cfg.usb_cdc_delay_ms))
                    else:
                        self.stats.uplink_uart_frames += 1
                        if self.cfg.wifi_drop_prob > 0.0 and self.rng.random() < self.cfg.wifi_drop_prob:
                            self.stats.uplink_wifi_dropped += 1
                            continue  # MQTT QoS 0: drop silently
                        uart_ms = self._uart_wire_ms(len(block) + 1)
                        wifi_ms = self._mm1_wifi_delay(now_ms + uart_ms, is_uplink=True)
                        deliver_ms = int(math.ceil(now_ms + uart_ms + wifi_ms))

                    self._seq_counter += 1
                    heapq.heappush(self._uplink_q, (deliver_ms, self._seq_counter, raw_pb))
            elif len(self._rx_buf) < self._rx_max:
                self._rx_buf.append(b)
            else:
                self._rx_buf.clear()

    def pop_age_biometrics(self, now_ms: int) -> List[bytes]:
        """Return all raw protobuf BiometricFrame payloads arriving at AGE by now_ms."""
        ready: List[bytes] = []
        while self._uplink_q and self._uplink_q[0][0] <= now_ms:
            _, _, payload = heapq.heappop(self._uplink_q)
            self.stats.uplink_delivered += 1
            ready.append(payload)
        return ready

    def send_age_haptic(self, raw_pb: bytes, now_ms: int, via_usb_cdc: bool = False) -> None:
        """Accept raw protobuf HapticCommand from UE5 AliveProto and queue to STM32 RX."""
        self.stats.downlink_submitted += 1

        # Exact ESP32 onMqtt(): decode via nanopb, re-encode via nanopb, COBS + 0x00
        cmd = an.nanopb_decode_haptic(raw_pb)
        if cmd is None:
            return
        re_pb = an.nanopb_encode_haptic(cmd)
        framed = an.cobs_encode(re_pb) + b"\x00"

        if via_usb_cdc:
            deliver_ms = now_ms + int(math.ceil(self.cfg.usb_cdc_delay_ms))
        else:
            # MQTT QoS 1: retry on wireless drop until acknowledged (cap at 5 retries)
            t = float(now_ms)
            for _ in range(5):
                if self.cfg.wifi_drop_prob > 0.0 and self.rng.random() < self.cfg.wifi_drop_prob:
                    self.stats.downlink_retries += 1
                    t += self.cfg.qos1_retry_ms
                else:
                    break
            wifi_ms = self._mm1_wifi_delay(t, is_uplink=False)
            uart_ms = self._uart_wire_ms(len(framed))
            deliver_ms = int(math.ceil(t + wifi_ms + uart_ms))

        self._seq_counter += 1
        heapq.heappush(self._downlink_q, (deliver_ms, self._seq_counter, framed))

    def pop_bau_rx(self, now_ms: int) -> List[bytes]:
        """Return all COBS-framed HapticCommand byte blocks arriving at STM32 by now_ms."""
        ready: List[bytes] = []
        while self._downlink_q and self._downlink_q[0][0] <= now_ms:
            _, _, framed = heapq.heappop(self._downlink_q)
            self.stats.downlink_delivered += 1
            ready.append(framed)
        return ready
