# Build and validation record

## Current release: 1.1.4

The startup log now records `Game build: <number>` before settings, tracking
and camera initialization. The number is the installed Steam appmanifest's
direct `AppState/buildid`, matched to the running game's installation. Missing,
invalid or ambiguous metadata produces `Game build: unknown` without blocking
startup. This diagnostic does not change camera compatibility checks.

### 1.1.4 checks

- The portable Steam build detection suite passed **32 checks**, covering the
  correct installation/app, nested executables, direct versus target/depot build
  numbers, full-game/demo separation, and malformed or oversized manifests.
- Native test compilation passed with `-Wall -Wextra -Werror -pedantic`.
- The Windows x64 test executable, launcher and DLL compiled successfully.
- The default INI, tracking, bindings, camera and UI implementation are unchanged.

The Windows game and Windows test executable were not run here. Only the
targeted build-number suite was executed for 1.1.4; older test results below
remain historical. `BUILD_RECEIPT.json` records the source and binary hashes.

## Historical 1.1.3 validation

### Escape-menu placement fix

The user's 1.1.2 screenshot shows Tobii overlapping **Leave Site**. The early
Settings-row insertion claimed the per-frame/context deduplication slot before
the final verified Escape row, and a later fixed-position native button occupied
that space. Version 1.1.3 appends Tobii after **Open Dumps Folder** on build
**27184849**, preserving the native button positions.

Camera profiles, tracking logic, Steam launch/session behavior, settings and
bindings are unchanged. Verification for this small change is limited to the
targeted UI regression suite and a Windows build; the full 12-suite record
below belongs to **1.1.2**, not a fresh 1.1.3 run.

### 1.1.3 checks

- The targeted native UI regression suite passed **129 checks**.
- The Windows x64 syntax check passed with `-Wall -Wextra -Werror`.
- The Windows x64 **EXE and DLL cross-build passed**, exit code **0**.
- An independent read-only source review found no material issues.

These checks do not constitute a fresh run of all 12 suites or execution of
the Windows game. The versioned `BUILD_RECEIPT.json` records source/binary
hashes and verification scope.

### Live-test limits

The screenshot confirms the earlier 1.1.2 overlap. Live post-fix Windows game
and tracker testing was not available, so it does not establish corrected
on-screen placement in 1.1.3.

## Historical 1.1.2 validation


Version 1.1.2 adds camera and native Tobii panel profiles for Steam build
**27184849**, retaining **27140130**. Camera fingerprints, call operands and
Sim offsets are selected as one coherent profile; native UI/cursor profiles
remain tied to their known executable identities. Steam launch/session behavior,
settings values, binding format and OpenTrack profiles are unchanged.

### Source checks

