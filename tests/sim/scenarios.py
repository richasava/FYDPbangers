"""
Scripted simulation scenarios for ALIVE Phase 4 CLI Simulator.

Each scenario configures SyntheticPlant + ChannelConfig + per-ms timeline callback,
drives the REAL compiled BAU -> WCL -> AGE closed loop, and evaluates explicit
pass/fail metrics against F1-F8 and N1-N7.
"""
from __future__ import annotations

import math
import statistics
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable, Dict, List, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an
from e2e.loop_runner import AliveSystemHarness
from e2e.synthetic_sensors import SyntheticPlant
from e2e.wcl_channel import ChannelConfig


@dataclass
class SpecCheck:
    name: str
    passed: bool
    detail: str


@dataclass
class ScenarioResult:
    scenario: str
    duration_ms: int
    passed: bool
    checks: List[SpecCheck]
    metrics: Dict[str, float | int | str | bool] = field(default_factory=dict)


@dataclass
class ScenarioSpec:
    name: str
    description: str
    default_duration_ms: int
    build: Callable[[int, bool], Tuple[AliveSystemHarness, Callable[[AliveSystemHarness], None], Callable[[AliveSystemHarness], ScenarioResult]]]


def _eval_result(name: str, harness: AliveSystemHarness, checks: List[SpecCheck], metrics: dict) -> ScenarioResult:
    return ScenarioResult(
        scenario=name,
        duration_ms=harness.now_ms,
        passed=all(c.passed for c in checks),
        checks=checks,
        metrics=metrics,
    )


# ---------------------------------------------------------------------------
# 1. calm_baseline
# ---------------------------------------------------------------------------
def _build_calm_baseline(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed, mount_roll_deg=5.0, gyro_bias_dps=(0.6, -0.4, 14.0))
    plant.state.hr_bpm = 68.0
    plant.state.gsr_us = 4.0
    harness = AliveSystemHarness(plant=plant, channel_seed=seed + 1, record_trace=record_trace)

    def on_tick(h: AliveSystemHarness) -> None:
        t = h.now_ms / 1000.0
        h.plant.state.hr_bpm = 68.0 + 2.0 * math.sin(2 * math.pi * 0.1 * t)
        h.plant.state.gsr_us = 4.0 + 0.1 * math.sin(2 * math.pi * 0.08 * t)

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        cal = h.calibrator.info
        f = h.last_age_frame
        max_lat = max(h.motion_latencies_ms) if h.motion_latencies_ms else 9999
        hr_err = abs(f.hr_bpm - h.plant.state.hr_bpm) if (f and f.hr_valid) else 999.0
        checks = [
            SpecCheck("N6 calibration <= 60s", cal["calibrated"] and cal["elapsed_ms"] <= 60000, f"{cal['elapsed_ms']} ms"),
            SpecCheck("F1 HR accuracy +/-5 bpm", f is not None and f.hr_valid and hr_err <= 5.0, f"err={hr_err:.2f} bpm"),
            SpecCheck("F3 rest roll/pitch +/-5 deg", f is not None and abs(f.imu_roll) <= 5.0 and abs(f.imu_pitch) <= 5.0,
                      f"roll={f.imu_roll:.2f} pitch={f.imu_pitch:.2f}" if f else "no frame"),
            SpecCheck("F6 stays Calm at rest", h.fsm.tier == an.EngagementTier.CALM, f"tier={h.fsm.tier.name}"),
            SpecCheck("N1 motion latency <= 100 ms", max_lat <= 100, f"max={max_lat} ms"),
            SpecCheck("RingBuffer 0 drops", h.ring.dropped == 0, f"dropped={h.ring.dropped}"),
        ]
        metrics = {
            "calib_ms": cal["elapsed_ms"],
            "final_hr_bpm": round(f.hr_bpm, 2) if f else 0.0,
            "max_motion_lat_ms": max_lat,
            "frames_applied": h.age_frames_applied,
        }
        return _eval_result("calm_baseline", h, checks, metrics)

    return harness, on_tick, evaluate


