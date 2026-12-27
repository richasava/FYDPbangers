# ALIVE virtual sensor and wireless tests

From the repository root on Windows with Visual Studio C++ tools and Python 3, run the following in PowerShell.

```powershell
.\tests\run_windows.cmd
python tests/sim/alive_sim.py --scenario arcade_stress --mode virtual --duration 300 --seed 42
python tests/sim/alive_sim.py --scenario arcade_stress --mode virtual --duration 600 --seed 42
```

The first command builds the native test DLL, runs the unit and end-to-end tests, and exercises the simulation CLI. The existing MinGW Makefile remains available. To run at human speed use `--mode realtime`. Virtual mode advances one simulated millisecond per step without deliberately sleeping. Avoid publishing accelerated traces to a live broker.

## What the stress test covers

- 50 seconds of baseline input, then repeating ten-second blocks of combined roll and pitch, yaw reversals every 250 ms, and changing HR and GSR.
- A one-second burst of 100 haptic requests per block. The dispatcher should accept some and suppress others. A simulated acknowledgment does not measure physical motor onset.
- A 500 ms conductance lead-off with checks for invalidation and recovery.
- Acquisition counts at 100/25/10 Hz, finite angles, normalized conductance, motion queue drops and maximum simulated motion latency. Use complete 10 s cycles, at least 60 seconds total.
- The F2 convention is 0.5 at the resting baseline and 1 at twice baseline or higher. The eight-sample moving average leaves some of the 1 s N1 budget for delivery. Invalid contact must be indicated by the validity flag. This changes the former unbounded ratio. Update readers together and label any older recordings.

The host compiles the portable BAU scheduler, DSP, WCL framing, UE codec and AGE core. Simulated sensors, radio, queue and game-thread timing stand in for physical equipment and UE rendering. The production STM32 main loop still has separate timing and acquisition work. Compare synchronized board traces before claiming real deadlines or accuracy. The June specification takes precedence over legacy scenario IDs.
