# Implementation and compatibility

## Steam launch integration in 1.1.4

The supported startup workflow is Steam's normal Play button or desktop game
icon, with the quoted path to this launcher followed by `%command%` in the
game's Launch Options. See the README for installation steps.

`launcher_options.hpp` recognizes the positional `dirttown.exe` as the boundary
between launcher switches and game arguments. It forwards all subsequent
argument values with Windows CRT quoting, including empty values, quotes and
trailing backslashes. This preserves parsed values, not raw command formatting.
The supplied executable still has to be an existing `dirttown.exe` path. The
old whole-file SHA-256 gate is no longer a prerequisite for creating the game
process.

The Steam branch calls `CreateProcessW` directly with the explicit game path,
a writable command line, the inherited environment and the captured Steam
working directory. It never changes the directory to the mod folder or calls
the Steam game URI. The EXE, DLL, mod INI and logs resolve beside the mod files.
This preserves the game's normal launch context while keeping each separately
extracted mod copy's configuration independent. Game creation occurs before
checking the optional tracking DLL or attempting mod initialization.

A missing DLL, injection/loading failure, rejected camera profile or other
optional mod-startup failure is logged as tracking unavailable. It does not
terminate the already running game, display a blocking mod-error popup, or
replace the game's exit code with a mod error. The Steam wrapper continues
waiting for the game and returns the game's exit code. An invalid executable
path or an actual CreateProcess failure is a game-launch failure, not this
optional-tracking fallback.

A bounded loader-readiness check handles startup before Windows' loader modules
are visible. A per-game named mutex serializes the already-loaded check and
DLL injection, including nested launchers from the legacy standalone path.
The mutex is released before waiting for the game's lifetime. A DLL that was
already present is not treated as fresh proof that its camera hook initialized;
the launcher directs the user to the DLL log for its status.

Steam mode minimizes its newly created launcher console after the optional
tracking attempt, including when tracking is unavailable, and retains
the game process handle until exit. It does not pause for Enter after the game
ends. `CREATE_NO_WINDOW` prevents a console-subsystem game from sharing the
launcher's console; Windows ignores this flag for GUI-subsystem games.
Startup diagnostics append to `DirtTownTobii-launcher.log` beside the launcher.

The legacy standalone and attach command-line paths remain for compatibility,
but they are not the normal installation/startup instructions. Clear the Steam
Launch Option before returning to an older standalone launcher or deleting the
referenced mod folder; otherwise Steam will still invoke that configured copy.

## Native desktop camera

The camera integration uses four hooks: the native world-rendering function,
projection function, vertex uniform upload and fragment uniform upload. The
world-rendering hook checks the return address against two verified gameplay
rendering call sites, reads the camera profile's camera mode and occupied-vehicle
state, and applies a head offset to a 56-byte local copy of the renderer's camera
argument. The renderer is called exactly once. The stored game camera and game
inputs are not written. The filter and camera composition are independent of
accumulated frame count. Native-menu hooks are separate and require a matching known executable/UI
profile for Steam build 27140130 or 27184849.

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

## Game and camera compatibility

The target is the full Windows x64 Steam game, app **5275590**. Version 1.1.4
includes camera and native UI profiles for **27184849** and retains **27140130**.
The game-first launch behavior introduced in 1.1.1 is unchanged: neither game
creation nor camera resolution requires a whole-executable hash match.

The camera resolver validates PE structure and executable sections, normalized/
masked SHA-256 function fingerprints, and all four required caller-to-renderer,
renderer-to-projection and renderer-to-View-builder relationships. Functions,
call operands and Sim layout must belong to one coherent profile. Missing,
ambiguous or mixed profile matches reject camera activation.

| Camera state | Steam 27140130 | Steam 27184849 |
|---|---|---|
| Camera mode, cab = 1 | `Sim+0x33EE0` | `Sim+0x345C0` |
| Active vehicle index | `Sim+0x1506C` | `Sim+0x152EC` |
| Player mode, seated = 2 | `Sim+0x15070` | `Sim+0x152F0` |

NativeCamera remains 56 bytes. Renderer dimensions remain at `0x140`/`0x144`,
and the View block remains `0x850` bytes, with VP/inverse VP/view at `0`/`64`/`192`.
Runtime read, size and value checks still apply.

Whole-file identity selects the optional fixed-RVA UI profile only:

- **27140130:** `2c00bcf74f0c00ba3afa26fb5290cf8ffe9e77e64d12885ad0e3b2d5cff731ee`.
- **27184849:** `7de2c8575898322ab337147cba25dfff372b83295862123b93fe945a0c8ca140`.

Each UI profile has its own verified native targets, call operands and cursor
patterns. An unrecognized identity skips menu/cursor integration; validated
camera tracking and saved bindings can operate without it. Edit the mod INI
with the game closed when the panel is unavailable.

The 27184849 profiles were ported from the pinned sources below. Live Windows
game/tracker testing was not available; source agreement and portable tests do
not establish on-screen behavior or compatibility with every future update.

The game executable is read for verification and is never modified on disk.
The launcher attempts to load only the adjacent mod DLL into the selected Dirt
Town process. Optional tracking failure leaves the game running. The launcher
does not elevate permissions, change autostart or modify controller configuration.

## Tracking input

Version 1.1.4 retains two OpenTrack outputs selected automatically. The original supplied
profile uses native Tobii input, which subscribes to Tobii's head-pose stream,
and the documented 48-byte OpenTrack UDP output format:
six little-endian IEEE-754 doubles, x/y/z centimetres then yaw/pitch/roll degrees.
The receiver exclusively binds loopback `127.0.0.1:4243`. It is nonblocking and
caps the number of datagrams handled per render. Invalid lengths, nonfinite
numbers and unreasonable values are rejected. No telemetry is transmitted.

