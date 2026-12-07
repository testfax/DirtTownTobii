// Native function fingerprints and PE parsing adapted from:
// https://github.com/ecke101/dirttown-vr-mod
// commit 50b07c797ac50411b4b8cdc9c1d46d8120bea439
// Copyright (c) 2026 Dirt Town VR Mod contributors, MIT.
// This file only identifies native desktop camera entry points. It has no VR code
// or runtime dependency. See licenses/CameraResearch-MIT.txt.
#include "camera_profile.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace dirt_town_tobii {
namespace {
struct CodeSignature {
    uint32_t size;
    std::string_view digest, mask;
};

#include "camera_signatures.inc"

// Each full renderer fingerprint selects one coherent set of function and
// layout checks. Relative call operands are offsets inside those functions.
// Sim offsets are corroborated by DirtTown-ModLoader commit
// 2b103dc8e26f9a209c84fc4f4c4b103bef62deaf, world_hud_hook.cpp.
struct CameraProfile {
    GameBuild build;
    CodeSignature renderer, view, first_caller, second_caller;
    uint32_t first_render_call, second_render_call, projection_call, view_call;
    uint32_t camera_mode_offset, player_mode_offset, seat_offset;
};
constexpr CameraProfile profiles[]{
    {GameBuild::Steam27140130,
     fullRenderCode, fullViewCode, fullPlay1Code, fullPlay2Code,
     0x258, 0x153, 0x7b5, 0x3faa,
     0x33ee0, 0x15070, 0x1506c},
    {GameBuild::Steam27184849,
     build27184849RenderCode, build27184849ViewCode,
     build27184849Play1Code, build27184849Play2Code,
     0x258, 0x293, 0x7ce, 0x4008,
     0x345c0, 0x152f0, 0x152ec},
};

template <class T> T read(std::string_view bytes, size_t offset) {
    if (offset > bytes.size() || sizeof(T) > bytes.size() - offset)
        throw std::runtime_error("Truncated executable");
    T value;
    std::memcpy(&value, bytes.data() + offset, sizeof(value));
    return value;
}

struct Section {
    uint32_t rva, size, offset, flags, mappedSize;
};

struct Function {
    uint32_t rva, size;
};

constexpr uint32_t executable = 0x20000000, readable = 0x40000000;

class GameImage {
    std::string_view bytes;
    std::vector<Section> sections;

  public:
    uintptr_t base;
    std::vector<Function> functions;

    GameImage(std::string_view image, uintptr_t mappedBase) : bytes(image), base(mappedBase) {
        if (read<uint16_t>(bytes, 0) != 0x5a4d)
            throw std::runtime_error("Expected a Windows PE executable");
        const size_t pe = read<uint32_t>(bytes, 0x3c);
        if (read<uint32_t>(bytes, pe) != 0x4550 || read<uint16_t>(bytes, pe + 4) != 0x8664)
            throw std::runtime_error("Expected an x64 Windows executable");
        const auto count = read<uint16_t>(bytes, pe + 6);
        const auto optionalSize = read<uint16_t>(bytes, pe + 20);
        const size_t optional = pe + 24;
        if (!count || count > 96 || optionalSize < 144 ||
            read<uint16_t>(bytes, optional) != 0x20b || read<uint32_t>(bytes, optional + 108) < 4)
            throw std::runtime_error("Invalid PE headers");
        const auto imageSize = read<uint32_t>(bytes, optional + 56);
        if (mappedBase && imageSize != image.size())
            throw std::runtime_error("PE image size changed during load");
        if (!mappedBase)
            base = read<uint64_t>(bytes, optional + 24);
        for (size_t i = 0; i < count; ++i) {
            const size_t field = optional + optionalSize + i * 40;
            const auto flags = read<uint32_t>(bytes, field + 36);
            const auto rva = read<uint32_t>(bytes, field + 12);
            const auto size = read<uint32_t>(bytes, field + 8);
            if (rva > imageSize || size > imageSize - rva)
                throw std::runtime_error("Invalid PE section range");
            const auto available =
                mappedBase ? size : std::min(size, read<uint32_t>(bytes, field + 16));
            const auto offset = mappedBase ? rva : read<uint32_t>(bytes, field + 20);
            if (available && (offset > bytes.size() || available > bytes.size() - offset))
                throw std::runtime_error("Truncated PE section");
            sections.push_back({rva, available, offset, flags, size});
        }
        const auto entries = region(read<uint32_t>(bytes, optional + 136),
                                    read<uint32_t>(bytes, optional + 140), readable);
        if (entries.empty() || entries.size() % 12)
            throw std::runtime_error("Missing or invalid x64 function table");
        functions.reserve(entries.size() / 12);
        for (size_t i = 0; i < entries.size(); i += 12) {
            const auto begin = read<uint32_t>(entries, i), end = read<uint32_t>(entries, i + 4);
            if (begin >= end || (!functions.empty() && begin <= functions.back().rva) ||
                region(begin, end - begin, executable).empty())
                throw std::runtime_error("Invalid x64 function bounds");
            functions.push_back({begin, end - begin});
        }
    }

    std::string_view region(uint32_t rva, uint32_t size, uint32_t flags) const {
        for (const auto& section : sections) {
            if (rva < section.rva || (section.flags & flags) != flags)
                continue;
            const auto offset = rva - section.rva;
            if (offset < section.size && size <= section.size - offset)
                return bytes.substr(size_t(section.offset) + offset, size);
        }
        return {};
    }