# ---------------------------------------------------------------------------
# 2. stress_spike
# ---------------------------------------------------------------------------
def _build_stress_spike(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed, ppg_noise_std=0.02, gsr_noise_std=0.03)
    plant.state.hr_bpm = 68.0
    plant.state.gsr_us = 4.0
    harness = AliveSystemHarness(plant=plant, channel_seed=seed + 1, record_trace=record_trace)

    def on_tick(h: AliveSystemHarness) -> None:
        t = h.now_ms / 1000.0
        if t < 48.0:
            h.plant.state.hr_bpm = 68.0 + 2.5 * math.sin(2 * math.pi * 0.12 * t)
            h.plant.state.gsr_us = 4.0 + 0.15 * math.sin(2 * math.pi * 0.08 * t)
            h.plant.state.yaw_rate_dps = 0.0
        elif t < 83.0:
            frac = min(1.0, (t - 48.0) / 28.0)
            h.plant.state.hr_bpm = 68.0 + 76.0 * frac
            h.plant.state.gsr_us = 4.0 + 4.8 * frac
            h.plant.state.yaw_rate_dps = 42.0 * frac * math.sin(2 * math.pi * 0.65 * (t - 48.0))
        else:
            h.plant.state.hr_bpm = 68.0
            h.plant.state.gsr_us = 4.0
            h.plant.state.yaw_rate_dps = 0.0

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        visited = {tier for _, tier, _ in h.tier_transitions}
        min_dt = min(
            (h.tier_transitions[i][0] - h.tier_transitions[i - 1][0] for i in range(1, len(h.tier_transitions))),
            default=9999,
        )
        checks = [
            SpecCheck("N6 calibrated <= 60s", h.calibrator.info["calibrated"] and h.calibrator.info["elapsed_ms"] <= 60000,
                      f"{h.calibrator.info['elapsed_ms']} ms"),
            SpecCheck("F5/F6 reached Panic on stress spike", an.EngagementTier.PANIC in visited,
                      f"visited={[t.name for t in sorted(visited)]}"),
            SpecCheck("F6 recovered to Calm", h.fsm.tier == an.EngagementTier.CALM, f"final={h.fsm.tier.name}"),
            SpecCheck("F6 cooldown >= 2000 ms", min_dt >= 2000, f"min_dt={min_dt} ms"),
        ]
        metrics = {
            "transitions": len(h.tier_transitions),
            "min_transition_dt_ms": min_dt,
            "final_tier": h.fsm.tier.name,
        }
        return _eval_result("stress_spike", h, checks, metrics)

    return harness, on_tick, evaluate


