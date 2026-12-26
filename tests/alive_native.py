"""
Python ctypes wrapper around tests/build/libalive_native.dll.

Every class/function here calls directly into the REAL compiled C/C++ source
files from firmware/Core/Src/ and src_game/Source/ALIVEGame/Private/.
"""
from __future__ import annotations

import ctypes
from ctypes import (
    POINTER,
    Structure,
    byref,
    c_double,
    c_float,
    c_int,
    c_int16,
    c_size_t,
    c_uint8,
    c_uint16,
    c_uint32,
    c_uint64,
    c_void_p,
)
from dataclasses import dataclass
from enum import IntEnum
from pathlib import Path
from typing import Optional, Tuple

_DLL_PATH = Path(__file__).resolve().parent / "build" / "libalive_native.dll"


class _FfiBiometricFrame(Structure):
    _fields_ = [
        ("seq", c_uint32),
        ("timestamp_ms", c_uint32),
        ("imu_roll", c_float),
        ("imu_pitch", c_float),
        ("imu_yaw", c_float),
        ("hr_bpm", c_float),
        ("gsr_conductance", c_float),
        ("imu_valid", c_uint8),
        ("hr_valid", c_uint8),
        ("gsr_valid", c_uint8),
    ]


class _FfiHapticCmd(Structure):
    _fields_ = [
        ("event_id", c_uint32),
        ("intensity", c_uint32),
        ("duration_ms", c_uint32),
    ]


class _FfiWclStats(Structure):
    _fields_ = [
        ("tx_ok", c_uint32),
        ("tx_fail", c_uint32),
        ("rx_ok", c_uint32),
        ("rx_cobs_err", c_uint32),
        ("rx_pb_err", c_uint32),
        ("rx_overflow", c_uint32),
        ("rx_uart_err", c_uint32),
        ("rx_restarts", c_uint32),
    ]


class _FfiZScore(Structure):
    _fields_ = [
        ("calibrated", c_int),
        ("degraded", c_int),
        ("z_hr", c_float),
        ("z_gsr", c_float),
        ("z_motion", c_float),
        ("z_composite", c_float),
        ("motion_activity", c_float),
    ]


class HalStatus(IntEnum):
    OK = 0
    ERROR = 1
    BUSY = 2
    TIMEOUT = 3


class WclTransport(IntEnum):
    UART = 0
    USB_CDC = 1


class HapticEvent(IntEnum):
    NONE = 0
    HEARTBEAT_PULSE = 1
    IMPACT_HIT = 2
    NEAR_MISS_RAMP = 3
    JUMPSCARE_BURST = 4
    AMBIENT_TENSION = 5


class EngagementTier(IntEnum):
    CALM = 0
    ENGAGED = 1
    STRESSED = 2
    PANIC = 3


@dataclass
class BiometricFrame:
    seq: int = 0
    timestamp_ms: int = 0
    imu_roll: float = 0.0
    imu_pitch: float = 0.0
    imu_yaw: float = 0.0
    hr_bpm: float = 0.0
    gsr_conductance: float = 0.0
    imu_valid: bool = False
    hr_valid: bool = False
    gsr_valid: bool = False

    def _to_c(self) -> _FfiBiometricFrame:
        return _FfiBiometricFrame(
            seq=self.seq & 0xFFFFFFFF,
            timestamp_ms=self.timestamp_ms & 0xFFFFFFFF,
            imu_roll=self.imu_roll,
            imu_pitch=self.imu_pitch,
            imu_yaw=self.imu_yaw,
            hr_bpm=self.hr_bpm,
            gsr_conductance=self.gsr_conductance,
            imu_valid=1 if self.imu_valid else 0,
            hr_valid=1 if self.hr_valid else 0,
            gsr_valid=1 if self.gsr_valid else 0,
        )

    @classmethod
    def _from_c(cls, c: _FfiBiometricFrame) -> "BiometricFrame":
        return cls(
            seq=int(c.seq),
            timestamp_ms=int(c.timestamp_ms),
            imu_roll=float(c.imu_roll),
            imu_pitch=float(c.imu_pitch),
            imu_yaw=float(c.imu_yaw),
            hr_bpm=float(c.hr_bpm),
            gsr_conductance=float(c.gsr_conductance),
            imu_valid=bool(c.imu_valid),
            hr_valid=bool(c.hr_valid),
            gsr_valid=bool(c.gsr_valid),
        )


@dataclass
class HapticCommand:
    event_id: int = 0
    intensity: int = 0
    duration_ms: int = 0


@dataclass
class WclStats:
    tx_ok: int
    tx_fail: int
    rx_ok: int
    rx_cobs_err: int
    rx_pb_err: int
    rx_overflow: int
    rx_uart_err: int
    rx_restarts: int


