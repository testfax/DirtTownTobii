# Build and validation record

Package: **DirtTownTobii 0.2.3**. Prepared **2026-12-05**.

## Roll defect and repair

The previous application settings explicitly set roll gain to zero, and the
renderer provider omitted the sixth rotation channel. The OpenTrack profile,
UDP decoder and pose filter already handled roll. This establishes a code-level
reason that head tilt could not affect the camera in 0.2.2.

The update removes both omissions, persists signed roll gain and its limit,
adds the live controls, and applies roll through a desktop projection plus
matching primary view uniforms. The native camera lane at `0x2C` is preserved;
writing that lane alone was not established as a functional render path.

The new settings default to **1.00x** roll and **30 degrees** of maximum tilt.
A revision-1 INI is not migrated again: existing bindings, sensitivities, inversion,
filter values and other settings survive. The earlier requested defaults remain.

## Checks completed for 0.2.3

| Suite | Result | What it establishes |
|---|---|---|
| Tracking | 368 checks passed | Production UDP/filter behavior, neutral calibration, gains, limits, smoothing, timeout, translation dead zones, auto-center and jitter reduction |
| Settings | 235 checks passed | Signed roll gain and limit parsing/save, inverted-zero persistence, old profiles gaining missing defaults, revision-1 choices retained, malformed values, binding preservation and preset scope |
| UDP-to-camera integration | 294 checks passed | Real localhost packets through the production decoder/filter and shared six-axis provider into roll projection and matched primary view uniforms; gain, degree/radian units, inverse consistency, optics, no drift and packet-loss return |
| Camera/resolver | Passed | Signed roll, native reference view, aspect-correct projection, depth/optical preservation, inverse matrices, exact uniform routing, unchanged mirror/other bytes, conservative culling bounds, invalid inputs, all required function fingerprints and call-graph checks |
| Camera memory/undefined behavior | Passed | Camera/resolver suite under AddressSanitizer and UndefinedBehaviorSanitizer, including 10,000 repeated compositions |

The tracking, settings and integration suites compiled with C++20,
`-Wall -Wextra -Werror -pedantic`, and executed on Linux. The camera/resolver suite
also used those warning settings and sanitizers. Leak checking was disabled for
the sanitizer run because the hosted environment uses ptrace.

The integration test now uses the same `camera_offset_from_tracking` adapter as
the renderer provider. It verifies an actual nonzero UDP roll at the final matrix
and primary uniform stage, rather than merely checking a successfully decoded
roll value. This covers the omitted hand-off that allowed the earlier defect.

An independent code review checked the native view convention, multiplication
order, renderer dimensions, View buffer offsets, pinned code fingerprints,
thread-local render scope, mirror routing and per-target hook cleanup. The
native projection camera retains 32-byte alignment.

## Windows build

The launcher EXE, camera DLL and all seven Windows test executables successfully
cross-compiled with LLVM-MinGW using `build_cross.py --tests`. The Windows test
executables were **compiled, not executed**, in this environment. Import checks
found Windows system libraries only; no separate compiler runtime is required.

The app package contains the compiled x64 launcher/DLL, settings, short guide,
one-time OpenTrack setup and license notices. It has no enclosing directory or
nested archive. Source, tests and build tools remain in the repository, which
also includes the EXE/DLL at its top level. `SHA256SUMS.txt` in the ZIP identifies
its contents. The repository provides the archive checksum in
`downloads/DirtTownTobii.zip.sha256`.

The packaging cleanup keeps the exact tested 0.2.3 EXE/DLL bytes. Archive
structure, setup-script relative paths and each manifest hash are verified;
gameplay tests are not repeated for this layout-only change.

The loader continues to require the exact executable hash for full Steam build
**27140130**. Camera verification now also checks both uniform upload functions
and the View builder, including the renderer's branch to it. The optional native
menu performs its own verification. Missing optional UI support leaves the
camera and keyboard path available, with the reason recorded in the log.

## Live validation boundary

No Windows game process or Tobii hardware is available in the build environment.
The checks above do not establish that the native hooks produce the expected
on-screen result in the user's game.

The earlier **0.1.0 camera path** was reported working by a tester after starting
Tobii Experience and matching the launcher's permissions to elevated Steam.
Later wandering/freezing reports motivated the retained 0.2.1 tracking-clock,
controller-worker and asynchronous logging changes. Those reports do not
constitute live validation of this new roll path or proof that every earlier
freeze cause has been resolved.

For the first live 0.2.3 check:

1. Close Dirt Town; replace only the launcher and DLL, retaining the current INI
   and already working OpenTrack profile.
2. Start the game through the launcher, enter a vehicle's cab, hold the head
   upright facing forward, and recenter once.
3. Tilt toward each shoulder. Check that roll follows, does not change zoom, and
   remains stable when looking sideways or up/down. Recenter should make the
   current upright pose neutral; toggle-off should ease back to the stock view.
4. Check mirrors, lighting and visible geometry near screen corners, including
   after a window-size change. Check Roll sensitivity, inversion and limit;
   restart to confirm saved values remain.

After the first successful roll projection and matched primary view upload,
`DirtTownTobii.log` records that both stages were reached. This distinguishes an
actual hooked render path from merely receiving a roll value in the panel.

Native menu layout/scrolling, every vehicle, all game interactions and all
controller hardware remain subject to live testing. The mod changes the rendered
view; separate world-space aiming/picking rays are not modified. Independent eye
gaze and a native vehicle-forward reset are not implemented by this update.
