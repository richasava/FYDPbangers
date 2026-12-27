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

## Board checks after the software tests

The F401RE build links against the tracked HAL, startup and flash linker script. The ESP32-C6 build uses USB CDC on boot, PubSubClient and a copy of the example settings. Compilation does not establish a network connection or operate the motors.

1. Put the board at rest. Interrupt I2C during startup and confirm that fewer than 90 readings out of 100 causes another calibration attempt. After a successful calibration, interrupt I2C again. Look for an invalid orientation flag and no repeated stale pose. Restore the sensor and compare the first pose to a known angle.
2. Capture USART1 with the bridge at 115200 baud. Count unique sequences over a minute, record the largest sample interval and measure source timing separately from UART arrival. The loop now budgets the read and transmit inside 10 ms. Blocking I2C, logging and UART can still miss slots.
3. Interrupt a UART frame mid-byte and reconnect. Check that the damaged suffix is discarded through a delimiter. Then suspend the broker long enough to accumulate serial data. Verify the bridge discards the backlog when polling stalls for 100 ms or longer. Check the first new timestamp after recovery.
4. Confirm a resubscription after a broker restart. Bound the delays with a common clock. The host simulation does not execute the production main loop, ESP32 network calls or UE's MQTT plugin.

PPG and GSR still publish invalid flags in the board loop. Actuator output, CDC failover and measured motion latency remain separate acceptance work.