# ---------------------------------------------------------------------------
# 3. jumpscare
# ---------------------------------------------------------------------------
def _build_jumpscare(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed, ppg_noise_std=0.02, gsr_noise_std=0.03)
    plant.state.hr_bpm = 70.0
    plant.state.gsr_us = 4.0
    cfg = ChannelConfig(uart_baud=115200, wifi_base_ms=7.0, wifi_service_ms=4.0, wifi_drop_prob=0.10, qos1_retry_ms=20.0)
    harness = AliveSystemHarness(plant=plant, channel_cfg=cfg, channel_seed=seed + 1, record_trace=record_trace)
    state = {"ambient_sent": False, "jump_sent": False, "saw_255": False}

    def on_tick(h: AliveSystemHarness) -> None:
        t = h.now_ms
        if t < 48000:
            sec = t / 1000.0
            h.plant.state.hr_bpm = 70.0 + 2.0 * math.sin(2 * math.pi * 0.1 * sec)
            h.plant.state.gsr_us = 4.0 + 0.1 * math.sin(2 * math.pi * 0.08 * sec)
        else:
            if not state["ambient_sent"] and t == 48200:
                state["ambient_sent"] = True
                h.submit_haptic(an.HapticEvent.AMBIENT_TENSION, 120, 600, priority=1)
                # Duplicate QoS-1 burst inside 100 ms dedup window
                h.submit_haptic(an.HapticEvent.AMBIENT_TENSION, 120, 600, priority=1)
            if not state["jump_sent"] and t == 48350:
                state["jump_sent"] = True
                h.submit_haptic(an.HapticEvent.JUMPSCARE_BURST, 255, 250, priority=4)
            # Sudden physiological & flinch spike after jumpscare
            h.plant.state.hr_bpm = 148.0
            h.plant.state.gsr_us = 9.0
            h.plant.state.yaw_rate_dps = 65.0 if t < 50000 else 0.0

        if h.last_bau_pwm == 255:
            state["saw_255"] = True

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        max_rtt = max(h.haptic_rtts_ms) if h.haptic_rtts_ms else 9999
        checks = [
            SpecCheck("F7 BAU actuated jumpscare (255 PWM)", state["saw_255"], f"rtts={h.haptic_rtts_ms}"),
            SpecCheck("N7 haptic RTT < 150 ms", len(h.haptic_rtts_ms) >= 2 and max_rtt < 150, f"max_rtt={max_rtt} ms"),
            SpecCheck("Haptic dedup suppressed duplicate", h.haptics.stats["deduped"] >= 1,
                      f"deduped={h.haptics.stats['deduped']}"),
            SpecCheck("High-priority jumpscare preempted ambient", h.haptics.stats["preempted"] >= 1,
                      f"preempted={h.haptics.stats['preempted']}"),
            SpecCheck("F6 escalated to Stressed/Panic", h.fsm.tier >= an.EngagementTier.STRESSED,
                      f"tier={h.fsm.tier.name}"),
        ]
        metrics = {
            "max_haptic_rtt_ms": max_rtt,
            "haptic_deduped": h.haptics.stats["deduped"],
            "haptic_preempted": h.haptics.stats["preempted"],
            "final_tier": h.fsm.tier.name,
        }
        return _eval_result("jumpscare", h, checks, metrics)

    return harness, on_tick, evaluate


# ---------------------------------------------------------------------------
# 4. sensor_dropout
# ---------------------------------------------------------------------------
def _build_sensor_dropout(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed, ppg_noise_std=0.02, gsr_noise_std=0.03)
    plant.state.hr_bpm = 74.0
    plant.state.gsr_us = 4.0
    harness = AliveSystemHarness(plant=plant, channel_seed=seed + 1, record_trace=record_trace)
    obs = {"saw_degraded": False, "saw_nan": False}

    def on_tick(h: AliveSystemHarness) -> None:
        t = h.now_ms
        if 48000 <= t < 53000:
            h.plant.state.ppg_flatline = True
            h.plant.state.gsr_leadoff = True
        else:
            h.plant.state.ppg_flatline = False
            h.plant.state.gsr_leadoff = False

        if h.last_z is not None:
            if t >= 51500 and t < 53000 and h.last_z.degraded:
                obs["saw_degraded"] = True
            if math.isnan(h.last_z.z_composite):
                obs["saw_nan"] = True

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        f = h.last_age_frame
        checks = [
            SpecCheck("Detected degraded mode on dropout", obs["saw_degraded"], f"degraded={obs['saw_degraded']}"),
            SpecCheck("No NaN in Zcomposite during dropout", not obs["saw_nan"], f"saw_nan={obs['saw_nan']}"),
            SpecCheck("Recovered HR & GSR validity", f is not None and f.hr_valid and f.gsr_valid,
                      f"hr_valid={f.hr_valid if f else False} gsr_valid={f.gsr_valid if f else False}"),
            SpecCheck("Recovered HR within +/-5 bpm (F1)", f is not None and abs(f.hr_bpm - 74.0) <= 5.0,
                      f"hr={f.hr_bpm:.2f}" if f else "none"),
        ]
        metrics = {
            "recovered_hr_bpm": round(f.hr_bpm, 2) if f else 0.0,
            "recovered_gsr": round(f.gsr_conductance, 3) if f else 0.0,
        }
        return _eval_result("sensor_dropout", h, checks, metrics)

    return harness, on_tick, evaluate