@dataclass
class ZScoreOutput:
    calibrated: bool
    degraded: bool
    z_hr: float
    z_gsr: float
    z_motion: float
    z_composite: float
    motion_activity: float


def _load_lib() -> ctypes.CDLL:
    if not _DLL_PATH.exists():
        raise FileNotFoundError(
            f"Native library not found at {_DLL_PATH}. Run 'mingw32-make -C tests build/libalive_native.dll' first."
        )
    lib = ctypes.CDLL(str(_DLL_PATH))

    # COBS
    lib.ffi_cobs_encode.argtypes = [POINTER(c_uint8), c_size_t, POINTER(c_uint8)]
    lib.ffi_cobs_encode.restype = c_size_t
    lib.ffi_cobs_decode.argtypes = [POINTER(c_uint8), c_size_t, POINTER(c_uint8)]
    lib.ffi_cobs_decode.restype = c_size_t
    lib.ffi_cobs_decode_max.argtypes = [POINTER(c_uint8), c_size_t, POINTER(c_uint8), c_size_t]
    lib.ffi_cobs_decode_max.restype = c_size_t
    lib.ffi_cobs_encode_bufsize.argtypes = [c_size_t]
    lib.ffi_cobs_encode_bufsize.restype = c_size_t

    # Protobuf (Nanopb + UE5 AliveProto)
    lib.ffi_pb_biometric_max_size.restype = c_size_t
    lib.ffi_pb_haptic_max_size.restype = c_size_t
    lib.ffi_nanopb_encode_biometric.argtypes = [POINTER(_FfiBiometricFrame), POINTER(c_uint8), c_size_t, POINTER(c_size_t)]
    lib.ffi_nanopb_encode_biometric.restype = c_int
    lib.ffi_nanopb_decode_biometric.argtypes = [POINTER(c_uint8), c_size_t, POINTER(_FfiBiometricFrame)]
    lib.ffi_nanopb_decode_biometric.restype = c_int
    lib.ffi_nanopb_encode_haptic.argtypes = [POINTER(_FfiHapticCmd), POINTER(c_uint8), c_size_t, POINTER(c_size_t)]
    lib.ffi_nanopb_encode_haptic.restype = c_int
    lib.ffi_nanopb_decode_haptic.argtypes = [POINTER(c_uint8), c_size_t, POINTER(_FfiHapticCmd)]
    lib.ffi_nanopb_decode_haptic.restype = c_int
    lib.ffi_ue5_decode_biometric.argtypes = [POINTER(c_uint8), c_size_t, POINTER(_FfiBiometricFrame)]
    lib.ffi_ue5_decode_biometric.restype = c_int
    lib.ffi_ue5_encode_haptic.argtypes = [c_uint32, c_uint32, c_uint32, POINTER(c_uint8), c_size_t, POINTER(c_size_t)]
    lib.ffi_ue5_encode_haptic.restype = c_int

    # HAL mock & WCL
    lib.ffi_hal_reset.argtypes = []
    lib.ffi_hal_set_tick.argtypes = [c_uint32]
    lib.ffi_hal_advance_tick.argtypes = [c_uint32]
    lib.ffi_hal_set_uart_init_status.argtypes = [c_int]
    lib.ffi_hal_set_uart_tx_status.argtypes = [c_int]
    lib.ffi_hal_uart_inited.restype = c_int
    lib.ffi_hal_uart_baud.restype = c_uint32
    lib.ffi_hal_gpio_pins.restype = c_uint32
    lib.ffi_hal_gpio_alt.restype = c_uint32
    lib.ffi_hal_tx_calls.restype = c_uint32
    lib.ffi_hal_tx_len.restype = c_size_t
    lib.ffi_hal_tx_copy.argtypes = [POINTER(c_uint8), c_size_t]
    lib.ffi_hal_tx_copy.restype = c_size_t
    lib.ffi_hal_tx_clear.argtypes = []
    lib.ffi_cdc_set_ok.argtypes = [c_int]
    lib.ffi_cdc_calls.restype = c_uint32
    lib.ffi_cdc_len.restype = c_size_t
    lib.ffi_cdc_copy.argtypes = [POINTER(c_uint8), c_size_t]
    lib.ffi_cdc_copy.restype = c_size_t
    lib.ffi_cdc_clear.argtypes = []
    lib.ffi_wcl_init.restype = c_int
    lib.ffi_wcl_set_transport.argtypes = [c_int]
    lib.ffi_wcl_get_transport.restype = c_int
    lib.ffi_wcl_send_biometric.argtypes = [c_float, c_float, c_float, c_int, c_float, c_int, c_float, c_int]
    lib.ffi_wcl_send_biometric.restype = c_int
    lib.ffi_wcl_rx_bytes.argtypes = [POINTER(c_uint8), c_size_t]
    lib.ffi_wcl_poll_haptic.argtypes = [POINTER(_FfiHapticCmd)]
    lib.ffi_wcl_poll_haptic.restype = c_int
    lib.ffi_wcl_get_stats.argtypes = [POINTER(_FfiWclStats)]

    # BAU IMU / PPG / GSR / Haptics / Scheduler
    lib.ffi_imu_new.restype = c_void_p
    lib.ffi_imu_free.argtypes = [c_void_p]
    lib.ffi_imu_accel_to_tilt.argtypes = [c_int16, c_int16, c_int16, POINTER(c_float), POINTER(c_float)]
    lib.ffi_imu_calib_begin.argtypes = [c_void_p, c_uint16]
    lib.ffi_imu_calib_feed.argtypes = [c_void_p, c_int16, c_int16, c_int16, c_int16, c_int16, c_int16]
    lib.ffi_imu_calib_feed.restype = c_int
    lib.ffi_imu_update.argtypes = [c_void_p, c_int16, c_int16, c_int16, c_int16, c_int16, c_int16, c_float]
    lib.ffi_imu_invalidate.argtypes = [c_void_p]
    lib.ffi_imu_state.argtypes = [c_void_p, POINTER(c_float), POINTER(c_float), POINTER(c_float),
                                  POINTER(c_float), POINTER(c_float), POINTER(c_float),
                                  POINTER(c_int), POINTER(c_int)]

    lib.ffi_ppg_new.restype = c_void_p
    lib.ffi_ppg_free.argtypes = [c_void_p]
    lib.ffi_ppg_filter_sample.argtypes = [c_void_p, c_float]
    lib.ffi_ppg_filter_sample.restype = c_float
    lib.ffi_ppg_update.argtypes = [c_void_p, c_float]
    lib.ffi_ppg_update.restype = c_int
    lib.ffi_ppg_invalidate.argtypes = [c_void_p]
    lib.ffi_ppg_state.argtypes = [c_void_p, POINTER(c_float), POINTER(c_int), POINTER(c_float)]

    lib.ffi_gsr_new.restype = c_void_p
    lib.ffi_gsr_free.argtypes = [c_void_p]
    lib.ffi_gsr_calib_begin.argtypes = [c_void_p, c_uint16]
    lib.ffi_gsr_set_baseline.argtypes = [c_void_p, c_float]
    lib.ffi_gsr_set_baseline.restype = c_int
    lib.ffi_gsr_update.argtypes = [c_void_p, c_float]
    lib.ffi_gsr_update.restype = c_int
    lib.ffi_gsr_state.argtypes = [c_void_p, POINTER(c_float), POINTER(c_float), POINTER(c_float),
                                  POINTER(c_int), POINTER(c_int)]

    lib.ffi_haptics_new.restype = c_void_p
    lib.ffi_haptics_free.argtypes = [c_void_p]
    lib.ffi_haptics_trigger.argtypes = [c_void_p, c_uint32, c_uint32, c_uint32]
    lib.ffi_haptics_tick_1ms.argtypes = [c_void_p]
    lib.ffi_haptics_tick_1ms.restype = c_uint8
    lib.ffi_haptics_state.argtypes = [c_void_p, POINTER(c_int), POINTER(c_uint8), POINTER(c_uint8)]

    lib.ffi_sched_new.argtypes = [c_int]
    lib.ffi_sched_new.restype = c_void_p
    lib.ffi_sched_free.argtypes = [c_void_p]
    lib.ffi_sched_set_sensors.argtypes = [c_void_p, c_int16, c_int16, c_int16, c_int16, c_int16, c_int16,
                                          c_int, c_float, c_int, c_float, c_int]
    lib.ffi_sched_calib_begin.argtypes = [c_void_p, c_uint16, c_uint16]
    lib.ffi_sched_tick_1ms.argtypes = [c_void_p]
    lib.ffi_sched_stats.argtypes = [c_void_p, POINTER(c_uint32), POINTER(c_uint32), POINTER(c_uint32),
                                    POINTER(c_uint32), POINTER(c_uint32), POINTER(c_uint8),
                                    POINTER(_FfiBiometricFrame)]

    # AGE Core
    lib.ffi_rb_new.restype = c_void_p
    lib.ffi_rb_free.argtypes = [c_void_p]
    lib.ffi_rb_reset.argtypes = [c_void_p]
    lib.ffi_rb_capacity.restype = c_size_t
    lib.ffi_rb_size.argtypes = [c_void_p]
    lib.ffi_rb_size.restype = c_size_t
    lib.ffi_rb_dropped.argtypes = [c_void_p]
    lib.ffi_rb_dropped.restype = c_uint64
    lib.ffi_rb_hwm.argtypes = [c_void_p]
    lib.ffi_rb_hwm.restype = c_size_t
    lib.ffi_rb_push.argtypes = [c_void_p, POINTER(_FfiBiometricFrame)]
    lib.ffi_rb_push.restype = c_int
    lib.ffi_rb_pop.argtypes = [c_void_p, POINTER(_FfiBiometricFrame)]
    lib.ffi_rb_pop.restype = c_int
    lib.ffi_rb_drain_latest.argtypes = [c_void_p, POINTER(_FfiBiometricFrame)]
    lib.ffi_rb_drain_latest.restype = c_size_t
    lib.ffi_rb_stress_spsc.argtypes = [c_uint32]
    lib.ffi_rb_stress_spsc.restype = c_int

    lib.ffi_cal_new.restype = c_void_p
    lib.ffi_cal_free.argtypes = [c_void_p]
    lib.ffi_cal_reset.argtypes = [c_void_p]
    lib.ffi_cal_ingest.argtypes = [c_void_p, POINTER(_FfiBiometricFrame), c_uint32, POINTER(_FfiZScore)]
    lib.ffi_cal_info.argtypes = [c_void_p, POINTER(c_int), POINTER(c_uint32),
                                 POINTER(c_double), POINTER(c_double), POINTER(c_int),
                                 POINTER(c_double), POINTER(c_double), POINTER(c_int)]

    lib.ffi_fsm_new.restype = c_void_p
    lib.ffi_fsm_free.argtypes = [c_void_p]
    lib.ffi_fsm_reset.argtypes = [c_void_p, c_uint8]
    lib.ffi_fsm_update.argtypes = [c_void_p, c_float, c_uint32]
    lib.ffi_fsm_update.restype = c_int
    lib.ffi_fsm_tier.argtypes = [c_void_p]
    lib.ffi_fsm_tier.restype = c_uint8
    lib.ffi_fsm_target_duration.argtypes = [c_void_p]
    lib.ffi_fsm_target_duration.restype = c_float
    lib.ffi_fsm_transitions.argtypes = [c_void_p]
    lib.ffi_fsm_transitions.restype = c_uint32

    lib.ffi_hdisp_new.argtypes = [c_uint32, c_size_t]
    lib.ffi_hdisp_new.restype = c_void_p
    lib.ffi_hdisp_free.argtypes = [c_void_p]
    lib.ffi_hdisp_submit.argtypes = [c_void_p, c_uint32, c_uint32, c_uint32, c_uint8, c_uint32]
    lib.ffi_hdisp_submit.restype = c_int
    lib.ffi_hdisp_poll.argtypes = [c_void_p, c_uint32, POINTER(_FfiHapticCmd), POINTER(c_uint8), POINTER(c_uint32)]
    lib.ffi_hdisp_poll.restype = c_int
    lib.ffi_hdisp_record_ack.argtypes = [c_void_p, c_uint32, c_uint32]
    lib.ffi_hdisp_stats.argtypes = [c_void_p, POINTER(c_size_t), POINTER(c_uint32), POINTER(c_uint32),
                                    POINTER(c_uint32), POINTER(c_uint32), POINTER(c_uint32)]
    return lib


