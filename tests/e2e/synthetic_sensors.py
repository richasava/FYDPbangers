"""
Deterministic synthetic physiological & motion sensor plant for ALIVE E2E tests
and Phase 4 CLI simulator.

Generates raw hardware-level sensor readings at virtual time t_s:
  - MPU-6050 raw int16 accel (+/-2g, 16384 LSB/g) & gyro (+/-250 dps, 131 LSB/dps)
  - MAX30102 optical PPG (continuous phase-integrated 50-180 bpm + dicrotic
    harmonics + 0.1 Hz wander + 0.25 Hz respiration + optional 6 Hz motion + noise)
  - GSR skin conductance in microsiemens (baseline + arousal + noise + lead-off)
"""
from __future__ import annotations

import math
import random
from dataclasses import dataclass
from typing import Tuple

ACCEL_LSB_PER_G = 16384.0
GYRO_LSB_PER_DPS = 131.0


@dataclass
class PlantState:
    """Instantaneous physiological & motion ground truth."""
    hr_bpm: float = 70.0
    gsr_us: float = 4.0
    roll_deg: float = 0.0
    pitch_deg: float = 0.0
    roll_rate_dps: float = 0.0
    pitch_rate_dps: float = 0.0
    yaw_rate_dps: float = 0.0

    # Fault / disturbance controls
    imu_online: bool = True
    ppg_online: bool = True
    ppg_flatline: bool = False
    gsr_online: bool = True
    gsr_leadoff: bool = False
    motion_artifact_amp: float = 0.0  # 6 Hz optical PPG disturbance amplitude


class SyntheticPlant:
    """Deterministic seeded sensor plant stepping at arbitrary dt."""

    def __init__(
        self,
        seed: int = 42,
        mount_roll_deg: float = 0.0,
        mount_pitch_deg: float = 0.0,
        gyro_bias_dps: Tuple[float, float, float] = (0.5, -0.4, 15.0),
        ppg_dc_pedestal: float = 50.0,
        ppg_noise_std: float = 0.03,
        gsr_noise_std: float = 0.04,
        accel_noise_g: float = 0.004,
        gyro_noise_dps: float = 0.08,
    ) -> None:
        self.rng = random.Random(seed)
        self.mount_roll_deg = mount_roll_deg
        self.mount_pitch_deg = mount_pitch_deg
        self.gyro_bias_dps = gyro_bias_dps
        self.ppg_dc_pedestal = ppg_dc_pedestal
        self.ppg_noise_std = ppg_noise_std
        self.gsr_noise_std = gsr_noise_std
        self.accel_noise_g = accel_noise_g
        self.gyro_noise_dps = gyro_noise_dps

        self.state = PlantState()
        self.t_s: float = 0.0
        self.ppg_phase: float = 0.3
        self.true_yaw_deg: float = 0.0

    def step(self, dt_s: float) -> None:
        """Advance continuous ground-truth phase and orientation by dt_s."""
        self.t_s += dt_s
        self.ppg_phase += 2.0 * math.pi * (self.state.hr_bpm / 60.0) * dt_s
        self.true_yaw_deg += self.state.yaw_rate_dps * dt_s

    @staticmethod
    def _clamp_i16(val: float) -> int:
        return max(-32768, min(32767, int(round(val))))

    def sample_imu(self) -> Tuple[bool, int, int, int, int, int, int]:
        """Return (ok, ax, ay, az, gx, gy, gz) raw MPU-6050 16-bit registers."""
        if not self.state.imu_online:
            return (False, 0, 0, 0, 0, 0, 0)

        r = math.radians(self.state.roll_deg + self.mount_roll_deg)
        p = math.radians(self.state.pitch_deg + self.mount_pitch_deg)

        # Gravity vector components matching bau_imu_accel_to_tilt():
        #   roll  = atan2(ay, az)
        #   pitch = atan2(-ax, sqrt(ay^2 + az^2))
        ax_g = -math.sin(p) + self.rng.gauss(0.0, self.accel_noise_g)
        ay_g = math.cos(p) * math.sin(r) + self.rng.gauss(0.0, self.accel_noise_g)
        az_g = math.cos(p) * math.cos(r) + self.rng.gauss(0.0, self.accel_noise_g)

        bx, by, bz = self.gyro_bias_dps
        gx_dps = self.state.roll_rate_dps + bx + self.rng.gauss(0.0, self.gyro_noise_dps)
        gy_dps = self.state.pitch_rate_dps + by + self.rng.gauss(0.0, self.gyro_noise_dps)
        gz_dps = self.state.yaw_rate_dps + bz + self.rng.gauss(0.0, self.gyro_noise_dps)

        return (
            True,
            self._clamp_i16(ax_g * ACCEL_LSB_PER_G),
            self._clamp_i16(ay_g * ACCEL_LSB_PER_G),
            self._clamp_i16(az_g * ACCEL_LSB_PER_G),
            self._clamp_i16(gx_dps * GYRO_LSB_PER_DPS),
            self._clamp_i16(gy_dps * GYRO_LSB_PER_DPS),
            self._clamp_i16(gz_dps * GYRO_LSB_PER_DPS),
        )

    def sample_ppg(self) -> Tuple[bool, float]:
        """Return (ok, raw_optical_sample) for 25 Hz MAX30102 PPG."""
        if not self.state.ppg_online:
            return (False, 0.0)
        if self.state.ppg_flatline:
            return (True, self.ppg_dc_pedestal)

        ph = self.ppg_phase
        t = self.t_s
        cardiac = (
            1.00 * math.sin(ph)
            + 0.35 * math.sin(2.0 * ph + 0.6)
            + 0.15 * math.sin(3.0 * ph + 1.2)
        )
        wander = 2.0 * math.sin(2.0 * math.pi * 0.10 * t)
        resp = 0.35 * math.sin(2.0 * math.pi * 0.25 * t)
        motion = self.state.motion_artifact_amp * math.sin(2.0 * math.pi * 6.0 * t)
        noise = self.rng.gauss(0.0, self.ppg_noise_std)
        return (True, self.ppg_dc_pedestal + cardiac + wander + resp + motion + noise)

    def sample_gsr(self) -> Tuple[bool, float]:
        """Return (ok, conductance_us) for 10 Hz GSR ADC."""
        if not self.state.gsr_online:
            return (False, 0.0)
        if self.state.gsr_leadoff:
            return (True, 0.0)
        val = max(0.06, self.state.gsr_us + self.rng.gauss(0.0, self.gsr_noise_std))
        return (True, val)
