# Tobii input setup — 0.2.2

This build uses **Tobii Eye Tracker 5 head tracking** through OpenTrack's native
Tobii input. OpenTrack sends pose data to the mod over local UDP. The mod controls
the camera directly; OpenTrack does not send mouse, keyboard, joystick, FreeTrack
or VR input. **Keep Tobii Experience running**, with the tracker calibrated.
The OpenTrack profile is unchanged from the working 0.1.0 version; an existing
working setup does not need to be reinstalled.

For this update, close Dirt Town and replace the EXE and DLL together, keeping
the existing root INI so your bindings survive. No OpenTrack profile change is
required. Version 0.2.2 applies the updated defaults once to an older mod INI,
backs it up as **DirtTownTobii.ini.pre-0.2.2.bak**, and preserves bindings,
inversions and unrelated settings. Open **Esc → Tobii** beside **Settings**,
wait for **Saved**, close the panel, look straight ahead and use your recenter
binding.

1. Install [OpenTrack 2026.1.0](https://github.com/opentrack/opentrack/releases/tag/opentrack-2026.1.0).
   Exit Tobii Game Hub from its tray icon while using this native Tobii profile.
2. Run **InstallOpenTrackProfile.bat** from this package. It installs only
   `DirtTownTobii.ini` in the Windows Documents folder used by OpenTrack. Choose
   **DirtTownTobii.ini** in OpenTrack's profile list.
3. Click **Start** in OpenTrack. The main window should show **Tobii Eye Tracker**
   as Input, **UDP over network** as Output, and an empty Filter. Keep OpenTrack
   running while the mod is running. The mod handles centering and sensitivity.

Turn your head and check that OpenTrack's **Raw tracker data** Yaw/Pitch numbers
change before starting the mod. **NO VIDEO** is normal for the native Tobii
input; it provides pose values without a webcam preview. If all values remain
zero while moving, first check that Tobii Experience is running.

Run **DirtTownTobii.exe** with the same permissions as Steam/the game. With
elevated Steam, right-click the launcher and choose **Run as administrator**.
Wait for **Camera hook initialized**, enter a vehicle's first-person view and
press **F9** while looking straight ahead.

## Sensitivity and bindings

During a game session, press **Esc** and click **Tobii** beside **Settings**.
The main menu also has this entry; **Ctrl+F8** opens the same controls panel.
Beside Quit is retained as a main-menu fallback location. The panel is separate
from the native **Controls → CAMERA** rows. If automatic cursor release is
unavailable, open **Esc** first so you can use the mouse.

The panel controls yaw/pitch sensitivity, center stabilization, all-angle jitter
reduction, optional
auto-center, optional leaning, position input scale and each position dead zone.
Changes apply immediately and save to the **root DirtTownTobii.ini beside the
launcher**, not the OpenTrack profile. Wait for the panel's **Saved** status
before exiting. These defaults also apply when using **Reset tracking settings**:

| Setting | Default |
|---|---|
| Re-center when returning to the game | Off |
| Head Sensitivity Yaw | 2.00× |
| Head Sensitivity Pitch | 2.00× |
| Center Stabilization | 1.00° |
| Jitter reduction at all viewing angles | 0.35° |
| Auto Center Enabled | Off |
| Use Position Offsets in Cockpits | On |
| Dead Zone Left / Right | 0.30 cm |
| Dead Zone Forward / Back | 0.30 cm |
| Dead Zone Up / Down | 0.30 cm |

The saved `defaults_revision=1` prevents this upgrade from reapplying the values
after you adjust them. Key bindings are preserved during both the upgrade and
Reset tracking settings.

**Jitter reduction at all viewing angles** defaults to **0.35°**, including when
the setting is absent from an older INI. It suppresses small motion while looking
away from neutral as well as around center. Set it to **0°** to disable it. This
is an angular threshold; it does not add a timed pose hold or a spike gate.

**Steady view preset** is an optional alternative. It sets yaw/pitch to **1.50×** with inversion preserved,
center stabilization and jitter reduction to **0.50°**, and smoothing to
**120 ms**. It turns off auto-center, leaning and recentering on focus return,
while preserving bindings, limits, tracking toggle and network settings.

Use **Bind** beside an action to assign a keyboard chord, extra mouse button, joystick
button or hat direction. F9 recenters; F10 toggles tracking; Ctrl+F8 opens the
panel. **Head Tracking (Hold)** starts unbound and temporarily enables tracking
when the persistent toggle is off. Joystick bindings identify the device by
instance GUID, so matching button numbers on different sticks stay separate.
The mod observes input without changing the game's or Gremlin's assignments;
use the pause menu while capturing a binding.

The names match the applicable [Star Citizen head controls documented by Tobii](https://help.tobii.com/hc/en-us/articles/360016498378-Star-Citizen).
The mod's displayed multipliers, degrees and centimetres describe its own
response implementation. They are not a claim of matching Star Citizen's
undocumented numerical curves. Input Mix, Gaze Responsiveness and gaze-based
Camera Boost require eye data that this head-pose feed does not contain.

For an installed OpenTrack, the profile directory is normally
`Documents\opentrack-2.3`. For the portable distribution, it is `ini` beside the
OpenTrack program. For portable OpenTrack, open the menu beside **Profile**,
select **Open configuration directory**, and copy `profiles/DirtTownTobii.ini`
there. Alternatively pass that directory explicitly:

```powershell
.\InstallOpenTrackProfile.ps1 -ProfileDirectory 'C:\your\opentrack\ini'
```

The installer uses Windows' actual Documents location, including OneDrive or
other redirection. It does not alter other profiles, OpenTrack's selected
profile, registry entries, global settings or startup detection. If an existing
`DirtTownTobii.ini` differs, the installer saves a timestamped backup of that
file before replacing it. An identical copy is left as it is.

The profile's UDP destination is `127.0.0.1:4243`. The mod and profile must use the
same port. Do not select a joystick or mouse output: the supplied profile already
selects UDP. No existing joystick or Gremlin profile needs to change.

## Scope

The native OpenTrack Tobii input currently subscribes to **head pose only**.
Independent gaze movement is not included. Tobii Game Hub can send a combined
Extended View signal through OpenTrack for its supported games, but activation
for Dirt Town has not been verified and is not required by this setup.

OpenTrack 2026.1.0 does not expose a documented `--profile` or `--start` command
line option in its application entry point. This package therefore uses the
profile selector and Start button instead of invented command line switches.

## Axis conventions

OpenTrack yaw is positive to the right and pitch is positive upward, matching
this mod's local camera offsets. Native Tobii input negates the tracker's X
translation; OpenTrack X is positive to the left, while the camera's local X
is positive to the right. If positional tracking is enabled, use `x_gain=-1`
with this supplied native Tobii profile. Y is positive upward and Z is positive
toward the user (backward from the screen). Translation is enabled by default.

## Source verification

Profile keys and behavior were checked against the released **opentrack-2026.1.0**
source and the upstream UDP specification:

- [Native Tobii input](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/tracker-tobii/tobii.cpp)
  subscribes to `tobii_head_pose_subscribe`, converts radians to degrees and
  millimetres to centimetres. It does not depend on a game title being recognized.
- [Module and main settings](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/logic/main-settings.hpp)
  define `tracker-dll`, `protocol-dll`, `filter-dll`, `apply-mapping-curves`,
  `centering-mode`, and the related configuration keys.
- [UDP output settings](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/proto-udp/ftnoir_protocol_ftn.h)
  define the `udp-proto` section, four IP components and port.
- [UDP output implementation](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/proto-udp/ftnoir_protocol_ftn.cpp)
  sends the six-double pose array as a single datagram.
- [UDP protocol](https://github.com/opentrack/opentrack/wiki/UDP-Protocol): exactly
  48 bytes, little-endian IEEE-754 doubles, x/y/z in centimetres followed by
  yaw/pitch/roll in degrees.
- [OpenTrack axis directions](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/proto-mouse/ftnoir_protocol_mouse.cpp)
  apply positive yaw to rightward motion and invert positive pitch for upward
  screen motion. This source is used only to verify convention; mouse output
  is not enabled or used by this mod.
- [Profile directory implementation](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/options/globals.cpp)
  and [application identifier](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/cmake/opentrack-variant.cmake)
  define the Documents and portable directories.
- [Entry point](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/opentrack/main.cpp)
  and [application initialization](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/gui/init.cpp)
  do not parse profile/start switches.

A tester confirmed live camera tracking worked with this setup, then reported
unwanted movement and intermittent freezes. Version 0.2.1 moves controller reads
and logging off the render thread and gives rendering and UI maintenance one
filter clock. The camera advances from each eligible world render. Stale
controller snapshots are released after 250 ms and require release before
reactivation. The new build has not yet established a hardware-level fix for
the reported freezes; the next live test uses the same OpenTrack setup.
