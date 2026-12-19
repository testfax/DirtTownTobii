#include "cab_center.hpp"
#include "tracking_input.hpp"
#include "tracking_camera.hpp"
#include "camera_math.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace dirt_town_tobii;

namespace {
using Controller = std::array<unsigned char,0x4c0>;
template<typename T> void put(Controller& c,size_t off,T value) {
    std::memcpy(c.data()+off,&value,sizeof(value));
}
void exercise(TrackingSource source) {
    CabCenter request;
    TrackingSettings settings;
    settings.smoothing_seconds=0;
    settings.auto_center_enabled=true;
    TrackingSourceSelector input(settings);
    auto tick=[&](double now) {
        auto result=input.tick(now,.01);
        if (result.reset_view) request.request();
        return result;
    };
    Controller c;
    c.fill(0x5a);
    put(c,0,1u);
    c[0x10]=0;
    put(c,0x174,1.3f);
    put(c,0x178,-.44f);
    assert(!request.apply(c));
    input.submit(source,{},0);
    assert(tick(0).reset_view && request.apply(c));
    // A new physical pose, with the game camera also looking away from center.
    const Pose current{3,-4,5,32,-17,10};
    input.submit(source,current,.01);
    auto moving=tick(.01);
    assert(!moving.reset_view && moving.offset.yaw_deg>10);
    put(c,0x174,-1.2f);
    put(c,0x178,.3f);
    c[0x24]=c[0x274]=1;
    put(c,0x2cc,.45f);
    assert(!request.apply(c));
    input.recenter();
    auto neutral=tick(.02);
    assert(neutral.reset_view && request.requested());
    assert(!tick(.03).reset_view && request.requested());
    // A short buffer, chase/free modes and a held rear view must not consume
    // the pending request. Only a valid cab update applies it.
    assert(!request.apply(std::span(c).first(0x2cf)));
    for (unsigned mode : {0u,2u}) {
        put(c,0,mode);
        auto before=c;
        assert(!request.apply(c) && before==c);
    }
    put(c,0,1u);
    c[0x10]=1;
    auto held=c;
    assert(!request.apply(c) && held==c && request.requested());
    c[0x10]=0;
    auto expected=c;
    put(expected,0x174,0ull);
    expected[0x24]=expected[0x274]=0;
    put(expected,0x2cc,0u);
    assert(request.apply(c) && c==expected && !request.requested());
    // The default is supplied by the game and can have any yaw and pitch.
    NativeCamera cab{{1,2,3,0},1.72f,-.32f,78,0,.01f,400},result{};
    assert(apply_camera_offset(cab,camera_offset_from_tracking(neutral),result));
    assert(!std::memcmp(&result,&cab,sizeof(cab)) && neutral.offset.roll_deg==0);
    put(c,0x174,.61f);
    auto after=c;
    for (int i=4;i<220;++i) {
        input.submit(source,current,i*.01);
        assert(!tick(i*.01).reset_view && !request.apply(c) && c==after);
    }
    input.submit(source,{},2.2);
    assert(tick(2.2).offset.yaw_deg<0);
    input.recenter();
    auto stale=tick(3);
    assert(!stale.receiving && stale.reset_view && stale.offset.yaw_deg==0 && request.apply(c));
    assert(!tick(3.01).reset_view);
    input.submit(source,current,3.02);
    auto resumed=tick(3.02);
    assert(resumed.receiving && resumed.offset.yaw_deg==0 && !resumed.reset_view);
}
}
int main() {
    // Only the verified Look Behind flag may delay the reset. The byte
    // next to it serves a different purpose and must remain untouched.
    for (unsigned flag : {0x10u,0x11u}) {
        CabCenter reset;
        Controller state{};
        put(state,0,1u);
        put(state,CabCenter::look,1.2f);
        state[flag]=1;
        auto held=state;
        reset.request();
        assert(!reset.apply(state,flag) && reset.requested() && state==held);
        assert(!reset.apply(state,0) && !reset.apply(state,0x12) && state==held);
        state[flag]=0;
        state[flag^1]=1;
        assert(reset.apply(state,flag) && !reset.requested());
        assert(state[flag^1]==1 && state[flag]==0);
        for (unsigned i=0;i<8;++i) assert(state[CabCenter::look+i]==0);
    }

    exercise(TrackingSource::Udp);
    exercise(TrackingSource::FreeTrack);
    std::puts("PASS forward cab reset, UDP and FreeTrack, held rear view, stale feed and mouse movement");
}
