// Native function fingerprints and PE parsing adapted from:
// https://github.com/ecke101/dirttown-vr-mod
// commit 20c27983a4f9108086aea737054da3559f1773e7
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

inline constexpr CodeSignature fullRenderCode{61012,
    "6d63d03590ecbd879925007adb862cf80c453605b74fa71e987bedea7fed8800",
    "S////////bb///a////////t//5//U/Y//qEFewEh//R1q//xZkEN//NFa3EME////AMUUUUMMU//Fl/z//t/r/7////"
    "//F///G///6//////5////////O6s/////////Vln//I/y/wnUVU///////E//U4/E/n///B/2///i/rz////dkEHQ/C"
    "///Iu/dOEN//o/xFa/Vdn////Udf/v////rJ/nE//qnSRUx////xJ/bE///NnSRUx///////VJ/hE/o//BnSRU/Na/J/"
    "///q//aJ/rE/9nSRU///z/AyJ/5U//CnSRU//QnSRU//d/bWS/PUf0VSJ/oE/Kfc/M/BrVSJ//ekzm////QP//x/X//h"
    "PMb/YF//yZC//C/G/jW/lYIEkE//s/W///wOOOOOOh//1V/////E//F/w///K/ps/q/o///HIJ/Q/L//G/////W//T//"
    "///Npl5kcQM//D//S//VnVOU/QOSJ/gE3//SnVOU/QOSJ/VE/eZE/QML4U3xLE/8/fO//LMLUaU///MS//BXr/u//yUU"
    "/Op//////xxLE/8/2Vn/ZWB/Hu/H/X8///PUXX/i////NUXX/////a/6JLJNEMI4VfL///X/////MqENNNNN///i/V//"
    "/1/Jt//4qNNNNNN//r//D///l/Ft//xqNNNNNN////C///p/Kt//EKm/jP7MQz/a/WJJ///5dc/xdn/wlMBX/////x9O"
    "//AMNyUUtn/Ub/R6/////JRV/zE///Ms//////vUIeF/C/////5Um6MMkXYy/B9d/l8///b/E//ZvMXU2qTU/aOc////"
    "/////////////////////////////////x//M/lyjc///I7MM/5/iMNyUUtL/yn/Qq3lo/F//nMM/x6//MTUXcgqUba/"
    "/F//j6//yUUv/Fk3/Pcg/6Uq/Jl/MuEggcW2ZcnMMkXa/F/Rj/Fj//N/Y9//cSx/Dl/55ds/N/Q9////CX6//G4/Zb//"
    "//////t///+//6iMMXUjn/Hh/H2G////x//7+////0//////LUXa/HV/VEMEE/I/K/z/Vczj///////DzU/c///////k"
    "//mE/////////H/y4sO/8//w/RgsJ/U/////////bZ/3g//5r/m//Mdc/F/F//ME/////////C//olvUUkbxl/5UU/D/"
    "FLnccM/yUU/xb/Gae///DqS/R//7/g1///b/zUU//Y3Z/pj//2/Y/9///WXX///R/Df///////////6E///9e/yE////"
    "///////////4//gdm/EhVJ///////////ASTBDEKRJJJEDEFEv/HoEDEDE"};

inline constexpr CodeSignature fullPlay1Code{837,
    "8f67946d4c0b7715769d45d601dc849b4c3e4df2be2e0a2489b5cb039b35c1f0",
    "cdO3/e/hm//OE0L/MkMVLtE"};

inline constexpr CodeSignature fullPlay2Code{859,
    "6961c1686ce0a116ea3a20ab5266074e8fd31ba61fa4b10cece139647b317074",
    "/W//eZOgH//1y3/hk"};

inline constexpr CodeSignature projectionCode{482,
    "0652d2929eeb3e30f0ab69e984722f0b074f46182fed6cb3bd6d24c872b9ab56",
    "0EJEGE"};

inline constexpr CodeSignature vertexCode{183,
    "68c54fcc4cdbb526e840ff8ce1f8e4989b8a56a6bd6f84163ce763446a6febb8",
    "/KDDBTFDDFMDF"};
inline constexpr CodeSignature fragmentCode{183,
    "8a921139f7f878ff1d828b36fe237fb696a86bd79a064386084e64a94737d983",
    "/KDDBTFDDFMDF"};
inline constexpr CodeSignature fullViewCode{6559,
    "978d4414063f3dd3bd36abecf2b0202390644c28cb79da048fd5de31030ee97a",
    "//T//////Z/j/CrEO///////O/c/N//eZEV/EKRB/////////////Pf//NE////////lJ////GO/2J/9///////K///N"
    "///////HL////////5Ec"};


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

uint32_t find_function(const GameImage& image, const CodeSignature& signature,
                       const char* name, Sha256Function hash256) {
    uint32_t found = 0;
    for (const auto& f : image.functions) {
        if (f.size != signature.size || !matches(image, f.rva, signature, hash256)) continue;
        if (found) throw std::runtime_error(std::string("Ambiguous native ") + name);
        found = f.rva;
    }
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
    CameraAddresses out{};
    out.renderer = find_function(image, fullRenderCode, "world renderer", hash256);
    out.projection = find_function(image, projectionCode, "camera projection", hash256);
    out.vertex_uniforms = find_function(image, vertexCode, "vertex camera uniforms", hash256);
    out.fragment_uniforms = find_function(image, fragmentCode, "fragment camera uniforms", hash256);
    out.view_builder = find_function(image, fullViewCode, "camera View builder", hash256);
    const auto first = find_function(image, fullPlay1Code, "gameplay renderer caller", hash256);
    const auto second = find_function(image, fullPlay2Code, "alternate gameplay renderer caller", hash256);
    verify_call(image, first + 0x258, out.renderer);
    verify_call(image, second + 0x153, out.renderer);
    verify_call(image, out.renderer + 0x7b5, out.projection);
    verify_call(image, out.renderer + 0x3faa, out.view_builder);
    out.gameplay_callers = {first + 0x25c, second + 0x157};
    return out;
}
}
