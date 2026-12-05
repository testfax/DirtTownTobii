# Implementation and compatibility

## Native desktop camera

The camera integration uses four hooks: the native world-rendering function,
projection function, vertex uniform upload and fragment uniform upload. The
world-rendering hook checks the return address against two verified gameplay
rendering call sites, reads the supported build's camera mode and occupied-vehicle
state, and applies a head offset to a 56-byte local copy of the renderer's camera
argument. The renderer is called exactly once. The stored game camera and game
inputs are not written. The filter and camera composition are independent of
accumulated frame count. Native-menu hooks are separate and unchanged.

Offsets are composed in the native camera's local basis. Source translation is
in centimetres and converted to metres; angles are degrees and converted to the
game's radians. The camera lane at offset `0x2C` is preserved: writing that lane
has not been established as a reliable way to produce visible roll in the native
renderer. Head roll instead uses the native projection as its baseline and keeps
the visible FOV, aspect and depth convention. A conservative FOV expansion applies
only to the temporary culling camera so a tilted view does not reveal geometry
discarded for the original unrolled bounds.

The vertex and fragment uniform hooks keep the primary view, view-projection and
inverse view-projection consistent with the roll transform. Matching is restricted
to the primary slot-0, `0x850`-byte block and the exact active view-projection;
mirror and auxiliary blocks remain unchanged. See `CAMERA_IMPLEMENTATION.md` for
the matrix and scope details. Tracking is restricted to the occupied vehicle's cab view and
the foreground game. Menus, chase view and on-foot views retain their original
camera.

The render hook owns no VR session, swapchain, eye buffer, headset, device or
OpenXR object. It does not load any VR runtime or any other game mod. Native
function fingerprint research was adapted under its MIT license from the public
camera reference below; it is an independently built desktop integration.

## Supported executable

- App: Dirt Town, full Steam app **5275590**.
- Build: **27140130**.
- SHA-256: `2c00bcf74f0c00ba3afa26fb5290cf8ffe9e77e64d12885ad0e3b2d5cff731ee`.
- Verified layout evidence: camera mode `Sim+0x33EE0`, active vehicle index
  `Sim+0x1506C`, player mode `Sim+0x15070`; cab mode is `1`, seated player mode is `2`.
- The implementation also validates normalized SHA-256 fingerprints of the
  renderer, projection function, both uniform upload functions and two gameplay
  callers, and checks their call relationships. Matching a filename alone is
  insufficient.

Future game builds deliberately remain disabled until their camera interface is
validated. The game executable is read for verification and is never modified on
disk. The launcher loads only this DLL into the selected, matching Dirt Town
process and waits for a positive initialization event. It does not elevate
permissions, change autostart, or modify system controller configuration.

## Tracking input

The supplied OpenTrack profile uses its native Tobii input, which subscribes to
Tobii's head-pose stream. Output is the documented 48-byte OpenTrack UDP format:
six little-endian IEEE-754 doubles, x/y/z centimetres then yaw/pitch/roll degrees.
The receiver exclusively binds loopback `127.0.0.1:4243`. It is nonblocking and
caps the number of datagrams handled per render. Invalid lengths, nonfinite
numbers and unreasonable values are rejected. No telemetry is transmitted.

Every gameplay render advances tracking. Native UI passes also update tracking
for menu status, using one shared clock that accounts each elapsed interval
once. Missing UI passes no longer hold a camera pose for 250 ms. A gap longer
than 100 ms starts with a 1/60-second smoothing step, while packet age continues
to use real time. There is no accumulated catch-up interval. The first sample
establishes neutral; F9 requests a new neutral. Gain, dead zone, rotation limits
and optional translation are configurable. Missing UDP packets or disabling
tracking cause the offset to decay toward the game camera. A sender that keeps
transmitting its last pose while the physical tracker loses the user's face
cannot be identified as stale by this packet format alone.

