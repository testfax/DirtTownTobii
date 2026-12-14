#include "tracking_camera.hpp"
#include "tracking_input.hpp"
#include "camera_math.hpp"
#include <array>
#include <cassert>
#include <cstdio>
#include <cstring>
using namespace dirt_town_tobii;

namespace {
void check_entry(TrackingSource source) {
    CabCenter cab;
    TrackingSettings settings;
    settings.auto_center_enabled=false;
    TrackingSourceSelector tracker(settings);
    std::array<unsigned char,0x4c0> state{};
    CabView view{0,{7,2}};
    uintptr_t world=1;
    bool allowed=true, enabled=true;
    auto frame=[&] {
        std::memcpy(state.data(),&view.mode,sizeof(view.mode));
        return cab.observe(world,view) && allowed && cab.apply(state);
    };
    auto look_away=[&] {
        const float mouse[]{1.1f,-.4f};
        std::memcpy(state.data()+CabCenter::look,mouse,sizeof(mouse));
    };
    auto forward=[&] {
        uint64_t look;
        std::memcpy(&look,state.data()+CabCenter::look,sizeof(look));
        return look==0;
    };
    auto tick=[&](double now) {
        return tick_cab_tracking(tracker,cab,enabled,true,now,.01);
    };
    auto neutral=[&](const TrackingOutput& out) {
        assert(out.reset_view && !cab.requested() && forward());
        NativeCamera base{{1,2,3,0},1.43f,-.18f,75,0,.01f,400}, result{};
        assert(apply_camera_offset(base,camera_offset_from_tracking(out),result));
        assert(std::memcmp(&base,&result,sizeof(base))==0 && out.offset.roll_deg==0);
    };

    // A source starts while in third person. Return with nonzero head and mouse angles.
    look_away();
    assert(tracker.submit(source,{},0));
    assert(tick(0).reset_view && !frame() && !forward());
    const Pose tilted{2,-3,1,25,-11,8};
    assert(tracker.submit(source,tilted,.01));
    assert(tick(.01).offset.yaw_deg>0 && !frame());
    view.mode=1;
    assert(frame() && cab.entry_number()==1);
    neutral(tick(.02));
    look_away();
    assert(tracker.submit(source,{},.03));
    assert(tick(.03).offset.yaw_deg<0);
    for (int i=4; i<35; ++i) {
        allowed=i%2==0; // focus/menu changes do not re-arm entry
        state[CabCenter::behind]=i%3==0;
        assert(!frame() && !forward() && !tick(i*.01).reset_view);
    }
    allowed=true;
    state[CabCenter::behind]=0;
    assert(!frame() && !forward() && cab.entry_number()==1);

    // No key or new transport needed on a subsequent switch back to first person.
    view.mode=2;
    assert(!frame() && !forward());
    view.mode=1;
    allowed=false;
    assert(!frame() && !forward());
    allowed=true;
    state[CabCenter::behind]=1;
    assert(!frame() && !forward() && cab.entry_number()==1);
    state[CabCenter::behind]=0;
    assert(frame() && cab.entry_number()==2);
    neutral(tick(.35));
    look_away();
    assert(!frame() && !forward());

    // Manual key still works inside the cab and cannot re-arm auto entry.
    tracker.recenter();
    assert(tick(.36).reset_view && frame() && forward());
    assert(!frame() && cab.entry_number()==2);
    view.occupant.player=1;
    look_away();
    assert(!frame() && !forward());
    view.occupant.player=2;
    view.occupant.seat=-1;
    assert(!frame() && !forward());
    view.occupant.seat=7;
    assert(frame() && cab.entry_number()==3);
    neutral(tick(.37));
    view.occupant.seat=9;
    look_away();
    assert(frame() && cab.entry_number()==4);
    neutral(tick(.38));
    ++world;
    look_away();
    assert(frame() && cab.entry_number()==5);
    neutral(tick(.39));

    // A stale source waits for the next pose without pulling the mouse back.
    view.mode=0;
    assert(!frame());
    tick(2.);
    look_away();
    view.mode=1;
    assert(frame() && forward() && !tick(2.01).receiving);
    look_away();
    assert(tracker.submit(source,tilted,2.02));
    auto resumed=tick(2.02);
    assert(!resumed.reset_view && resumed.offset.yaw_deg==0 && !frame() && !forward());

    // Disabled head tracking leaves the camera alone. F6 remains explicit.
    enabled=false;
    tick(2.03);
    view.mode=0;
    assert(!frame());
    view.mode=1;
    assert(!frame() && !forward() && !tick(2.04).reset_view);
    tracker.recenter();
    assert(tick(2.05).reset_view && frame() && forward());
    enabled=true;
    tick(2.06);
    look_away();
    assert(!frame() && !forward());
    view.mode=0;
    assert(!frame());
    view.mode=1;
    assert(frame() && forward());
    neutral(tick(2.07));
}
}
int main() {
    check_entry(TrackingSource::Udp);
    check_entry(TrackingSource::FreeTrack);
    std::puts("PASS first-person entry, view and vehicle changes, neutral pose, deferred and disabled resets, manual F6");
}
