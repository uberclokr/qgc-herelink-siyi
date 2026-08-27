# QGC-SIYI for Herelink — Design Decisions

Fork of [CubePilot/qgroundcontrol-herelink](https://github.com/CubePilot/qgroundcontrol-herelink)
(`Stable_V5.0-Herelink`, v5.0.8.5, Qt 6.6.3 / Android API 25) that integrates SIYI cameras and the
SIYI AI Tracking Module II into the Herelink v1.1 handset. Based on the working bench PoC
[uberclokr/siyi-system](https://github.com/uberclokr/siyi-system).

Decided 2026-08-26 in the kickoff interview. Change this file when a decision changes.

## Hardware & topology

| | |
|---|---|
| Handset | Herelink v1.1 (Android 7.1 → Qt 6.6.3 is the ceiling, NDK r25b, arm64-v8a) |
| Camera | SIYI ZR10 gimbal camera (`192.168.144.25:37260`, UDP) |
| AI | SIYI AI Tracking Module II (`192.168.144.60:37260`, **UDP** — see findings; TCP available as a setting) |
| Video | ZR10 → AI Module II → **HDMI out → Herelink air unit HDMI in**. The handset sees the AI feed (with the module's own white candidate / blue tracked boxes burnt in). No RTSP on the handset. |
| Control | IP. Herelink air unit is on `192.168.144.0/24` (air unit ≈ `.10`) so SIYI devices are reachable directly. No re-addressing, no routing. |
| Aircraft | ArduPlane (QuadPlane VTOL fleet). PX4 out of scope. |
| Deploy | `adb connect 192.168.1.127:5555` → `adb install`. Replaces stock QGC on the handset. |

## Product decisions

1. **Stock QGC camera panel is hidden while a SIYI device is active**; one SIYI panel replaces it.
2. **Tap on video = pick target** (`AI 0x06` point-pick at the tap, mapped to the module's
   1280×720 centre-origin frame). We do *not* draw candidate boxes; the module's HDMI OSD does.
3. **Drag on video = virtual-joystick rate control** (`0x07` at 10 Hz, dead zone + expo, invert
   pitch option). Lift = stop. Drag while locked = cancel lock, then move (setting).
4. **Herelink scroll wheel = zoom.** All other functions are on-screen widgets. Actions are named
   & bindable from day one so more hardware bindings are a settings change later.
5. **Overlay is minimal**: state chip (`AI OFF / SEARCHING / LOCKED·person / LOST`, gimbal mode),
   drag-stick ghost, zoom readout, REC, small yaw/pitch. Optional (default off) own `0x0A` box.
6. **SIYI settings section** in app settings: addresses/protocols, scan button, gesture tuning,
   automation toggles, lock-n-loiter parameters, overlay options.
7. **Detection**: auto-probe configured addresses on start + network change with backoff, forever.
   Firmware `0.0.0` for ~30 s after power-on = *booting*, not absent. Independent of any vehicle
   connection (bench use without FC). Subnet scan available in settings for first-time setup.

## Lock lifecycle defaults (all toggles in settings)

| Event | Default behaviour |
|---|---|
| Tap while AI off | Auto-enable AI (`0x04 01`), wait for gimbal mode 3, then point-pick |
| Tap while locked | Auto cancel + retarget (handles status 6 "already tracking", polls through status 0) |
| Target lost | Show `LOST`; **no automatic gimbal action**; big CANCEL available |
| Lock/Follow/FPV picked while in mode 3 | Just do it, chip shows `AI OFF` (no in-flight dialogs) |
| AI drives gimbal onto yaw stop (>135°) | Warning chip + one-tap Recenter (Follow + Center) |

Protocol facts these rely on (from the PoC, verified on ZR10 fw 0.4.3 / AI fw 1.1.0):
gimbal working mode 3 = AI control (undocumented); any `0x0C` mode command ends it; `0x07/0x0E/0x08`
are ack'd-and-ignored in mode 3; AI `0x06` status 6 = already tracking; `0x0A` is 30 Hz once tracking.

## Lock-n-loiter (primary requirement)

Goal: keep the aircraft trained on a locked target without exceeding the ZR10's ±135° yaw, by
loitering around the target's ground position and re-centring the loiter if the target moves.

* **Ground point**: ray from aircraft position (`GLOBAL_POSITION_INT`) + attitude (`ATTITUDE`) +
  gimbal pitch/yaw (SIYI attitude stream) + target box offset from frame centre (`0x0A` × FOV at
  current zoom), intersected iteratively with **terrain elevation from QGC's terrain query**
  (Starlink in the field = assume internet). If no terrain data: fall back to flat earth at home
  altitude **and show a persistent "TERRAIN: FLAT — expect undesired handling" warning**.
* **Sanity gate**: reject solutions with look angle < ~10° below horizon or range > max (default
  3 km). Low-pass the ground point before commanding.
* **Gimbal yaw reference** must be validated on the bench (encoder yaw relative to mount + aircraft
  heading; mount reported upside-down → pitch folding).
* **Aircraft command**: ArduPlane **GUIDED** + `SET_POSITION_TARGET_GLOBAL_INT` centre updates
  (plane loiters at `WP_LOITER_RAD` around a guided point). Radius / direction / altitude-hold in
  settings. Loiter direction chosen so the target stays on the side with more gimbal yaw margin and
  never swings through nose/tail. Loiter driver behind an interface (PX4 later).
* **Engage**: explicit `LOITER ON TARGET` button (appears once locked). Auto-engage-on-lock exists
  as a setting, default off.
* **Disengage**: any external mode change (mode ≠ GUIDED or changed by someone else) → stop
  commanding, never fight the pilot. `CANCEL` ends lock + loiter. `STOP LOITER` keeps the lock.
* **Target lost while loitering**: hold last good centre, chip `LOST — HOLDING`.
* **Preconditions** (button greyed with reason): ArduPilot vehicle, armed & airborne, target locked
  and fresh, geometry gate passes, altitude = hold current. *Geofence containment is not checked by
  QGC in v1* — the vehicle-side `GeoFenceManager` does not expose polygons; ArduPlane's own fence
  (`FENCE_ACTION`) remains the enforcement point.

## Gimbal-only mode (decided 2026-08-27)

When no AI module is present — `aiInstalled` off, AI address blank, or the module has **never answered** since
the links were (re)opened — `SiyiManager::gimbalOnly()` is true and:

* **Tap = point the camera**: `SiyiTargetSolver::pointingDelta()` converts the tapped picture point into the pan /
  tilt change that centres it (exact for a vertical pan axis: a horizontal offset needs more pan the further the
  camera is pitched down), then `0x0E` + touch autofocus. Unit-tested against the ray model.
* **Lock-n-loiter becomes "loiter on view"**: the loiter controller runs in *boresight mode* — the solver uses the
  picture centre, the AI gates are skipped, "lost" means "no ground solution", and the operator re-aims by dragging.
  Same explicit engage / never-fight-the-pilot policy.
* UI: AI/CANCEL row and the AI connection dot are hidden; the chip shows `GIMBAL [mode]` (or `AI: NOT FOUND [mode]`
  when a module is expected but silent); the loiter button reads `LOITER ON VIEW`.
* If the module later answers, the app leaves gimbal-only mode automatically; an AI module that answered once and
  then went silent is treated as a fault (offline warnings), not as absence.

## Engineering decisions

* Repo: fork under `uberclokr`, branch `siyi-herelink`, QGC dual license inherited.
* SIYI protocol re-implemented in **C++/Qt** (not wrapped). PoC test vectors ported as unit tests.
* Device scope v1: ZR10 + AI Module II; keep the model table (ZR30/ZT30/ZT6/A8) so a ZT30 laser
  range can later replace terrain in the solver.
* Out of scope v1: MAVLink gimbal bridging, PX4, multi-camera, TF-card media browser, PoC
  console/files tabs.
* Dev loop: desktop Linux build + ArduPlane SITL (QuadPlane) + PoC `siyi/sim.py` (extended with a
  moving fake target). Herelink builds are integration checkpoints. Hardware stages: bench →
  aircraft on ground disarmed (geometry vs known landmark) → flight.
* Toolchain lives in the `ubuntu24` distrobox: `tools/setup-herelink-toolchain.sh`.

## Implementation map (2026-08-26)

| Piece | Where |
|---|---|
| Protocol (frames, CRC, decoders, packers) | `src/Siyi/SiyiProtocol.{h,cc}` — tests `test/Siyi/SiyiProtocolTest` |
| Transport (UDP/TCP, ack correlation, heartbeat, liveness) | `src/Siyi/SiyiLink.{h,cc}` |
| Devices | `src/Siyi/SiyiGimbal.*`, `src/Siyi/SiyiAiModule.*` |
| Policy / gestures / actions / status chip | `src/Siyi/SiyiManager.*` (QML: `QGroundControl.siyiManager`) |
| Ground-point solver (pure) | `src/Siyi/SiyiTargetSolver.*` — tests `test/Siyi/SiyiTargetSolverTest` |
| Lock-n-loiter | `src/Siyi/SiyiLoiterController.*` → `Vehicle::guidedModeGotoLocation(centre, ±radius)` = `MAV_CMD_DO_REPOSITION` |
| Settings | `src/Settings/Siyi.SettingsGroup.json`, `SiyiSettings.*`; page `src/UI/AppSettings/SiyiSettings.qml` |
| Video overlay (tap / drag / wheel / HUD) | `src/FlightDisplay/SiyiVideoOverlay.qml`, hooked in `FlyViewVideo.qml` |
| Control panel | `src/FlightMap/Widgets/SiyiControlPanel.qml`, hooked in `FlyViewTopRightColumnLayout.qml` (hides stock panel) |
| Herelink buttons | `custom/src/HerelinkCorePlugin.cc::joystickActions()` → `Joystick::unknownAction` → `SiyiManager::performAction` |

Logging categories: `qgc.siyi.link`, `qgc.siyi.gimbal`, `qgc.siyi.ai`, `qgc.siyi.manager`, `qgc.siyi.loiter`.

## Bench findings (2026-08-26, desktop build on this LAN via wlan0 secondary 192.168.144.5)

* The AI Tracking Module II (fw 1.1.0) **answers SDK requests over UDP but not over a fresh TCP
  session** (no reply to 0x01 with or without heartbeat, three variants). The PoC's TCP session
  worked on 2026-08-25; the difference is unexplained (possibly a single-TCP-client limit held by
  the module). Since the handset uses HDMI, RTSP (the only reason for TCP) is irrelevant → UDP default.
* Auto-detection works unchanged against real hardware: ZR10 `6B02219649` identified, AI on,
  gimbal reports mode 3 while the module owns it.
* The periodic 0x25 (attitude stream re-arm) request occasionally times out on the real ZR10; the
  stream itself keeps flowing, so it is only log noise.
* QGC settings for a non-stable desktop build live in `~/.config/Cubepilot/QGroundControl-v5 Daily.ini`
  (`[Siyi]` group). Useful for pointing a desktop build at the simulator (`127.0.0.1`, AI port 37261).

## Open items before flight

1. Bench-validate the gimbal yaw reference (encoder vs earth) and the upside-down pitch folding
   against a known bearing; set `gimbalYawOffset` / `gimbalYawIsAbsolute` accordingly.
2. On the Herelink: confirm how the scroll wheel arrives (Qt wheel event vs `gpio-keys` buttons). The
   overlay handles wheel events; the SIYI zoom actions are bindable to buttons as the fallback.
3. Verify touch→AI-frame mapping on the handset (letterboxing of the HDMI feed) with a real pick.
4. SITL: exercise lock-n-loiter with ArduPlane QuadPlane + the PoC simulator's wandering target.