The earlier application settings forced `gains[5]` to zero, and `CameraOffset`
omitted roll even though the UDP decoder and pose filter already handled it.
Version 0.2.3 removes both omissions, retains roll throughout the provider path,
and applies it in the desktop renderer. The existing centering, jitter filter,
smoothing, timeout return and tracking toggle cover all three rotation axes.

This build provides head look, including roll. It does not provide independent
gaze, gaze selection, or modified game aiming/interaction rays. The new roll path
still requires a live Windows game/Tobii test; source-level and automated checks
alone do not establish its behavior on the user's hardware.

## Live controls and input bindings (0.2.3)

The panel uses the game's native UI functions from the exact full-build SDK
profile. It verifies 23 UI entry points, the main-menu Quit call branch, and the
unique ImGui Render signature after the complete executable hash passes. The
Tobii entry is attached to the native Settings button shared by the main and
in-session Escape menus. This uses the verified native button function and its
Settings label, with the caller constrained to the verified game text section
and a valid UI context; no unverified pause-menu RVA is introduced. Entry
insertion is deduplicated per frame/context, and the verified main-menu Quit
call remains a fallback. The panel is separate from the built-in CAMERA section;
no verified extension point for appending to that section was found.

The optional cursor hook uses the SDK's two unique mouse-focus/grab signatures
and cross-checks their branch target and SDL thunk. It clears the focus bit only
at the exact gameplay mouse-mode call site while this panel is open. The game
then performs its own relative-mouse switch. Other window-flag callers and
controller input remain unchanged. If these extra checks fail, open the panel
from the Esc menu instead.

Head control names and documented purposes follow Tobii's Star Citizen guide.
Numeric ranges and the filtering formulas are this mod's implementation; CIG's
proprietary behavior is not claimed. Center Stabilization is a rotational dead
zone in degrees. Position dead zones are three independent distances in cm;
Position - Input Scale multiplies the resulting translation. The retained 0.2.2
defaults are yaw/pitch magnitude 2.00, rotational dead zone 1.00°, jitter width
0.35°, translation enabled with all three position dead zones 0.30 cm, and
focus recentering disabled. Auto Center is off by default. With it on, a stable pose within 3 cm / 3 degrees of neutral is
held for 1.5 seconds, then absorbed with a 5-second exponential time constant.
A deliberate small pose in that region can also be absorbed. Manual recentering
resets the neutral immediately when valid data is available.

**Head Sensitivity Roll** defaults to 1.00×. **Invert roll** and **Roll limit**
appear in advanced controls; the limit defaults to 30° and is bounded to 0–60°.
The signed `roll_gain` INI value stores sensitivity and inversion together,
consistent with yaw and pitch. `roll_limit_degrees` persists the limit. Zero gain
or zero limit disables roll. The panel's live camera-offset readout includes it.

Jitter reduction uses a floating rotational dead band at every viewing angle,
before applying sensitivity. Its default width is 0.35 physical degrees; zero
restores the previous behavior. The retained target moves by the excess once
motion exceeds this width. Successive small intentional movements accumulate,
so slow continuous turns still work. Retention resets on recentering, entering
the neutral zone, lost/disabled tracking, or changing the width. There is no
timed pose hold or spike-confirmation gate. Large tracker outliers are not
classified by this filter.

The optional Steady view preset sets yaw/pitch magnitude to 1.5x, center and
jitter widths to 0.5 degrees, and smoothing to 120 ms. It disables leaning,
automatic centering and focus recentering. Roll sensitivity, bindings, inversions, limits,
network settings and other position settings are preserved.

Keyboard chords are observed with GetAsyncKeyState. Joystick buttons and hats
are read through DirectInput8 with background, nonexclusive access. All DirectInput
initialization, enumeration and reads run on a worker. The UI consumes a completed
immutable snapshot through a nonblocking try-lock and keeps its previous snapshot
if publication is busy. A driver read never holds that publication lock. Snapshots
older than 250 ms clear controller actions; release is required after recovery.
Keyboard reads remain immediate on the UI thread even if a driver stalls. Bindings use
the saved instance GUID, not enumeration order. Healthy devices are not
re-acquired repeatedly. Disconnect/reconnect and focus transitions require a
release before a binding can fire. Interactive capture reserves left-click for
the panel's own controls; keyboard, modifier chords, extra mouse buttons, stick
buttons and hats can be captured. No keys are injected or consumed; assigning a
button here does not remove an existing game or Gremlin action from that button.