LIB = _load_lib()


def _to_u8_arr(data: bytes):
    return (c_uint8 * len(data)).from_buffer_copy(data)


# ---------------- COBS ----------------
def cobs_encode_bufsize(srclen: int) -> int:
    return int(LIB.ffi_cobs_encode_bufsize(srclen))


def cobs_encode(data: bytes) -> bytes:
    cap = cobs_encode_bufsize(len(data)) + 1
    out = (c_uint8 * cap)()
    src = _to_u8_arr(data) if data else (c_uint8 * 1)()
    n = LIB.ffi_cobs_encode(src, len(data), out)
    return bytes(out[:n])


def cobs_decode(data: bytes) -> bytes:
    out = (c_uint8 * max(len(data), 1))()
    src = _to_u8_arr(data) if data else (c_uint8 * 1)()
    n = LIB.ffi_cobs_decode(src, len(data), out)
    return bytes(out[:n])


def cobs_decode_max(data: bytes, dstcap: int, guard_fill: int = 0xAA) -> Tuple[int, bytearray]:
    """Returns (decoded_len, full_buffer_with_canary_tail) so overflow can be asserted."""
    total = dstcap + 16
    buf = (c_uint8 * total)(*([guard_fill] * total))
    src = _to_u8_arr(data) if data else (c_uint8 * 1)()
    n = int(LIB.ffi_cobs_decode_max(src, len(data), buf, dstcap))
    return n, bytearray(buf)


