# ALIVE specification gap analysis

Reference: *ALIVE: Adaptive Live Interactive Virtual Engine, Project Specifications and Risk Assessment*, Group 2026.04, 14 June 2026.

Status reflects the tracked implementation, virtual tests, and known hardware integration state. A passing simulator test is not counted as physical validation.

## Functional specifications

| ID | Status | Current evidence | Missing work / acceptance evidence |
|---|---|---|---|
| F1 Heart rate, ±5 bpm from 50–180 bpm | Partial | Portable PPG DSP and virtual E2E tests cover the stated range. | Configure and sample MAX30102 FIFO in production firmware; compare against a reference pulse oximeter with multiple users. Production currently transmits HR invalid. |
| F2 GSR normalized 0–1 | Partial | Portable filtering and baseline-relative GSR modules exist. | Add the physical ADC/front end to production firmware. Clamp or redefine the current ratio output, because tests currently allow values above 1. Validate against known conductance changes. |
| F3 roll/pitch/yaw ±5°, acceleration ±2g | Partial | Production IMU calibration, complementary filtering, yaw integration, 100 Hz motion frames, and simulator tests exist. | The transmitted schema has orientation but no linear acceleration fields. Validate physical accuracy, axis signs, drift, and ±2g range. |
| F4 baseline calibration ≤60 s | Partial | IMU startup calibration is active. A 45 s physiological calibrator exists in portable AGE core tests. | Integrate HR/GSR baseline calibration into the live Unreal actor and show calibration state before adaptive gameplay begins. |
| F5 wireless stream over 5 m | Partial | STM32→ESP32 UART, MQTT publish, and Unreal MQTT decoding are implemented. | Perform measured 5 m line-of-sight range, packet-loss, reconnect, and latency tests. Finish deterministic USB CDC fallback. |
| F6 adapt difficulty, pacing, and audio | Partial | Draft mini-games now adapt tolerances, target speed, beat windows, and bomb timing when valid HR/GSR is present. | Integrate calibrated stress/FSM instead of raw values. Add and verify adaptive audio cues as the third distinct parameter. Define a safe adaptation policy to avoid stress-positive feedback. |
| F7 haptic round trip <150 ms | Partial | Protocol, AGE dispatcher, virtual RTT tests, WCL decoding, and haptic envelope code exist across branches. | Merge connection-recovery work, poll commands in production main/scheduler, configure motor PWM, and measure physical perceived RTT. |

## Non-functional specifications

| ID | Status | Current evidence | Missing work / acceptance evidence |
|---|---|---|---|
| N1 motion ≤100 ms; HR/GSR ≤1 s | Partial | Virtual channel tests measure motion latency; game displays input freshness. | Live MQTT currently queues game-thread tasks rather than using the tested ring buffer. Measure end-to-end timestamps on hardware; GSR test expectation must change from 5 s to the document's 1 s. |
| N2 IMU 100 Hz, PPG 25 Hz, GSR 10 Hz | Partial | Portable scheduler and virtual tests use these rates; production IMU targets 100 Hz. | Production main bypasses the scheduler, PPG and GSR acquisition, and uses blocking calls. Measure actual sample rates and jitter. |
| N3 condition every biometric channel | Partial | IMU filtering is live; portable PPG/GSR filtering exists. | Wire portable PPG/GSR DSP into production acquisition and document filter response and rejection criteria. |
| N4 ≥2 h on 1000 mAh Li-Po | Missing evidence | Battery capacity is specified. | Add current measurements for idle, sensor sampling, Wi-Fi TX, haptics, and worst case; run a supervised endurance test. |
| N5 isolated player-contact circuits below 5 V | Missing evidence | Design targets 3.3 V logic. | Add schematics, isolation/current-limit review, enclosure evidence, protection/BMS details, and electrical safety verification. |
| N6 UE5 without engine source changes | On track | Project builds and starts in launcher UE 5.9 using project modules only. | Package and run on a clean machine with stock UE prerequisites; retain this as a release regression check. |

## Current game preparation

- Motion Arcade exposes roll, pitch, yaw, HR, GSR, validity, and an adaptive-load indicator. Simulator sessions intentionally show `--` for unavailable physiological channels.
- Bomb Defusal uses valid HR/GSR to shorten its timer, narrow alignment tolerances, and lengthen hold requirements. Values are clamped to prevent unbounded difficulty.
- Heading Gates narrows yaw tolerance, Precision Surgeon speeds its target and narrows its safe corridor, and Tilt Rhythm shortens beat windows as adaptive load rises.
- These adaptations currently use raw valid values. They must switch to baseline deltas and the existing hysteretic engagement FSM before human-subject evaluation.
- `M` is the in-game return-to-menu key because Unreal Editor reserves Esc to stop Play-In-Editor. Esc remains a packaged-build fallback.

## Priority integration sequence

1. Merge the connection-recovery branch and reconcile firmware documentation.
2. Wire real PPG and GSR acquisition through `bau_scheduler` into WCL frames.
3. Add acceleration fields to the shared schema and regenerate STM32/ESP32/Unreal codecs.
4. Integrate the 45 s AGE calibrator, ring buffer, and engagement FSM into `AFinalDemoActor`.
5. Replace raw adaptive load with calibrated baseline deltas; approve safe adaptation direction with the project team.
6. Complete STM32 haptic RX polling and PWM actuation, then measure physical RTT.
7. Add Unreal automation for menu entry/re-entry and M-key navigation.
8. Collect physical accuracy, latency, wireless-range, battery-runtime, and safety evidence.

## Main mismatches to resolve

- The design document requires GSR response within 1 s, while the current virtual test accepts up to 5 s.
- F3 requires linear acceleration, but `BiometricFrame` carries only orientation.
- The production firmware does not yet use the portable scheduler/DSP path that the strongest tests exercise.
- The live Unreal MQTT path does not yet use the tested bounded ring buffer, calibrator, FSM, or haptic dispatcher.
- Audio adaptation, production HR/GSR acquisition, physical motor actuation, power testing, and electrical safety evidence remain missing.