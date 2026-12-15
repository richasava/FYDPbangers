"""
Reusable closed-loop BAU -> WCL -> AGE -> Haptics -> BAU virtual-time runner.

Drives 100% REAL compiled C/C++ production modules via libalive_native.dll:
  - STM32 BAU: bau_scheduler, bau_imu, bau_ppg, bau_gsr, bau_haptics, wcl, cobs, nanopb
  - UE5 AGE:   AliveProto, RingBuffer(256), BiometricCalibrator, EngagementFsm, HapticDispatcher

Used by both Phase 3 E2E spec tests and Phase 4 CLI simulator.
"""
from __future__ import annotations

import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an
from e2e.synthetic_sensors import SyntheticPlant
from e2e.wcl_channel import ChannelConfig, WclChannelSim


@dataclass
class TracePoint:
    t_ms: int
    true_hr: float
    est_hr: float
    hr_valid: bool
    true_gsr: float
    est_gsr: float
    gsr_valid: bool
    true_roll: float
    est_roll: float
    est_pitch: float
    est_yaw: float
    imu_valid: bool
    z_hr: float
    z_gsr: float
    z_motion: float
    z_composite: float
    calibrated: bool
    degraded: bool
    tier: int
    bau_pwm: int
    rb_size: int
    motion_latency_ms: int


