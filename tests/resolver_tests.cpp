#include "camera_profile.hpp"
#include <cassert>
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>
#include <vector>
using namespace dirt_town_tobii;

namespace {
using U32=uint32_t;
template<class T=U32> T get(const std::string& b, size_t pos) {
    T v;
    assert(pos<=b.size() && sizeof(v)<=b.size()-pos);
    std::memcpy(&v,b.data()+pos,sizeof(v));
    return v;
}
void set(std::string& b, size_t pos, U32 v) {
    assert(pos<=b.size() && sizeof(v)<=b.size()-pos);
    std::memcpy(b.data()+pos,&v,sizeof(v));
}

// Relocate every section and the unwind table together. The image exists
// only as a data fixture and is never executed or written back to the game.
std::string mapped(const std::string& b, U32 delta=0) {
    U32 pe=get(b,0x3c),opt=pe+24, size=get(b,opt+56), headers=get(b,opt+60);
    assert(size<=128*1024*1024 && headers<=size);
    std::string result(size+delta,0);
    result.replace(0,headers,b,0,headers);
    set(result,opt+56,size+delta);
    for (U32 i=0; i<get<uint16_t>(b,pe+6); ++i) {
        U32 row=opt+get<uint16_t>(b,pe+20)+40*i;
        U32 where=get(b,row+12)+delta, n=std::min(get(b,row+8),get(b,row+16));
        set(result,row+12,where);
        if (n) result.replace(where,n,b,get(b,row+20),n);
    }
    U32 table=get(b,opt+136)+delta;
    set(result,opt+136,table);
    for (U32 i=table; i<table+get(b,opt+140); i+=4) set(result,i,get(result,i)+delta);
    return result;
}

struct Expected {
    const char* build;
    const char* id;
    U32 world,call1,call2,projection,vert,frag,occupied,blocked,mode,player,seat;
    U32 draw,name_call,camera,tick,header_call,mode_read,mode_check,camera_load;
    U32 look_key,select_mode,reset,controller,update;
    std::array<U32,size_t(Ui::Count)> ui;
    bool r15 = false;
};

constexpr Expected dec10{
    "27290801","5c25db8fe242",0xbe7b20,0x9156e2,0x87fa10,0xdfd50,0x1361ee0,0x1361fa0,
    0xc7e810,0xc51e00,0x356e0,0x15b60,0x15b5c,
    0x12055d0,0x8a9166,0x35ba0,0x173a4,0x12638cf,0x8a081d,0x8a0880,0x89a6ab,
    0x8a045d,0x8aa49f,0x8ab4ad,0x89bc25,0x8a2628,
    {0x128D730,0x175A600,0x1751620,0x1755090,0x17550D0,0x177C050,0x1788970,0x178BB90,0x1788E00,0x128B780,0x128C640,0x1289BC0,0x12680B0,0x128E190,0x1267E10,0x1267F00,0x1755290,0x17552F0,0x175A6D0,0x175A6F0,0x175B230,0x17EA9D0,0x17B4720,0x178dbf0,0x1268340}
};
constexpr Expected dec13{
    "27345207","3c3449b46d64",0xc5b460,0x980162,0x8e7870,0xe6150,0x13d6ea0,0x13d6f60,
    0xce6220,0xcb9fa0,0x34a00,0x154f0,0x154ec,
    0x12742b0,0x918b6d,0x34ec0,0x16d44,0x12d917f,0x90fc3c,0x90fc9f,0x9098bb,
    0x90f87d,0x919de2,0x91b324,0x90aeb6,0x911bf8,
    {0x1302BF0,0x17CF5C0,0x17C65E0,0x17CA050,0x17CA090,0x17F1010,0x17FD930,0x1800B50,0x17FDDC0,0x1300C40,0x1301B00,0x12FEDE0,0x12DD8B0,0x1303650,0x12DD610,0x12DD700,0x17CA250,0x17CA2B0,0x17CF690,0x17CF6B0,0x17D01F0,0x185F990,0x18296E0,0x1802bb0,0x12ddb40}
};
constexpr Expected hotfix{
    "25c710534b58","25c710534b58",0xc5b4a0,0x9801a2,0x8e7870,0xe6150,0x13d7a20,0x13d7ae0,
    0xce6260,0xcb9fe0,0x34a00,0x154f0,0x154ec,
    0x12749b0,0x919384,0x34ec0,0x16d44,0x12d9cff,0x90fb8d,0x90fbf0,0x9097fa,
    0x90f7cd,0x919d01,0x91b6ce,0x90ade4,0x911b58,
    {0x1303770,0x17d0140,0x17c7160,0x17cabd0,0x17cac10,0x17f1b90,0x17fe4b0,0x18016d0,0x17fe940,0x13017c0,0x1302680,0x12ff960,0x12de430,0x13041d0,0x12de190,0x12de280,0x17cadd0,0x17cae30,0x17d0210,0x17d0230,0x17d0d70,0x1860510,0x182a260,0x1803730,0x12de6c0}
};
constexpr Expected staging3{
    "staging3 27489676","6b14b4017d86",0xcdd8a0,0x9ff332,0x94e730,0xeb710,0x14b02a0,0x14b0360,
    0xd69820,0xd3ef40,0x351e0,0x158a0,0x1589c,
    0x132cc30,0x9957dd,0x356a0,0x171e4,0x13968bf,0x98c030,0x98c092,0x985aa6,
    0x98bc72,0x99616f,0x9980ea,0x987100,0x98e077,
    {0x13db330,0x18a9240,0x18a0260,0x18a3cd0,0x18a3d10,0x18cac90,0x18d75b0,0x18da7d0,0x18d7a40,0x13d9380,0x13da240,0x13d7520,0x139aff0,0x13dbd90,0x139ad50,0x139ae40,0x18a3ed0,0x18a3f30,0x18a9310,0x18a9330,0x18a9e70,0x1939610,0x1903360,0x18dc830,0x139b280},
    true
};
constexpr uintptr_t base=0x7ff600000000ull;
void check(const CameraAddresses& a, const Expected& e, U32 shift=0, U32 fields=0) {
    assert(a.camera_error.empty());
    assert(a.center_error.empty() && a.behind_offset == (e.r15 ? 0x11u : 0x10u));
    assert(a.gyro_error.empty() && a.cab_aim_offset == e.mode + fields + 0x17c);
    assert(a.cab_active_offset == e.mode + fields + 0x310);
    assert(a.renderer==e.world+shift && a.projection==e.projection+shift);
    assert(a.vertex_uniforms==e.vert+shift && a.fragment_uniforms==e.frag+shift);
    assert(a.occupied==e.occupied+shift && a.blocked==e.blocked+shift);
    assert(a.gameplay_callers[0]==e.call1+5+shift && a.gameplay_callers[1]==e.call2+5+shift);
    assert(a.camera_mode_offset==e.mode+fields && a.player_mode_offset==e.player+fields);
    assert(a.seat_offset==e.seat+fields && a.camera_offset==e.camera+fields && a.tick_offset==e.tick+fields);
    assert(a.name_draw==e.draw+shift && a.name_return==e.name_call+5+shift);
    assert(a.ui.general_call==e.header_call+shift);
    for (size_t i=0;i<e.ui.size();++i) assert(a.ui.functions[i]==e.ui[i]+shift);
    assert(a.ui_error.empty() && a.name_error.empty() && a.roll_error.empty());
}
void rejected(std::string_view data,uintptr_t address=base) {
    if (!address) {
        try { resolve_camera_addresses(data,address); }
        catch (const std::runtime_error&) { return; }
        throw std::runtime_error("Invalid PE accepted");
    }
    auto a=resolve_camera_addresses(data,address,true);
    assert(!a.renderer && !a.name_draw && !a.projection && !a.camera_error.empty());
    assert(a.ui.general_call && a.ui_error.empty());
}

void shared_render_tests(std::string& m,const Expected& e) {
    const U32 sites[]{e.call1,e.call2};
    const U32 original[]{get(m,e.call1+1),get(m,e.call2+1)};
    // DirtTown8Player 1.1.1 redirects 0x8E7870 on 27345207. Model loader
    // stubs both above and below the image, and both possible shared sites.
    for (unsigned shared : {1u,0u}) {
        const U32 stub=shared ? U32(m.size()+0x10000) : U32(-0x10000);
        set(m,sites[shared]+1,stub-sites[shared]-5);
        auto strict=resolve_camera_addresses(m,base);
        assert(!strict.renderer && !strict.camera_error.empty() && strict.ui.general_call==e.header_call);
        auto a=resolve_camera_addresses(m,base,true);
        check(a,e);
        assert(a.redirected_call==int(shared));
        int callbacks[2]{}, previous[2]{};
        // The loader compares the requested target to its own record.
        // If it rejects the shared call no other site should be touched.
        for (unsigned allowed : {0u,1u,2u}) {
            RenderChain chain;
            unsigned count=0;
            auto hook=[&](const char*,U32 site,U32 target,void* fn,void** next) {
                unsigned i=shared ^ count++;
                assert(i<2 && site==sites[i] && target==e.world && fn==&callbacks[i]);
                if (count>allowed) return 0;
                *next=&previous[i];
                return 1;
            };
            bool ok=chain.attach(a,hook,{callbacks,callbacks+1});
            assert(ok==(allowed==2) && count==std::min(allowed+1,2u));
            assert(chain.next[shared]==(allowed ? &previous[shared] : nullptr));
            assert(chain.next[1-shared]==(ok ? &previous[1-shared] : nullptr));
        }
        // Reject two external targets and any conflicting in-image call.
        unsigned other=1-shared;
        set(m,sites[other]+1,stub-sites[other]-5);
        rejected(m);
        set(m,sites[other]+1,original[other]);
        set(m,sites[shared]+1,e.draw-sites[shared]-5);
        rejected(m);
        set(m,sites[shared]+1,original[shared]);
    }
    std::cout<<"PASS "<<e.build<<" shared render calls, loader refusal, Settings without camera\n";
}
void timer_tests(std::string& m,const Expected& e) {
    // Align the common timer block at key + 21 in either encoding.
    const U32 key=e.look_key-(e.r15 ? 3u : 0u), tap=key+21+get(m,key+17);
    const auto held=m.substr(key,68), released=m.substr(tap,41);
    // A different compiler allocation with the same timer computation.
    // Load into XMM1, add into XMM7, reload into XMM6 and XMM5.
    m[key+24]=char(0x8c); m[key+31]=char(0xf3);
    m[key+33]=m[key+42]=char(0xbc);
    m[key+51]=char(0xb4); m[key+60]=char(0x35);
    m[tap+3]=char(0xac); m[tap+16]=char(0xe8); m[tap+34]=char(0xc5);
    check(resolve_camera_addresses(m,base,true),e);
    // A different register on just one side of any data dependency must
    // disable only forward reset, even with a loader-routed camera event.
    for (auto addr : {key+24,key+31,key+33,key+42,key+51,key+60,tap+3,tap+16,tap+34}) {
        const int mask=addr==tap+34 ? 1 : 8;
        m[addr]^=mask;
        auto a=resolve_camera_addresses(m,base,true);
        assert(!a.center_error.empty() && a.renderer==e.world && a.ui.general_call && a.name_draw && a.projection);
        m[addr]^=mask;
    }
    m.replace(key,held.size(),held);
    m.replace(tap,released.size(),released);
    std::cout<<"PASS "<<e.build<<" timer register changes and inconsistent operands\n";
}
void exercise(const std::string& file,const Expected& e) {
    check(resolve_camera_addresses(file,0),e);
    std::string m=mapped(file);
    check(resolve_camera_addresses(m,base),e);
    // The loader routes the camera event before any other plugin runs.
    set(m,e.update+1,U32(m.size()+0x20000)-e.update-5);
    shared_render_tests(m,e);
    timer_tests(m,e);
    // A changed cab branch disables only the optional gyro. Confirm both
    // the raw look pair and the post-tilt roll/activation writes.
    const auto aim = e.r15 ? m.find(std::string("\xc5\xfa\x58\x83\x74\x01\x00\x00",8))
                           : m.find(std::string("\xc4\xc1\x7a\x58\x86\x74\x01\x00\x00",9));
    assert(aim!=m.npos);
    const auto gyro_fields=e.r15 ? std::array<int,9>{4,14,30,54,81,1008,1015,1042,1055}
                                : std::array<int,9>{5,16,33,54,102,959,967,995,1009};
    for (auto delta : gyro_fields) {
        m[aim+delta]^=1;
        auto a=resolve_camera_addresses(m,base,true);
        assert(!a.cab_aim_offset && !a.cab_active_offset && !a.gyro_error.empty());
        assert(a.renderer==e.world && a.projection && a.ui.general_call && a.name_draw && a.center_error.empty());
        m[aim+delta]^=1;
    }
    const U32 d=e.r15 ? 3 : 4;
    const auto key=e.look_key, timer=key+(e.r15 ? 18 : 21);
    const auto behind=key+(e.r15 ? 68 : 72), store=key+(e.r15 ? 77 : 82);
    const auto follow=store+4+d, smooth=follow+5+d, elapsed=smooth+5+d;
    const auto look=e.reset+d, reset_follow=look+8+d, reset_smooth=reset_follow+5+d;
    const auto reset_elapsed=reset_smooth+5+d;
    for (auto addr : {key+1,timer-4,timer+12,timer+21,behind,e.select_mode+d,
                      e.select_mode+d+9,look,look+4,reset_follow,reset_smooth,
                      reset_elapsed,reset_elapsed+9,e.controller+d,e.update-42}) {
        m[addr]^=1;
        auto a=resolve_camera_addresses(m,base,true);
        assert(!a.center_error.empty() && a.renderer==e.world && a.ui.general_call && a.name_draw && a.projection);
        m[addr]^=1;
    }
    for (auto addr : {e.world,e.world+0xdc,e.world+(e.r15 ? 0x7b2 : 0x79e),e.call1,e.call2+1,e.mode_read,e.mode_check,e.occupied+10,
                      e.blocked+34,e.occupied+45,e.blocked+52}) {
        m[addr]^=1;
        rejected(m);
        m[addr]^=1;
    }
    // Exercise another valid pair of XMM registers, then corrupt a stack
    // operand and a value dependency. The two visible camera angles must
    // share the same argument and math function.
    const auto pitch=m.find(std::string("\xc5\xfa\x10\x40\x24\xe8",6),e.world);
    assert(pitch!=m.npos && pitch>e.world+42 && pitch<e.world+0x2000);
    const auto reload=pitch-18;
    auto saved=m.substr(reload,18);
    m[reload+1]=char(0x7a); m[reload+3]=char(0x94);
    m[reload+10]=char(0xfa); m[reload+12]=char(0xbc);
    check(resolve_camera_addresses(m,base,true),e);
    for (auto at : {reload+1,reload+3,reload+5,reload+10,reload+12,reload+14}) {
        m[at]^=1; rejected(m); m[at]^=1;
    }
    m[reload+10]=m[reload+1]; m[reload+12]=m[reload+3];
    rejected(m);
    m.replace(reload,18,saved);
    // Seeing both valid compiler encodings must never select the first
    // plausible camera via scan order. Construct the other form in memory.
    auto mode=m.substr(e.mode_read-d,38+d);
    if (e.r15) mode.replace(2,1,std::string("\xbc\x24",2));
    else mode.replace(2,2,std::string("\xbf",1));
    const auto spare=e.world+600;
    auto keep=m.substr(spare,mode.size());
    m.replace(spare,mode.size(),mode);
    rejected(m);
    m.replace(spare,mode.size(),keep);
    // Redirect the exclusion check to a near-twin which returns the opposite boolean.
    U32 edge=e.mode_check+52;
    set(m,edge,get(m,edge)+0x110);
    rejected(m);
    set(m,edge,get(m,edge)-0x110);
    // A second identical match must not be picked by position or scan order.
    auto duplicate=m.substr(e.call1-41,55);
    auto backup=m.substr(e.world+600,55);
    m.replace(e.world+600,55,duplicate);
    rejected(m);
    m.replace(e.world+600,55,backup);
    for (auto addr : {e.draw,e.name_call+1,e.camera_load,e.call2-22}) {
        m[addr]^=1;
        auto a=resolve_camera_addresses(m,base);
        assert(!a.name_draw && !a.name_error.empty() && a.projection && a.ui.general_call && a.renderer==e.world);
        m[addr]^=1;
    }
    for (auto addr : {e.projection,e.vert,e.frag}) {
        m[addr]^=1;
        auto a=resolve_camera_addresses(m,base);
        assert(!a.projection && !a.roll_error.empty() && a.name_draw && a.ui.general_call && a.renderer==e.world);
        m[addr]^=1;
    }
    for (auto addr : {e.ui[0],e.ui[2]+3,e.header_call+1,e.ui[size_t(Ui::Render)]}) {
        m[addr]^=1;
        auto a=resolve_camera_addresses(m,base);
        assert(!a.ui.general_call && !a.ui_error.empty() && a.name_draw && a.projection && a.renderer==e.world);
        m[addr]^=1;
    }
    const U32 shift=0x3000, change=0x180;
    m=mapped(file,shift);
    for (auto at : {e.mode_read,e.mode_check,e.occupied+10,e.occupied+34,e.blocked+9,e.blocked+34,
                    behind,store,follow,smooth,elapsed,
                    e.select_mode+d,look,reset_follow,reset_smooth,reset_elapsed,e.controller+d,
                    e.call1-18,e.call2-22,e.camera_load-(d+4),e.camera_load,
                    e.camera_load+(e.r15 ? 24 : 26),e.camera_load+(e.r15 ? 58 : 61),
                    e.name_call-(e.r15 ? 64 : 65),e.name_call-30}) {
        set(m,shift+at,get(m,shift+at)+change);
    }
    auto id=m.find(e.id);
    assert(id!=m.npos);
    for (; id!=m.npos; id=m.find(e.id,id+12)) m.replace(id,12,"0000abcd1234");
    check(resolve_camera_addresses(m,base),e,shift,change);
    std::cout<<"PASS "<<e.build<<" raw and mapped image, relocated code, new build ID and fields, "
                "ambiguous and corrupt targets, feature isolation\n";
}
} // namespace

