# ALIVE Motion Arcade

Double-click **Play-ALIVE.cmd** in the repository root. It launches a 1280 × 720 UE5 game window directly. The Development window uses the installed Unreal executable and the compiled project module. It does not require opening the editor UI. It is not a packaged distribution.

## First run and rebuild

1. Install UE 5.9 with the MQTT plugin, Visual Studio C++ game development tools and Git LFS. Run `git lfs pull` in the repository. In particular, verify the scalpel in `src_game/Content/ALIVE/Props/Scalpel`. For a nonstandard installation set `$env:UE_59_ROOT` to the UE_5.9 directory.
2. Save work and close the standalone game and Unreal Editor. From the repository root in PowerShell run `.\Play-ALIVE.cmd build`. This invokes UnrealBuildTool and then starts the game. The explicit build is important after pulling source changes. Double-clicking reuses the existing DLL when present.
3. For editing, open `src_game/ALIVEGame.uproject`. An empty Entry map before Play is normal. If the old tutorial shows up, restart on the project default map. Discard any shortcut to the retired engine.uproject name.
4. If the window does not appear, check the first compiler error, missing LFS files, the UE version and `src_game/Saved/Logs/ArcadePlay.log`. A locked DLL requires closing the running game or editor. No engine source edits are needed.

Equivalent direct commands for the default installation in PowerShell:

```powershell
$ue = 'C:\Program Files\Epic Games\UE_5.9\Engine'
$project = (Resolve-Path .\src_game\ALIVEGame.uproject).Path
& "$ue\Build\BatchFiles\Build.bat" ALIVEGameEditor Win64 Development $project -WaitMutex -NoHotReloadFromIDE
if ($LASTEXITCODE) { throw 'Build failed' }
& "$ue\Binaries\Win64\UnrealEditor.exe" $project -game -windowed -ResX=1280 -ResY=720
```

## Keyboard simulator

The clean Entry map starts in keyboard mode with no sender, board or broker required. Hover over a game for a looping preview. Click to play. Press **K** to show or hide controls, **M** to return. Esc may stop PIE.

| Input | Action |
|---|---|
| A/D or left/right | Roll. Release to hold the angle. |
| W/S or up/down | Increase/decrease pitch. |
| Q/E | Yaw left/right. |
| R | Level all axes. |
| Hold H or G | Raise synthetic heart rate or skin conductance respectively after baseline. |
| B | Toggle simulated biometric validity. |
| Hold X | Drop input. Release all motion and biometric keys to rearm. |

The simulated pose uses fixed 10 ms steps. A slow frame catches up at most 100 ms. The latest state drives gameplay and physics. This is not a high-frequency key event recorder. Simulated rest values are synthetic. A two-second simulator baseline accelerates iteration. The live calibrator targets 45 seconds and has a 60-second ceiling. Do not infer a player's emotional state from the load indicator.

## Six games

- **Balance Basin** — keep the ball center over the 100 cm radius mint disc for five consecutive seconds. The disc has no collision. The physical basin clamps tilt at 12°.
- **Heading Gates** — match relative yaw targets and hold each for one uninterrupted second.
- **Precision Surgeon** — match the moving roll and pitch targets. Stay within the safe radius to accumulate progress.
- **Tilt Rhythm** — match eight highlighted directional prompts. A missed beat advances without a point.
- **Bomb Defusal** — align yaw, level the controller, tilt left and then forward. High calibrated load speeds the countdown without jumping the timer.
- **Mosslight** — collect eleven shards and reach the beacon. Hold D briefly to build positive roll. Release to keep moving. Raise pitch to at least 9° to jump, lower it below 4° before jumping again. Use R for a full reset of orientation. Roll has a 3° dead zone and a smooth ramp to 92 virtual pixels/s at 15°. Larger angles cannot increase that limit. Spikes cost 20 HP unless the shield is full. Valid GSR above the player's baseline accelerates recharge. Missing GSR leaves slow recharge intact.

## Other sources and tests

Add **one** flag to the direct game command to override the Entry map's keyboard provider. Explicitly placed platform actors retain their own source.

- `-AliveUDP` uses the original motion receiver. Run `python sensor_sim/fake_imu_sender.py` separately. The 32-byte little-endian packet carries sequence, timestamp in milliseconds, roll, pitch, yaw and three acceleration values. No HR/GSR fields.
- `-AliveMQTT` selects the live raw protobuf receiver at the configured broker. It consumes the latest pending sample on each game tick. Use an isolated test broker and valid per-channel flags. Do not mix the old unbounded GSR ratio and the new normalized convention.

Run `.\tests\test_arcade.cmd` for deterministic host checks. With the game closed, the following offscreen test uses the paths defined above. It clicks each card delegate twice, injects motion, X and M, and checks transitions, collision isolation and ball physics. It does not evaluate subjective game feel.

```powershell
& "$ue\Binaries\Win64\UnrealEditor.exe" $project -game -RenderOffscreen -windowed -ResX=1280 -ResY=720 -unattended -NoSound -AliveScreens '-ExecCmds=Automation RunTests ALIVE.Arcade.RoundTrip' '-TestExit=Automation Test Queue Empty' -Log=ArcadeVerify.log
```

Look for `Result={Success}` in `src_game/Saved/Logs/ArcadeVerify.log`. Screenshots are in `src_game/Saved/Screenshots/WindowsEditor`. For the compiled sensor and wireless harness see [PR 7's virtual test guide](https://github.com/richasava/FYDPbangers/blob/review/connection-recovery/tests/ARCADE_STRESS.md).
