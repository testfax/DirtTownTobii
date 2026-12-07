#include "native_ui_profile.hpp"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <vector>

using namespace dirt_town_tobii;
namespace ui = dirt_town_tobii::native_ui;
namespace {
unsigned checks = 0;
void check(bool condition, const char* message) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << message << '\n'; std::exit(1); }
}

// These are synthetic executable sections, not recordings from the game. They
// exercise the actual resolver's rejection paths without calling native code.
struct Fixture {
    static constexpr std::uint32_t text_rva = 0x1000;
    static constexpr std::uint32_t render_rva = 0x1100;
    static constexpr std::uint32_t focus_rva = 0x1200;
    static constexpr std::uint32_t grab_rva = 0x1300;
    static constexpr std::uint32_t spare_rva = 0x2000;
    const ui::Profile& profile;
    std::vector<unsigned char> bytes;

    explicit Fixture(GameBuild build)
        : profile(*ui::profile_for(build)), bytes(0x01900000 - text_rva, 0xCC) {
        for (const auto& target : profile.functions) put_target(target);
        put_target(profile.quit_call);
        if (profile.escape_call.rva) put_target(profile.escape_call);
        put_pattern(render_rva, ui::render_pattern());
        put_pattern(focus_rva, profile.mouse_focus_pattern);
        put_pattern(grab_rva, profile.mouse_grab_pattern);
        set_relative(focus_rva + 8, profile.window_flags_rva);
        set_relative(focus_rva + 23, grab_rva);
    }
    ui::TextSection section() const { return {text_rva, bytes}; }
    unsigned char& at(std::uint32_t rva) { return bytes.at(rva - text_rva); }
    void put_target(const ui::Target& target) {
        std::copy_n(target.signature.begin(), target.signature_size,
                    bytes.begin() + (target.rva - text_rva));
    }
    void put_pattern(std::uint32_t rva, std::span<const int> pattern) {
        for (std::size_t i = 0; i != pattern.size(); ++i)
            at(rva + static_cast<std::uint32_t>(i)) = pattern[i] < 0 ? 0 : static_cast<unsigned char>(pattern[i]);
    }
    void erase(std::uint32_t rva, std::size_t size) {
        std::fill_n(bytes.begin() + (rva - text_rva), size, 0xCC);
    }
    void set_relative(std::uint32_t instruction, std::uint32_t target) {
        const auto difference = std::int64_t{target} - instruction - 5;
        check(difference >= std::numeric_limits<std::int32_t>::min() &&
              difference <= std::numeric_limits<std::int32_t>::max(), "fixture relative address fits");
        auto value = std::bit_cast<std::uint32_t>(static_cast<std::int32_t>(difference));
        for (unsigned i = 0; i != 4; ++i) {
            at(instruction + 1 + i) = static_cast<unsigned char>(value & 255);
            value >>= 8;
        }
    }
};