# ---------------------------------------------------------------------------
# 5. wifi_contention
# ---------------------------------------------------------------------------
def _build_wifi_contention(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed)
    plant.state.hr_bpm = 85.0
    cfg = ChannelConfig(
        uart_baud=115200,
        wifi_base_ms=10.0,
        wifi_service_ms=4.5,
        wifi_contention_ms=3.0,
        wifi_drop_prob=0.25,
        qos1_retry_ms=20.0,
    )
    harness = AliveSystemHarness(plant=plant, channel_cfg=cfg, channel_seed=seed + 1,
                                 imu_calib_samples=20, gsr_calib_samples=10, record_trace=record_trace)

    def on_tick(h: AliveSystemHarness) -> None:
        if h.now_ms in (1000, 3000, 5000, 7000):
            h.submit_haptic(an.HapticEvent.IMPACT_HIT, 220, 120, priority=3)

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        cs = h.channel.stats
        max_rtt = max(h.haptic_rtts_ms) if h.haptic_rtts_ms else 9999
        checks = [
            SpecCheck("Experienced QoS-0 Wi-Fi drops", cs.uplink_wifi_dropped > 50, f"dropped={cs.uplink_wifi_dropped}"),
            SpecCheck("Zero COBS/Protobuf desyncs", cs.uplink_cobs_errors == 0 and cs.uplink_pb_errors == 0,
                      f"cobs_err={cs.uplink_cobs_errors} pb_err={cs.uplink_pb_errors}"),
            SpecCheck("QoS-1 haptics all delivered", len(h.haptic_rtts_ms) == 4, f"delivered={len(h.haptic_rtts_ms)}/4"),
            SpecCheck("N7 haptic RTT < 150 ms under contention", max_rtt < 150, f"max_rtt={max_rtt} ms"),
        ]
        metrics = {
            "wifi_dropped_qos0": cs.uplink_wifi_dropped,
            "qos1_retries": cs.downlink_retries,
            "max_haptic_rtt_ms": max_rtt,
        }
        return _eval_result("wifi_contention", h, checks, metrics)

    return harness, on_tick, evaluate


# ---------------------------------------------------------------------------
# 6. usb_cdc_fallback
# ---------------------------------------------------------------------------
def _build_usb_cdc_fallback(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed)
    cfg = ChannelConfig(
        uart_baud=115200,
        wifi_base_ms=15.0,
        wifi_service_ms=8.0,
        wifi_contention_ms=10.0,
        wifi_drop_prob=0.25,
        usb_cdc_delay_ms=1.0,
    )
    harness = AliveSystemHarness(plant=plant, channel_cfg=cfg, channel_seed=seed + 1,
                                 imu_calib_samples=20, gsr_calib_samples=10, record_trace=record_trace)
    obs = {"drops_at_switch": 0}

    def on_tick(h: AliveSystemHarness) -> None:
        if h.now_ms == 3000:
            obs["drops_at_switch"] = h.channel.stats.uplink_wifi_dropped
            h.set_usb_cdc_fallback(True)

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        cs = h.channel.stats
        cdc_lats = [lat for ts, lat in h.motion_latency_records if ts >= 3000]
        max_cdc = max(cdc_lats) if cdc_lats else 9999
        med_cdc = statistics.median(cdc_lats) if cdc_lats else 9999.0
        checks = [
            SpecCheck("Wi-Fi dropped frames pre-switch", obs["drops_at_switch"] > 20, f"pre_drops={obs['drops_at_switch']}"),
            SpecCheck("Zero drops after USB CDC fallback", cs.uplink_wifi_dropped == obs["drops_at_switch"],
                      f"post_drops={cs.uplink_wifi_dropped - obs['drops_at_switch']}"),
            SpecCheck("USB CDC delivered all 100 Hz frames", cs.uplink_cdc_frames >= 295, f"cdc_frames={cs.uplink_cdc_frames}"),
            SpecCheck("USB CDC deterministic latency <= 25 ms", max_cdc <= 25, f"median={med_cdc:.1f} max={max_cdc} ms"),
        ]
        metrics = {
            "pre_switch_wifi_drops": obs["drops_at_switch"],
            "cdc_frames": cs.uplink_cdc_frames,
            "cdc_median_lat_ms": round(med_cdc, 1),
            "cdc_max_lat_ms": max_cdc,
        }
        return _eval_result("usb_cdc_fallback", h, checks, metrics)

    return harness, on_tick, evaluate


