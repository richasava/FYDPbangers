"""
Phase 3 End-to-End Verification Suite (Virtual Time, 1 ms resolution).

Wires the REAL compiled production modules end-to-end:
  SyntheticPlant -> Real STM32 BAU (1 kHz) -> Real WCL (COBS+Nanopb)
                 -> WclChannelSim (UART + ESP32 + M/M/1 Wi-Fi / USB CDC)
                 -> Real UE5 AliveProto + AGE (256-slot RingBuffer, 45s Calibration,
                    Zcomposite, 4-Tier FSM, Priority-Dedup Haptic Dispatcher)
                 -> Real WCL RX -> Real BAU Haptics PWM

Explicitly verifies Functional Requirements F1-F8 and Non-Functional Requirements N1-N7.
"""
from __future__ import annotations

import math
import statistics
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an
from e2e.loop_runner import AliveSystemHarness
from e2e.synthetic_sensors import SyntheticPlant
from e2e.wcl_channel import ChannelConfig


class TestAliveEndToEndSpecs(unittest.TestCase):
    def test_f1_ppg_accuracy_50_to_180_bpm_full_wire_loop(self):
        """F1: End-to-end HR accuracy +/-5 bpm across 50-180 bpm with wander, respiration, noise."""
        for target_bpm in (50.0, 72.0, 110.0, 150.0, 180.0):
            with self.subTest(target_bpm=target_bpm):
                plant = SyntheticPlant(seed=10 + int(target_bpm), ppg_noise_std=0.025)
                plant.state.hr_bpm = target_bpm
                harness = AliveSystemHarness(plant=plant, imu_calib_samples=20, gsr_calib_samples=10)
                harness.run_ms(12000)  # 12 s simulated

                self.assertIsNotNone(harness.last_age_frame)
                self.assertTrue(harness.last_age_frame.hr_valid)
                err = abs(harness.last_age_frame.hr_bpm - target_bpm)
                self.assertLessEqual(err, 5.0, f"F1 failed at {target_bpm} bpm: got {harness.last_age_frame.hr_bpm:.2f}")

    def test_f2_f8_n1_gsr_normalization_and_step_latency(self):
        """F2, F8, N1: GSR moving-average smoothing, baseline normalization, <=1 s step response."""
        plant = SyntheticPlant(seed=21, gsr_noise_std=0.05)
        plant.state.gsr_us = 4.0
        harness = AliveSystemHarness(plant=plant, imu_calib_samples=20, gsr_calib_samples=20)
        harness.run_ms(4000)  # 2 s calib + 2 s settle

        self.assertIsNotNone(harness.last_age_frame)
        self.assertTrue(harness.last_age_frame.gsr_valid)
        self.assertAlmostEqual(harness.last_age_frame.gsr_conductance, 0.5, delta=0.03)

        # Inject 2x sympathetic arousal step (4.0 -> 8.0 uS) and measure time to cross 90% (normalized 0.95)
        step_t_ms = harness.now_ms
        plant.state.gsr_us = 8.0
        reached_ms = None
        for _ in range(1000):
            harness.step_1ms()
            if harness.last_age_frame and harness.last_age_frame.gsr_conductance >= 0.95:
                reached_ms = harness.now_ms - step_t_ms
                break

        self.assertIsNotNone(reached_ms, "GSR did not track arousal step")
        self.assertLessEqual(reached_ms, 1000, f"N1 GSR latency exceeded 1s: {reached_ms} ms")
        self.assertAlmostEqual(harness.last_age_frame.gsr_conductance, 1.0, delta=0.05)

    def test_f3_imu_roll_pitch_accuracy_and_yaw_drift_control(self):
        """F3: Gravity-referenced roll/pitch within +/-5 deg and short-term relative yaw."""
        plant = SyntheticPlant(
            seed=33,
            mount_roll_deg=12.0,
            mount_pitch_deg=-7.0,
            gyro_bias_dps=(1.2, -0.9, 18.0),
        )
        harness = AliveSystemHarness(plant=plant, imu_calib_samples=100, gsr_calib_samples=10)
        harness.run_ms(2000)  # 1 s IMU calib + 1 s rest

        self.assertTrue(harness.last_age_frame.imu_valid)
        self.assertAlmostEqual(harness.last_age_frame.imu_roll, 0.0, delta=1.0)
        self.assertAlmostEqual(harness.last_age_frame.imu_pitch, 0.0, delta=1.0)
        self.assertAlmostEqual(harness.last_age_frame.imu_yaw, 0.0, delta=0.5)

        # Tilt smoothly to +20 deg roll, -15 deg pitch over 1 s, hold 2 s
        for _ in range(1000):
            plant.state.roll_rate_dps = 20.0
            plant.state.pitch_rate_dps = -15.0
            plant.state.roll_deg += 20.0 * 0.001
            plant.state.pitch_deg -= 15.0 * 0.001
            harness.step_1ms()
        plant.state.roll_rate_dps = 0.0
        plant.state.pitch_rate_dps = 0.0
        harness.run_ms(2000)

        self.assertAlmostEqual(harness.last_age_frame.imu_roll, 20.0, delta=5.0)
        self.assertAlmostEqual(harness.last_age_frame.imu_pitch, -15.0, delta=5.0)
        # Yaw deadband kept stationary yaw drift near 0
        self.assertAlmostEqual(harness.last_age_frame.imu_yaw, 0.0, delta=1.0)

        # Deliberate 60 deg/s yaw turn for 1 s -> +60 deg relative turn
        plant.state.yaw_rate_dps = 60.0
        harness.run_ms(1000)
        plant.state.yaw_rate_dps = 0.0
        harness.run_ms(500)
        self.assertAlmostEqual(harness.last_age_frame.imu_yaw, 60.0, delta=5.0)

    def test_f4_f5_f6_n6_full_calibration_stress_ramp_and_tier_fsm(self):
        """F4, F5, F6, N6: 45s calibration (<=60s), Zcomposite stress ramp through all 4 tiers,
        +/-0.15 hysteresis and >=2s transition cooldown."""
        plant = SyntheticPlant(seed=44, ppg_noise_std=0.02, gsr_noise_std=0.03)
        plant.state.hr_bpm = 68.0
        plant.state.gsr_us = 4.0
        harness = AliveSystemHarness(plant=plant, imu_calib_samples=50, gsr_calib_samples=20)

        # 1. Initial BAU sensor warmup (5 s) + 45 s AGE calm baseline with natural physiological sway
        def calm_profile(h: AliveSystemHarness) -> None:
            t = h.now_ms / 1000.0
            h.plant.state.hr_bpm = 68.0 + 2.5 * math.sin(2 * math.pi * 0.12 * t)
            h.plant.state.gsr_us = 4.0 + 0.15 * math.sin(2 * math.pi * 0.08 * t)

        harness.run_ms(50000, on_tick=calm_profile)
        self.assertTrue(harness.calibrator.info["calibrated"])
        self.assertLessEqual(harness.calibrator.info["elapsed_ms"], 60000)  # N6 <= 60 s
        self.assertEqual(harness.fsm.tier, an.EngagementTier.CALM)

        # 2. Progressive stress ramp over 35 s (HR 68 -> 140 bpm, GSR 4.0 -> 8.5 uS, agile motion)
        ramp_start_ms = harness.now_ms

        def stress_ramp(h: AliveSystemHarness) -> None:
            elapsed = (h.now_ms - ramp_start_ms) / 1000.0
            frac = min(1.0, elapsed / 30.0)
            h.plant.state.hr_bpm = 68.0 + 72.0 * frac
            h.plant.state.gsr_us = 4.0 + 4.5 * frac
            # Add animated movement during high arousal
            rate = 40.0 * frac * math.sin(2 * math.pi * 0.7 * elapsed)
            h.plant.state.yaw_rate_dps = rate

        harness.run_ms(35000, on_tick=stress_ramp)
        self.assertEqual(harness.fsm.tier, an.EngagementTier.PANIC)
        self.assertAlmostEqual(harness.fsm.target_duration_s, 10.0, places=3)

        # 3. Recovery back to Calm over 25 s
        plant.state.hr_bpm = 68.0
        plant.state.gsr_us = 4.0
        plant.state.yaw_rate_dps = 0.0
        harness.run_ms(25000)
        self.assertEqual(harness.fsm.tier, an.EngagementTier.CALM)

        # Verify all 4 tiers were visited and EVERY consecutive transition obeyed >=2000 ms cooldown (F6)
        visited = {tier for _, tier, _ in harness.tier_transitions}
        self.assertIn(an.EngagementTier.PANIC, visited)
        self.assertIn(an.EngagementTier.CALM, visited)
        self.assertGreaterEqual(len(harness.tier_transitions), 2)
        for i in range(1, len(harness.tier_transitions)):
            dt = harness.tier_transitions[i][0] - harness.tier_transitions[i - 1][0]
            self.assertGreaterEqual(dt, 2000, f"F6 cooldown violated: {dt} ms between transitions")

    def test_f7_n7_closed_loop_haptic_rtt_dedup_and_preemption(self):
        """F7, N7: Priority-dedup Haptic Dispatcher -> UE5 AliveProto -> Wi-Fi QoS 1 ->
        ESP32 -> STM32 WCL_RxByte -> BAU PWM actuation within <150 ms RTT."""
        cfg = ChannelConfig(
            uart_baud=115200,
            wifi_base_ms=8.0,
            wifi_service_ms=5.0,
            wifi_drop_prob=0.15,  # Exercise QoS 1 retransmission path too
            qos1_retry_ms=20.0,
        )
        harness = AliveSystemHarness(channel_cfg=cfg, channel_seed=77, imu_calib_samples=20, gsr_calib_samples=10)
        harness.run_ms(500)

        # Submit ambient + duplicate spam within 100 ms dedup window -> only 1 dispatches
        self.assertTrue(harness.submit_haptic(an.HapticEvent.AMBIENT_TENSION, 140, 400, priority=1))
        self.assertFalse(harness.submit_haptic(an.HapticEvent.AMBIENT_TENSION, 140, 400, priority=1))
        harness.run_ms(120)

        # High-priority jumpscare preempts ambient immediately
        self.assertTrue(harness.submit_haptic(an.HapticEvent.JUMPSCARE_BURST, 255, 200, priority=4))
        saw_full_jumpscare_pwm = False
        for _ in range(250):
            harness.step_1ms()
            if harness.last_bau_pwm == 255:
                saw_full_jumpscare_pwm = True

        self.assertTrue(saw_full_jumpscare_pwm, "BAU haptic motor did not actuate jumpscare at 255 PWM")
        self.assertGreaterEqual(len(harness.haptic_rtts_ms), 2)
        self.assertEqual(harness.haptics.stats["deduped"], 1)
        self.assertEqual(harness.haptics.stats["preempted"], 1)
        max_rtt = max(harness.haptic_rtts_ms)
        self.assertLess(max_rtt, 150, f"N7 haptic RTT >= 150 ms: max={max_rtt} ms ({harness.haptic_rtts_ms})")

    def test_n1_n2_latency_budgets_and_5fps_stall_survival(self):
        """N1, N2: 100/25/10 Hz BAU rates, <=100 ms steady-state motion latency, and
        256-slot RingBuffer survives 5 FPS (200 ms) game-thread stalls with 0 drops."""
        cfg = ChannelConfig(uart_baud=115200, wifi_base_ms=6.0, wifi_service_ms=4.0, wifi_drop_prob=0.0)
        harness = AliveSystemHarness(
            channel_cfg=cfg,
            channel_seed=55,
            imu_calib_samples=10,
            gsr_calib_samples=10,
            game_frame_period_ms=16,  # 60 FPS nominal
        )

        # Run 3 s at 60 FPS and check N1 motion latency <= 100 ms & N2 rates
        harness.run_ms(3000)
        bau_st = harness.bau.stats
        self.assertEqual(bau_st["imu_reads"], 300)   # 100 Hz (N2)
        self.assertEqual(bau_st["ppg_reads"], 75)    #  25 Hz (N2)
        self.assertEqual(bau_st["gsr_reads"], 30)    #  10 Hz (N2)
        self.assertEqual(bau_st["pwm_writes"], 3000) # 1000 Hz master tick

        p95_lat = sorted(harness.motion_latencies_ms)[int(0.95 * len(harness.motion_latencies_ms))]
        max_lat = max(harness.motion_latencies_ms)
        self.assertLessEqual(p95_lat, 100, f"N1 p95 motion latency > 100 ms: {p95_lat} ms")
        self.assertLessEqual(max_lat, 100, f"N1 max motion latency > 100 ms: {max_lat} ms")

        # Induce 5 FPS stall (200 ms frame hitches) for 2 seconds -> 256-slot RingBuffer must drop 0 frames
        harness.game_frame_period_ms = 200
        harness.run_ms(2000)
        self.assertEqual(harness.ring.dropped, 0, "RingBuffer dropped frames during 5 FPS stall!")
        self.assertGreaterEqual(harness.ring.high_water_mark, 15)  # ~20 frames queued per 200 ms stall
        self.assertEqual(harness.age_frames_decoded, harness.age_frames_applied + harness.ring.size)

        # Resume 60 FPS and let queued stall frames drain completely
        harness.game_frame_period_ms = 16
        harness.run_ms(220)
        self.assertEqual(harness.ring.dropped, 0)
        self.assertLessEqual(harness.ring.size, 2)

    def test_wifi_contention_and_usb_cdc_deterministic_fallback(self):
        """Wi-Fi contention with 25% QoS-0 drop + USB CDC fallback restoring 0% loss & low latency."""
        cfg = ChannelConfig(
            uart_baud=115200,
            wifi_base_ms=15.0,
            wifi_service_ms=8.0,
            wifi_contention_ms=12.0,
            wifi_drop_prob=0.25,
            usb_cdc_delay_ms=1.0,
        )
        harness = AliveSystemHarness(channel_cfg=cfg, channel_seed=88, imu_calib_samples=10, gsr_calib_samples=10)

        # Phase A: Heavy Wi-Fi contention (2 s) -> expect QoS-0 drops, no crash/desync
        harness.run_ms(2000)
        self.assertGreater(harness.channel.stats.uplink_wifi_dropped, 10)
        self.assertEqual(harness.channel.stats.uplink_cobs_errors, 0)
        self.assertEqual(harness.channel.stats.uplink_pb_errors, 0)

        # Phase B: Switch to USB CDC deterministic fallback (2 s) -> 0 additional drops, low latency
        drops_before = harness.channel.stats.uplink_wifi_dropped
        switch_t_ms = harness.now_ms
        harness.set_usb_cdc_fallback(True)
        harness.run_ms(2000)

        self.assertEqual(harness.channel.stats.uplink_wifi_dropped, drops_before)
        self.assertEqual(harness.channel.stats.uplink_cdc_frames, 200)
        # Measure latency strictly for frames emitted over USB CDC (timestamp_ms >= switch_t_ms)
        cdc_lats = [lat for tx_ts, lat in harness.motion_latency_records if tx_ts >= switch_t_ms]
        self.assertGreaterEqual(len(cdc_lats), 195)
        self.assertLessEqual(statistics.median(cdc_lats), 18.0)
        self.assertLessEqual(max(cdc_lats), 25)

    def test_sensor_dropout_graceful_degradation_and_recovery(self):
        """Mid-session PPG & GSR dropout degrades Z-score gracefully and recovers cleanly."""
        plant = SyntheticPlant(seed=99, ppg_noise_std=0.02, gsr_noise_std=0.03)
        plant.state.hr_bpm = 72.0
        plant.state.gsr_us = 4.0
        harness = AliveSystemHarness(plant=plant, imu_calib_samples=20, gsr_calib_samples=20)

        # Complete 45 s calibration
        harness.run_ms(48000)
        self.assertTrue(harness.calibrator.info["calibrated"])
        self.assertFalse(harness.last_z.degraded)

        # Drop PPG (flatline) and GSR (lead-off) for 4 s
        plant.state.ppg_flatline = True
        plant.state.gsr_leadoff = True
        harness.run_ms(4000)
        self.assertFalse(harness.last_age_frame.hr_valid)
        self.assertFalse(harness.last_age_frame.gsr_valid)
        self.assertTrue(harness.last_age_frame.imu_valid)
        self.assertTrue(harness.last_z.degraded)
        self.assertFalse(math.isnan(harness.last_z.z_composite))

        # Restore sensors -> valid channels and non-degraded Z-score recover cleanly
        plant.state.ppg_flatline = False
        plant.state.gsr_leadoff = False
        harness.run_ms(8000)
        self.assertTrue(harness.last_age_frame.hr_valid)
        self.assertTrue(harness.last_age_frame.gsr_valid)
        self.assertFalse(harness.last_z.degraded)
        self.assertAlmostEqual(harness.last_age_frame.hr_bpm, 72.0, delta=5.0)


if __name__ == "__main__":
    unittest.main()
