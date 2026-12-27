"""Unit tests for REAL portable BAU C modules: bau_imu, bau_ppg, bau_gsr, bau_haptics, bau_scheduler."""
import math
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an


def _g(val: float) -> int:
    return round(val * an.BauImu.ACCEL_LSB_PER_G)


def _dps(val: float) -> int:
    return round(val * an.BauImu.GYRO_LSB_PER_DPS)


class TestBauDsp(unittest.TestCase):
    def test_imu_tilt_calib_fusion_and_yaw_deadband(self):
        r, p = an.BauImu.accel_to_tilt(0, 0, _g(1.0))
        self.assertAlmostEqual(r, 0.0, delta=0.05)
        self.assertAlmostEqual(p, 0.0, delta=0.05)

        rad30 = math.radians(30.0)
        r, p = an.BauImu.accel_to_tilt(0, _g(math.sin(rad30)), _g(math.cos(rad30)))
        self.assertAlmostEqual(r, 30.0, delta=0.1)
        self.assertAlmostEqual(p, 0.0, delta=0.1)

        imu = an.BauImu()
        imu.calib_begin(100)
        rad10 = math.radians(10.0)
        rest_ay, rest_az = _g(math.sin(rad10)), _g(math.cos(rad10))
        bias_gz = _dps(18.0)

        for i in range(100):
            done = imu.calib_feed(0, rest_ay, rest_az, 0, 0, bias_gz)
            self.assertEqual(done, i == 99)

        st = imu.state
        self.assertTrue(st["calibrated"])
        self.assertAlmostEqual(st["roll_offset"], 10.0, delta=0.1)
        self.assertAlmostEqual(st["gz_bias"], 18.0, delta=0.1)

        # Residual 0.8 dps (< 1.5 dps deadband) produces zero yaw creep over 5 s
        for _ in range(500):
            imu.update(0, rest_ay, rest_az, 0, 0, _dps(18.8), 0.01)
        self.assertAlmostEqual(imu.state["roll"], 0.0, delta=0.1)
        self.assertAlmostEqual(imu.state["yaw"], 0.0, delta=1e-4)

        # Deliberate 45 deg/s yaw turn for 1 s -> +45 deg
        for _ in range(100):
            imu.update(0, rest_ay, rest_az, 0, 0, _dps(18.0 + 45.0), 0.01)
        self.assertAlmostEqual(imu.state["yaw"], 45.0, delta=0.5)

        # +25 deg tilt from rest (35 deg absolute) converges well within F3 (+/-5 deg)
        rad35 = math.radians(35.0)
        for _ in range(300):
            imu.update(0, _g(math.sin(rad35)), _g(math.cos(rad35)), 0, 0, bias_gz, 0.01)
        self.assertAlmostEqual(imu.state["roll"], 25.0, delta=1.0)

        # NaN dt safely ignored
        prev_roll = imu.state["roll"]
        imu.update(0, 0, _g(1.0), 0, 0, 0, float("nan"))
        self.assertAlmostEqual(imu.state["roll"], prev_roll, delta=1e-6)

    def _measure_ppg_gain_db(self, freq_hz: float) -> float:
        ppg = an.BauPpg()
        peak = 0.0
        for k in range(500):
            y = ppg.filter_sample(math.sin(2.0 * math.pi * freq_hz * (k / an.BauPpg.FS_HZ)))
            if k >= 250:
                peak = max(peak, abs(y))
        return 20.0 * math.log10(peak + 1e-12)

    def test_ppg_butterworth_frequency_response(self):
        self.assertLess(self._measure_ppg_gain_db(0.10), -25.0)       # baseline wander
        self.assertLess(self._measure_ppg_gain_db(0.25), -12.0)       # respiration
        self.assertAlmostEqual(self._measure_ppg_gain_db(1.20), 0.0, delta=0.5)  # passband
        self.assertLess(self._measure_ppg_gain_db(6.00), -10.0)       # motion artifact
        self.assertLess(self._measure_ppg_gain_db(10.0), -28.0)       # optical flicker

    def test_ppg_hr_accuracy_f1_sweep_50_to_180_bpm(self):
        for target_bpm in (50.0, 60.0, 75.0, 100.0, 120.0, 150.0, 180.0):
            with self.subTest(bpm=target_bpm):
                ppg = an.BauPpg()
                f = target_bpm / 60.0
                for k in range(300):  # 12 s @ 25 Hz
                    t = k / an.BauPpg.FS_HZ
                    sig = (
                        1.00 * math.sin(2 * math.pi * f * t + 0.3)
                        + 0.35 * math.sin(2 * math.pi * 2 * f * t + 0.9)
                        + 0.15 * math.sin(2 * math.pi * 3 * f * t + 1.5)
                        + 2.50 * math.sin(2 * math.pi * 0.10 * t)  # baseline wander
                        + 0.40 * math.sin(2 * math.pi * 0.25 * t)  # respiration
                        + 50.0                                     # optical DC pedestal
                    )
                    ppg.update(sig)
                st = ppg.state
                self.assertTrue(st["hr_valid"])
                self.assertAlmostEqual(st["hr_bpm"], target_bpm, delta=5.0)  # F1: +/-5 bpm

    def test_ppg_dropout_and_motion_spike_recovery(self):
        ppg = an.BauPpg()
        for k in range(200):
            ppg.update(math.sin(2 * math.pi * (80.0 / 60.0) * (k / an.BauPpg.FS_HZ)))
        self.assertTrue(ppg.state["hr_valid"])

        # 3 s flatline clears validity and resets peak_env
        for _ in range(75):
            ppg.update(0.0)
        self.assertFalse(ppg.state["hr_valid"])
        self.assertLess(ppg.state["peak_env"], an.BauPpg.MIN_AMPLITUDE)

        # 50x motion spike + dropout -> must still recover cleanly to 80 bpm
        ppg.update(50.0)
        for _ in range(75):
            ppg.update(0.0)
        for k in range(200):
            ppg.update(math.sin(2 * math.pi * (80.0 / 60.0) * (k / an.BauPpg.FS_HZ)))
        self.assertTrue(ppg.state["hr_valid"])
        self.assertAlmostEqual(ppg.state["hr_bpm"], 80.0, delta=3.0)

    def test_gsr_moving_average_normalization_and_faults(self):
        gsr = an.BauGsr()
        gsr.calib_begin(20)
        for _ in range(20):
            gsr.update(4.0)
        self.assertTrue(gsr.state["calibrated"] and gsr.state["valid"])
        self.assertAlmostEqual(gsr.state["normalized"], 0.5, places=4)
        self.assertFalse(gsr.set_baseline(float("nan")))
        for value, expected in ((8.0, 1.0), (12.0, 1.0), (2.0, 0.25)):
            for _ in range(8):
                gsr.update(value)
                self.assertTrue(0 <= gsr.state["normalized"] <= 1)
            self.assertAlmostEqual(gsr.state["normalized"], expected, places=4)
        gsr.calib_begin(2)
        gsr.update(5.0)
        gsr.update(5.0)
        self.assertAlmostEqual(gsr.state["normalized"], 0.5, places=4)

        # Lead-off (0 uS), rail fault (150 uS), and NaN invalidate channel
        for bad in (0.0, 150.0, float("nan")):
            self.assertFalse(gsr.update(bad))
            self.assertFalse(gsr.state["valid"])

    def test_haptics_lut_patterns_and_expiry(self):
        h = an.BauHaptics()
        self.assertEqual(h.tick_1ms(), 0)

        # Impact hit clamps intensity to 255 and decays linearly
        h.trigger(an.HapticEvent.IMPACT_HIT, 999, 100)
        self.assertEqual(h.state["intensity"], 255)
        pwms = [h.tick_1ms() for _ in range(100)]
        self.assertEqual(pwms[0], 255)
        self.assertTrue(100 < pwms[49] < 255)
        self.assertEqual(h.tick_1ms(), 0)
        self.assertFalse(h.state["active"])

        # Heartbeat lub-dub double pulse
        h.trigger(an.HapticEvent.HEARTBEAT_PULSE, 200, 100)
        hb = [h.tick_1ms() for _ in range(100)]
        self.assertEqual(hb[0], 200)
        self.assertEqual(hb[25], 0)
        self.assertEqual(hb[40], 140)

        # Near-miss triangle ramp
        h.trigger(an.HapticEvent.NEAR_MISS_RAMP, 200, 100)
        nm = [h.tick_1ms() for _ in range(100)]
        self.assertEqual(nm[0], 0)
        self.assertEqual(nm[50], 200)

        # Jumpscare strobe
        h.trigger(an.HapticEvent.JUMPSCARE_BURST, 200, 100)
        js = [h.tick_1ms() for _ in range(100)]
        self.assertEqual(js[0], 200)
        self.assertEqual(js[55], 50)

        # Ambient steady 50%
        h.trigger(an.HapticEvent.AMBIENT_TENSION, 180, 20)
        self.assertEqual(h.tick_1ms(), 90)

    def test_scheduler_1khz_multi_rate_timing(self):
        sched = an.BauScheduler(wire_wcl=False)
        for _ in range(1000):  # 1.000 s
            sched.tick_1ms()
        st = sched.stats
        self.assertEqual(st["pwm_writes"], 1000)  # 1000 Hz
        self.assertEqual(st["imu_reads"], 100)    #  100 Hz
        self.assertEqual(st["frames"], 100)       #  100 Hz
        self.assertEqual(st["ppg_reads"], 25)     #   25 Hz
        self.assertEqual(st["gsr_reads"], 10)     #   10 Hz


if __name__ == "__main__":
    unittest.main()