void test_profile(GameBuild build) {
    Fixture fixture(build);
    const auto& profile = fixture.profile;
    auto resolved = ui::resolve(build, fixture.section());
    check(resolved.has_value(), "known build with complete matching section resolves");
    check(resolved->profile == &profile, "resolver selects one complete build profile");
    check(resolved->render_rva == Fixture::render_rva, "unique Render match is used");
    check(resolved->quit_return_rva == profile.quit_call.rva + 5, "quit anchor is a verified call return");
    check(resolved->window_flags_rva == profile.window_flags_rva &&
          resolved->mouse_focus_return_rva == Fixture::focus_rva + 13,
          "cursor gate requires matching call and branch destinations");
    check(resolved->escape_return_rva == (profile.escape_call.rva ? profile.escape_call.rva + 5 : 0),
          "only a profile with a verified ESC call publishes the fallback");

    const GameBuild other = build == GameBuild::Steam27140130
        ? GameBuild::Steam27184849 : GameBuild::Steam27140130;
    check(!ui::resolve(other, fixture.section()), "new and old profiles cannot be mixed");
    check(!ui::resolve(GameBuild::Unknown, fixture.section()), "unknown identity never borrows valid UI bytes");
    check(!ui::resolve(build, {Fixture::text_rva, std::span(fixture.bytes).first(63)}),
          "short code section rejected");
    check(!ui::resolve(build, {0xFFFFFFF0u, fixture.bytes}), "overflowing code range rejected");
    check(!ui::resolve(build, {Fixture::text_rva + 1, fixture.bytes}), "incorrect code origin rejected");

    for (const auto& target : profile.functions) {
        auto& byte = fixture.at(target.rva + static_cast<std::uint32_t>(target.signature_size) - 1);
        byte ^= 1;
        check(!ui::resolve(build, fixture.section()), "each required UI signature is checked before use");
        byte ^= 1;
    }
    const auto& last = *std::max_element(profile.functions.begin(), profile.functions.end(),
        [](const auto& a, const auto& b) { return a.rva + a.signature_size < b.rva + b.signature_size; });
    const auto truncated_size = last.rva - Fixture::text_rva + last.signature_size - 1;
    check(!ui::resolve(build, {Fixture::text_rva, std::span(fixture.bytes).first(truncated_size)}),
          "signature crossing the code-section boundary is rejected");
    fixture.at(profile.quit_call.rva + 1) ^= 1;
    check(!ui::resolve(build, fixture.section()), "changed quit call cannot become a menu anchor");
    fixture.at(profile.quit_call.rva + 1) ^= 1;

    fixture.put_pattern(Fixture::spare_rva, ui::render_pattern());
    check(!ui::resolve(build, fixture.section()), "ambiguous Render pattern disables UI");
    fixture.erase(Fixture::spare_rva, ui::render_pattern().size());
    fixture.at(Fixture::render_rva) ^= 1;
    check(!ui::resolve(build, fixture.section()), "missing Render pattern disables UI");
    fixture.at(Fixture::render_rva) ^= 1;
    fixture.at(Fixture::render_rva + 30) ^= 0x7F;
    check(ui::resolve(build, fixture.section()).has_value(), "Render displacement wildcard accepts relocation");
    fixture.at(Fixture::render_rva + 30) ^= 0x7F;

    fixture.set_relative(Fixture::focus_rva + 8, profile.window_flags_rva + 16);
    resolved = ui::resolve(build, fixture.section());
    check(resolved && !resolved->window_flags_rva && !resolved->mouse_focus_return_rva,
          "wrong SDL call target disables cursor interception without disabling the menu");
    fixture.set_relative(Fixture::focus_rva + 8, profile.window_flags_rva);
    fixture.set_relative(Fixture::focus_rva + 23, Fixture::grab_rva + 1);
    resolved = ui::resolve(build, fixture.section());
    check(resolved && !resolved->window_flags_rva, "wrong focus-to-grab branch disables cursor interception");
    fixture.set_relative(Fixture::focus_rva + 23, Fixture::grab_rva);

    fixture.put_pattern(Fixture::spare_rva, profile.mouse_focus_pattern);
    resolved = ui::resolve(build, fixture.section());
    check(resolved && !resolved->window_flags_rva, "ambiguous focus pattern leaves menu usable without cursor hook");
    fixture.erase(Fixture::spare_rva, profile.mouse_focus_pattern.size());
    fixture.put_pattern(Fixture::spare_rva, profile.mouse_grab_pattern);
    resolved = ui::resolve(build, fixture.section());
    check(resolved && !resolved->window_flags_rva, "ambiguous grab pattern cannot enable cursor hook");
    fixture.erase(Fixture::spare_rva, profile.mouse_grab_pattern.size());
    fixture.at(Fixture::focus_rva) ^= 1;
    resolved = ui::resolve(build, fixture.section());
    check(resolved && !resolved->window_flags_rva, "missing optional cursor pattern leaves menu usable");
    fixture.at(Fixture::focus_rva) ^= 1;

    if (profile.escape_call.rva) {
        fixture.at(profile.escape_call.rva + 1) ^= 1;
        resolved = ui::resolve(build, fixture.section());
        check(resolved && !resolved->escape_return_rva,
              "changed ESC call disables only its optional fallback");
        check(ui::select_entry_anchor("Settings", true, false, false,
                  resolved->profile->escape_call.rva != 0, resolved->escape_return_rva != 0) == ui::EntryAnchor::None,
              "failed new-build ESC validation cannot fall back to unsafe Settings insertion");
        check(ui::select_entry_anchor("quit", true, true, false,
                  resolved->profile->escape_call.rva != 0, resolved->escape_return_rva != 0) == ui::EntryAnchor::Quit,
              "verified main-menu Quit remains available when ESC validation fails");
        fixture.at(profile.escape_call.rva + 1) ^= 1;
    }
    resolved = ui::resolve(build, fixture.section());
    check(resolved && resolved->window_flags_rva == profile.window_flags_rva,
          "restoring the verified bytes restores the complete selected profile");
}