# ---------------- Protobuf (Nanopb + UE5 AliveProto) ----------------
BIOMETRIC_MAX_SIZE = int(LIB.ffi_pb_biometric_max_size())
HAPTIC_MAX_SIZE = int(LIB.ffi_pb_haptic_max_size())


def nanopb_encode_biometric(frame: BiometricFrame) -> bytes:
    c_in = frame._to_c()
    buf = (c_uint8 * BIOMETRIC_MAX_SIZE)()
    out_len = c_size_t(0)
    ok = LIB.ffi_nanopb_encode_biometric(byref(c_in), buf, BIOMETRIC_MAX_SIZE, byref(out_len))
    if not ok:
        raise RuntimeError("nanopb encode BiometricFrame failed")
    return bytes(buf[: out_len.value])


def nanopb_decode_biometric(raw: bytes) -> Optional[BiometricFrame]:
    out = _FfiBiometricFrame()
    src = _to_u8_arr(raw) if raw else (c_uint8 * 1)()
    ok = LIB.ffi_nanopb_decode_biometric(src, len(raw), byref(out))
    return BiometricFrame._from_c(out) if ok else None


def nanopb_encode_haptic(cmd: HapticCommand) -> bytes:
    c_in = _FfiHapticCmd(cmd.event_id, cmd.intensity, cmd.duration_ms)
    buf = (c_uint8 * HAPTIC_MAX_SIZE)()
    out_len = c_size_t(0)
    ok = LIB.ffi_nanopb_encode_haptic(byref(c_in), buf, HAPTIC_MAX_SIZE, byref(out_len))
    if not ok:
        raise RuntimeError("nanopb encode HapticCommand failed")
    return bytes(buf[: out_len.value])


