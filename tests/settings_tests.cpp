#include "app_settings.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <vector>

using namespace dirt_town_tobii;

namespace {
unsigned checks = 0;
void require(bool condition, const char* message) {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
void near(double actual, double expected, const char* message) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > 1e-12)
        std::fprintf(stderr, "%s: actual %.17g expected %.17g\n", message, actual, expected);
    require(std::isfinite(actual) && std::abs(actual - expected) <= 1e-12, message);
}
bool contains(const std::vector<std::string>& warnings, const std::string& text) {
    return std::any_of(warnings.begin(), warnings.end(), [&](const std::string& warning) {
        return warning.find(text) != std::string::npos;
    });
}
unsigned action(TrackingAction value) { return static_cast<unsigned>(value); }

void test_legacy_migration() {
    const std::string legacy = R"ini(; Existing 0.1.0 profile
[tracking]
port=4243
enabled=1
yaw_gain=2.5
pitch_gain=2.5
translation_enabled=1
translation_deadzone_cm=0.8
x_gain=-1
[hotkeys]
recenter=120
toggle=121
)ini";
    std::vector<std::string> warnings;
    const auto settings = parse_settings(legacy, &warnings);
    require(warnings.empty(), "valid legacy profile has no warning");
    require(settings.port == 4243 && settings.enabled, "legacy port and enabled retained");
    near(settings.tracking.gains[0], -1, "legacy X sign retained");
    near(settings.tracking.gains[3], 2.5, "legacy yaw retained");
    near(settings.tracking.gains[4], 2.5, "legacy pitch retained");
    require(settings.tracking.translation_enabled, "legacy lean enabled retained");
    near(settings.tracking.translation_deadzone_cm, .8, "legacy scalar position dead zone retained");
    for (double zone : settings.tracking.translation_deadzones_cm)
        near(zone, .8, "legacy scalar migrates to every position axis");
    require(settings.bindings[action(TrackingAction::Toggle)] == *parse_binding("121"), "legacy F10 migration");
    require(settings.bindings[action(TrackingAction::Recenter)] == *parse_binding("120"), "legacy F9 migration");
    require(settings.bindings[action(TrackingAction::Hold)].kind == BindingKind::None, "new hold binding starts unbound");
    require(settings.bindings[action(TrackingAction::Menu)].kind == BindingKind::None, "menu key is opt-in");
    require(!settings.tracking.auto_center_enabled, "legacy auto-center remains disabled");
    near(settings.tracking.position_input_scale, 1, "legacy position scale unchanged");
    near(settings.tracking.gains[5], 1, "legacy profiles acquire one-to-one roll sensitivity");
    near(settings.tracking.max_roll_deg, 30, "legacy profiles acquire the default roll limit");
    near(settings.tracking.jitter_reduction_degrees, .35, "older profiles acquire default all-angle jitter reduction");

    const auto migrated = parse_settings(serialize_settings(settings));
    for (unsigned i = 0; i < kActionCount; ++i)
        require(migrated.bindings[i] == settings.bindings[i], "legacy bindings survive upgrade save");
    for (double zone : migrated.tracking.translation_deadzones_cm)
        near(zone, .8, "legacy dead zone survives upgrade save");
    const auto cleared = parse_settings("[hotkeys]\nrecenter=0\ntoggle=0\n");
    require(cleared.bindings[0].kind == BindingKind::None && cleared.bindings[1].kind == BindingKind::None,
        "legacy zero bindings remain unbound");
}