    bool mappedRegion(uint32_t rva, uint32_t size, uint32_t flags) const {
        return std::any_of(sections.begin(), sections.end(), [&](const Section& section) {
            return (section.flags & flags) == flags && rva >= section.rva &&
                   size <= section.mappedSize && rva - section.rva <= section.mappedSize - size;
        });
    }

    uint32_t pointerRva(uint32_t rva) const {
        const auto address = read<uint64_t>(region(rva, 8, readable), 0);
        if (address < base || address - base > UINT32_MAX)
            throw std::runtime_error("Invalid SDL function pointer");
        return static_cast<uint32_t>(address - base);
    }

    uint32_t functionSize(uint32_t rva) const {
        const auto found = std::lower_bound(functions.begin(), functions.end(), rva,
                                            [](auto function, auto value) {
                                                return function.rva < value;
                                            });
        return found != functions.end() && found->rva == rva ? found->size : 0;
    }

    // x64 relative operands are signed and based at the end of the instruction.
    uint32_t relative(uint32_t operand) const {
        const auto data = region(operand, 4, executable);
        const auto target = int64_t(operand) + 4 + read<int32_t>(data, 0);
        if (target <= 0 || target > UINT32_MAX)
            throw std::runtime_error("Invalid relative address");
        return static_cast<uint32_t>(target);
    }
};


bool matches(const GameImage& image, uint32_t rva, const CodeSignature& signature,
             Sha256Function hash256) {
    if (image.functionSize(rva) != signature.size) return false;
    const auto region = image.region(rva, signature.size, executable);
    if (region.size() != signature.size) return false;
    std::string code(region);
    constexpr std::string_view alphabet =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t offset = 0;
    for (char c : signature.mask) {
        const auto delta = alphabet.find(c);
        if (delta == std::string_view::npos || delta > code.size() - std::min(offset, code.size()))
            throw std::runtime_error("Invalid camera signature mask");
        offset += delta;
        if (delta == 63) continue;
        if (offset > code.size() || code.size() - offset < 4)
            throw std::runtime_error("Camera signature mask exceeds function");
        std::fill_n(code.begin() + offset, 4, '\0');
        offset += 4;
    }
    return hash256(code) == signature.digest;
}

uint32_t find_optional_function(const GameImage& image, const CodeSignature& signature,
                               const char* name, Sha256Function hash256) {
    uint32_t found = 0;
    for (const auto& f : image.functions) {
        if (f.size != signature.size || !matches(image, f.rva, signature, hash256)) continue;
        if (found) throw std::runtime_error(std::string("Ambiguous native ") + name);
        found = f.rva;
    }
    return found;
}
uint32_t find_function(const GameImage& image, const CodeSignature& signature,
                       const char* name, Sha256Function hash256) {
    const auto found = find_optional_function(image, signature, name, hash256);
    if (!found) throw std::runtime_error(std::string("Unsupported game: native ") + name + " fingerprint missing");
    return found;
}
void verify_call(const GameImage& image, uint32_t operand, uint32_t target) {
    const auto opcode = image.region(operand - 1, 1, executable);
    if (opcode.size() != 1 || static_cast<unsigned char>(opcode[0]) != 0xe8 ||
        image.relative(operand) != target)
        throw std::runtime_error("Unsupported game: camera call graph differs");
}
}
CameraAddresses resolve_camera_addresses(std::string_view bytes, uintptr_t mapped_base,
                                         Sha256Function hash256) {
    if (!hash256) throw std::runtime_error("Missing SHA256 implementation");
    const GameImage image(bytes, mapped_base);
    const CameraProfile* selected = nullptr;
    CameraAddresses out{};
    for (const auto& profile : profiles) {
        const auto candidate = find_optional_function(image, profile.renderer, "world renderer", hash256);
        if (!candidate) continue;
        if (selected) throw std::runtime_error("Ambiguous native world renderer profiles");
        selected = &profile;
        out.renderer = candidate;
    }
    if (!selected) throw std::runtime_error("Unsupported game: native world renderer fingerprint missing");
    out.build = selected->build;
    out.camera_mode_offset = selected->camera_mode_offset;
    out.player_mode_offset = selected->player_mode_offset;
    out.seat_offset = selected->seat_offset;
    out.projection = find_function(image, projectionCode, "camera projection", hash256);
    out.vertex_uniforms = find_function(image, vertexCode, "vertex camera uniforms", hash256);
    out.fragment_uniforms = find_function(image, fragmentCode, "fragment camera uniforms", hash256);
    out.view_builder = find_function(image, selected->view, "camera View builder", hash256);
    const auto first = find_function(image, selected->first_caller, "gameplay renderer caller", hash256);
    const auto second = find_function(image, selected->second_caller, "alternate gameplay renderer caller", hash256);
    const auto first_operand = first + selected->first_render_call;
    const auto second_operand = second + selected->second_render_call;
    verify_call(image, first_operand, out.renderer);
    verify_call(image, second_operand, out.renderer);
    verify_call(image, out.renderer + selected->projection_call, out.projection);
    verify_call(image, out.renderer + selected->view_call, out.view_builder);
    out.gameplay_callers = {first_operand + 4, second_operand + 4};
    return out;
}
}
