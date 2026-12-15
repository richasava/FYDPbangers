"""
Minimal zero-dependency MQTT 3.1.1 client over Python stdlib sockets.

Supports the exact subset ALIVE needs for `--mode realtime` streaming to a local
Mosquitto broker / UE5 without requiring external pip packages:
  - CONNECT / CONNACK (anonymous, clean session)
  - PUBLISH QoS 0 (`alive/biometrics`, `alive/biometrics/json`)
  - SUBSCRIBE QoS 1 (`alive/haptics`) + SUBACK
  - Inbound PUBLISH handling (QoS 0 & QoS 1 with automatic PUBACK)
  - PINGREQ / PINGRESP keepalive + DISCONNECT
"""
from __future__ import annotations

import socket
import struct
import time
from typing import Callable, List, Optional, Tuple


def _encode_remaining_length(length: int) -> bytes:
    out = bytearray()
    while True:
        byte = length % 128
        length //= 128
        if length > 0:
            byte |= 0x80
        out.append(byte)
        if length == 0:
            break
    return bytes(out)


def _decode_remaining_length(buf: bytes, offset: int) -> Optional[Tuple[int, int]]:
    multiplier = 1
    value = 0
    idx = offset
    while idx < len(buf):
        b = buf[idx]
        idx += 1
        value += (b & 0x7F) * multiplier
        if (b & 0x80) == 0:
            return (value, idx)
        multiplier *= 128
        if multiplier > 128 * 128 * 128:
            raise ValueError("Malformed MQTT remaining length")
    return None  # Need more bytes


def _encode_utf8(s: str) -> bytes:
    raw = s.encode("utf-8")
    return struct.pack("!H", len(raw)) + raw


def build_connect_packet(client_id: str, keepalive_s: int = 30) -> bytes:
    var_header = _encode_utf8("MQTT") + bytes([0x04, 0x02]) + struct.pack("!H", keepalive_s)
    payload = _encode_utf8(client_id)
    body = var_header + payload
    return bytes([0x10]) + _encode_remaining_length(len(body)) + body


def build_publish_packet(topic: str, payload: bytes, qos: int = 0, packet_id: int = 1) -> bytes:
    flags = (qos & 0x03) << 1
    body = _encode_utf8(topic)
    if qos > 0:
        body += struct.pack("!H", packet_id & 0xFFFF)
    body += payload
    return bytes([0x30 | flags]) + _encode_remaining_length(len(body)) + body


def build_subscribe_packet(topic: str, qos: int = 1, packet_id: int = 1) -> bytes:
    body = struct.pack("!H", packet_id & 0xFFFF) + _encode_utf8(topic) + bytes([qos & 0x03])
    return bytes([0x82]) + _encode_remaining_length(len(body)) + body


def build_puback_packet(packet_id: int) -> bytes:
    return bytes([0x40, 0x02]) + struct.pack("!H", packet_id & 0xFFFF)


class MinimalMqttClient:
    """Non-blocking-friendly MQTT 3.1.1 client for ALIVE realtime simulation."""

    def __init__(self, client_id: str = "alive-ecu-sim", keepalive_s: int = 30) -> None:
        self.client_id = client_id
        self.keepalive_s = keepalive_s
        self._sock: Optional[socket.socket] = None
        self._rx_buf = bytearray()
        self._next_pkt_id = 1
        self._last_tx = 0.0
        self.on_message: Optional[Callable[[str, bytes], None]] = None
        self.connected = False

    def _alloc_pkt_id(self) -> int:
        pid = self._next_pkt_id
        self._next_pkt_id = (self._next_pkt_id % 65535) + 1
        return pid

    def connect(self, host: str, port: int = 1883, timeout_s: float = 3.0) -> None:
        sock = socket.create_connection((host, port), timeout=timeout_s)
        sock.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        sock.sendall(build_connect_packet(self.client_id, self.keepalive_s))

        # Wait for CONNACK (4 bytes: 0x20 0x02 <flags> <rc>)
        ack = bytearray()
        while len(ack) < 4:
            chunk = sock.recv(4 - len(ack))
            if not chunk:
                sock.close()
                raise ConnectionError("MQTT broker closed connection during CONNACK")
            ack.extend(chunk)
        if ack[0] != 0x20 or ack[1] != 0x02 or ack[3] != 0x00:
            sock.close()
            raise ConnectionError(f"MQTT CONNACK rejected: {ack.hex()}")

        sock.setblocking(False)
        self._sock = sock
        self._last_tx = time.monotonic()
        self.connected = True

    def subscribe(self, topic: str, qos: int = 1) -> None:
        if not self._sock:
            raise RuntimeError("MQTT client not connected")
        pkt = build_subscribe_packet(topic, qos=qos, packet_id=self._alloc_pkt_id())
        self._sock.sendall(pkt)
        self._last_tx = time.monotonic()

    def publish(self, topic: str, payload: bytes, qos: int = 0) -> None:
        if not self._sock:
            return
        pid = self._alloc_pkt_id() if qos > 0 else 0
        pkt = build_publish_packet(topic, payload, qos=qos, packet_id=pid)
        self._sock.sendall(pkt)
        self._last_tx = time.monotonic()

    def poll(self) -> List[Tuple[str, bytes]]:
        """Non-blocking read of incoming packets; returns any (topic, payload) messages."""
        if not self._sock:
            return []

        now = time.monotonic()
        if (now - self._last_tx) >= (self.keepalive_s * 0.6):
            self._sock.sendall(bytes([0xC0, 0x00]))  # PINGREQ
            self._last_tx = now

        try:
            while True:
                chunk = self._sock.recv(4096)
                if not chunk:
                    self.connected = False
                    break
                self._rx_buf.extend(chunk)
        except BlockingIOError:
            pass

        messages: List[Tuple[str, bytes]] = []
        while len(self._rx_buf) >= 2:
            pkt_type = self._rx_buf[0] >> 4
            flags = self._rx_buf[0] & 0x0F
            rem = _decode_remaining_length(self._rx_buf, 1)
            if rem is None:
                break
            rem_len, hdr_end = rem
            total_len = hdr_end + rem_len
            if len(self._rx_buf) < total_len:
                break

            body = bytes(self._rx_buf[hdr_end:total_len])
            del self._rx_buf[:total_len]

            if pkt_type == 3:  # PUBLISH
                qos = (flags >> 1) & 0x03
                if len(body) < 2:
                    continue
                tlen = struct.unpack("!H", body[:2])[0]
                idx = 2 + tlen
                if idx > len(body):
                    continue
                topic = body[2:idx].decode("utf-8", errors="replace")
                if qos > 0:
                    if idx + 2 > len(body):
                        continue
                    pkt_id = struct.unpack("!H", body[idx : idx + 2])[0]
                    idx += 2
                    if self._sock:
                        self._sock.sendall(build_puback_packet(pkt_id))
                payload = body[idx:]
                messages.append((topic, payload))
                if self.on_message:
                    self.on_message(topic, payload)

        return messages

    def disconnect(self) -> None:
        if self._sock:
            try:
                self._sock.sendall(bytes([0xE0, 0x00]))  # DISCONNECT
            except OSError:
                pass
            try:
                self._sock.close()
            except OSError:
                pass
            self._sock = None
        self.connected = False