void test_full_round_trip() {
    AppSettings source;
    source.port = 54321;
    source.enabled = false;
    require(source.cab_gyro && parse_settings("[tracking]\nenabled=1\n").cab_gyro,
            "new and existing profiles default to cab gyro");
    source.cab_gyro = false;
    source.recenter_on_focus = false;
    auto& t = source.tracking;
    t.gains = {{-10, 7.12345678901234, -2.25, 6.125, -3.875, -0.625}};
    t.max_translation_cm = 32.125;
    t.max_yaw_deg = 152.25;
    t.max_pitch_deg = 85.625;
    t.max_roll_deg = 44.875;
    t.rotation_deadzone_deg = .8125;
    t.jitter_reduction_degrees = .81234567890123;
    t.translation_deadzone_cm = .625;
    t.translation_deadzones_cm = {{.125, .25, .5}};
    t.position_input_scale = 4.125;
    t.smoothing_seconds = .123456789;
    t.loss_return_seconds = 1.125;
    t.timeout_seconds = 3.5;
    t.translation_enabled = true;
    t.auto_center_enabled = true;
    source.bindings[0] = *parse_binding("joy:{12345678-ABCD-1234-5678-123456789ABC}:button:127");
    source.bindings[1] = *parse_binding("joy:{87654321-ABCD-1234-5678-123456789ABC}:pov:3:7");
    source.bindings[2] = *parse_binding("key:75:7");
    source.bindings[3] = *parse_binding("key:119:2");
    const auto serialized = serialize_settings(source);
    require(serialized.find("{12345678-abcd-1234-5678-123456789abc}") != std::string::npos,
        "serialized stick GUID is canonical and stable");
    require(serialized.find("button:127") != std::string::npos, "button128 preserves zero-based stored index");
    require(serialized.find("pov:3:7") != std::string::npos, "fourth hat direction persists");
    std::vector<std::string> warnings;
    const auto copy = parse_settings(serialized, &warnings);
    require(warnings.empty(), "complete valid profile round trip has no warning");
    require(copy.port == source.port, "port round trip");
    require(copy.enabled == source.enabled, "enabled round trip");
    require(!copy.cab_gyro,"cab gyro off persists");
    require(copy.recenter_on_focus == source.recenter_on_focus, "focus recenter round trip");
    for (unsigned i = 0; i < 6; ++i) near(copy.tracking.gains[i], t.gains[i], "all applied gains round trip");
    near(copy.tracking.max_translation_cm, t.max_translation_cm, "position limit round trip");
    near(copy.tracking.max_yaw_deg, t.max_yaw_deg, "yaw limit round trip");
    near(copy.tracking.max_pitch_deg, t.max_pitch_deg, "pitch limit round trip");
    near(copy.tracking.max_roll_deg, t.max_roll_deg, "roll limit round trip");
    near(copy.tracking.rotation_deadzone_deg, t.rotation_deadzone_deg, "center stabilization round trip");
    near(copy.tracking.jitter_reduction_degrees, t.jitter_reduction_degrees, "floating jitter reduction round trip");
    near(copy.tracking.translation_deadzone_cm, t.translation_deadzone_cm, "legacy scalar fallback round trip");
    for (unsigned i = 0; i < 3; ++i)
        near(copy.tracking.translation_deadzones_cm[i], t.translation_deadzones_cm[i], "per-axis dead zone round trip");
    near(copy.tracking.position_input_scale, t.position_input_scale, "position scale round trip");
    near(copy.tracking.smoothing_seconds, t.smoothing_seconds, "smoothing round trip");
    near(copy.tracking.loss_return_seconds, t.loss_return_seconds, "return time round trip");
    near(copy.tracking.timeout_seconds, t.timeout_seconds, "timeout round trip");
    require(copy.tracking.translation_enabled == t.translation_enabled, "lean enabled round trip");
    require(copy.tracking.auto_center_enabled == t.auto_center_enabled, "auto center enabled round trip");
    for (unsigned i = 0; i < kActionCount; ++i)
        require(copy.bindings[i] == source.bindings[i], "all distinct key/device bindings round trip");
    require(serialize_settings(copy) == serialized, "canonical profile serialization is stable");
}