# ---------------------------------------------------------------------------
# 7. fps_stall_5hz
# ---------------------------------------------------------------------------
def _build_fps_stall_5hz(seed: int, record_trace: bool):
    plant = SyntheticPlant(seed=seed)
    cfg = ChannelConfig(uart_baud=115200, wifi_base_ms=5.0, wifi_service_ms=3.0)
    harness = AliveSystemHarness(plant=plant, channel_cfg=cfg, channel_seed=seed + 1,
                                 imu_calib_samples=10, gsr_calib_samples=10,
                                 game_frame_period_ms=16, record_trace=record_trace)
    obs = {"nominal_max_lat": 0}

    def on_tick(h: AliveSystemHarness) -> None:
        if h.now_ms == 2000:
            obs["nominal_max_lat"] = max(h.motion_latencies_ms) if h.motion_latencies_ms else 9999
            h.game_frame_period_ms = 200  # 5 FPS stall
        elif h.now_ms == 5000:
            h.game_frame_period_ms = 16   # Recover to 60 FPS

    def evaluate(h: AliveSystemHarness) -> ScenarioResult:
        checks = [
            SpecCheck("N1 nominal 60 FPS latency <= 100 ms", obs["nominal_max_lat"] <= 100,
                      f"max={obs['nominal_max_lat']} ms"),
            SpecCheck("256-slot RingBuffer 0 drops during 5 FPS stall", h.ring.dropped == 0,
                      f"dropped={h.ring.dropped}"),
            SpecCheck("RingBuffer absorbed 5 FPS burst (HWM >= 15)", h.ring.high_water_mark >= 15,
                      f"hwm={h.ring.high_water_mark}"),
            SpecCheck("Drained cleanly after stall recovery", h.ring.size <= 2, f"residual={h.ring.size}"),
        ]
        metrics = {
            "nominal_max_lat_ms": obs["nominal_max_lat"],
            "ring_hwm": h.ring.high_water_mark,
            "ring_dropped": h.ring.dropped,
        }
        return _eval_result("fps_stall_5hz", h, checks, metrics)

    return harness, on_tick, evaluate


SCENARIOS: Dict[str, ScenarioSpec] = {
    "calm_baseline": ScenarioSpec(
        "calm_baseline", "55s resting baseline calibration (N6, F1, F3, F6, N1)", 55000, _build_calm_baseline
    ),
    "stress_spike": ScenarioSpec(
        "stress_spike", "105s calibration -> stress ramp -> Panic -> Calm recovery (F5, F6, N6)", 105000, _build_stress_spike
    ),
    "jumpscare": ScenarioSpec(
        "jumpscare", "60s baseline + jumpscare haptic preemption, dedup, and arousal spike (F6, F7, N7)", 60000, _build_jumpscare
    ),
    "sensor_dropout": ScenarioSpec(
        "sensor_dropout", "62s baseline + 5s PPG/GSR dropout + graceful degradation & recovery", 62000, _build_sensor_dropout
    ),
    "wifi_contention": ScenarioSpec(
        "wifi_contention", "10s congested M/M/1 Wi-Fi (25% QoS-0 drops) + QoS-1 haptic retries", 10000, _build_wifi_contention
    ),
    "usb_cdc_fallback": ScenarioSpec(
        "usb_cdc_fallback", "6s congested Wi-Fi -> live switch to deterministic USB CDC fallback", 6000, _build_usb_cdc_fallback
    ),
    "fps_stall_5hz": ScenarioSpec(
        "fps_stall_5hz", "6s nominal 60 FPS -> 3s 5 FPS game-thread stall -> recovery (256-slot RingBuffer)", 6000, _build_fps_stall_5hz
    ),
}