void test_menu_entries() {
    check(ui::is_escape_entry_label("open dumps folder"), "upstream ESC dumps-folder anchor recognized");
    check(ui::is_escape_entry_label("Open Dumps Folder"), "ESC anchor accepts native title case");
    check(ui::is_escape_entry_label("DUMPS"), "ESC anchor accepts uppercase label");
    check(!ui::is_escape_entry_label("resume") && !ui::is_escape_entry_label("settings") &&
          !ui::is_escape_entry_label("dump") && !ui::is_escape_entry_label(""),
          "other buttons in the same ESC loop are not fallback anchors");

    int primary = 0, other = 0;
    ui::EntryDeduplicator entries;
    check(!entries.claim(nullptr, 4) && !entries.claim(&other, -1), "invalid frames do not choose a context");
    check(entries.claim(&primary, 4), "first native anchor emits one entry");
    check(!entries.claim(&primary, 4), "second Settings/Quit/ESC anchor in same frame is suppressed");
    check(!entries.claim(&other, 4), "secondary native context cannot emit another entry");
    check(entries.claim(&primary, 5), "paused game can emit entry in its next native frame");
    check(!entries.claim(&other, 6) && !entries.claim(&primary, 5), "other contexts do not reset frame deduplication");
    check(entries.claim(&primary, 6), "primary context continues after rejected secondary context");
}

void test_anchor_selection() {
    int context = 0;
    // Regression: all these rows have the same native ESC caller. Claiming the
    // frame at Settings used to place Tobii under the later Leave Site row and
    // suppress the safe dumps-row insertion. Exercise selection and dedup as a
    // single sequence, including a repeated dumps call in that same frame.
    for (std::string_view settings : {"Settings", "settings"}) {
        ui::EntryDeduplicator entries;
        std::vector<std::string_view> inserted_after;
        for (std::string_view label : {settings, std::string_view{"Leave Site"},
                                      std::string_view{"Open Dumps Folder"}, std::string_view{"Open Dumps Folder"}}) {
            const auto anchor = ui::select_entry_anchor(label, true, false, true, true, true);
            if (anchor != ui::EntryAnchor::None && entries.claim(&context, 20))
                inserted_after.push_back(label);
        }
        check(inserted_after.size() == 1 && inserted_after.front() == "Open Dumps Folder",
              "ESC Settings then Leave Site leaves exactly one Tobii entry after Dumps");
    }

    // Main-menu Settings and Quit remain eligible outside the ESC loop. This
    // also preserves the older profile's generic Settings entry when it has no
    // dedicated ESC callsite, without letting both anchors emit in one frame.
    for (GameBuild build : {GameBuild::Steam27140130, GameBuild::Steam27184849}) {
        const bool expects_escape = ui::profile_for(build)->escape_call.rva != 0;
        ui::EntryDeduplicator entries;
        std::vector<std::string_view> inserted_after;
        for (std::string_view label : {"Settings", "quit"}) {
            const auto anchor = ui::select_entry_anchor(label, true, label == "quit", false,
                                                        expects_escape, expects_escape);
            if (anchor != ui::EntryAnchor::None && entries.claim(&context, 30))
                inserted_after.push_back(label);
        }
        check(inserted_after.size() == 1 && inserted_after.front() == "Settings",
              "old and new main menus preserve the single Settings entry before Quit");
    }

    ui::EntryDeduplicator entries;
    for (std::string_view label : {"Settings", "Leave Site", "Open Dumps Folder"})
        check(ui::select_entry_anchor(label, true, false, false, true, false) == ui::EntryAnchor::None,
              "expected but missing ESC anchor does not claim any pause-menu row");
    check(ui::select_entry_anchor("quit", true, true, false, true, false) == ui::EntryAnchor::Quit &&
          entries.claim(&context, 40), "missing ESC anchor leaves the frame available for verified Quit");
    check(ui::select_entry_anchor("Open Dumps Folder", true, false, false, true, true) == ui::EntryAnchor::None,
          "dumps label outside the verified ESC caller cannot append an entry");
    check(ui::select_entry_anchor("Settings", false, false, false, false, false) == ui::EntryAnchor::None &&
          ui::select_entry_anchor("quit", false, true, false, true, true) == ui::EntryAnchor::None,
          "callers outside verified game code cannot select a menu anchor");
}
} // namespace

int main() {
    check(!ui::profile_for(GameBuild::Unknown) && !ui::profile_for(static_cast<GameBuild>(99)),
          "unrecognized build values do not select fixed addresses");
    check(ui::profile_for(GameBuild::Steam27140130)->function(ui::Function::Button).rva == 0x01296150 &&
          ui::profile_for(GameBuild::Steam27184849)->function(ui::Function::Button).rva == 0x01308B90,
          "independent upstream menu-button anchors retained for both Steam builds");
    check(ui::profile_for(GameBuild::Steam27184849)->escape_call.rva == 0x0125CAC4,
          "new build uses the upstream verified ESC loop callsite");
    test_profile(GameBuild::Steam27140130);
    test_profile(GameBuild::Steam27184849);
    test_menu_entries();
    test_anchor_selection();
    std::cout << "PASS: native UI profiles, code bounds/signatures, Render uniqueness, cursor call graph, ESC row selection and context dedup ("
              << checks << " checks)\n";
}