void test_bounds_and_invalid_values() {
    std::vector<std::string> warnings;
    const auto bounded = parse_settings(R"ini([tracking]
port=999999
enabled=-5
recenter_on_focus=3
x_gain=-100
y_gain=100
z_gain=-100
yaw_gain=100
pitch_gain=-100
roll_gain=-100
translation_limit_cm=1000
yaw_limit_degrees=1000
pitch_limit_degrees=1000
roll_limit_degrees=1000
deadzone_degrees=-1
jitter_reduction_degrees=1000
translation_deadzone_cm=1000
deadzone_left_right_cm=-1
deadzone_up_down_cm=1000
deadzone_forward_back_cm=0.125
position_input_scale=1000
auto_center_enabled=3
smoothing_ms=9999
return_ms=-5
timeout_ms=-5
translation_enabled=3
)ini", &warnings);
    require(warnings.empty(), "out-of-range finite numbers clamp without parse warnings");
    require(bounded.port == 65535, "port high clamp");
    require(!bounded.enabled && bounded.recenter_on_focus, "boolean thresholds bounded");
    for (unsigned i = 0; i < 6; ++i)
        near(std::abs(bounded.tracking.gains[i]), 10, "axis sensitivity bounds");
    near(bounded.tracking.max_translation_cm, 50, "position limit bounded");
    near(bounded.tracking.max_yaw_deg, 170, "yaw limit bounded");
    near(bounded.tracking.max_pitch_deg, 89, "pitch limit bounded");
    near(bounded.tracking.max_roll_deg, 60, "roll limit bounded");
    near(bounded.tracking.rotation_deadzone_deg, 0, "center stabilization low clamp");
    near(bounded.tracking.jitter_reduction_degrees, 3, "jitter reduction high clamp");
    near(bounded.tracking.translation_deadzone_cm, 10, "legacy scalar high clamp");
    near(bounded.tracking.translation_deadzones_cm[0], 0, "axis dead zone low clamp");
    near(bounded.tracking.translation_deadzones_cm[1], 10, "axis dead zone high clamp");
    near(bounded.tracking.translation_deadzones_cm[2], .125, "valid axis dead zone unmodified");
    near(bounded.tracking.position_input_scale, 10, "position scale high clamp");
    near(bounded.tracking.smoothing_seconds, 2, "smoothing high clamp");
    near(bounded.tracking.loss_return_seconds, 0, "return low clamp");
    near(bounded.tracking.timeout_seconds, .05, "timeout low clamp");
    require(bounded.tracking.auto_center_enabled && bounded.tracking.translation_enabled, "boolean true clamps");
    require(parse_settings("[tracking]\nport=-1\n").port == 1024, "port low clamp");
    near(parse_settings("[tracking]\njitter_reduction_degrees=-1\n").tracking.jitter_reduction_degrees, 0,
        "jitter reduction low clamp");
    near(parse_settings("[tracking]\njitter_reduction_degrees=0\n").tracking.jitter_reduction_degrees, 0,
        "zero jitter reduction is an intentional off setting");

    const AppSettings defaults;
    for (const std::string invalid : {"nan", "NaN", "inf", "-inf", "1e309", "2.5junk", "2.5 3", "", "abc"}) {
        warnings.clear();
        const auto result = parse_settings("[tracking]\nyaw_gain=" + invalid + "\n", &warnings);
        near(result.tracking.gains[3], defaults.tracking.gains[3], "invalid numeric sensitivity falls back");
        require(contains(warnings, "yaw_gain"), "invalid numeric warning identifies property");
        warnings.clear();
        const auto roll = parse_settings("[tracking]\nroll_gain=" + invalid +
            "\nroll_limit_degrees=" + invalid + "\n", &warnings);
        near(roll.tracking.gains[5], 1, "invalid roll sensitivity falls back to one-to-one");
        near(roll.tracking.max_roll_deg, 30, "invalid roll limit falls back to default");
        require(contains(warnings, "roll_gain") && contains(warnings, "roll_limit_degrees"),
            "invalid roll values report their property names");
    }
    warnings.clear();
    const auto bad_jitter = parse_settings("[tracking]\njitter_reduction_degrees=NaN\n", &warnings);
    near(bad_jitter.tracking.jitter_reduction_degrees, .35, "NaN jitter reduction falls back to default");
    require(contains(warnings, "jitter_reduction_degrees"), "invalid jitter warning identifies the new field");
    warnings.clear();
    const auto malformed = parse_settings(R"ini([tracking]
port=nan
enabled=nope
position_input_scale=2.0oops
deadzone_left_right_cm=inf
translation_deadzone_cm=0.7
[hotkeys]
toggle=key:999:0
recenter=joy:0:button:1
hold=key:75:16
menu=key:119:2:extra
)ini", &warnings);
    require(malformed.port == defaults.port && malformed.enabled == defaults.enabled,
        "invalid port and enabled safely default");
    near(malformed.tracking.position_input_scale, 1, "malformed new scale defaults");
    near(malformed.tracking.translation_deadzones_cm[0], .7, "invalid axis dead zone inherits valid scalar");
    for (unsigned i = 0; i < kActionCount; ++i)
        require(malformed.bindings[i] == defaults.bindings[i], "malformed binding preserves action default");
    require(warnings.size() == 8, "each malformed property produces a warning");
}

