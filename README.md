<p align="center">
  <img src="https://raw.githubusercontent.com/Dronecode/UX-Design/35d8148a8a0559cd4bcf50bfa2c94614983cce91/QGC/Branding/Deliverables/QGC_RGB_Logo_Horizontal_Positive_PREFERRED/QGC_RGB_Logo_Horizontal_Positive_PREFERRED.svg" alt="QGroundControl Logo" width="500">
</p>

# QGC-Herelink-SIYI

A fork of [CubePilot's Herelink build of QGroundControl](https://github.com/CubePilot/qgroundcontrol-herelink)
that integrates the **SIYI camera platform** — the ZR10 gimbal camera and the AI Tracking Module II — into the
**CubePilot Herelink v1.1** handset, and adds a **lock-n-loiter** capability for fixed-wing VTOL aircraft.

It grew out of [siyi-system](https://github.com/uberclokr/siyi-system), a bench console that proved the SIYI SDK,
AI tracking and gimbal behaviour on real hardware. The protocol layer and the hard-won device quirks from that
proof of concept are re-implemented here in C++/QML inside QGroundControl's own camera-control pipeline.

## Why this fork exists

Herelink already brings the SIYI video to the handset — the AI module's HDMI output goes into the air unit and
arrives as the normal Herelink video stream — but nothing on the handset can *talk* to the camera. Because the
Herelink air unit and the SIYI devices share the `192.168.144.0/24` network, the handset can drive them directly
over IP. This fork uses that link to make the video pane itself the control surface:

| Gesture / control | Result |
|---|---|
| **Tap** an object on the video | The AI module locks onto it (the module's own white/blue boxes in the HDMI feed show what it sees). Without an AI module, tap **points the camera** at that spot and autofocuses |
| **Drag** on the video | Virtual-joystick rate control of the gimbal (dead zone, expo, max rate, invert — all configurable) |
| **Scroll wheel** | Zoom |
| SIYI panel | AI on/off, cancel lock, center, Lock/Follow/FPV, zoom ±, photo, record, autofocus, **LOITER ON TARGET** (or **LOITER ON VIEW** without AI) |
| Herelink buttons | Bindable to SIYI actions (zoom, cancel, center, AI toggle, photo, record, loiter) via QGC's joystick setup |

The stock QGC camera panel is hidden while a SIYI gimbal is detected, so there is exactly one set of camera controls.
Detection is automatic (configured addresses are probed with a slow backoff, forever) and independent of any
vehicle connection, so the camera can be exercised on the bench with the autopilot off.

### Lock-n-loiter

The ZR10's yaw travel is limited to ±135°, so a fixed-wing aircraft cannot simply keep a locked target in view
by pointing the camera — the aircraft has to orbit it. Lock-n-loiter:

1. Computes where on the ground the locked target is, from aircraft position and attitude, gimbal attitude, the
   target's position inside the picture (via the AI coordinate stream and the lens FOV at the current zoom), and
   terrain elevation from QGC's terrain data (with a loud flat-earth fallback warning when no data is available).
2. Puts an **ArduPlane** aircraft into GUIDED mode loitering around that point (`MAV_CMD_DO_REPOSITION`, radius and
   direction chosen so the target stays on the side with the most gimbal yaw margin).
3. Re-centres the loiter as the target moves, holds the last good centre if the target is lost, and **disengages the
   moment anyone changes the flight mode** — it never fights the pilot. Engagement is an explicit button press
   (auto-engage on lock is available as a setting, off by default), gated on armed, airborne, a fresh lock and a sane
   geometry solution.

### Gimbal-only rigs (no AI module)

Everything above except the AI lock still works with just a ZR10: the app drops into *gimbal-only* mode when the
AI module is switched off in settings or has never answered. Tap becomes click-to-point (the tapped spot is slewed to
the centre of the picture), and lock-n-loiter becomes **loiter on view** — the aircraft loiters around the ground
point on the camera's boresight while the operator keeps the camera on the subject by dragging.

## Scope and status

* Target platform: Herelink v1.1 (Android 7.1 → Qt 6.6.3), built from CubePilot's `Stable_V5.0-Herelink`.
* Devices: SIYI ZR10 + AI Tracking Module II (the protocol layer already knows ZR30/ZT30/ZT6/A8 mini ids).
* Autopilot: ArduPlane (QuadPlane VTOL fleet). PX4 is out of scope.
* Verified so far: unit tests for the SDK protocol and the geometry solver; desktop build detecting real hardware and
  the simulator; APK installed and running on a Herelink handset. Flight testing of lock-n-loiter is pending
  (see the open items in the design doc).

## Documentation

* [docs/siyi/DESIGN.md](docs/siyi/DESIGN.md) — every design decision, the policy defaults, implementation map,
  bench findings and open items.
* [docs/siyi/BUILD.md](docs/siyi/BUILD.md) — toolchain setup, desktop/Android builds, running against the simulator,
  deploying to the handset.
* In-app: **Settings → SIYI** for device addresses, gesture tuning, lock automation, overlay and loiter parameters.

For everything that is not SIYI-specific, this is CubePilot's Herelink QGC; see the
[QGroundControl manual](https://docs.qgroundcontrol.com/en/) and the
[Herelink documentation](https://docs.cubepilot.org/user-guides/herelink/herelink-overview).

## Sideloading via ADB

You can install the QGC-Herelink-SIYI APK manually on your Herelink controller using ADB over USB. Follow the steps below if you're not familiar with sideloading.

### Install ADB

Install `adb` (Android Debug Bridge) if you don't have it already:

- **Linux (Debian/Ubuntu):** `sudo apt install android-tools-adb`
- **macOS:** `brew install android-platform-tools`
- **Windows:** Download [Android SDK Platform-Tools](https://developer.android.com/tools/releases/platform-tools) and extract it. Add the folder to your PATH or run `adb` from there directly.

### Enable USB debugging

1. Enable developer mode on the Herelink controller: `Settings` -> `About phone` -> Tap `Build number` 7 times.
2. Then, enable USB debugging in `Settings` > `Developer options` -> `USB debugging`.
3. Connect the Herelink controller to your computer via USB.

### Install the APK

1. Build the APK (see [docs/siyi/BUILD.md](docs/siyi/BUILD.md)) or download it from this repository's Releases page.
2. The stock CubePilot QGC on the handset is signed with a different key, so it must be removed first
   (this discards its settings), then install:
   ```
   adb uninstall org.cubepilot.qgroundcontrol_herelink
   adb install QGroundControl-v5-siyi.apk
   ```
   Subsequent updates built with the same key can use `adb install -r`.
   `adb connect <handset-ip>:5555` works as well as USB once wireless debugging is enabled.