The runtime serializes published input, filter and settings access. The controller
worker never takes the runtime mutex. A separate writer
debounces edits and atomically replaces only this mod's INI, keeping one
pre-panel backup. Save status distinguishes an active edit from an edit saved
to disk. It does not write Dirt Town's bindings.toml, OpenTrack profiles, or
controller configuration.

Older settings files without `tracking/defaults_revision` are parsed normally
with revision 0. A separate one-time migration applies only the designated
0.2.2 values, retains the sign of yaw/pitch gains, and preserves every binding
and all unrelated tracking/network properties. Revision 1 is serialized with
the updated profile. The writer preserves the current INI as
`DirtTownTobii.ini.pre-0.2.2.bak` before the update; the runtime does not perform
that file operation in a rendering callback. Later profile changes are not
migrated again. Fresh profiles and Reset tracking settings use the same default
values; the optional Steady view preset retains its distinct tuning.

The roll update does not advance the defaults revision. An existing 0.2.2 INI
with revision 1 gets missing `roll_gain` / `roll_limit_degrees` values from the
defaults (1.00 / 30) without rerunning the requested-defaults migration. Explicit
roll settings, including zero and negative gain, are retained through parsing and
saving. Reset tracking settings restores roll defaults along with the other
tracking settings and keeps key bindings.

Event logging also uses a background worker. Render callbacks append to a
bounded 256-record queue using try-lock; they never open, write or flush a log
file. Under contention or saturation, records can be dropped and a count is
reported later. This intentionally avoids delaying a frame to preserve a log.

## Reference sources

1. [DirtTown-ModLoader](https://github.com/masterknack/DirtTown-ModLoader), MIT,
   commit `49344c4e64e2dc19a3f05d0e90328f35616d67ed`.
   Its `src/hook/world_hud_hook.cpp`, `src/hook/state.hpp` and
   `src/hook/script_host.cpp` document the full-game camera and player layout,
   SHA-256 and camera-mode enum. The public SDK exposes camera reads; the render
   adapter in this project supplies the camera write functionality.
2. [Native camera research](https://github.com/ecke101/dirttown-vr-mod), MIT,
   commit `20c27983a4f9108086aea737054da3559f1773e7`.
   Function fingerprints, the PE resolver approach, native camera layout,
   gameplay call sites and uniform-layout research inform the desktop adapter.
   No VR session, stereo rendering or VR runtime is included. The original license is retained in
   `licenses/CameraResearch-MIT.txt`.
3. [OpenTrack 2026.1.0](https://github.com/opentrack/opentrack/releases/tag/opentrack-2026.1.0).
   `tracker-tobii`, `proto-udp`, `logic/main-settings.hpp` and
   `options/globals.cpp` were checked for the Tobii input, packet and profile
   definitions. OpenTrack itself is downloaded separately from its author.
4. [OpenTrack UDP protocol](https://github.com/opentrack/opentrack/wiki/UDP-Protocol).
5. MinHook 1.3.4, vendored from DirtTown-ModLoader with its local trampoline fix.
   Source and BSD license are included in `third_party/minhook`.
6. [Tobii's Star Citizen settings guide](https://help.tobii.com/hc/en-us/articles/360016498378-Star-Citizen)
   and [Camera Boost guide](https://help.tobii.com/hc/en-us/articles/24508023042705-Camera-Boost-in-Star-Citizen).
7. [DirectInput cooperative access](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee417921(v=vs.85))
   and [device instance identifiers](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/ee416610(v=vs.85)).

The package also includes the LLVM runtime license for the statically linked
C++ runtime used by the supplied Windows binaries.
