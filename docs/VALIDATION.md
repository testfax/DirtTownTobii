# Build and validation record

Package: **DirtTownTobii 0.2.2**. Prepared **2026-12-05**.

## Live result already reported

A tester confirmed that **0.1.0 camera tracking works in Dirt Town**. The
launcher verified full Steam build **27140130**. An initial module-enumeration
failure reported Windows error 5; rerunning the launcher as administrator to
match elevated Steam resolved it. Tobii Experience was also started for the
OpenTrack head-pose input.

That confirms the earlier camera/input path on that test setup. It does not
establish that the new 0.2.1 stability changes have been exercised in the real
game. After the 0.2.0 update, the tester reported random camera movement and
intermittent freezing/resumption. Turning tracking off stopped the unwanted
movement. No live pose recording or frame trace was available to establish the
complete cause.

## Earlier stability changes retained from 0.2.1

Code review identified two concrete blocking/timing risks in 0.2.0: DirectInput
reads occurred in the UI/render callback, and the renderer could wait 250 ms for
a UI update before advancing tracking itself. Independently timed UI/render
steps could then cause a catch-up movement. Version 0.2.1 moves controller reads
off the render thread, advances tracking on every gameplay render, and uses one
clock with bounded stall recovery. Logging was also moved off render callbacks.
The filter now suppresses small rotational changes around any held viewing
angle, and the Steady view preset supplies conservative optional tuning.

These changes eliminate the identified code paths. The reported hardware
freeze/jump behavior still requires a live retest; it is not claimed solved by
cross-compilation or synthetic tests alone.

## Version 0.2.2 changes

The release updates the defaults and applies them once to older INI
files while preserving key bindings, inversion and unrelated settings. A
separate backup preserves the pre-update INI. The defaults revision is persisted
so later user tuning survives startup; Reset tracking settings uses the new
values.

The native Tobii entry is now attached beside Settings in the in-session Escape
menu and the main menu. It reuses the existing verified native button ABI,
validates that the caller belongs to the game's text section and that the UI
context is usable, and deduplicates insertion per frame/context. The existing
Quit callsite remains a fallback. No guessed pause-menu address is added.

## Version 0.2.2 checks completed

| Suite | Result | What it establishes |
|---|---|---|
| Tracking | 368 checks passed | Production UDP/filter behavior with the new defaults, including centering, limits, smoothing, position dead zones, auto-center and jitter reduction |
| Settings | 194 checks passed | Parsing and persistence, migration of only the designated fields, preserved device GUID bindings and inversions, unrelated settings retained, migration applied once, later edits surviving serialization/reload, and future defaults revisions not downgraded |

Both suites compiled with `-Wall -Wextra -Werror -pedantic` and executed the
portable production code on Linux. The native menu object also independently
cross-compiled with warnings treated as errors. These checks do not run the
proprietary Windows game. The actual Escape-menu placement and its interaction
with the running game require a live check.

## Previous release: 0.2.1 portable production-code checks

The results below record the preceding release. The tracking and settings
suites were rerun for 0.2.2 as listed above; the other unchanged suites were not
rerun for this defaults/menu update.

| Suite | Result | What it exercises |
|---|---|---|
| Tracking | 367 checks passed | Real localhost UDP, exclusive bind, malformed packets, centering, limits, inversion, smoothing, timeout, restart, per-axis dead zones, auto-center and all-angle jitter reduction |
| Integration | 270 checks passed | Actual UDP through the production receiver/filter into camera composition; units, preserved optics, baseline camera, no drift, input loss and port ownership |
| Bindings | 53 checks passed | Legacy keys, modifier chords, stable device GUIDs, distinct sticks, buttons/hats, edge detection, release-before-rebind behavior and capture cancellation |
| Settings | 160 checks passed | Legacy migration, full round trips, bounds, malformed/NaN inputs, duplicate bindings, quoted/case-insensitive names, jitter persistence and preset scope |
| Shared clock | 38 checks passed | Interleaved UI/render timestamps, repeated/backward/invalid times, EMA equivalence and bounded recovery after a stall |
| Asynchronous input | 25 checks passed | Blocked controller read while 1,000 UI polls complete; responsive keyboard/capture, stale-state expiry, release on recovery and nonblocking destruction |
| Camera/resolver | Passed | Local camera composition, byte identity at zero offset, optics/padding preservation, malformed PE rejection and 10,000-frame no-accumulation check |