class AliveSystemHarness:
    """Full virtual-time closed-loop ALIVE system (1 ms resolution)."""

    def __init__(
        self,
        plant: SyntheticPlant | None = None,
        channel_cfg: ChannelConfig | None = None,
        channel_seed: int = 101,
        imu_calib_samples: int = 100,
        gsr_calib_samples: int = 20,
        game_frame_period_ms: int = 16,
        record_trace: bool = False,
    ) -> None:
        an.HalMock.reset()
        assert an.Wcl.init(), "WCL_Init failed under HAL mock"

        self.plant = plant or SyntheticPlant()
        self.channel = WclChannelSim(channel_cfg or ChannelConfig(), seed=channel_seed)
        self.bau = an.BauScheduler(wire_wcl=True)
        self.bau.calib_begin(imu_samples=imu_calib_samples, gsr_samples=gsr_calib_samples)

        self.ring = an.RingBuffer()
        self.calibrator = an.BiometricCalibrator()
        self.fsm = an.EngagementFsm()
        self.haptics = an.HapticDispatcher()

        self.now_ms: int = 0
        self.game_frame_period_ms: int = game_frame_period_ms
        self._next_game_tick_ms: int = 0
        self.usb_cdc_mode: bool = False

        # Telemetry & verification metrics
        self.last_age_frame: Optional[an.BiometricFrame] = None
        self.last_z: Optional[an.ZScoreOutput] = None
        self.last_bau_pwm: int = 0
        self.age_frames_decoded: int = 0
        self.age_frames_applied: int = 0
        self.motion_latencies_ms: List[int] = []
        self.motion_latency_records: List[Tuple[int, int]] = []  # (frame.timestamp_ms, latency_ms)
        self.tier_transitions: List[Tuple[int, an.EngagementTier, float]] = []
        self.haptic_rtts_ms: List[int] = []
        self._pending_haptic_dispatch_ms: List[int] = []
        self._prev_wcl_rx_ok: int = 0

        self.record_trace = record_trace
        self.trace: List[TracePoint] = []

    def set_usb_cdc_fallback(self, enabled: bool) -> None:
        self.usb_cdc_mode = enabled
        an.Wcl.set_transport(an.WclTransport.USB_CDC if enabled else an.WclTransport.UART)

    def submit_haptic(self, event_id: int, intensity: int, duration_ms: int, priority: int) -> bool:
        return self.haptics.submit(event_id, intensity, duration_ms, priority, self.now_ms)

    def step_1ms(self) -> None:
        """Advance the entire closed-loop ALIVE system by exactly 1 virtual millisecond."""
        t = self.now_ms

        # 1. Sample synthetic plant only on rates BAU actually reads (avoid extra RNG draws)
        if t % 10 == 0:
            imu_ok, ax, ay, az, gx, gy, gz = self.plant.sample_imu()
        else:
            imu_ok, ax, ay, az, gx, gy, gz = True, 0, 0, 16384, 0, 0, 0

        if t % 40 == 0:
            ppg_ok, ppg_raw = self.plant.sample_ppg()
        else:
            ppg_ok, ppg_raw = True, 0.0

        if t % 100 == 0:
            gsr_ok, gsr_us = self.plant.sample_gsr()
        else:
            gsr_ok, gsr_us = True, 2.0

        # 2. Deliver any inbound WCL haptic bytes arriving at STM32 UART RX
        for framed in self.channel.pop_bau_rx(t):
            an.Wcl.rx_bytes(framed)

        # 3. Step real 1 kHz STM32 BAU scheduler (reads sensors, runs DSP, emits WCL TX, ticks PWM)
        self.bau.set_sensors(
            ax=ax, ay=ay, az=az, gx=gx, gy=gy, gz=gz, imu_ok=imu_ok,
            ppg_raw=ppg_raw, ppg_ok=ppg_ok,
            gsr_us=gsr_us, gsr_ok=gsr_ok,
        )
        self.bau.tick_1ms()

        # Check BAU haptic actuation (works for both idle-start and preemption) for N7 RTT
        bau_pwm = self.bau.stats["last_pwm"]
        self.last_bau_pwm = bau_pwm
        rx_ok = an.Wcl.stats().rx_ok
        while rx_ok > self._prev_wcl_rx_ok:
            self._prev_wcl_rx_ok += 1
            if self._pending_haptic_dispatch_ms:
                disp_ms = self._pending_haptic_dispatch_ms.pop(0)
                self.haptics.record_ack(disp_ms, t)
                self.haptic_rtts_ms.append(t - disp_ms)

        # 4. Pull real COBS+Nanopb bytes emitted by wcl.c into the simulated channel
        if self.usb_cdc_mode:
            tx_bytes = an.HalMock.cdc_bytes()
            if tx_bytes:
                an.HalMock.cdc_clear()
                self.channel.ingest_bau_tx(tx_bytes, t, via_usb_cdc=True)
        else:
            tx_bytes = an.HalMock.tx_bytes()
            if tx_bytes:
                an.HalMock.tx_clear()
                self.channel.ingest_bau_tx(tx_bytes, t, via_usb_cdc=False)

        # 5. AGE network worker thread: decode arriving protobuf via REAL UE5 AliveProto -> push into 256-slot RingBuffer
        for raw_pb in self.channel.pop_age_biometrics(t):
            frame = an.ue5_decode_biometric(raw_pb)
            if frame is not None:
                self.age_frames_decoded += 1
                self.ring.try_push(frame)

        # 6. AGE Game Thread Tick (runs every game_frame_period_ms, e.g. 16 ms @ 60 FPS or 200 ms @ 5 FPS stall)
        if t >= self._next_game_tick_ms:
            self._next_game_tick_ms = t + max(1, self.game_frame_period_ms)

            # Drain all queued biometric frames in FIFO order (preserving full calibration/Z-score cadence)
            last_latency = 0
            while True:
                f = self.ring.try_pop()
                if f is None:
                    break
                self.age_frames_applied += 1
                self.last_age_frame = f
                last_latency = t - f.timestamp_ms
                self.motion_latencies_ms.append(last_latency)
                self.motion_latency_records.append((f.timestamp_ms, last_latency))

                z = self.calibrator.ingest(f, t)
                self.last_z = z
                if z.calibrated:
                    if self.fsm.update(z.z_composite, t):
                        self.tier_transitions.append((t, self.fsm.tier, z.z_composite))

            # Poll AGE Haptic Dispatcher and transmit via REAL UE5 AliveProto::EncodeHapticCommand
            rec = self.haptics.poll_dispatch(t)
            if rec is not None:
                cmd, _prio, disp_ms = rec
                wire_pb = an.ue5_encode_haptic(cmd)
                self._pending_haptic_dispatch_ms.append(disp_ms)
                self.channel.send_age_haptic(wire_pb, t, via_usb_cdc=self.usb_cdc_mode)

            if self.record_trace and self.last_age_frame is not None and self.last_z is not None:
                f = self.last_age_frame
                z = self.last_z
                self.trace.append(
                    TracePoint(
                        t_ms=t,
                        true_hr=self.plant.state.hr_bpm,
                        est_hr=f.hr_bpm,
                        hr_valid=f.hr_valid,
                        true_gsr=self.plant.state.gsr_us,
                        est_gsr=f.gsr_conductance,
                        gsr_valid=f.gsr_valid,
                        true_roll=self.plant.state.roll_deg,
                        est_roll=f.imu_roll,
                        est_pitch=f.imu_pitch,
                        est_yaw=f.imu_yaw,
                        imu_valid=f.imu_valid,
                        z_hr=z.z_hr,
                        z_gsr=z.z_gsr,
                        z_motion=z.z_motion,
                        z_composite=z.z_composite,
                        calibrated=z.calibrated,
                        degraded=z.degraded,
                        tier=int(self.fsm.tier),
                        bau_pwm=bau_pwm,
                        rb_size=self.ring.size,
                        motion_latency_ms=last_latency,
                    )
                )

        # 7. Advance synthetic plant & virtual clock by 1 ms
        self.plant.step(0.001)
        self.now_ms += 1

    def run_ms(
        self,
        duration_ms: int,
        on_tick: Optional[Callable[["AliveSystemHarness"], None]] = None,
    ) -> None:
        for _ in range(duration_ms):
            if on_tick is not None:
                on_tick(self)
            self.step_1ms()