def nanopb_decode_haptic(raw: bytes) -> Optional[HapticCommand]:
    out = _FfiHapticCmd()
    src = _to_u8_arr(raw) if raw else (c_uint8 * 1)()
    ok = LIB.ffi_nanopb_decode_haptic(src, len(raw), byref(out))
    return HapticCommand(out.event_id, out.intensity, out.duration_ms) if ok else None


def ue5_decode_biometric(raw: bytes) -> Optional[BiometricFrame]:
    out = _FfiBiometricFrame()
    src = _to_u8_arr(raw) if raw else (c_uint8 * 1)()
    ok = LIB.ffi_ue5_decode_biometric(src, len(raw), byref(out))
    return BiometricFrame._from_c(out) if ok else None


def ue5_encode_haptic(cmd: HapticCommand) -> bytes:
    buf = (c_uint8 * 64)()
    out_len = c_size_t(0)
    ok = LIB.ffi_ue5_encode_haptic(cmd.event_id, cmd.intensity, cmd.duration_ms, buf, 64, byref(out_len))
    if not ok:
        raise RuntimeError("AliveProto::EncodeHapticCommand failed")
    return bytes(buf[: out_len.value])


# ---------------- HAL Mock + WCL ----------------
class HalMock:
    @staticmethod
    def reset() -> None:
        LIB.ffi_hal_reset()

    @staticmethod
    def set_tick(ms: int) -> None:
        LIB.ffi_hal_set_tick(ms)

    @staticmethod
    def advance_tick(delta_ms: int) -> None:
        LIB.ffi_hal_advance_tick(delta_ms)

    @staticmethod
    def set_uart_init_status(status: HalStatus) -> None:
        LIB.ffi_hal_set_uart_init_status(int(status))

    @staticmethod
    def set_uart_tx_status(status: HalStatus) -> None:
        LIB.ffi_hal_set_uart_tx_status(int(status))

    @staticmethod
    def uart_inited() -> bool:
        return bool(LIB.ffi_hal_uart_inited())

    @staticmethod
    def uart_baud() -> int:
        return int(LIB.ffi_hal_uart_baud())

    @staticmethod
    def gpio_pins() -> int:
        return int(LIB.ffi_hal_gpio_pins())

    @staticmethod
    def gpio_alt() -> int:
        return int(LIB.ffi_hal_gpio_alt())

    @staticmethod
    def tx_calls() -> int:
        return int(LIB.ffi_hal_tx_calls())

    @staticmethod
    def tx_bytes() -> bytes:
        n = int(LIB.ffi_hal_tx_len())
        if n == 0:
            return b""
        buf = (c_uint8 * n)()
        copied = int(LIB.ffi_hal_tx_copy(buf, n))
        return bytes(buf[:copied])

    @staticmethod
    def tx_clear() -> None:
        LIB.ffi_hal_tx_clear()

    @staticmethod
    def cdc_calls() -> int:
        return int(LIB.ffi_cdc_calls())

    @staticmethod
    def cdc_bytes() -> bytes:
        n = int(LIB.ffi_cdc_len())
        if n == 0:
            return b""
        buf = (c_uint8 * n)()
        copied = int(LIB.ffi_cdc_copy(buf, n))
        return bytes(buf[:copied])

    @staticmethod
    def cdc_clear() -> None:
        LIB.ffi_cdc_clear()