The preceding tracking implementation also passed AddressSanitizer and UndefinedBehaviorSanitizer.
Leak checking was disabled because the hosted environment uses ptrace. These
tests execute portable production logic on Linux; they do not execute the
proprietary Windows game or substitute for a live input/UI test.

The unchanged OpenTrack 2026.1.0 profile and its six-double UDP wire format were
reviewed against the released source. The existing installer was reviewed
statically; its Windows/PowerShell execution has not been validated here.

## Build boundary

The package contains Windows x64 launcher/DLL binaries and complete source.
The build scripts use MinGW-w64 or LLVM-MinGW and link the C++ runtime statically.
Windows input support uses DirectInput nonexclusively; it does not create a
virtual device or alter controller axes/mappings. No VR runtime is used.

The 0.2.2 Windows x64 launcher, camera DLL and all seven test executables
successfully cross-compiled with LLVM-MinGW using `build_cross.py --tests`.
The Windows test executables were compiled, not executed here. Imported DLLs
are Windows system libraries; no separately installed compiler runtime is
required. The asynchronous logger's earlier review established bounded enqueue
behavior with no file I/O or blocking waits in its producer.

The launcher and camera hook require the exact supported game executable hash.
The added native panel verifies its own UI signatures separately. If optional
UI verification fails, the camera path and keyboard bindings remain available;
the failure is recorded in **DirtTownTobii.log**.

`SHA256SUMS.txt` inside the downloadable ZIP identifies its exact binaries and
source files. The repository provides the ZIP checksum in
`downloads/DirtTownTobii.zip.sha256`; the manifest is not a repository-root file. A successful cross-build establishes that the Windows programs
compile; it does not establish that their native UI calls work in the game.

## Still requires live validation in 0.2.2

- Opening **Esc → Tobii** beside **Settings** during a game session, the main-menu
  entry, and the **Ctrl+F8** panel; native layout, scrolling and automatic mouse
  release/restore at the test display resolution.
- Confirming the one-time defaults update, its pre-update backup, and preservation
  of existing key bindings; changing settings afterward and checking that the
  saved values survive another start.
- Capturing keyboard/modifier and physical VIRPIL button/hat bindings while other
  devices and Gremlin remain active.
- Default-enabled leaning and optional auto-center feel in individual vehicles.
- Whether the reported freezes and camera jumps cease with the new timing,
  controller worker and updated default values on the actual hardware.
- Camera alignment with native world interaction/aiming rays, which this mod
  does not rewrite.

The first 0.2.2 check should use the already working OpenTrack profile and keep
the game paused while assigning buttons. Watch for the panel's **Saved** status
before exiting. Report the launcher output and **DirtTownTobii.log** if the
panel or bindings fail.

## Interpretation of Star Citizen control names

The applicable head-control labels and documented purposes were checked against
[Tobii's Star Citizen guide](https://help.tobii.com/hc/en-us/articles/360016498378-Star-Citizen).
The guide does not disclose Star Citizen's numerical response curves or its
auto-center algorithm. This mod uses explicit multipliers, degrees and
centimetres with its own tested response behavior. Eye/head Input Mix and gaze
Camera Boost are not implemented by the head-only input path.

Auto-center is disabled by default. When enabled, a steady posture within
3 degrees and 3 centimetres per axis of neutral begins adapting after 1.5 seconds, with a
five-second time constant. An intentionally held small movement inside that
region can also be absorbed; movements outside it are preserved.