The second profile uses Game Hub's UDP input and **freetrack 2.0 Enhanced**
output. The new reader opens `FT_SharedMem` read-only and consumes its 108-byte
FreeTrack heap. Processed pose starts at byte 12: yaw/pitch/roll are floats in
radians and XYZ are floats in millimetres. Inverting OpenTrack's writer means
negating yaw/pitch and converting to degrees, retaining roll's sign, and dividing
translation by ten. Raw fields are not used; the processed pose matches what
OpenTrack would send through UDP. No GameID handshake, registry edits, client
DLL or NPClient loading is required.

The `FT_Mutext` mutex is attempted with zero wait. Duplicate bounded snapshots
and DataID checks reject observed concurrent changes. OpenTrack itself writes
individual fields without this mutex, so its protocol does not provide a
transactionally atomic six-axis frame. The first observed frame establishes
only a counter baseline; zero, reset and wrap are supported. An unchanged heap
is not counted as fresh data and is eventually released so an exited producer's
mapping can disappear. A missing sender is retried without creating a mapping,
which also avoids an elevated game pre-creating an inaccessible object.

The automatic selector feeds one PoseFilter. It keeps the selected source while
it remains live; UDP wins an initial simultaneous tie. Once that source goes
stale, the other live source can take over with a new neutral and a smooth
transition. Sources are never added. A failed UDP bind leaves the independent
FreeTrack input available, and UDP is retried at a bounded cadence. Both paths
share all sensitivity, roll, leaning, recenter and toggle controls.

Every gameplay render advances tracking. Native UI passes also update tracking
for menu status, using one shared clock that accounts each elapsed interval
once. Missing UI passes no longer hold a camera pose for 250 ms. A gap longer
than 100 ms starts with a 1/60-second smoothing step, while packet age continues
to use real time. There is no accumulated catch-up interval. The first sample
establishes neutral; F9 requests a new neutral. Gain, dead zone, rotation limits
and optional translation are configurable. Missing output updates or disabling
tracking cause the offset to decay toward the game camera. A sender that keeps
transmitting its last pose while the physical tracker loses the user's face
cannot be identified as stale by either output format alone. A FreeTrack DataID
heartbeat confirms OpenTrack publication, not physical face visibility.

The earlier application settings forced `gains[5]` to zero, and `CameraOffset`
omitted roll even though the UDP decoder and pose filter already handled it.
Version 0.2.3 removes both omissions, retains roll throughout the provider path,
and applies it in the desktop renderer. The existing centering, jitter filter,
smoothing, timeout return and tracking toggle cover all three rotation axes.

This build provides head look, including roll. It does not provide independent
gaze, gaze selection, or modified game aiming/interaction rays. Source-level and
automated checks do not establish live camera/roll behavior on an updated game
binary that has not been supplied or tested.

## Optional native controls and saved input bindings

The panel uses fixed-RVA native UI functions selected by the known executable
identity for Steam build 27140130 or 27184849. That identity must agree with
the resolved camera profile. It verifies the selected profile's UI entry points,
main-menu Quit call branch and ImGui Render signature. An
unrecognized identity skips these hooks even when camera fingerprints validate.
Camera updates and saved keyboard/joystick bindings remain available when the
camera path initializes; edit the mod INI with the game closed if needed.

On 27184849, the verified Escape-loop caller takes an exclusive path: only
its final **Open Dumps Folder** row can append Tobii. Early Settings and Leave
Site rows do not insert it or claim the per-frame/context deduplication slot.
The game keeps its native button positions, and clicking Settings still closes
the mod panel. Main-menu and 27140130 entry behavior is unchanged.

If the expected 27184849 Escape anchor fails validation, generic Settings-row
insertion is suppressed to avoid the same overlap. The verified main-menu Quit
entry and configured hotkey remain available. Caller/text-section, UI-context
and deduplication checks still apply. The panel remains separate from
Controls → CAMERA.

The optional cursor hook uses the selected profile's mouse-focus/grab signatures
and cross-checks their branch target and SDL thunk. It clears the focus bit only
at the exact gameplay mouse-mode call site while this panel is open. The game
then performs its own relative-mouse switch. Other window-flag callers and
controller input remain unchanged. If only the cursor checks fail while the
native UI itself is verified, open Esc before using the panel. On an unknown
UI profile, the whole native panel is disabled rather than using those addresses.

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

1. [DirtTown-ModLoader](https://github.com/masterknack/DirtTown-ModLoader/tree/2b103dc8e26f9a209c84fc4f4c4b103bef62deaf), MIT,
   commit `2b103dc8e26f9a209c84fc4f4c4b103bef62deaf` supplies the 27184849 native
   UI/cursor profile. Original 27140130 layout/UI research came from
   `49344c4e64e2dc19a3f05d0e90328f35616d67ed`.
2. [Native camera research](https://github.com/ecke101/dirttown-vr-mod/tree/50b07c797ac50411b4b8cdc9c1d46d8120bea439), MIT,
   commit `50b07c797ac50411b4b8cdc9c1d46d8120bea439` supplies the 27184849
   function fingerprints, call relationships and native layout. The original
   27140130 profile came from `20c27983a4f9108086aea737054da3559f1773e7`.
   This desktop adapter includes no VR session or stereo rendering. The license
   is retained in `licenses/CameraResearch-MIT.txt`.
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