class Wcl:
    @staticmethod
    def init() -> bool:
        return bool(LIB.ffi_wcl_init())

    @staticmethod
    def set_transport(mode: WclTransport) -> None:
        LIB.ffi_wcl_set_transport(int(mode))

    @staticmethod
    def get_transport() -> WclTransport:
        return WclTransport(int(LIB.ffi_wcl_get_transport()))

    @staticmethod
    def send_biometric(
        roll: float, pitch: float, yaw: float, imu_valid: bool,
        hr_bpm: float, hr_valid: bool,
        gsr: float, gsr_valid: bool,
    ) -> bool:
        return bool(
            LIB.ffi_wcl_send_biometric(
                roll, pitch, yaw, int(imu_valid),
                hr_bpm, int(hr_valid),
                gsr, int(gsr_valid),
            )
        )

    @staticmethod
    def rx_bytes(data: bytes) -> None:
        if not data:
            return
        LIB.ffi_wcl_rx_bytes(_to_u8_arr(data), len(data))

    @staticmethod
    def poll_haptic() -> Optional[HapticCommand]:
        out = _FfiHapticCmd()
        if LIB.ffi_wcl_poll_haptic(byref(out)):
            return HapticCommand(out.event_id, out.intensity, out.duration_ms)
        return None

    @staticmethod
    def stats() -> WclStats:
        s = _FfiWclStats()
        LIB.ffi_wcl_get_stats(byref(s))
        return WclStats(
            s.tx_ok, s.tx_fail, s.rx_ok, s.rx_cobs_err, s.rx_pb_err,
            s.rx_overflow, s.rx_uart_err, s.rx_restarts,
        )


# ---------------- BAU DSP & Scheduler ----------------
class BauImu:
    ACCEL_LSB_PER_G = 16384.0
    GYRO_LSB_PER_DPS = 131.0

    def __init__(self) -> None:
        self._ptr = LIB.ffi_imu_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_imu_free(self._ptr)
            self._ptr = None

    @staticmethod
    def accel_to_tilt(ax: int, ay: int, az: int) -> Tuple[float, float]:
        r, p = c_float(), c_float()
        LIB.ffi_imu_accel_to_tilt(ax, ay, az, byref(r), byref(p))
        return float(r.value), float(p.value)

    def calib_begin(self, samples: int) -> None:
        LIB.ffi_imu_calib_begin(self._ptr, samples)

    def calib_feed(self, ax: int, ay: int, az: int, gx: int, gy: int, gz: int) -> bool:
        return bool(LIB.ffi_imu_calib_feed(self._ptr, ax, ay, az, gx, gy, gz))

    def update(self, ax: int, ay: int, az: int, gx: int, gy: int, gz: int, dt_s: float) -> None:
        LIB.ffi_imu_update(self._ptr, ax, ay, az, gx, gy, gz, dt_s)

    def invalidate(self) -> None:
        LIB.ffi_imu_invalidate(self._ptr)

    @property
    def state(self) -> dict:
        r, p, y, ro, po, gzb = c_float(), c_float(), c_float(), c_float(), c_float(), c_float()
        cal, val = c_int(), c_int()
        LIB.ffi_imu_state(self._ptr, byref(r), byref(p), byref(y), byref(ro), byref(po), byref(gzb), byref(cal), byref(val))
        return {
            "roll": r.value, "pitch": p.value, "yaw": y.value,
            "roll_offset": ro.value, "pitch_offset": po.value, "gz_bias": gzb.value,
            "calibrated": bool(cal.value), "valid": bool(val.value),
        }


class BauPpg:
    FS_HZ = 25.0
    MIN_AMPLITUDE = 1.0e-3

    def __init__(self) -> None:
        self._ptr = LIB.ffi_ppg_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_ppg_free(self._ptr)
            self._ptr = None

    def filter_sample(self, x: float) -> float:
        return float(LIB.ffi_ppg_filter_sample(self._ptr, x))

    def update(self, x: float) -> bool:
        return bool(LIB.ffi_ppg_update(self._ptr, x))

    def invalidate(self) -> None:
        LIB.ffi_ppg_invalidate(self._ptr)

    @property
    def state(self) -> dict:
        hr, env = c_float(), c_float()
        val = c_int()
        LIB.ffi_ppg_state(self._ptr, byref(hr), byref(val), byref(env))
        return {"hr_bpm": hr.value, "hr_valid": bool(val.value), "peak_env": env.value}


