#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace dirt_town_tobii {
// Identity of the optional, fixed-RVA native UI adapter. Camera eligibility is
// decided by resolve_camera_addresses, never by this whole-file identity.
inline constexpr const char* kKnownNativeUiExecutableSha256 =
    "2c00bcf74f0c00ba3afa26fb5290cf8ffe9e77e64d12885ad0e3b2d5cff731ee";

struct CameraAddresses {
    uint32_t renderer = 0;
    uint32_t projection = 0;
    uint32_t vertex_uniforms = 0, fragment_uniforms = 0, view_builder = 0;
    std::array<uint32_t, 2> gameplay_callers{};
};
using Sha256Function = std::string (*)(std::string_view);

// Accepts a complete file image (mapped_base=0) or the loaded module image.
// Throws on malformed PE, missing/ambiguous fingerprints, or changed call graph.
CameraAddresses resolve_camera_addresses(std::string_view image,
                                         uintptr_t mapped_base,
                                         Sha256Function hash256);
}
