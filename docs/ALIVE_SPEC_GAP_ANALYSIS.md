# ALIVE requirements and risk review

Basis — ECE Group 2026.04, June 14, 2026 design specification. Review updated December 26, 2026 for the combined [game](https://github.com/richasava/FYDPbangers/pull/6) and [recovery](https://github.com/richasava/FYDPbangers/pull/7) work. PR 7 targets the game branch. Until combined, each checkout contains only its own changes.

The document's F1–F7 and N1–N6 take precedence over historical simulator IDs. F4, N4 and N6 are nonessential in this specification. All other rows are essential. No physical acceptance is inferred from a host test.

## Requirements and next evidence

| ID | Implementation reviewed | Remaining acceptance work |
|---|---|---|
| F1 · HR ±5 bpm, 50–180 bpm | Portable PPG processing and synthetic tests. Production firmware does not supply valid HR. | Configure MAX30102 FIFO, validate contact and compare readings to a reference pulse oximeter across the range. |
| F2 · baseline-relative GSR, 0–1 | PR 7 bounds filtered conductance at 0.5 times the baseline ratio, saturated at 1. Valid zero and invalid flags are distinct in AGE. | Wire ADC and verify with known inputs, lead-off, drift and repeats. Record this convention in device traces. Old ratio values were 1 at rest. |
| F3 · angles ±5°, linear acceleration ±2g | Orientation and relative yaw available. UDP simulator includes three acceleration values but live protobuf lacks them. | Agree on axes and units, define gravity removal, update shared schema and codecs, test known rotations, drift and acceleration range on hardware. |
| F4 · calibration ≤60 s | AGE calibrator and hysteretic engagement FSM now feed the live platform. Target 45 s, ceiling 60 s. Keyboard uses a 2 s baseline. | Validate baseline quality, intermittent data and recalibration on the actual wearer. Missing baseline leaves fixed difficulty. Check thresholds and device orientation offsets across sessions. |
| F5 · wireless at 5 m line of sight | ESP32/MQTT implementation and recovery work. | Log sequence gaps, reconnect duration and N1 at 5 m. A USB CDC simulation is separate from a physical fallback and cannot satisfy wireless range. |
| F6 · three gameplay parameters | Calibrated load controls timing, tolerances, hold duration and target speed. Mosslight uses GSR alone to assist shield recovery. | Verify three independent effects with matched physical traces. Confirm with the advisor whether audio and enemy pacing are mandatory. Neither is demonstrated as a biometric effect yet. |
| F7 · haptics <150 ms | Dispatcher and virtual loop exist. PR 7 adds UART RX, error rearming and decoded commands. | Trace commands from game events through polling to actuator PWM. Measure perceptible onset and repeat under loss. Simulated transport acknowledgment does not prove motor activation. |
| N1 · motion ≤100 ms, HR/GSR ≤1 s | Live pose processing keeps the latest pending sample. PR 7 limits the virtual GSR step test to 1 s. Local frame age is a freshness indicator. | Align device and host clocks or instrument a shared trace. Measure acquisition to applied gameplay by channel, include stalls and losses. Report maximum and misses separately from average delay. |
| N2 · IMU ≥100 Hz, PPG ≥25 Hz, GSR ≥10 Hz | Portable scheduler counts tested. The STM32 loop budgets sensor and UART work within each 10 ms period and skips missed slots. The keyboard generates fixed steps. | Measure unique hardware samples under load. Production blocking UART, I²C and debug work can reduce rates. Repeated publications are not new measurements. |
| N3 · conditioning on all channels | IMU fusion, portable PPG processing and GSR moving average present. | Demonstrate required filtering or oversampled averaging before transmission on every production channel. Compare raw and filtered traces and delay. |
| N4 · ≥2 h on 1000 mAh | Unverified. | Supervised endurance run at representative radio, sensor and haptic load. Record runtime and current trace. |
| N5 · isolation and <5 V on contact circuits | No signed electrical evidence in the material reviewed. | Hardware owner to document isolation, fault protection, charging, enclosure and contact voltages including wired configurations. Require appropriate review before wearable trials. |
| N6 · stock UE5 | Launcher UE 5.9 built the project and ran automated game transitions without engine source changes. | Repeat on a clean machine and verify packaged asset cooking, especially the scalpel. |

## Risk register

Priority order is proposed. Retain the original four likelihood/impact ratings except the explicit integration impact change. Add named owners, test dates, evidence links and residual risk at each review.

| Risk | Likelihood / impact | Owner | Mitigation and closing check |
|---|---|---|---|
| End-to-end latency | Medium / High | WCL + AGE | Bound queued motion, expire stale input, correlate sequence and acquisition time to game state. Verify each N1 limit across reconnects. |
| Sensor integration | Medium / High, raised from Low | BAU | Missing production channels jeopardize F1, F2 and adaptation. Validate one full channel at a time and repeat on a second unit. |
| Irregular data and drift | High / Medium | BAU + AGE | Use validity flags, a calibrated baseline and hysteresis. Test lead-off during calibration and sustained drift. Do not infer emotions from a scalar. |
| Battery fault | Low / High, likelihood provisional | Hardware | Separate enclosure, protection and isolation sign-off from endurance results. Do not use a successful USB demonstration as evidence for N4 or N5. |
| Difficulty increases physiological load | Medium / High | Gameplay | Clamp the response and use a cooldown. Compare fixed versus adaptive conditions. Provide a user-selectable fixed mode before participant trials. |
| Disconnect, rollover or stale replay | High / High | WCL + AGE | Simulate gaps, duplicates, restart, sequence wrap and late frames. Check neutralization, frozen progress, safe haptic cancellation and return. Exercise physical wire pulls separately. |
| Simulation overstates fidelity | High / High | QA | Compare matched board and synthetic input traces at 1× and virtual speed. Record model differences and input timing. Keep open until a physical comparison exists. |
| Data or credential exposure | Medium / High | WCL | Confirm old lab credentials rotated, limit broker access, minimize saved data and exclude identifying sensor traces from Git. |
| Scene contamination | Medium / Medium | Gameplay | Enter every scene twice. Check only the basin enables physics, props have no collision, scores reset and M returns. Repeat in packaged builds. |

## Reproducible checks

See [play and rebuild](PLAY.md) for keyboard and Unreal automation. Run the sensor-side commands from [the recovery guide](https://github.com/richasava/FYDPbangers/blob/review/connection-recovery/tests/ARCADE_STRESS.md).

| Seed 42, unpaced host simulation | 5 min | 10 min |
|---|---:|---:|
| IMU / PPG / GSR reads | 30,000 / 7,500 / 3,000 | 60,000 / 15,000 / 6,000 |
| GSR lead-off and recovery cycles | 25 | 55 |
| Haptic requests accepted / submitted | 250 / 2,500 | 550 / 5,500 |
| Maximum simulated motion delay | 58 ms | 58 ms |
| Ring overflow drops | 0 | 0 |
| Frames applied by cutoff | 29,998 | 59,998 |

The first 50 s are a baseline. Two frames were unapplied at each cutoff. Verify delayed deliveries separately from queue overflow. A second native test drives the UE keyboard and runner code for 60,000 ticks and checks angle bounds, disconnect recovery, GSR assistance and both endings. Neither test fast-forwards UE rendering, simulates battery faults, or validates the STM32 production loop.

## Recommended integration sequence

1. Review PR 7 into PR 6 and repeat the combined host test. Keep known versioned traces for the normalized GSR change.
2. Wire production acquisition and scheduling, check contact and filtering, add acceleration fields and regenerate all codecs.
3. Measure and compare transport, input freshness, application latency, clock drift, adaptive transitions and actuator onset against the host results.
4. Close power and contact safety evidence before wear testing. Run the clean machine and packaged-game regressions.

## Follow-up review of device integration

| Failure mode | Software response | Test still needed |
|---|---|---|
| The IMU drops out during calibration or play | PR 7 requires at least 90 of 100 startup samples, retries calibration and reports an invalid pose on read failure. The first recovered tilt is seeded from gravity. | Check for a stuck bus or implausible yet acknowledged values. Verify the gyro bias after reattachment. |
| UART is interrupted, or a broker operation blocks the ESP32 | Discard the damaged frame through a delimiter. The bridge drops buffered serial data following a poll gap of 100 ms or longer and retries a failed haptic subscription. | Inject pauses on each side of the threshold. Measure the oldest frame still accepted, including delays during a single publish call. |
| A duplicate or delayed packet renews the last pose | UDP and MQTT check the wrapping sequence number. Repeats do not renew freshness. Changed counters may restart after timeout. MQTT ignores retained messages and retries subscription. | Replay a board reboot, a broker restart and a delayed but monotonically increasing stream. A sequence number alone cannot establish packet age. |
| Input is corrupted or goes quiet | Invalid poses clear input. Accumulated yaw is wrapped before interpolation. The games stop scoring without fresh input and rebase relative heading on resume. | The 350 ms stale guard is a gameplay fallback. N1 still requires measured motion response within 100 ms. Test actual clockwise direction and tilt axes. |
| Keyboard GSR response is mistaken for human data | The HUD labels the source. Mosslight shows change from baseline and the shield rate. The host test compares resting, elevated and missing GSR with exactly the same movement. | Keep footage and test logs separated by source. Collect a synchronized physical reference before claiming model fidelity. |

Both board targets compiled during review (F401RE ARM link and ESP32-C6 sketch with example settings). No device was flashed. The production STM32 loop still sets HR and GSR invalid. Motor control and wired CDC failover remain open. The software stress harness exercises selected shared modules separately from the hardware and broker.