class BauGsr:
    def __init__(self) -> None:
        self._ptr = LIB.ffi_gsr_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_gsr_free(self._ptr)
            self._ptr = None

    def calib_begin(self, samples: int) -> None:
        LIB.ffi_gsr_calib_begin(self._ptr, samples)

    def set_baseline(self, baseline_us: float) -> bool:
        return bool(LIB.ffi_gsr_set_baseline(self._ptr, baseline_us))

    def update(self, conductance_us: float) -> bool:
        return bool(LIB.ffi_gsr_update(self._ptr, conductance_us))

    @property
    def state(self) -> dict:
        b, f, n = c_float(), c_float(), c_float()
        cal, val = c_int(), c_int()
        LIB.ffi_gsr_state(self._ptr, byref(b), byref(f), byref(n), byref(cal), byref(val))
        return {
            "baseline_us": b.value, "filtered_us": f.value, "normalized": n.value,
            "calibrated": bool(cal.value), "valid": bool(val.value),
        }


class BauHaptics:
    def __init__(self) -> None:
        self._ptr = LIB.ffi_haptics_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_haptics_free(self._ptr)
            self._ptr = None

    def trigger(self, event_id: int, intensity: int, duration_ms: int) -> None:
        LIB.ffi_haptics_trigger(self._ptr, int(event_id), int(intensity), int(duration_ms))

    def tick_1ms(self) -> int:
        return int(LIB.ffi_haptics_tick_1ms(self._ptr))

    @property
    def state(self) -> dict:
        act = c_int()
        inten, pwm = c_uint8(), c_uint8()
        LIB.ffi_haptics_state(self._ptr, byref(act), byref(inten), byref(pwm))
        return {"active": bool(act.value), "intensity": int(inten.value), "pwm": int(pwm.value)}


class BauScheduler:
    def __init__(self, wire_wcl: bool = False) -> None:
        self._ptr = LIB.ffi_sched_new(1 if wire_wcl else 0)

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_sched_free(self._ptr)
            self._ptr = None

    def set_sensors(
        self,
        ax: int = 0, ay: int = 0, az: int = 16384,
        gx: int = 0, gy: int = 0, gz: int = 0, imu_ok: bool = True,
        ppg_raw: float = 0.0, ppg_ok: bool = True,
        gsr_us: float = 2.0, gsr_ok: bool = True,
    ) -> None:
        LIB.ffi_sched_set_sensors(
            self._ptr, ax, ay, az, gx, gy, gz, int(imu_ok),
            ppg_raw, int(ppg_ok), gsr_us, int(gsr_ok),
        )

    def calib_begin(self, imu_samples: int = 0, gsr_samples: int = 0) -> None:
        LIB.ffi_sched_calib_begin(self._ptr, imu_samples, gsr_samples)

    def tick_1ms(self) -> None:
        LIB.ffi_sched_tick_1ms(self._ptr)

    @property
    def stats(self) -> dict:
        ir, pr, gr, pw, fr = c_uint32(), c_uint32(), c_uint32(), c_uint32(), c_uint32()
        lp = c_uint8()
        lf = _FfiBiometricFrame()
        LIB.ffi_sched_stats(self._ptr, byref(ir), byref(pr), byref(gr), byref(pw), byref(fr), byref(lp), byref(lf))
        return {
            "imu_reads": ir.value, "ppg_reads": pr.value, "gsr_reads": gr.value,
            "pwm_writes": pw.value, "frames": fr.value, "last_pwm": lp.value,
            "last_frame": BiometricFrame._from_c(lf),
        }


# ---------------- AGE Core ----------------
class RingBuffer:
    def __init__(self) -> None:
        self._ptr = LIB.ffi_rb_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_rb_free(self._ptr)
            self._ptr = None

    def reset(self) -> None:
        LIB.ffi_rb_reset(self._ptr)

    @property
    def capacity(self) -> int:
        return int(LIB.ffi_rb_capacity())

    @property
    def size(self) -> int:
        return int(LIB.ffi_rb_size(self._ptr))

    @property
    def dropped(self) -> int:
        return int(LIB.ffi_rb_dropped(self._ptr))

    @property
    def high_water_mark(self) -> int:
        return int(LIB.ffi_rb_hwm(self._ptr))

    def try_push(self, frame: BiometricFrame) -> bool:
        c_in = frame._to_c()
        return bool(LIB.ffi_rb_push(self._ptr, byref(c_in)))

    def try_pop(self) -> Optional[BiometricFrame]:
        out = _FfiBiometricFrame()
        return BiometricFrame._from_c(out) if LIB.ffi_rb_pop(self._ptr, byref(out)) else None

    def drain_latest(self) -> Tuple[int, Optional[BiometricFrame]]:
        out = _FfiBiometricFrame()
        n = int(LIB.ffi_rb_drain_latest(self._ptr, byref(out)))
        return (n, BiometricFrame._from_c(out) if n > 0 else None)

    @staticmethod
    def stress_multithreaded_spsc(total_items: int = 50000) -> bool:
        return bool(LIB.ffi_rb_stress_spsc(total_items))


