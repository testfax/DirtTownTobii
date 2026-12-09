# Tracking setup — Dirt Town Tobii 1.1.4

**Keep an already working OpenTrack profile.** Version 1.1.4 accepts both
OpenTrack UDP and **FreeTrack 2.0 Enhanced** output. Start tracking, then launch
Dirt Town through its normal Steam Play button or Steam desktop icon using the
[1.1.4 Steam Launch Options setup](../README.md#install-and-launch-through-steam).

| Connection | Tracking software | OpenTrack Input | OpenTrack Output |
|---|---|---|---|
| Native Tobii | Tobii Experience | Tobii Eye Tracker | UDP over network → `127.0.0.1:4243` |
| Game Hub | Tobii Game Hub | UDP over network | freetrack 2.0 Enhanced |

Both carry X/Y/Z, yaw, pitch and roll into the same camera controls, filters
and bindings. There is no manual transport selector in the mod. The root
`DirtTownTobii.ini` configures the mod; the files under `setup/profiles` configure
OpenTrack and serve a different purpose.

## Native Tobii / UDP connection

Use this section only when configuring a new profile or repairing this input.

1. Install [OpenTrack 2026.1.0](https://github.com/opentrack/opentrack/releases/tag/opentrack-2026.1.0).
2. Keep **Tobii Experience** running with the tracker calibrated. Exit Tobii
   Game Hub from its tray icon while using OpenTrack's native Tobii input.
3. Install the supplied native profile using
   **setup\InstallOpenTrackProfile.bat**, then select **DirtTownTobii.ini**
   in OpenTrack. For a portable installation, use the profile-location steps
   below instead.
4. Select **Input: Tobii Eye Tracker**, **Output: UDP over network**, and leave
   **Filter** empty. Set the output destination to **127.0.0.1**, port **4243**.
5. Click **Start** and confirm that both **Raw tracker data** and **Game data**
   change when you turn and tilt your head. Leave tracking running and start
   Dirt Town through Steam.

**NO VIDEO** is normal because this input does not provide a webcam preview.
If its values stay at zero while you move, check the tracker in Experience
before troubleshooting the game's camera.

## Game Hub / FreeTrack connection

This connection uses Game Hub's pose output and OpenTrack's UDP input. It is
the supported receive path for the Game Hub / Tracker 6 configuration; it does
not require OpenTrack's native Tobii input.

1. Configure and calibrate the tracker in
   [Tobii Game Hub](https://gaming.tobii.com/getstarted/), then keep Game Hub
   running. Tracker 6 uses Game Hub; see
   [Tobii's Tracker 6 software guidance](https://help.tobii.com/hc/en-us/articles/53643449175697-Do-I-need-Tobii-Experience-for-Tobii-Tracker-6).
2. Configure Game Hub to send poses to OpenTrack using
   [Tobii's OpenTrack guide](https://help.tobii.com/hc/en-us/articles/28217654574865-How-to-do-Opentrack-setup-for-Tobii-Game-Hub).
   Use the tracker-specific software guidance above if an older section of
   that guide describes Experience.
3. Keep an existing working Game Hub profile. For a new profile, run
   **setup\InstallGameHubProfile.bat** and select **DirtTownTobii-GameHub.ini**
   in OpenTrack, or copy it to the portable profile directory described below.
4. Set **Input: UDP over network**. The supplied profile's input port is
   **4242**; match this to Game Hub's destination port if yours differs. Its
   additional rotation offsets are zero.
5. Set **Output: freetrack 2.0 Enhanced** and leave **Filter** empty. The
   supplied profile selects **Use freetrack, disable TrackIR**. The output's
   **Enable both** setting also supplies the FreeTrack interface.
6. Leave **Center at startup** disabled, with mapping curves bypassed or
   linear 1:1. The supplied profile already has these settings.
7. Click **Start**. Confirm both raw and game data change when you move, then
   leave Game Hub and OpenTrack running and start Dirt Town through Steam.

In this connection, **UDP input** receives Game Hub's pose and **FreeTrack
output** publishes it to the mod. A UDP output port is not part of this route.
No FreeTrack client DLL needs to be copied into the game. **NO VIDEO** is normal.

The mod does not activate Game Hub's upstream feed. If OpenTrack's readings
remain zero, resolve the Game Hub → OpenTrack connection first. A receiver in
the mod cannot produce missing poses. A crash of OpenTrack itself also needs
separate diagnosis; switching to UDP input avoids its native Tobii-input
startup path but cannot repair every cause of an OpenTrack crash.

### Sensitivity with Game Hub

Game Hub may apply sensitivity, smoothing, limits and an eye/head mix before
OpenTrack receives a pose. The mod then applies its own controls to that pose.

For an already tuned Game Hub profile:

- Begin with mod **Head Sensitivity Yaw**, **Pitch** and **Roll** at **1.00×**
  if you want to avoid an additional sensitivity multiplier. The supplied mod
  defaults remain 2.00× yaw/pitch and 1.00× roll.
- To let Game Hub provide the filtering, optionally set mod **Center
  Stabilization** and **Jitter reduction at all viewing angles** to **0°**, and
  advanced **Smoothing** to **0 ms**.
- Adjust one application's sensitivity or filtering at a time. The mod's
  camera limits and toggle/recenter controls still apply.

These are optional tuning choices, not automatic changes made by 1.1.4.

## Automatic source selection

The mod selects the first live source. UDP wins if both sources initially
become live together. It keeps the selected source while that stream updates;
it does not add UDP and FreeTrack poses together or alternate between them.
If the selected source stops updating for the configured timeout, normally
**400 ms**, a live alternate source can take over. The mod recalibrates neutral
when sources change, with normal smoothing.

The DLL log identifies **UDP** or **FreeTrack** as the current source. The
panel shows it too when a supported native UI profile is available.
For an intentional switch, stop the current OpenTrack output and start the
other profile. Use one active output during normal play.

FreeTrack uses shared memory in the same Windows session. If the log reports
mapping-access errors, check that OpenTrack has permissions compatible with
Steam and the game. The mod's reader does not install client DLLs or change
registry entries. OpenTrack's own output may perform its normal client
registration when started.

### Held poses and lost tracking

Stream freshness does not prove that the tracker is seeing your face.
OpenTrack can continue publishing held values after an upstream tracker stops
producing new poses. The mod detects a stopped output stream but cannot infer
hidden upstream face-tracking loss from FreeTrack's frame counter. Handle that
condition in the tracking software or toggle the mod off with **F10**.

## Camera controls and bindings

Version 1.1.4 retains camera and native UI profiles for Steam builds **27184849**
and **27140130**. When the UI profile verifies, press **Esc → Tobii** or **Ctrl+F8**.
On 27184849, Tobii is appended after **Open Dumps Folder**, preserving the native
button positions. The main menu also has a Tobii entry. If mouse capture
prevents using the panel, open Esc first.

On an unrecognized game build, this native UI is disabled. If the camera code validates,
camera tracking and existing saved bindings remain available. **F9** is the
default recenter key and **F10** toggles tracking; **Head Tracking (Hold)** starts
unbound. Saved bindings can use keyboard chords, extra mouse buttons, joystick
buttons or hats. Close Dirt Town before editing its INI to change those settings
when the panel is unavailable.

Where available, the panel controls yaw, pitch, roll, center stabilization, jitter reduction,
auto-center, leaning, input scale and position dead zones. See the
[default settings](../DirtTownTobii.ini) and
[controls and binding instructions](../README.md#in-game-controls).

Roll sensitivity defaults to **1.00×**, with a **30°** limit. Advanced controls
include inversion and a **0–60°** roll limit. Setting sensitivity or the limit
to zero disables head tilt. Roll uses the same stabilization, smoothing and
recenter action as yaw and pitch. Recenter upright to establish neutral head
tilt; this does not reset the game's native look direction to vehicle forward.

Settings belong to the **root mod INI in the release folder**, not the
OpenTrack profile. With the panel, wait for its **Saved** status before exiting.
Without the panel, edit this INI only while Dirt Town is closed and relaunch
to load the changes.
`defaults_revision=1` continues to prevent repeated default resets. A copied
revision-1 INI retains its values; the existing earlier migration and backup
behavior is unchanged.

## Profile installation and location

For portable OpenTrack, use **Profile → Open configuration directory** and
copy the desired profile from `setup/profiles` into that directory. An installed
OpenTrack normally uses `Documents\opentrack-2.3`; the setup scripts resolve
Windows' actual Documents location, including redirection.

The optional profile installers affect OpenTrack's named profile files. They
are for first-time input setup, not for launching Dirt Town. Keep an existing
working profile instead of reinstalling it. When replacing a different file,
the installer retains a timestamped backup. It does not select the profile
for you or change game/joystick/Gremlin settings.

The PowerShell installer also accepts an explicit profile directory:

```powershell
.\setup\InstallOpenTrackProfile.ps1 -Mode Native -ProfileDirectory 'C:\your\opentrack\ini'
.\setup\InstallOpenTrackProfile.ps1 -Mode GameHub -ProfileDirectory 'C:\your\opentrack\ini'
```

`InstallOpenTrackProfile.bat` selects Native mode; `InstallGameHubProfile.bat`
selects GameHub mode. The Game Hub profile configures OpenTrack, not Game Hub.

## Axis conventions

Both transports are normalized to X/Y/Z in centimetres and yaw/pitch/roll in
degrees. FreeTrack's millimetres and radians are converted in its receiver
before both inputs use the same filtering and camera path.

OpenTrack yaw is positive right and pitch positive up. Its native Tobii input
negates the tracker's X translation: OpenTrack X is positive left while camera
local X is positive right. The mod's default `x_gain=-1` accounts for that.
Y is positive upward and Z is toward the user, backward from the screen.
If a custom profile inverts an axis upstream, change the profile or the mod's
corresponding inversion once rather than reversing it in both places.

Both receivers supply a six-axis pose without separate eye-gaze values.
Game Hub can incorporate gaze before sending the pose; adjust that behavior
in Game Hub. The mod's multipliers, degrees and centimetres describe its own
response, not another game's proprietary numerical curves.

## References and validation scope

The profiles and receiver implementation were checked against
**opentrack-2026.1.0**:

- [Native Tobii input](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/tracker-tobii/tobii.cpp)
- [UDP input](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/tracker-udp/ftnoir_tracker_udp.h)
- [FreeTrack settings](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/proto-ft/ftnoir_protocol_ft.h) and [publication](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/proto-ft/ftnoir_protocol_ft.cpp)
- [UDP output](https://github.com/opentrack/opentrack/blob/opentrack-2026.1.0/proto-udp/ftnoir_protocol_ftn.cpp) and [protocol](https://github.com/opentrack/opentrack/wiki/UDP-Protocol)
- [Tracker 6 game support](https://help.tobii.com/hc/en-us/articles/53614743776145-Which-games-work-with-Tobii-Tracker-6)

Version 1.1.3 fixes Escape-menu button placement while retaining the camera
and native UI profiles for Steam builds **27184849** and **27140130**. It preserves the game-first Steam startup and camera
PE, function-fingerprint and call-relationship checks. The native settings UI
requires one of its known executable profiles; camera tracking may work without it.

Live post-fix Windows/game/tracker testing was not available, and Game Hub
feed activation for Dirt Town remains
unverified. Current and historical test scope is in [Validation](VALIDATION.md).