void test_duplicates_and_input_tolerance() {
    std::vector<std::string> warnings;
    const auto duplicates = parse_settings("[hotkeys]\ntoggle=120\nrecenter=key:120:0\nhold=none\nmenu=0\n", &warnings);
    require(duplicates.bindings[0] == duplicates.bindings[1], "legacy duplicate bindings preserved for repair");
    require(warnings.size() == 1 && contains(warnings, "Duplicate hotkey: toggle / recenter"),
        "duplicate action warning names both actions");
    warnings.clear();
    const auto same_device = parse_settings(
        "[hotkeys]\ntoggle=joy:{12345678-ABCD-1234-5678-123456789ABC}:button:4\n"
        "recenter=joy:{12345678-abcd-1234-5678-123456789abc}:button:4\n", &warnings);
    require(same_device.bindings[0] == same_device.bindings[1], "GUID capitalization cannot conceal duplicate");
    require(contains(warnings, "Duplicate hotkey"), "same joystick button duplicate warning");
    warnings.clear();
    parse_settings("[hotkeys]\ntoggle=none\nrecenter=none\nhold=none\nmenu=none\n", &warnings);
    require(warnings.empty(), "unbound actions do not count as duplicates");
    parse_settings("[hotkeys]\ntoggle=key:120:0\nrecenter=key:120:2\n", &warnings);
    require(warnings.empty(), "distinct modifier chords are not duplicates");
    parse_settings(
        "[hotkeys]\ntoggle=joy:{12345678-abcd-1234-5678-123456789abc}:button:4\n"
        "recenter=joy:{87654321-abcd-1234-5678-123456789abc}:button:4\n", &warnings);
    require(warnings.empty(), "same numbered button on distinct sticks is not duplicate");

    const auto tolerant = parse_settings(
        "\xEF\xBB\xBF; UTF-8 BOM and CRLF\r\n# comment\r\n"
        "[ tracking ]\r\n  yaw_gain = 3.25 \r\nunknown_future_key=123\r\n"
        "[hotkeys]\r\n  toggle = key:121:2 \r\n", &warnings);
    near(tolerant.tracking.gains[3], 3.25, "BOM CRLF and outer whitespace accepted");
    require(tolerant.bindings[0] == *parse_binding("key:121:2"), "binding whitespace accepted");
    require(warnings.empty(), "comments and future properties ignored");
    require(std::string(action_name(0)) == "Enable Head Tracking (Toggle)", "toggle action name");
    require(std::string(action_name(1)) == "Re-center Head Tracking Device", "recenter action name");
    require(std::string(action_name(kActionCount)) == "Unknown action", "out-of-range action label safe");
}

void test_legacy_key_case() {
    // Win32 GetPrivateProfileStringW, used by 0.1.0, accepts section and key
    // names without case sensitivity. Upgrading must retain those values.
    const auto settings = parse_settings("[TrAcKiNg]\nYaW_GaIn=6.5\nTRANSLATION_DEADZONE_CM=0.9\n"
        "[HOTKEYS]\nRECENTER=121\nTOGGLE=120\n");
    near(settings.tracking.gains[3], 6.5, "legacy section/property case compatibility");
    for (double zone : settings.tracking.translation_deadzones_cm)
        near(zone, .9, "mixed-case legacy scalar migration");
    require(settings.bindings[0] == *parse_binding("120") && settings.bindings[1] == *parse_binding("121"),
        "mixed-case legacy hotkeys preserved");
    const auto quoted = parse_settings("[tracking]\nyaw_gain=\"6.5\"\npitch_gain='3.75'\n"
        "[hotkeys]\nrecenter='121'\ntoggle=\"120\"\n");
    near(quoted.tracking.gains[3], 6.5, "legacy double-quoted value accepted");
    near(quoted.tracking.gains[4], 3.75, "legacy single-quoted value accepted");
    require(quoted.bindings[0] == *parse_binding("120") && quoted.bindings[1] == *parse_binding("121"),
        "legacy quoted hotkeys preserved");
}

