#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>
#include "game_build.hpp"

namespace dirt_town_tobii {
struct CameraAddresses {
    // The complete renderer fingerprint selects code and Sim layout together.
    GameBuild build = GameBuild::Unknown;
    uint32_t camera_mode_offset = 0, player_mode_offset = 0, seat_offset = 0;
    uint32_t renderer = 0;
    uint32_t projection = 0;
    uint32_t vertex_uniforms = 0, fragment_uniforms = 0, view_builder = 0;
    std::array<uint32_t, 2> gameplay_callers{};
};
using Sha256Function = std::string (*)(std::string_view);

// Accepts a complete file image (mapped_base=0) or the loaded module image.
// Throws on malformed PE, missing/ambiguous or mixed-profile fingerprints,
// or a changed call graph. Whole-file identity is not a camera requirement.
CameraAddresses resolve_camera_addresses(std::string_view image,
                                         uintptr_t mapped_base,
                                         Sha256Function hash256);
}
