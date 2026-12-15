#!/usr/bin/env python3
"""
ALIVE High-Fidelity CLI Simulator (Phase 4).

Drives the REAL compiled STM32 BAU (C), WCL (COBS+Nanopb), and UE5 AGE (C++17)
production code in libalive_native.dll without physical hardware.

Modes:
  --mode virtual   Deterministic faster-than-real-time execution with F1-F8/N1-N7 pass/fail report.
  --mode realtime  1x wall-clock paced ECU sim; optionally bridges live to an MQTT broker / UE5
                   (`alive/biometrics` QoS 0 + `alive/haptics` QoS 1) with zero hardware.

Examples:
  python tests/sim/alive_sim.py --list
  python tests/sim/alive_sim.py --scenario all
  python tests/sim/alive_sim.py --scenario jumpscare --trace trace.csv
  python tests/sim/alive_sim.py --mode realtime --scenario stress_spike --mqtt 127.0.0.1:1883 --json-mirror
"""
from __future__ import annotations

import argparse
import csv
import dataclasses
import json
import sys
import time
from pathlib import Path
from typing import List, Optional, Tuple

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
import alive_native as an
from e2e.loop_runner import AliveSystemHarness, TracePoint
from sim.mqtt_client import MinimalMqttClient
from sim.scenarios import SCENARIOS, ScenarioResult


TOPIC_BIOMETRICS = "alive/biometrics"
TOPIC_BIOMETRICS_JSON = "alive/biometrics/json"
TOPIC_HAPTICS = "alive/haptics"


def write_trace(path: Path, points: List[TracePoint]) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.suffix.lower() == ".jsonl":
        with path.open("w", encoding="utf-8") as fh:
            for pt in points:
                fh.write(json.dumps(dataclasses.asdict(pt)) + "\n")
    else:
        fields = [f.name for f in dataclasses.fields(TracePoint)]
        with path.open("w", encoding="utf-8", newline="") as fh:
            writer = csv.DictWriter(fh, fieldnames=fields)
            writer.writeheader()
            for pt in points:
                writer.writerow(dataclasses.asdict(pt))


def _parse_host_port(spec: str) -> Tuple[str, int]:
    if ":" in spec:
        host, port_s = spec.rsplit(":", 1)
        return host, int(port_s)
    return spec, 1883


def _format_biometric_json(f: an.BiometricFrame) -> bytes:
    return (
        f'{{"seq":{f.seq},"roll":{f.imu_roll:.1f},"pitch":{f.imu_pitch:.1f},'
        f'"yaw":{f.imu_yaw:.1f},"imu":{int(f.imu_valid)},'
        f'"hr_bpm":{f.hr_bpm:.1f},"hr_valid":{int(f.hr_valid)},'
        f'"gsr_conductance":{f.gsr_conductance:.3f},"gsr_valid":{int(f.gsr_valid)}}}'
    ).encode("utf-8")


def run_scenario(
    name: str,
    mode: str = "virtual",
    seed: int = 42,
    duration_override_ms: Optional[int] = None,
    mqtt_target: Optional[str] = None,
    json_mirror: bool = False,
    trace_path: Optional[Path] = None,
    quiet: bool = False,
) -> Tuple[ScenarioResult, dict]:
    spec = SCENARIOS[name]
    duration_ms = duration_override_ms if duration_override_ms is not None else spec.default_duration_ms
    harness, on_tick, evaluate = spec.build(seed, trace_path is not None)

    mqtt_client: Optional[MinimalMqttClient] = None
    mqtt_stats = {"pub_bio": 0, "pub_json": 0, "rx_haptics": 0}

    if mqtt_target:
        host, port = _parse_host_port(mqtt_target)
        mqtt_client = MinimalMqttClient(client_id=f"alive-sim-{name}")
        mqtt_client.connect(host, port)
        mqtt_client.subscribe(TOPIC_HAPTICS, qos=1)
        if not quiet:
            print(f"[mqtt] connected to {host}:{port} (pub={TOPIC_BIOMETRICS}, sub={TOPIC_HAPTICS})")

    last_published_seq = -1
    wall_t0 = time.perf_counter()
    next_status_ms = 1000

    try:
        while harness.now_ms < duration_ms:
            if mode == "realtime":
                elapsed_ms = int((time.perf_counter() - wall_t0) * 1000.0)
                if harness.now_ms > elapsed_ms:
                    time.sleep(0.001)
                    continue

            # Poll inbound live MQTT haptic commands -> feed straight into real STM32 WCL_RxByte
            if mqtt_client is not None and (harness.now_ms % 5 == 0):
                for topic, payload in mqtt_client.poll():
                    if topic == TOPIC_HAPTICS:
                        cmd = an.nanopb_decode_haptic(payload)
                        if cmd is not None:
                            mqtt_stats["rx_haptics"] += 1
                            re_pb = an.nanopb_encode_haptic(cmd)
                            an.Wcl.rx_bytes(an.cobs_encode(re_pb) + b"\x00")

            on_tick(harness)
            harness.step_1ms()

            # Stream real STM32-produced BiometricFrames to live MQTT broker (100 Hz)
            if mqtt_client is not None and harness.last_age_frame is not None:
                f = harness.last_age_frame
                if f.seq != last_published_seq:
                    last_published_seq = f.seq
                    raw_pb = an.nanopb_encode_biometric(f)
                    mqtt_client.publish(TOPIC_BIOMETRICS, raw_pb, qos=0)
                    mqtt_stats["pub_bio"] += 1
                    if json_mirror:
                        mqtt_client.publish(TOPIC_BIOMETRICS_JSON, _format_biometric_json(f), qos=0)
                        mqtt_stats["pub_json"] += 1

            if mode == "realtime" and not quiet and harness.now_ms >= next_status_ms:
                next_status_ms += 1000
                f = harness.last_age_frame
                z = harness.last_z
                if f and z:
                    print(
                        f"[t={harness.now_ms/1000.0:5.1f}s] "
                        f"HR={f.hr_bpm:5.1f}({int(f.hr_valid)}) "
                        f"GSR={f.gsr_conductance:4.2f}({int(f.gsr_valid)}) "
                        f"R={f.imu_roll:+5.1f} P={f.imu_pitch:+5.1f} Y={f.imu_yaw:+5.1f} "
                        f"Z={z.z_composite:+5.2f} tier={harness.fsm.tier.name:<8s} "
                        f"pwm={harness.last_bau_pwm:3d}"
                    )
    finally:
        if mqtt_client is not None:
            mqtt_client.disconnect()

    wall_elapsed_s = time.perf_counter() - wall_t0
    result = evaluate(harness)
    result.metrics["wall_s"] = round(wall_elapsed_s, 3)
    if mqtt_target:
        result.metrics["mqtt_pub_bio"] = mqtt_stats["pub_bio"]
        result.metrics["mqtt_rx_haptics"] = mqtt_stats["rx_haptics"]

    if trace_path is not None:
        write_trace(trace_path, harness.trace)

    return result, mqtt_stats