void test_steady_view_preset_scope() {
    AppSettings settings;
    settings.port = 54321;
    settings.enabled = false;
    settings.recenter_on_focus = true;
    auto& t = settings.tracking;
    t.gains = {{-2.25, 3.75, -4.125, -6.5, 3.75, -0.75}};
    t.max_translation_cm = 32.75;
    t.max_yaw_deg = 164.5;
    t.max_pitch_deg = 80.5;
    t.max_roll_deg = 44.5;
    t.rotation_deadzone_deg = .125;
    t.jitter_reduction_degrees = 0;
    t.translation_deadzone_cm = .225;
    t.translation_deadzones_cm = {{.125, .375, .625}};
    t.position_input_scale = 2.125;
    t.smoothing_seconds = .033;
    t.timeout_seconds = .75;
    t.loss_return_seconds = .333;
    t.auto_center_enabled = true;
    t.translation_enabled = true;
    settings.bindings[0] = *parse_binding("joy:{12345678-abcd-1234-5678-123456789abc}:button:41");
    settings.bindings[1] = *parse_binding("joy:{87654321-abcd-1234-5678-123456789abc}:pov:2:6");
    settings.bindings[2] = *parse_binding("key:75:7");
    settings.bindings[3] = *parse_binding("key:119:3");
    const AppSettings before = settings;

    apply_steady_view_preset(settings);
    near(t.gains[3], -1.5, "steady preset preserves inverted yaw");
    near(t.gains[4], 1.5, "steady preset preserves ordinary pitch");
    near(t.rotation_deadzone_deg, .5, "steady preset enlarges center stabilization");
    near(t.jitter_reduction_degrees, .5, "steady preset applies all-angle jitter reduction");
    near(t.smoothing_seconds, .12, "steady preset uses120ms smoothing");
    require(!t.auto_center_enabled && !t.translation_enabled && !settings.recenter_on_focus,
        "steady preset disables moving neutral, leaning and focus recentering");

    require(settings.port == before.port, "steady preset preserves UDP port");
    require(settings.enabled == before.enabled, "steady preset does not silently enable tracking");
    require(settings.bindings == before.bindings, "steady preset preserves all specific device and keyboard bindings");
    for (unsigned i : {0u, 1u, 2u, 5u})
        near(t.gains[i], before.tracking.gains[i], "steady preset preserves other axis gains");
    near(t.max_translation_cm, before.tracking.max_translation_cm, "steady preset preserves position limit");
    near(t.max_yaw_deg, before.tracking.max_yaw_deg, "steady preset preserves yaw limit");
    near(t.max_pitch_deg, before.tracking.max_pitch_deg, "steady preset preserves pitch limit");
    near(t.max_roll_deg, before.tracking.max_roll_deg, "steady preset preserves roll limit");
    near(t.timeout_seconds, before.tracking.timeout_seconds, "steady preset preserves timeout");
    near(t.loss_return_seconds, before.tracking.loss_return_seconds, "steady preset preserves return time");
    near(t.translation_deadzone_cm, before.tracking.translation_deadzone_cm, "steady preset preserves common position deadzone");
    require(t.translation_deadzones_cm == before.tracking.translation_deadzones_cm,
        "steady preset preserves per-axis position deadzones for later use");
    near(t.position_input_scale, before.tracking.position_input_scale, "steady preset preserves position scale for later use");
    const auto once = serialize_settings(settings);
    apply_steady_view_preset(settings);
    require(serialize_settings(settings) == once, "repeating steady preset is idempotent");
    const auto reloaded = parse_settings(once);
    near(reloaded.tracking.jitter_reduction_degrees, .5, "steady preset jitter persists after restart");
    require(reloaded.bindings == before.bindings, "preset saved profile retains specific controller bindings");
    near(reloaded.tracking.gains[5], before.tracking.gains[5], "steady preset preserves saved roll sensitivity and inversion");
    near(reloaded.tracking.max_roll_deg, before.tracking.max_roll_deg, "steady preset preserves saved roll limit");

    // Zero-valued inverted axes retain their sign when sensitivity is restored.
    settings.tracking.gains[3] = 0.0;
    settings.tracking.gains[4] = -0.0;
    apply_steady_view_preset(settings);
    near(settings.tracking.gains[3], 1.5, "zero positive yaw remains ordinary in preset");
    near(settings.tracking.gains[4], -1.5, "zero negative pitch retains inversion in preset");
}

