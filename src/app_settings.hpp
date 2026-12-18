#pragma once
#include "tracking.hpp"
#include "hotkeys.hpp"
#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace dirt_town_tobii {
enum class TrackingAction : unsigned { Toggle, Recenter, Hold, Menu, Count };
constexpr unsigned kActionCount = static_cast<unsigned>(TrackingAction::Count);
constexpr unsigned kDefaultsRevision = 1;

struct AppSettings {
    TrackingSettings tracking;
    std::uint16_t port = 4243;
    bool enabled = true;
    bool cab_gyro = true;
    bool recenter_on_focus = false;
    unsigned defaults_revision = kDefaultsRevision;
    std::array<InputBinding, kActionCount> bindings;
    AppSettings();
};

// Standalone UTF-8 INI codec. Old numeric F9/F10 bindings and scalar position
// deadzone remain compatible. Missing/invalid properties use safe defaults.
AppSettings parse_settings(std::string_view text, std::vector<std::string>* warnings = nullptr);
std::string serialize_settings(const AppSettings& settings);
// Apply the user's requested defaults once when upgrading an older profile.
// Preserve bindings, inversion signs, and every setting outside that request.
bool migrate_requested_defaults(AppSettings& settings) noexcept;
// A conservative live preset. Preserve bindings, inversions, limits and network.
void apply_steady_view_preset(AppSettings& settings) noexcept;
const char* action_name(unsigned index) noexcept;
} // namespace dirt_town_tobii
