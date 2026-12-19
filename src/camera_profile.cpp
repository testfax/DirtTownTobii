// Native function fingerprints and PE parsing adapted from:
// https://github.com/ecke101/dirttown-vr-mod
// commit 50b07c797ac50411b4b8cdc9c1d46d8120bea439
// Copyright (c) 2026 Dirt Town VR Mod contributors, MIT.
// This file only identifies native desktop camera entry points. It has no VR code
// or runtime dependency. See licenses/CameraResearch-MIT.txt.
#include "camera_profile.hpp"
#include "cab_center.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <vector>

namespace dirt_town_tobii {
namespace {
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
    uint32_t text_start = 0;
    std::string_view text;
    std::vector<Function> functions;

    GameImage(std::string_view image, uintptr_t mappedBase) : bytes(image) {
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
        if (imageSize > 512u * 1024 * 1024) throw std::runtime_error("Implausible image size");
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
            if ((flags & executable) && bytes.substr(field, 8) == std::string_view(".text\0\0\0", 8)) {
                if (text_start || !rva || !available) throw std::runtime_error("Invalid .text");
                text_start = rva;
                text = bytes.substr(offset, available);
            }
            sections.push_back({rva, available, offset, flags, size});
        }
        if (!text_start) throw std::runtime_error("Missing executable .text");
        const auto entries = region(read<uint32_t>(bytes, optional + 136),
                                    read<uint32_t>(bytes, optional + 140), readable);
        if (entries.empty() || entries.size() % 12)
            throw std::runtime_error("Missing or invalid x64 function table");
        functions.reserve(entries.size() / 12);
        for (size_t i = 0; i < entries.size(); i += 12) {
            const auto begin = read<uint32_t>(entries, i), end = read<uint32_t>(entries, i + 4);
            if (begin >= end || (!functions.empty() && begin < functions.back().rva + functions.back().size) ||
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

    uint32_t value(uint32_t rva) const {
        return read<uint32_t>(region(rva, 4, executable), 0);
    }
    int64_t destination(uint32_t operand) const {
        return int64_t(operand) + 4 + read<int32_t>(region(operand, 4, executable), 0);
    }
    bool outside_image(uint32_t operand) const {
        auto address = destination(operand);
        return address < 0 || uint64_t(address) >= bytes.size();
    }
    uint32_t relative(uint32_t operand) const {
        auto address = destination(operand);
        if (address <= 0 || address > UINT32_MAX) throw std::runtime_error("Invalid relative reference");
        return uint32_t(address);
    }
    Function owner(uint32_t rva) const {
        auto it = std::upper_bound(functions.begin(), functions.end(), rva,
            [](uint32_t key, Function fn){ return key < fn.rva; });
        if (it == functions.begin() || rva - (it-1)->rva >= (it-1)->size)
            throw std::runtime_error("Address outside x64 function table");
        return *(it-1);
    }
};

void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

// Parse once per pattern at initialization. Choose the longest literal span
// to find candidates, then check the whole masked instruction sequence.
class Pattern {
    std::string literal, mask;
    size_t anchor = 0, length = 0;
    static unsigned digit(char c) {
        if (c >= '0' && c <= '9') return c-'0';
        if (c >= 'a' && c <= 'f') return c-'a'+10;
        throw std::logic_error("Invalid signature digit");
    }
public:
    explicit Pattern(std::string_view hex) {
        size_t run = 0;
        require(hex.size()%2 == 0, "Invalid signature length");
        for (size_t i=0; i<hex.size(); i+=2) {
            bool fixed = hex.substr(i,2) != "??";
            literal.push_back(fixed ? char(digit(hex[i])*16 + digit(hex[i+1])) : 0);
            mask.push_back(char(fixed));
            run = fixed ? run+1 : 0;
            if (run > length) { length = run; anchor = literal.size()-run; }
        }
        require(length >= 2, "Missing signature anchor");
    }
    size_t size() const { return literal.size(); }
    bool matches(std::string_view code) const {
        if (code.size() < size()) return false;
        for (size_t i=0; i<size(); ++i) if (mask[i] && literal[i]!=code[i]) return false;
        return true;
    }
    uint32_t unique(std::string_view bytes, uint32_t start, const char* name, bool optional = false) const {
        const auto key = std::string_view(literal).substr(anchor,length);
        uint32_t found = 0;
        for (size_t pos=anchor; (pos=bytes.find(key,pos))!=bytes.npos; ++pos) {
            if (!matches(bytes.substr(pos-anchor))) continue;
            if (found) throw std::runtime_error(std::string("Multiple matches for ")+name);
            found = start + uint32_t(pos-anchor);
        }
        if (!found && !optional) throw std::runtime_error(std::string("Missing ")+name);
        return found;
    }
};

uint32_t site(const GameImage& g, const char* name, const char* hex) {
    Pattern pattern(hex);
    auto rva = pattern.unique(g.text, g.text_start, name);
    auto f = g.owner(rva);
    require(rva+pattern.size() <= f.rva+f.size, "Pattern crosses a function boundary");
    return rva;
}

// Accept either compiler layout only when there is exactly one candidate
// across both. Never pick a layout by Steam branch or build number.
struct VariantSite { uint32_t rva; bool alternate; };
VariantSite variant_site(const GameImage& g, const char* name, const char* first, const char* second) {
    const Pattern a(first), b(second);
    const auto x=a.unique(g.text,g.text_start,name,true);
    const auto y=b.unique(g.text,g.text_start,name,true);
    if (x && y) throw std::runtime_error(std::string("Conflicting layouts for ")+name);
    if (!x && !y) throw std::runtime_error(std::string("Missing ")+name);
    auto rva=x ? x : y;
    auto f=g.owner(rva);
    require(rva+(x ? a : b).size() <= f.rva+f.size, "Pattern crosses a function boundary");
    return {rva, y!=0};
}

uint32_t entry(const GameImage& g, const char* name, const char* hex, const char* next=nullptr) {
    Pattern pattern(hex);
    uint32_t result = 0;
    for (auto fn : g.functions) {
        if (fn.rva < g.text_start || fn.rva-g.text_start >= g.text.size() || fn.size < pattern.size()) continue;
        if (!pattern.matches(g.text.substr(fn.rva-g.text_start, fn.size))) continue;
        // Two font getters have identical bodies. Require the companion font
        // pointer getter immediately after the one used by Settings.
        if (next && !Pattern(next).matches(g.region(fn.rva+fn.size, 16, executable))) continue;
        if (result) throw std::runtime_error(std::string("Ambiguous ")+name);
        result = fn.rva;
    }
    if (!result) throw std::runtime_error(std::string("Missing ")+name);
    return result;
}

uint32_t callee(const GameImage& g, uint32_t call) {
    require(g.region(call,1,executable)=="\xe8", "Expected direct call");
    auto target = g.relative(call+1);
    require(g.owner(target).rva==target, "Call does not target a function entry");
    return target;
}
uint32_t field(const GameImage& g, uint32_t at) {
    auto value = g.value(at);
    require(value>=0x1000 && value<=0x100000 && value%4==0, "Implausible Sim field");
    return value;
}

UiAddresses resolve_ui(const GameImage& g) {
    static constexpr struct { Ui id; const char *name, *pattern; } signatures[] = {
#include "ui_signatures.inc"
    };
    static_assert(std::size(signatures)==size_t(Ui::Count));
    UiAddresses result;
    for (auto sig : signatures) {
        result.functions[size_t(sig.id)] = entry(g, sig.name, sig.pattern,
            sig.id==Ui::FontSize ? "488b05????????488b8050130000c3" : nullptr);
    }
    const auto context = g.relative(result[Ui::GetIO]+3);
    require(g.mappedRegion(context,8,0x80000000) && g.relative(result[Ui::Render]+30)==context,
            "ImGui context mismatch");
    for (auto id : {Ui::NextPosition, Ui::NextSize, Ui::DrawList, Ui::FontSize, Ui::Cursor,
                    Ui::SetCursor, Ui::SameLine, Ui::Available})
        require(g.relative(result[id]+3)==context, "Inconsistent ImGui global");
    auto start = site(g, "Settings header call",
        "488d0d????????c5fe7f9424????????c5fa58c0c57a7f8424????????c5fa118424????????c5f877e8????????4889c1e8????????4084f60f85????????");
    require(g.region(g.relative(start+3),8,readable)==std::string_view("GENERAL\0",8),
            "Settings label changed");
    result.general_call = start+49;
    require(callee(g,result.general_call)==result[Ui::General], "Wrong Settings header target");
    return result;
}

// Check the timer's data flow without pinning temporary XMM registers to
// one compiler allocation. These are the two-byte VEX forms used below.
bool timer_registers(std::string_view held, std::string_view released) {
    // ModR/M = 10 reg 100 for [rsp+disp32]. The following SIB byte and
    // each instruction's opcode are checked by the surrounding patterns.
    auto stack_reg=[](uint8_t operand) {
        require((operand & 0xc7)==0x84, "Changed Look Behind stack operand");
        return (operand >> 3) & 7;
    };
    const int input=stack_reg(held[3]);
    const int sum=stack_reg(held[12]);
    const int elapsed=stack_reg(held[30]);
    const int tap=stack_reg(released[3]);
    // VADDSD's first source is encoded inverted in VEX.vvvv. Its result
    // must be the value stored, and both comparisons must use the reloads.
    return uint8_t(held[10])==(0xfb ^ (input<<3)) && stack_reg(held[21])==sum &&
           uint8_t(held[39])==(0x05 | (elapsed<<3)) &&
           tap!=0 && uint8_t(released[16])==(0xc0 | (tap<<3)) &&
           uint8_t(released[34])==(0xc0 | tap);
}

uint32_t resolve_cab_center(const GameImage& g, uint32_t mode_site, uint32_t mode, bool r15) {
    const auto frame=g.owner(mode_site);
    const auto body=g.region(frame.rva,frame.size,executable);
    auto at=[&](uint32_t rva, const char* pattern) {
        Pattern p(pattern);
        return rva>=frame.rva && rva-frame.rva<body.size() && p.matches(body.substr(rva-frame.rva));
    };
    // Follow the released Look Behind action to the short-tap branch. The
    // held and released paths must use the same timer and threshold.
    // Compared to R12, R15-based loads omit the SIB byte. The timer
    // instructions stay the same even when the input argument moves.
    auto key=Pattern(r15 ?
        "ba15000000e8????????84c00f84????????c5fb10??24????????"
        "c5??58??24????????c5fb11??24????????c5fb10??24????????"
        "c5f92f??????????0f97c0413887????????7422418887????????"
        "41c687????????0041c687????????0041c787????????00000000" :
        "ba150000004c89f9e8????????84c00f84????????c5fb10??24????????"
        "c5??58??24????????c5fb11??24????????c5fb10??24????????"
        "c5f92f??????????0f97c041388424????????742641888424????????"
        "41c68424????????0041c68424????????0041c78424????????00000000")
        .unique(body,frame.rva,"Look Behind input");
    const auto timer=key+(r15 ? 18 : 21);
    auto tap=g.relative(timer-4);
    require(at(tap,"c5fb10??24????????c5f957c0c5f92f??0f86????????c5fb1005????????"
                   "c5f92f??0f87????????48c78424????????00000000e9????????") &&
            timer_registers(body.substr(timer-frame.rva,47),body.substr(tap-frame.rva,41)) &&
            g.value(timer+5)==g.value(timer+23) && g.value(timer+23)==g.value(timer+32) &&
            g.value(timer+32)==g.value(tap+5) && g.value(tap+5)==g.value(tap+45) &&
            g.relative(timer+40)==g.relative(tap+27) &&
            g.relative(tap+19)==timer+27 && g.relative(tap+54)==timer+27,
            "Changed Look Behind timer");
    auto select=g.relative(tap+37);
    const uint32_t disp=r15 ? 3 : 4;
    require(at(select,r15 ? "418b87????????83f8010f84????????85c00f85????????" :
                            "418b8424????????83f8010f84????????85c00f85????????") &&
            g.value(select+disp)==mode && g.relative(select+disp+17)==tap+41,
            "Changed camera mode selection");
    auto reset=g.relative(select+disp+9);
    const auto behind=g.value(key+(r15 ? 68 : 72));
    const auto follow=reset+disp+8;
    const auto zero=follow+2*(disp+5);
    require(at(reset,r15 ?
            "49c787????????0000000041c687????????0041c687????????0041c787????????00000000e9????????" :
            "49c78424????????0000000041c68424????????0041c68424????????0041c78424????????00000000e9????????") &&
            g.relative(zero+disp+9)==tap+41 && g.value(reset+disp)==mode+CabCenter::look &&
            g.value(follow+disp)==mode+CabCenter::follow &&
            g.value(follow+2*disp+5)==mode+CabCenter::smooth &&
            g.value(zero+disp)==mode+CabCenter::elapsed &&
            behind>=mode && CabCenter::valid_behind(behind-mode) &&
            g.value(key+(r15 ? 77 : 82))==behind &&
            g.region(key+(r15 ? 81 : 86),3*disp+18,executable)==g.region(follow,3*disp+18,executable),
            "Changed native cab reset");

    // ML_CAMERA passes the fourth argument. Confirm it is the controller
    // whose mode and fields we just verified. The loader redirects the call.
    auto save=Pattern(r15 ?
        "c4e37538e001c4e1f96ee848898424????????488d8424????????c4e3d122c801c5fe7fa424????????" :
        "c4e37538e801c4e1f96e??48898424????????488d8424????????c5fe7fac24????????")
        .unique(body,frame.rva,"camera controller pointer");
    auto update=Pattern(r15 ?
        "4c8b8c24????????48c744242800000000488d9424????????4c8b8424????????"
        "c57a116424204c89f989442430e8????????0fb68424????????84c0" :
        "4c8b8c24????????48c744242800000000488d9424????????4c8b8424????????"
        "c57a116424204c89e189442430e8????????0fb68424????????84c0")
        .unique(body,frame.rva,"camera update");
    const auto load=r15 ? save-15 :
        (at(save-20,"498d8424????????48c78424????????00000000") ? save-20 : save-8);
    require(at(load,r15 ? "498d87????????c68424????????00" : "498d8424????????") &&
            g.value(load+disp)==mode && g.value(save+15)==g.value(update+4) &&
            save<key && key<update, "Changed camera event argument");
    return behind-mode;
}

void resolve_cab_gyro(const GameImage& g, CameraAddresses& out) {
    // Locate the controller's independent yaw and pitch *before* the cab
    // basis is applied. Check the same look pair cleared by the F6 reset,
    // Look Behind, the native pitch clamp and the two consecutive stores.
    const auto [at,rbx] = variant_site(g, "cab aim before tilt",
        "c4c17a5886????????c5e857d241807e??007408c5fa1015????????"
        "c4c172588e????????c5ea58c0c5fa1015????????"
        "c4c17a1186????????c5f82fd1c5fa114620770cc5fa1015????????c5ea5dd1"
        "4c8d8424????????488d9424????????c4c17a1196????????c5fa104e20",
        "c5fa5883????????c5e857d2807b??007408c5fa1015????????c5f2588b????????"
        "c5ea58c0c5fa1015????????c5f82fd1c5fa1183????????c5fa114720770c"
        "c5fa1015????????c5ea5dd1c5fa1193????????c5fa104f204c8d8424????????488d9424????????");
    const auto yaw = g.value(at+54);
    require(g.value(at+(rbx ? 4 : 5)) == CabCenter::look &&
            g.value(at+(rbx ? 30 : 33)) == CabCenter::look+4 &&
            (g.value(at+(rbx ? 14 : 16)) & 255) == out.behind_offset &&
            yaw == CabCenter::look+8 && g.value(at+(rbx ? 81 : 102)) == yaw+4,
            "Inconsistent cab look and aim fields");
    const auto fn = g.owner(at);
    const auto body = g.region(fn.rva,fn.size,executable);
    const auto roll = Pattern(rbx ?
        "c5fa11472c80bb????????000f85????????c5fa104730c4e37921472810c5f81383????????c74730cdcc4c3dc683????????01" :
        "c5fa11462c4180be????????000f85????????c5fa104630"
        "c4e37921462810c4c1781386????????c74630cdcc4c3d41c686????????01")
        .unique(body,fn.rva,"cab roll and active view");
    const auto active = g.value(roll+(rbx ? 7 : 8));
    require(roll > at+106 && active > yaw+8 && active < 0x500 &&
            g.value(roll+(rbx ? 34 : 36))==active+4 && g.value(roll+(rbx ? 47 : 50))==active,
            "Inconsistent cab activation fields");
    out.cab_aim_offset = out.camera_mode_offset + yaw;
    out.cab_active_offset = out.camera_mode_offset + active;
}

void resolve_roll(const GameImage& g, CameraAddresses& out) {
    auto renderer = g.owner(out.renderer);
    auto body = g.region(renderer.rva,renderer.size,executable);
    // Verify the dimension loads, aspect calculation, call and subsequent
    // yaw load inside the chosen renderer, independently of its start RVA.
    auto projection_block = Pattern(
        "8b8340010000c5c057ffc4c17a109f????????488d8c24????????488b9424????????c4e1c22ad0"
        "8b8344010000c4e1c22ac0418b87????????c5ea5ed0c4e1c22ac0418b87????????c4e1c22ac8"
        "c5fa59c3c5f259cbc5fa5fc1c5fa5905????????c5fa100d????????c5f25fd8e8????????"
        "488b8424????????4c8d8424????????488d9424????????c5fa104020").unique(body,renderer.rva,"projection call");
    auto projection = callee(g,projection_block+111);
    require(Pattern("56534881ecc8000000c5f811b424a0000000c5f811bc24b00000004889cb4889d6488d4c2460"
                    "c5fa119c24f8000000c5f810fae8????????c5fa1005????????c5fa594628c5fa5e05????????"
                    "c5fa5905????????c5fa107630").matches(g.region(projection,g.owner(projection).size,executable)),
            "Changed projection camera layout");
    auto vertex = entry(g,"vertex uniforms",
        "4883ec284885c974??4d85c00f84????????83fa0377??488b0180b8ac0200000074??80b9090100000075??488b80180100004883c42848ffe0");
    auto fragment = entry(g,"fragment uniforms",
        "4883ec284885c974??4d85c00f84????????83fa0377??488b0180b8ac0200000074??80b9090100000075??488b80200100004883c42848ffe0");
    out.projection=projection;
    out.vertex_uniforms=vertex;
    out.fragment_uniforms=fragment;
}

void resolve_plates(const GameImage& g, CameraAddresses& out, uint32_t mode_site, uint32_t tick, bool r15) {
    auto camera = site(g,"native camera initialization", r15 ?
        "498987????????498d87????????4c8b8424????????498d9f????????c4c17d1187????????"
        "4889c2c5f81005????????c4e3c922f30148898424????????c4c1781187????????" :
        "49898424????????498d8424????????4c8b8424????????498d9c24????????c4c17d118424????????4889c2c5f81005????????c4e3c922f30148898424????????c4c178118424????????");
    auto offset=field(g,camera+(r15 ? 10 : 12));
    require(offset%8==0 && offset==field(g,camera+(r15 ? 34 : 38)) &&
            offset+48==field(g,camera+(r15 ? 3 : 4)) &&
            offset+32==field(g,camera+(r15 ? 68 : 73)),
            "Inconsistent camera layout");
    auto setup = site(g,"nameplate draw call", r15 ?
        "488bbc24????????498d8f????????4c89fa4989f8e8????????4531c04c89fa4c89e9e8????????"
        "c4c17e6f87????????488d9424????????4989f84c89e9c5fe7f8424????????c5f877e8????????488b9c24????????" :
        "488bbc24????????498d8c24????????4c89e24989f8e8????????4531c04c89e24c89f1e8????????"
        "c4c17e6f8424????????488d9424????????4989f84c89f1c5fe7f8424????????c5f877e8????????488b9c24????????");
    auto frame = g.owner(mode_site).rva;
    require(g.owner(camera).rva==frame && g.owner(setup).rva==frame &&
            field(g,setup+(r15 ? 11 : 12))==offset+96 && field(g,setup+(r15 ? 45 : 47))==offset+96 &&
            g.value(setup+(r15 ? 53 : 55))==g.value(setup+(r15 ? 68 : 70)) &&
            g.value(camera+(r15 ? 59 : 63))==g.value(setup+4),
            "Nameplate camera does not belong to this frame");
    auto draw=callee(g,setup+(r15 ? 75 : 77));
    auto body=g.region(draw,g.owner(draw).size,executable);
    require(Pattern("4157415641554154555756534881ecc8020000c5f811b42420020000").matches(body),
            "Changed nameplate renderer");
    auto stored=Pattern("4c898424????????4989c7e8????????31c94889c6").unique(body,draw,"nameplate camera argument");
    auto readback=Pattern("488b8424????????48c78424????????00000000c57a11742474c57a105020c5fa107024c57a117c2478c5fa10402c")
        .unique(body,draw,"nameplate camera angles");
    require(g.value(stored+4)==g.value(readback+4), "Changed nameplate camera argument");
    out.camera_offset=offset;
    out.name_draw=draw;
    out.name_return=setup+(r15 ? 80 : 82);
    out.tick_offset=tick;
}
CameraAddresses resolve_camera(const GameImage& g, bool loader_chaining) {
    CameraAddresses out;
    auto first=site(g,"primary gameplay renderer call",
        "4c8b4308488b0b4989f948896c24284889f2c4c14a2ab0????????c5ca5e35????????c5fa11742420e8????????90c5f810b424????????");
    auto second=site(g,"alternate gameplay renderer call",
        "488b1e4c8b460848896c2428c5f857c04889fa4889d9c4c17a2a80????????c5fa5e05????????c5fa114424204c8b4e18e8????????904881c4????????5b5e5f5d");
    require(g.owner(first).rva!=g.owner(second).rva, "Gameplay render callers overlap");
    // Mod Loader can route one E8 to a stub above or below the game image.
    // Keep the surrounding patterns, the other direct call and all renderer
    // checks mandatory. In-image mismatches must still fail immediately.
    const uint32_t calls[] = {first+41,second+49};
    uint32_t renderer = 0;
    for (int i=0; i<2; ++i) {
        if (loader_chaining && g.outside_image(calls[i]+1)) {
            require(out.redirected_call<0, "No direct gameplay renderer call to verify");
            out.redirected_call=i;
            continue;
        }
        auto target=callee(g,calls[i]);
        require(!renderer || renderer==target, "Gameplay render calls disagree");
        renderer=target;
    }
    auto world=g.region(renderer,g.owner(renderer).size,executable);
    require(Pattern("4157b8????????41564155415455575653e8????????4829c4c5f811b424????????").matches(world),
            "Changed world renderer");
    // Match the actual fourth argument saved by the renderer to the camera
    // reloaded for both yaw and pitch. Allow the stack frame itself to move.
    auto saved=Pattern("48c1f8064c898c24????????490fafc0488d0c48").unique(world,renderer,"camera argument");
    auto yaw=Pattern("488b8424????????4c8d8424????????488d9424????????c5fa104020e8????????")
        .unique(world,renderer,"world camera yaw");
    auto pitch=Pattern("488b8424????????4c8d8424????????488d9424????????c5??10??24????????c5??10??24????????c5fa104024e8????????")
        .unique(world,renderer,"world camera pitch");
    // XMM allocation varies. Validate both stack reads against the two
    // outputs of the yaw call instead of hard-coding XMM6 and XMM9.
    auto xmm=[&](uint32_t pos) {
        const auto vex=g.value(pos+1)&255, operand=g.value(pos+3)&255;
        require((vex==0xfa || vex==0x7a) && (operand&0xc7)==0x84, "Changed camera stack load");
        return ((operand>>3)&7) + (vex==0x7a ? 8 : 0);
    };
    const auto first_reg=xmm(pitch+24), second_reg=xmm(pitch+33);
    require(first_reg && second_reg && first_reg!=second_reg &&
            g.value(yaw+12)==g.value(pitch+29) && g.value(yaw+20)==g.value(pitch+38) &&
            g.value(saved+8)==g.value(yaw+4) && g.value(saved+8)==g.value(pitch+4) &&
            callee(g,yaw+29)==callee(g,pitch+47), "World camera argument or angle layout changed");
    out.renderer=renderer;
    out.gameplay_callers={first+46,second+54};

    auto [mode,r15]=variant_site(g,"cab mode comparison",
        "4183bc24????????010f84????????0fb69c24????????84db0f84????????c5fa109c24????????31db",
        "4183bf????????010f84????????0fb69c24????????84db0f84????????c5fa109c24????????31db");
    auto check=site(g,"cab mode and seat check", r15 ?
        "418bbf????????85ff0f94c009c30fb6d34c89f9e8????????80bc24????????0074??0fb69424????????4c89f9e8????????4c89f9e8????????84c0" :
        "418bac24????????85ed0f94c009c30fb6d34c89e1e8????????80bc24????????0074??0fb69424????????4c89e1e8????????4c89e1e8????????84c0");
    require(g.owner(check).rva==g.owner(mode).rva && field(g,mode+(r15 ? 3 : 4))==field(g,check+(r15 ? 3 : 4)),
            "Camera mode reads disagree");
    out.camera_mode_offset=field(g,mode+(r15 ? 3 : 4));
    out.occupied=entry(g,"vehicle occupant helper",
        "534883ec304989ca83b9????????0274??31c04883c4305bc30f1f80000000008b81????????85c078??4c8b81????????4c8b99????????4889c34d29c349c1fb034c39d873??498b14c04885d20f84????????");
    out.blocked=callee(g,check+(r15 ? 54 : 55));
    auto helper=g.region(out.blocked,g.owner(out.blocked).size,executable);
    require(Pattern(
        "4883ec384989ca83b9????????0274??31c04883c438c3660f1f8400000000008b81????????85c078??4c8b89????????4c8b99????????4d29cb49c1fb034c39d873??498b14c14885d274??4c8b81????????4c894c24284c89c14c89442420e8????????4885c074??496392????????490392????????4c39da73??4c8b4c2428498b0cd14885c974??4c8b442420498b4010").matches(helper), "Changed cab exclusion helper");
    Pattern("8b80????????c1e81f4883c438c3").unique(helper,out.blocked,"cab exclusion result");
    out.player_mode_offset=field(g,out.occupied+10);
    out.seat_offset=field(g,out.occupied+34);
    require(out.player_mode_offset==field(g,out.blocked+9) &&
            out.seat_offset==field(g,out.blocked+34) && out.seat_offset+4==out.player_mode_offset &&
            field(g,out.occupied+45)==field(g,out.blocked+45) &&
            field(g,out.occupied+52)==field(g,out.blocked+52) &&
            field(g,out.occupied+45)+8==field(g,out.occupied+52) &&
            out.camera_mode_offset>out.player_mode_offset,
            "Inconsistent cab and seat layout");

    try { out.behind_offset=resolve_cab_center(g,mode,out.camera_mode_offset,r15); }
    catch (const std::runtime_error& e) { out.center_error=e.what(); }
    if (out.center_error.empty()) {
        try { resolve_cab_gyro(g,out); }
        catch (const std::runtime_error& e) { out.gyro_error=e.what(); }
    } else out.gyro_error = "Cab controller layout unavailable";
    try { resolve_roll(g,out); }
    catch (const std::runtime_error& e) { out.roll_error=e.what(); }
    try {
        auto tick=field(g,first+23);
        require(tick==field(g,second+27), "Simulation ticks disagree");
        resolve_plates(g,out,mode,tick,r15);
    } catch (const std::runtime_error& e) { out.name_error=e.what(); }
    return out;
}
} // namespace

CameraAddresses resolve_camera_addresses(std::string_view image, uintptr_t mapped_base, bool loader_chaining) {
    GameImage g(image,mapped_base);
    CameraAddresses out;
    try { out=resolve_camera(g,mapped_base && loader_chaining); }
    catch (const std::runtime_error& e) { out.camera_error=e.what(); }
    try { out.ui=resolve_ui(g); }
    catch (const std::runtime_error& e) { out.ui_error=e.what(); }
    return out;
}
}
