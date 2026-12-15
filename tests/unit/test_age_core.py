"""Unit tests for REAL portable AGE C++17 core modules via libalive_native.dll."""
import sys
import unittest
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an


class TestAgeCore(unittest.TestCase):
    def test_ring_buffer_capacity_5fps_stall_and_spsc_threads(self):
        rb = an.RingBuffer()
        self.assertEqual(rb.capacity, 256)
        self.assertEqual(rb.size, 0)

        # Fill all 256 slots
        for i in range(256):
            self.assertTrue(rb.try_push(an.BiometricFrame(seq=i)))
        self.assertEqual(rb.size, 256)
        self.assertEqual(rb.high_water_mark, 256)

        # 257th push drops cleanly without overwriting stored items
        self.assertFalse(rb.try_push(an.BiometricFrame(seq=999)))
        self.assertEqual(rb.dropped, 1)

        # FIFO preserved
        for i in range(256):
            item = rb.try_pop()
            self.assertIsNotNone(item)
            self.assertEqual(item.seq, i)
        self.assertIsNone(rb.try_pop())

        # 5 FPS game-thread stall (200 ms = 20 frames @ 100 Hz) -> 0 drops
        rb.reset()
        for i in range(20):
            self.assertTrue(rb.try_push(an.BiometricFrame(seq=100 + i)))
        self.assertEqual(rb.dropped, 0)
        count, latest = rb.drain_latest()
        self.assertEqual(count, 20)
        self.assertEqual(latest.seq, 119)
        self.assertEqual(rb.size, 0)

        # Real native 2-thread SPSC concurrency stress test (50,000 items)
        self.assertTrue(an.RingBuffer.stress_multithreaded_spsc(50000))

    def test_calibration_45s_zcomposite_and_dropout_renormalization(self):
        cal = an.BiometricCalibrator()

        # 45 s baseline @ 10 Hz: HR alternating 68/72 (mean 70, std ~2), GSR 0.95/1.05 (mean 1.0, std ~0.05)
        for ms in range(0, 45000, 100):
            even = (ms // 100) % 2 == 0
            s = an.BiometricFrame(
                hr_bpm=68.0 if even else 72.0,
                gsr_conductance=0.95 if even else 1.05,
                imu_valid=True,
                hr_valid=True,
                gsr_valid=True,
            )
            out = cal.ingest(s, ms)
            self.assertFalse(out.calibrated)

        # At t = 45000 ms (<= 60 s N6), baseline finalizes cleanly without stimulus pollution
        post = an.BiometricFrame(
            hr_bpm=76.0,          # +3 sigma
            gsr_conductance=1.10, # +2 sigma
            imu_valid=True,
            hr_valid=True,
            gsr_valid=True,
        )
        out = cal.ingest(post, 45000)
        self.assertTrue(out.calibrated)
        self.assertFalse(out.degraded)
        self.assertLessEqual(cal.info["elapsed_ms"], 60000)
        self.assertAlmostEqual(cal.info["hr_mean"], 70.0, delta=1e-6)
        self.assertAlmostEqual(out.z_hr, 3.0, delta=0.01)
        self.assertAlmostEqual(out.z_gsr, 2.0, delta=0.01)
        self.assertAlmostEqual(out.z_motion, 0.0, delta=0.01)
        # Zcomposite = 0.5*3.0 + 0.3*2.0 + 0.2*0.0 = 2.10
        self.assertAlmostEqual(out.z_composite, 2.10, delta=0.01)

        # Single-channel dropout (GSR invalid) re-normalizes over HR (0.5) & Motion (0.2)
        post.gsr_valid = False
        out = cal.ingest(post, 45100)
        self.assertTrue(out.degraded)
        self.assertAlmostEqual(out.z_composite, 1.5 / 0.7, delta=0.02)

    def test_calibration_n6_60s_ceiling(self):
        cal = an.BiometricCalibrator()
        for ms in range(0, 60001, 1000):
            out = cal.ingest(an.BiometricFrame(imu_valid=True), ms)
        self.assertTrue(out.calibrated)
        self.assertEqual(cal.info["elapsed_ms"], 60000)
        self.assertFalse(cal.info["hr_valid"])

    def test_engagement_fsm_tiers_hysteresis_and_2s_cooldown(self):
        fsm = an.EngagementFsm()
        self.assertEqual(fsm.tier, an.EngagementTier.CALM)
        self.assertAlmostEqual(fsm.target_duration_s, 45.0, places=4)

        # +/-0.15 hysteresis around 0.5: 0.64 stays Calm, 0.65 -> Engaged
        self.assertFalse(fsm.update(0.64, 1000))
        self.assertEqual(fsm.tier, an.EngagementTier.CALM)
        self.assertTrue(fsm.update(0.65, 1000))
        self.assertEqual(fsm.tier, an.EngagementTier.ENGAGED)
        self.assertAlmostEqual(fsm.target_duration_s, 30.0, places=4)

        # 2 s cooldown blocks transition at t=2999 ms, allows multi-tier jump to Panic at t=3000 ms
        self.assertFalse(fsm.update(2.80, 2999))
        self.assertEqual(fsm.tier, an.EngagementTier.ENGAGED)
        self.assertTrue(fsm.update(2.80, 3000))
        self.assertEqual(fsm.tier, an.EngagementTier.PANIC)
        self.assertAlmostEqual(fsm.target_duration_s, 10.0, places=4)

        # Downward hysteresis: 2.36 stays Panic, 2.35 -> Stressed (18 s)
        self.assertFalse(fsm.update(2.36, 5000))
        self.assertTrue(fsm.update(2.35, 5000))
        self.assertEqual(fsm.tier, an.EngagementTier.STRESSED)
        self.assertAlmostEqual(fsm.target_duration_s, 18.0, places=4)

        # Stressed -> Engaged -> Calm
        self.assertTrue(fsm.update(1.35, 7000))
        self.assertEqual(fsm.tier, an.EngagementTier.ENGAGED)
        self.assertFalse(fsm.update(0.36, 9000))
        self.assertTrue(fsm.update(0.35, 9000))
        self.assertEqual(fsm.tier, an.EngagementTier.CALM)
        self.assertEqual(fsm.transitions, 5)

    def test_haptic_dispatcher_priority_dedup_eviction_and_rtt(self):
        disp = an.HapticDispatcher(dedup_window_ms=100, max_pending=16)

        # Ambient (priority 1, dur 500 ms) + duplicate within 100 ms suppressed
        self.assertTrue(disp.submit(5, 120, 500, priority=1, now_ms=1000))
        self.assertFalse(disp.submit(5, 120, 500, priority=1, now_ms=1050))
        self.assertEqual(disp.stats["deduped"], 1)

        rec = disp.poll_dispatch(1000)
        self.assertIsNotNone(rec)
        self.assertEqual(rec[0].event_id, 5)

        # Equal priority waits while active
        self.assertTrue(disp.submit(1, 150, 100, priority=1, now_ms=1100))
        self.assertIsNone(disp.poll_dispatch(1100))

        # High priority jumpscare (priority 4) preempts immediately
        self.assertTrue(disp.submit(4, 255, 200, priority=4, now_ms=1120))
        rec = disp.poll_dispatch(1120)
        self.assertIsNotNone(rec)
        self.assertEqual(rec[0].event_id, 4)
        self.assertEqual(disp.stats["preempted"], 1)

        # RTT tracking (N7 < 150 ms)
        disp.record_ack(rec[2], 1162)
        self.assertEqual(disp.stats["last_rtt_ms"], 42)
        self.assertEqual(disp.stats["max_rtt_ms"], 42)

        # Queued heartbeat dispatches once jumpscare ends at 1320 ms
        self.assertIsNone(disp.poll_dispatch(1319))
        rec2 = disp.poll_dispatch(1320)
        self.assertIsNotNone(rec2)
        self.assertEqual(rec2[0].event_id, 1)

        # Queue-full rejection must NOT poison dedup window; higher priority evicts lowest
        small = an.HapticDispatcher(dedup_window_ms=100, max_pending=2)
        self.assertTrue(small.submit(10, 100, 50, priority=2, now_ms=2000))
        self.assertTrue(small.submit(11, 100, 50, priority=2, now_ms=2000))
        self.assertFalse(small.submit(12, 100, 50, priority=1, now_ms=2000))
        self.assertEqual(small.stats["deduped"], 0)
        self.assertIsNotNone(small.poll_dispatch(2000))
        self.assertTrue(small.submit(12, 100, 50, priority=1, now_ms=2010))
        self.assertTrue(small.submit(13, 255, 50, priority=5, now_ms=2010))
        top = small.poll_dispatch(2010)
        self.assertIsNotNone(top)
        self.assertEqual(top[0].event_id, 13)


if __name__ == "__main__":
    unittest.main()
