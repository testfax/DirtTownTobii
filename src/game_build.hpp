#pragma once
#include <string_view>

namespace dirt_town_tobii {
enum class GameBuild { Unknown, Steam27140130, Steam27184849 };

// Whole-file identity selects the optional fixed-address UI adapter only.
// Camera profiles are selected by verified function fingerprints and call graph.
constexpr GameBuild known_executable_build(std::string_view sha256) {
    if (sha256 == "2c00bcf74f0c00ba3afa26fb5290cf8ffe9e77e64d12885ad0e3b2d5cff731ee")
        return GameBuild::Steam27140130;
    if (sha256 == "7de2c8575898322ab337147cba25dfff372b83295862123b93fe945a0c8ca140")
        return GameBuild::Steam27184849;
    return GameBuild::Unknown;
}

constexpr const char* game_build_name(GameBuild build) {
    switch (build) {
    case GameBuild::Steam27140130: return "27140130";
    case GameBuild::Steam27184849: return "27184849";
    default: return "unknown";
    }
}
}