int main(int argc,char** argv) {
    rejected("",0);
    rejected(std::string(512,0),0);
    if (argc==1) std::cout<<"No EXEs supplied. Only malformed image guards tested.\n";
    for (int i=1;i<argc;++i) {
        std::ifstream input(argv[i], std::ios::binary);
        if (!input) return 1;
        std::string file{std::istreambuf_iterator<char>(input),{}};
        if (file.find(staging3.id)!=file.npos) exercise(file,staging3);
        else if (file.find(hotfix.id)!=file.npos) exercise(file,hotfix);
        else if (file.find(dec13.id)!=file.npos) exercise(file,dec13);
        else if (file.find(dec10.id)!=file.npos) exercise(file,dec10);
        else {
            auto a=resolve_camera_addresses(file,0);
            std::cout<<"Scan result, renderer "<<std::hex<<a.renderer<<", roll "<<a.projection
                     <<", plates "<<a.name_draw<<", Settings "<<a.ui.general_call<<"\n"
                     <<a.camera_error<<" "<<a.roll_error<<" "<<a.name_error<<" "<<a.ui_error<<" "<<a.center_error<<" "<<a.gyro_error<<"\n";
            if (!a.renderer || !a.projection || !a.name_draw || !a.ui.general_call ||
                !a.behind_offset || !a.cab_aim_offset || !a.cab_active_offset) return 1;
            std::cout<<"All required features resolved. No address fixture for this build.\n";
        }
    }
}