void test_requested_defaults_migration() {
    const auto legacy = R"ini([tracking]
port=54321
enabled=0
recenter_on_focus=1
x_gain=-2.25
y_gain=3.75
z_gain=-4.125
yaw_gain=-6.5
pitch_gain=3.75
roll_gain=-0.75
translation_limit_cm=32.75
yaw_limit_degrees=164.5
pitch_limit_degrees=80.5
roll_limit_degrees=44.5
deadzone_degrees=0.125
jitter_reduction_degrees=0
translation_deadzone_cm=0.225
deadzone_left_right_cm=0.125
deadzone_up_down_cm=0.375
deadzone_forward_back_cm=0.625
position_input_scale=2.125
smoothing_ms=33
timeout_ms=750
return_ms=333
auto_center_enabled=1
translation_enabled=0
[hotkeys]
toggle=joy:{12345678-abcd-1234-5678-123456789abc}:button:41
recenter=joy:{87654321-abcd-1234-5678-123456789abc}:pov:2:6
hold=key:75:7
menu=key:119:3
)ini";
    AppSettings settings = parse_settings(legacy);
    const AppSettings before = settings;
    require(settings.defaults_revision == 0, "legacy profile has no defaults revision");
    require(migrate_requested_defaults(settings), "legacy requested defaults applied once");
    require(settings.defaults_revision == kDefaultsRevision, "successful migration advances revision");
    const auto& t = settings.tracking;
    near(t.gains[3], -2.0, "requested yaw magnitude preserves existing inversion");
    near(t.gains[4], 2.0, "requested pitch magnitude applied");
    near(t.rotation_deadzone_deg, 1.0, "requested center stabilization applied");
    near(t.jitter_reduction_degrees, .35, "requested all-angle jitter reduction applied");
    near(t.translation_deadzone_cm, .30, "requested common translation dead zone applied");
    for (const double zone : t.translation_deadzones_cm)
        near(zone, .30, "requested dead zone applied to each position axis");
    require(t.translation_enabled && !t.auto_center_enabled && !settings.recenter_on_focus,
        "requested position and centering switches applied");
    require(settings.bindings == before.bindings,
        "migration preserves every keyboard chord and distinct joystick GUID/button/hat");
    require(settings.port == before.port && settings.enabled == before.enabled,
        "migration preserves port and enabled state");
    for (unsigned i : {0u, 1u, 2u, 5u})
        near(t.gains[i], before.tracking.gains[i], "migration preserves other axis gains");
    near(t.max_translation_cm, before.tracking.max_translation_cm, "migration preserves translation limit");
    near(t.max_yaw_deg, before.tracking.max_yaw_deg, "migration preserves yaw limit");
    near(t.max_pitch_deg, before.tracking.max_pitch_deg, "migration preserves pitch limit");
    near(t.max_roll_deg, before.tracking.max_roll_deg, "migration preserves roll limit");
    near(t.position_input_scale, before.tracking.position_input_scale, "migration preserves position scale");
    near(t.smoothing_seconds, before.tracking.smoothing_seconds, "migration preserves smoothing");
    near(t.timeout_seconds, before.tracking.timeout_seconds, "migration preserves timeout");
    near(t.loss_return_seconds, before.tracking.loss_return_seconds, "migration preserves return time");

    const auto migrated_text = serialize_settings(settings);
    AppSettings reloaded = parse_settings(migrated_text);
    require(reloaded.defaults_revision == kDefaultsRevision, "defaults revision persists after reload");
    require(!migrate_requested_defaults(reloaded), "saved profile does not migrate again");
    require(serialize_settings(reloaded) == migrated_text, "repeat migration leaves saved settings unchanged");

    // A later user choice must survive restart rather than being reset on load.
    reloaded.tracking.gains[3] = -4.75;
    reloaded.tracking.gains[4] = .75;
    reloaded.tracking.rotation_deadzone_deg = .625;
    reloaded.tracking.jitter_reduction_degrees = 0;
    reloaded.tracking.translation_deadzone_cm = .45;
    reloaded.tracking.translation_deadzones_cm = {{.15, .55, .95}};
    reloaded.tracking.translation_enabled = false;
    reloaded.tracking.auto_center_enabled = true;
    reloaded.recenter_on_focus = true;
    const auto customized_text = serialize_settings(reloaded);
    AppSettings customized = parse_settings(customized_text);
    require(!migrate_requested_defaults(customized), "later user changes do not re-trigger migration");
    require(serialize_settings(customized) == customized_text,
        "later user settings survive migration check after serialized reload");
    require(customized.bindings == before.bindings, "bindings survive migration and later restarts");

    customized.defaults_revision = kDefaultsRevision + 1;
    const auto future_text = serialize_settings(customized);
    require(!migrate_requested_defaults(customized), "future profile revision is not downgraded");
    require(serialize_settings(customized) == future_text, "future profile values remain unchanged");
}