The new native UI profile uses DirtTown-ModLoader commit
[`2b103dc8e26f9a209c84fc4f4c4b103bef62deaf`](https://github.com/masterknack/DirtTown-ModLoader/tree/2b103dc8e26f9a209c84fc4f4c4b103bef62deaf).
The camera profile uses ecke101's camera research commit
[`50b07c797ac50411b4b8cdc9c1d46d8120bea439`](https://github.com/ecke101/dirttown-vr-mod/tree/50b07c797ac50411b4b8cdc9c1d46d8120bea439).
Independent source comparison matched all 11 camera size/hash/mask entries,
all 49 old/new UI targets/calls and all four cursor patterns to those pinned
sources.

### 1.1.2 automated verification

All **12 portable suites passed**. The ten suites outside the
camera resolver used `-O2 -std=c++20 -pthread -Wall -Wextra -Werror -pedantic`.

| Native suite | Result |
|---|---|
| Tracking | 368 checks passed |
| UDP-to-camera integration | 294 checks passed |
| Combined tracking input | 68 checks passed |
| FreeTrack | 118 checks passed |
| Settings | 235 checks passed |
| Hotkeys | 53 checks passed |
| Tracking clock | 38 checks passed |
| Asynchronous input | 44 checks passed |
| Launcher options/quoting | 82 checks passed |
| Launcher session | 17 checks passed |
| Camera/resolver | Passed; cases below |
| Native UI profiles | 117 checks passed |

The camera suite passed composition, desktop roll/inverse/view matrices,
aspect/depth preservation, primary/mirror routing, culling and 10,000-frame
no-drift tests. Resolver coverage includes coherent 27140130/27184849 profiles
and Sim layouts, unrelated build changes, relocation, all four call edges,
mixed/ambiguous profile rejection and invalid inputs.

The native UI suite covers profile bytes/bounds, unknown and mixed builds,
Render-signature uniqueness, cursor call/branch mismatches, optional Escape
fallback failure and menu-entry deduplication.

The **Windows x64 EXE, DLL and all 12 Windows test executables compiled
successfully**, with build exit code 0. Import inspection found normal
Windows/UCRT imports only and no external compiler runtime dependency.
The Windows test executables were **compiled, not run**. The versioned
`BUILD_RECEIPT.json` records final source/binary hashes and test scope.

### Live-test limits

The Windows game and physical tracker were unavailable. This release does not
claim a live test of the new Tobii button, camera movement, cursor interaction
or arbitrary future game builds. Portable profile tests and upstream agreement
do not replace those checks. Earlier user confirmation belongs to 1.1.0, not
to this newly ported profile.

## Historical 1.1.1 validation

The following results and original-profile restrictions describe 1.1.1, before
the 27184849 camera and UI profiles were added in 1.1.2.

### Game startup and optional tracking

The launcher starts Steam's supplied game command before checking the adjacent
tracking DLL or attempting mod initialization. If the DLL is missing, loading
fails or the camera resolver rejects the game, the failure is logged as tracking
unavailable. The game remains running without a blocking mod-error popup, and
the wrapper retains its game-lifetime wait and the game's exit code.

The old whole-executable SHA-256 gates are removed from launcher startup and
camera loading. Runtime PE checks, masked camera-function fingerprints and
required call relationships remain prerequisites for camera activation.

The native UI still requires its original known executable profile because it
uses fixed RVAs. Another profile can use camera tracking and saved bindings
when camera validation succeeds, with the native panel disabled. Its settings
can be edited in the mod INI while the game is closed.

### 1.1.1 automated verification

All **11 native test suites** executed on Linux and passed:

| Native suite | Result |
|---|---|
| Tracking | 368 checks passed |
| UDP-to-camera integration | 294 checks passed |
| Combined tracking input | 68 checks passed |
| FreeTrack | 118 checks passed |
| Settings | 235 checks passed |
| Hotkeys | 53 checks passed |
| Tracking clock | 38 checks passed |
| Asynchronous input | 44 checks passed |
| Camera/resolver | Passed; compatibility and no-drift cases below |
| Launcher options/quoting | 82 checks passed |
| Launcher session | 17 checks passed |

The camera/resolver suite passed cases with altered PE timestamps, unrelated
byte changes and relocated verified functions, together with the existing
negative cases and 10,000-frame no-drift coverage. These checks verify resolver
behavior under those changes; they do not substitute for testing the user's
updated game executable.

The portable launcher-session suite covers game-start ordering, optional mod
failures, diagnostic failure, retaining the game-lifetime wait and returning
the game's exit code. These are session-logic tests, not execution of the
Windows process/injection APIs.

The **Windows x64 EXE, DLL and all 11 Windows test executables compiled
successfully** with build exit code 0. Import inspection found only system
imports, with no external compiler runtime dependency. The Windows test
executables were **compiled, not run**: this environment has neither Windows
nor Wine. Live Windows/game/tracker behavior therefore remains outside these
automated results.

### Evidence and limits

No copy of the user's updated game executable was supplied. This change is not
an assertion that its camera code passes, that the updated game was run here,
or that every future update is compatible. The user-confirmed Steam workflow
below belongs to **1.1.0**, before the reported game update.

The release receipt, `BUILD_RECEIPT.json`, identifies the source/binary hashes
and the tests executed for its stated version. Only results explicitly marked
**1.1.1** establish that release's automated verification; all result counts
under historical headings below apply to those older versions. The ZIP's
checksum is in its accompanying `.sha256` file.

The relevant checks cover launching independently of optional tracking,
retained process/exit handling, rejection of incompatible camera fingerprints
and call relationships, original-profile UI gating, and existing input/camera
behavior. Source and portable test results cannot replace a live test against
an updated proprietary game executable. Windows-only API execution and actual
tracking on that updated game must be reported separately when performed.

## Historical 1.1.0 validation — 2026-12-06

### User-confirmed Steam startup

The testing user confirmed that the complete separate SteamTest package works
from the normal Steam launch workflow on 2026-12-06. That package combined the
0.2.5 launcher and unchanged 0.2.4 dual-input DLL. Version 1.1.0 retains that
launcher/tracking behavior and updates current version labels and documentation.

The checked source comparison found only the launcher's display banner changed
from the accepted SteamTest launcher. Its argument helper is identical. The DLL
source matches the tested dual-input source except startup/serialized-INI version
labels. The defaults revision and legacy migration logic remain unchanged.

The user's confirmation establishes reported successful Steam startup on that
system. It does not establish every tracker, vehicle, Steam Overlay or Cloud
combination. This build environment did not run the Windows-only API tests or
the physical game/tracker session.

### 1.1.0 release verification

The 1.1.0 build included ten test suites, including the
new launcher parser/quoting suite and the existing receiver/camera tests. Native
suites execute on Linux; Windows-specific cases are cross-compiled only.

The 1.1.0 Windows x64 EXE/DLL and all ten Windows test executables built
successfully. All ten native suites executed and passed: tracking (368 checks),
UDP-to-camera integration (294), combined input (68), FreeTrack (118), settings
(235), hotkeys (53), tracking clock (38), asynchronous input (25), camera/resolver
(including 10,000-frame no-drift coverage), and launcher options/quoting (82).

The launcher tests cover standalone compatibility, the positional Steam game
command, opaque forwarded flags, paths with spaces/Unicode, empty arguments,
embedded quotes, trailing backslashes, invalid option combinations and Windows'
command-line length limit. Windows builds also include CommandLineToArgvW
round-trip cases.

The 1.1.0 package was checked for ZIP integrity, root-level EXE/DLL/INI and
per-file SHA-256 hashes. Use the current README/START-HERE Steam instructions
for installation; these historical checks do not change the current workflow.

## Historical 0.2.4 validation

The following results describe the previously local 0.2.4 build prepared on
2026-12-05. Use the current README/START-HERE Steam instructions for installation.

## Change in 0.2.4

The prior mod consumed only OpenTrack's loopback UDP output. A user selecting
**UDP over network** Input and **freetrack 2.0 Enhanced** Output supplied no UDP
packets to the mod, so that configuration could not control its camera even
when tracking worked inside OpenTrack.

This update adds a FreeTrack shared-memory reader and automatic input selection.
It normalizes FreeTrack units to the same pose convention used by UDP, then feeds
the existing filter, controls and six-axis camera adapter. Both sources are
monitored; one active source is retained until it stops updating. Sources are
never added together. A source change recalibrates neutral.

The default tracking values and `defaults_revision=1` are retained. The original
native-Tobii/UDP OpenTrack profile is unchanged. A separate Game Hub profile uses
UDP input and FreeTrack output, with a separate installer. The app ZIP stays
flat, with the launcher/DLL at its top level and optional setup in `setup`.

## 0.2.4 verification

All nine native test suites were compiled and executed successfully on Linux:

| Suite | Result | Scope |
|---|---|---|
| FreeTrack | 118 checks passed | Exact byte layout, processed-pose selection, signs/units, nonfinite/range rejection, float boundary rounding, stale counter, zero/reset/wrap and restart baseline |
| Combined input | 68 checks passed | FreeTrack/UDP pose and camera-adapter equivalence, first-source choice, sticky selection, fallback, smooth neutral change, queued recenter, roll, malformed inactive feed and actual localhost UDP through the new combined receiver |
| Existing tracking | 368 checks passed | UDP decoding, filtering, gains, neutral calibration, jitter/dead zones, timeout and real socket input |
| Existing UDP-to-camera integration | 294 checks passed | Production six-axis adapter, roll projection/uniforms, units/gains, optics, no drift and packet-loss return |
| Settings | 235 checks passed | Existing INI parsing, migration, defaults, bindings, roll settings and saved-value retention |
| Hotkeys | 53 checks passed | Binding parsing and edge behavior |
| Tracking clock | 38 checks passed | Shared UI/render time, smoothing and stall recovery |
| Asynchronous controller input | 25 checks passed | Blocked driver isolation, responsive keyboard/UI, stale input and recovery |
| Camera/resolver | Passed | Camera/roll matrices, inverse/view consistency, optics, mirror routing, culling, 10,000-frame no-drift and pinned executable checks |

The FreeTrack and combined-input suites also passed AddressSanitizer and
UndefinedBehaviorSanitizer. LeakSanitizer was disabled because this hosted
environment's ptrace setup prevents it from running.

The Windows x64 launcher and DLL, plus all nine Windows test executables,
cross-compiled successfully with LLVM-MinGW. The final FreeTrack Windows test
also compiled with warnings treated as errors. Its Windows-only cases exercise
real named mappings/mutexes, startup in either order, producer exit/restart,
nonblocking mutex contention, recovery after a long rendering pause, and
FreeTrack through the combined receiver while the UDP port is occupied.
Those Windows-only cases were **compiled, not executed**: this environment has
no Windows runtime or Wine. The mock publisher refuses to overwrite an existing
FreeTrack mapping or mutex, so running these tests cannot replace a live
OpenTrack stream.

Binary import inspection found Windows system libraries only; no extra compiler
runtime or FreeTrack client DLL is required. The app package is checked for
archive integrity, top-level launcher layout and exact per-file SHA-256 hashes.

Independent review verified the released OpenTrack ABI and conversion rules,
read-only mapping access, bounded polling, source arbitration, recenter behavior
and UDP regression scope. Review found and corrected a needless reconnect delay
after a long renderer pause and float rounding at the +/-360-degree boundary.
Historical 0.2.3 results below are retained as prior evidence.

## Live validation boundary for 0.2.4

No physical Tracker 6 / Game Hub / Dirt Town session has been run in this
build environment. Source inspection and automated tests can establish ABI,
conversion, freshness and arbitration behavior; they cannot establish the
complete hardware/software chain or an on-screen result in the user's game.

OpenTrack's frame counter shows that its output is publishing. OpenTrack may
keep publishing a held pose after losing an upstream tracker. The mod does not
infer face presence or identify that hidden upstream loss from FreeTrack.

The historical receiver test checklist remains useful after installing with
the current Steam instructions:

1. Start the separately installed release through Steam, with OpenTrack running.
2. With the existing native-Tobii/UDP setup, verify tracking and the source
   status, yaw/pitch/roll, lean, recenter and toggle behavior remain working.
3. With the Game Hub setup, verify OpenTrack's raw and game values change, use
   **freetrack 2.0 Enhanced** Output, and confirm the mod reports **FreeTrack**.
4. Verify yaw/pitch/roll and leaning directions. Compare a matching pose across
   transports, using 1:1 gains for a protocol comparison. Do not mistake Game
   Hub's own gains/filtering for a receiver unit-conversion error.
5. Stop the active OpenTrack output and check the normal return to neutral.
   Restart it and verify recovery. If switching to a different live transport,
   verify neutral is recalibrated without combining both sources.
6. Check all recenter/toggle bindings and saved settings. Restart the game to
   verify persistence and the selected source status.

The reader itself does not modify OpenTrack's registration or controller setup.
OpenTrack's own FreeTrack output may update its standard client registration.
A matching Windows session and sufficient shared-memory access are required.

## Historical 0.2.3 validation

The following record describes the earlier roll update and its tested binaries.
The camera/roll implementation remains the basis of the 0.2.4 camera path.

### Roll defect and repair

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

### Checks completed for 0.2.3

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

### Windows build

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

In 0.2.3, the loader required the exact executable hash for full Steam build
**27140130**. That whole-file gate was later removed from the launcher and
camera path in **1.1.1**. Camera verification still checks both uniform upload
functions and the View builder, including the renderer's branch to it. The
optional native menu retains its separate known-profile verification.

### Live validation boundary

No Windows game process or Tobii hardware is available in the build environment.
The checks above do not establish that the native hooks produce the expected
on-screen result in the user's game.

The earlier **0.1.0 camera path** was reported working by a tester after starting
Tobii Experience and matching the launcher's permissions to elevated Steam.
Later wandering/freezing reports motivated the retained 0.2.1 tracking-clock,
controller-worker and asynchronous logging changes. Those reports do not
constitute live validation of this new roll path or proof that every earlier
freeze cause has been resolved.

The historical roll-validation scenarios remain useful with the current release:

1. Install into a separate folder using the current Steam instructions and
   keep the already working OpenTrack profile.
2. Start the game through Steam, enter a vehicle's cab, hold the head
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