def _print_result(res: ScenarioResult, quiet: bool = False) -> None:
    tag = "PASS" if res.passed else "FAIL"
    print(f"[{tag}] {res.scenario} ({res.duration_ms/1000.0:.1f}s sim, {res.metrics.get('wall_s', 0):.3f}s wall)")
    if not quiet or not res.passed:
        for chk in res.checks:
            ctag = "OK  " if chk.passed else "FAIL"
            print(f"    [{ctag}] {chk.name}: {chk.detail}")
        metric_str = ", ".join(f"{k}={v}" for k, v in res.metrics.items() if k != "wall_s")
        if metric_str:
            print(f"    metrics: {metric_str}")


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="ALIVE High-Fidelity CLI Simulator (real compiled BAU+WCL+AGE)")
    parser.add_argument("--list", action="store_true", help="List available scripted scenarios and exit")
    parser.add_argument("--scenario", default="jumpscare", help="Scenario name or 'all'")
    parser.add_argument("--mode", choices=("virtual", "realtime"), default="virtual",
                        help="Execution pacing: deterministic 'virtual' or 1x wall-clock 'realtime'")
    parser.add_argument("--mqtt", default=None, metavar="HOST:PORT",
                        help="Optional MQTT broker (e.g. 127.0.0.1:1883) for live streaming to Mosquitto/UE5")
    parser.add_argument("--json-mirror", action="store_true",
                        help="Also publish human-readable JSON mirror on alive/biometrics/json")
    parser.add_argument("--duration", type=float, default=None,
                        help="Override scenario duration in seconds")
    parser.add_argument("--seed", type=int, default=42, help="Deterministic RNG seed")
    parser.add_argument("--trace", type=Path, default=None,
                        help="Export simulation trace to .csv or .jsonl (for single scenario)")
    parser.add_argument("--quiet", action="store_true", help="Print compact pass/fail summary only")
    args = parser.parse_args(argv)

    if args.list:
        print("Available ALIVE simulation scenarios:")
        for s in SCENARIOS.values():
            print(f"  {s.name:<18s} ({s.default_duration_ms/1000.0:5.1f}s) - {s.description}")
        return 0

    if args.scenario == "all":
        names = list(SCENARIOS.keys())
    elif args.scenario in SCENARIOS:
        names = [args.scenario]
    else:
        print(f"Unknown scenario '{args.scenario}'. Use --list to see valid scenarios.", file=sys.stderr)
        return 2

    dur_ms = int(round(args.duration * 1000.0)) if args.duration is not None else None
    all_passed = True
    for name in names:
        tpath = args.trace if len(names) == 1 else None
        res, _ = run_scenario(
            name=name,
            mode=args.mode,
            seed=args.seed,
            duration_override_ms=dur_ms,
            mqtt_target=args.mqtt,
            json_mirror=args.json_mirror,
            trace_path=tpath,
            quiet=args.quiet,
        )
        _print_result(res, quiet=args.quiet)
        if not res.passed:
            all_passed = False

    if len(names) > 1:
        print(f"=== Scenario Summary: {'ALL PASSED' if all_passed else 'FAILURES DETECTED'} ({len(names)} scenarios) ===")
    return 0 if all_passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