class BiometricCalibrator:
    def __init__(self) -> None:
        self._ptr = LIB.ffi_cal_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_cal_free(self._ptr)
            self._ptr = None

    def reset(self) -> None:
        LIB.ffi_cal_reset(self._ptr)

    def ingest(self, sample: BiometricFrame, now_ms: int) -> ZScoreOutput:
        c_in = sample._to_c()
        out = _FfiZScore()
        LIB.ffi_cal_ingest(self._ptr, byref(c_in), now_ms, byref(out))
        return ZScoreOutput(
            calibrated=bool(out.calibrated),
            degraded=bool(out.degraded),
            z_hr=float(out.z_hr),
            z_gsr=float(out.z_gsr),
            z_motion=float(out.z_motion),
            z_composite=float(out.z_composite),
            motion_activity=float(out.motion_activity),
        )

    @property
    def info(self) -> dict:
        cal, hv, gv = c_int(), c_int(), c_int()
        el = c_uint32()
        hm, hs, gm, gs = c_double(), c_double(), c_double(), c_double()
        LIB.ffi_cal_info(self._ptr, byref(cal), byref(el), byref(hm), byref(hs), byref(hv), byref(gm), byref(gs), byref(gv))
        return {
            "calibrated": bool(cal.value), "elapsed_ms": el.value,
            "hr_mean": hm.value, "hr_std": hs.value, "hr_valid": bool(hv.value),
            "gsr_mean": gm.value, "gsr_std": gs.value, "gsr_valid": bool(gv.value),
        }


class EngagementFsm:
    def __init__(self) -> None:
        self._ptr = LIB.ffi_fsm_new()

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_fsm_free(self._ptr)
            self._ptr = None

    def reset(self, tier: EngagementTier = EngagementTier.CALM) -> None:
        LIB.ffi_fsm_reset(self._ptr, int(tier))

    def update(self, z_composite: float, now_ms: int) -> bool:
        return bool(LIB.ffi_fsm_update(self._ptr, z_composite, now_ms))

    @property
    def tier(self) -> EngagementTier:
        return EngagementTier(int(LIB.ffi_fsm_tier(self._ptr)))

    @property
    def target_duration_s(self) -> float:
        return float(LIB.ffi_fsm_target_duration(self._ptr))

    @property
    def transitions(self) -> int:
        return int(LIB.ffi_fsm_transitions(self._ptr))


class HapticDispatcher:
    def __init__(self, dedup_window_ms: int = 100, max_pending: int = 16) -> None:
        self._ptr = LIB.ffi_hdisp_new(dedup_window_ms, max_pending)

    def __del__(self) -> None:
        if getattr(self, "_ptr", None):
            LIB.ffi_hdisp_free(self._ptr)
            self._ptr = None

    def submit(self, event_id: int, intensity: int, duration_ms: int, priority: int, now_ms: int) -> bool:
        return bool(LIB.ffi_hdisp_submit(self._ptr, event_id, intensity, duration_ms, priority, now_ms))

    def poll_dispatch(self, now_ms: int) -> Optional[Tuple[HapticCommand, int, int]]:
        cmd = _FfiHapticCmd()
        prio = c_uint8()
        disp_ms = c_uint32()
        if LIB.ffi_hdisp_poll(self._ptr, now_ms, byref(cmd), byref(prio), byref(disp_ms)):
            return (HapticCommand(cmd.event_id, cmd.intensity, cmd.duration_ms), int(prio.value), int(disp_ms.value))
        return None

    def record_ack(self, dispatched_ms: int, ack_ms: int) -> None:
        LIB.ffi_hdisp_record_ack(self._ptr, dispatched_ms, ack_ms)

    @property
    def stats(self) -> dict:
        pend = c_size_t()
        disp, dedup, pre, lrtt, mrtt = c_uint32(), c_uint32(), c_uint32(), c_uint32(), c_uint32()
        LIB.ffi_hdisp_stats(self._ptr, byref(pend), byref(disp), byref(dedup), byref(pre), byref(lrtt), byref(mrtt))
        return {
            "pending": pend.value, "dispatched": disp.value,
            "deduped": dedup.value, "preempted": pre.value,
            "last_rtt_ms": lrtt.value, "max_rtt_ms": mrtt.value,
        }