void test_roll_upgrade_without_reset() {
    // 0.2.2 profiles already carry revision 1 and have no roll properties.
    // Adding the axis must not repeat the old requested-defaults migration.
    auto upgraded = parse_settings("[tracking]\ndefaults_revision=1\n"
        "yaw_gain=3.25\npitch_gain=-4.5\ndeadzone_degrees=0.6\n"
        "jitter_reduction_degrees=0.2\nrecenter_on_focus=1\n"
        "translation_enabled=0\n[hotkeys]\nrecenter=key:75:2\n");
    const auto before = serialize_settings(upgraded);
    require(!migrate_requested_defaults(upgraded), "roll upgrade does not reset revision-1 settings");
    require(serialize_settings(upgraded) == before, "roll upgrade preserves every existing configured value");
    near(upgraded.tracking.gains[5], 1, "missing roll gain defaults to one-to-one after upgrade");
    near(upgraded.tracking.max_roll_deg, 30, "missing roll limit defaults to thirty degrees after upgrade");

    // Zero is an intentional disable, including an inverted zero whose sign
    // must survive saving so raising sensitivity retains the selected inversion.
    const auto disabled = parse_settings("[tracking]\ndefaults_revision=1\n"
        "roll_gain=-0\nroll_limit_degrees=0\n");
    const auto reloaded = parse_settings(serialize_settings(disabled));
    near(reloaded.tracking.gains[5], 0, "zero roll gain remains disabled after reload");
    require(std::signbit(reloaded.tracking.gains[5]), "zero roll gain retains inversion after reload");
    near(reloaded.tracking.max_roll_deg, 0, "zero roll limit remains disabled after reload");
    near(parse_settings("[tracking]\nroll_limit_degrees=-1\n").tracking.max_roll_deg,
        0, "negative roll limit clamps to zero");
}
} // namespace

int main() {
    const AppSettings fresh;
    require(fresh.bindings[0] == *parse_binding("key:117:1"), "Shift+F6 toggle");
    require(fresh.bindings[1] == *parse_binding("key:117:0"), "F6 center");
    test_legacy_migration();
    test_full_round_trip();
    test_bounds_and_invalid_values();
    test_duplicates_and_input_tolerance();
    test_legacy_key_case();
    test_steady_view_preset_scope();
    test_requested_defaults_migration();
    test_roll_upgrade_without_reset();
    std::printf("PASS: %u settings checks (legacy migration, round trip, bounds, invalid data, duplicate bindings, preset scope)\n", checks);
    return 0;
}
