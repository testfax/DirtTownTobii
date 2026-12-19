#include "cab_gyro.hpp"
#include "app_settings.hpp"
#include "pose_cache.hpp"
#include "tracking_camera.hpp"
#include "roll_math.hpp"
#include <cassert>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>

using namespace dirt_town_tobii;

namespace {
constexpr double rad = 3.141592653589793 / 180.0;
float angle(double d) { return float(d*rad); }
void near(double a,double b,double e = 1e-6) { assert(std::isfinite(a) && std::abs(a-b)<=e); }

void capture(double look, double rendered_yaw, double rendered_pitch, double roll, double y) {
    int world=1;
    NativeCamera source{{72.,y,35.,123.},angle(rendered_yaw),angle(rendered_pitch),80,angle(roll),.05f,1000};
    const auto original = source;
    TrackingOutput tracked{};
    tracked.accepted_packets=1;
    tracked.receiving=tracked.enabled=true;
    ViewSample s{camera_offset_from_tracking(tracked,true)};
    CabHeight suspension;
    s.base=suspension.sample(&world,17,1,0,y,{angle(look),angle(-9)});
    NativeCamera result{};
    assert(compose_cab_view(source,s,result));
    near(result.yaw,angle(look));
    near(result.pitch,angle(-9));
    near(result.preserved,0);
    near(result.position[1],y);
    assert(result.fov==source.fov && result.near_z==source.near_z && result.far_z==source.far_z);
    assert(result.position[3]==123 && !std::memcmp(&source,&original,sizeof(source)));
    // Actual head pitch follows the leveled view and lean remains additive.
    s.head.pitch_deg=12;
    s.head.y_cm=5;
    s.head.roll_deg=3;
    assert(compose_cab_view(source,s,result));
    near(result.pitch,angle(3));
    near(result.position[1],y+.05*std::cos(angle(-9)));
    near(result.preserved,0);
    RollMatrices m;
    assert(prepare_roll_matrices(result,s.head.roll_deg,native_view_matrix(result),m));
    assert(m.view!=native_view_matrix(result));
    PoseCache<ViewSample> cache;
    cache.save(&world,&source,78,.1,s,1);
    ViewSample cached;
    assert(cache.take(&world,&source,78,.11,cached,1));
    NativeCamera plate{};
    assert(compose_cab_view(source,cached,plate));
    assert(!std::memcmp(&plate,&result,sizeof(plate)));
    for (bool receiving : {false,true}) for (bool enabled : {false,true})
        for (bool on : {false,true}) {
            tracked.receiving=receiving;
            tracked.enabled=enabled;
            s.head=camera_offset_from_tracking(tracked,on);
            assert(s.head.gyro==(on && enabled && receiving));
            assert(compose_cab_view(source,s,result));
            if(!s.head.gyro) assert(!std::memcmp(&result,&source,sizeof(source)));
        }
    for (auto aim : {CabAim{0,2},CabAim{NAN,0},CabAim{0,INFINITY}}) {
        s.base = suspension.sample(&world,17,1,.1,y,aim);
        assert(!s.base.valid && compose_cab_view(source,s,result));
        assert(!std::memcmp(&source,&result,sizeof(result)));
    }
}

void switch_with_live_tracking() {
    auto settings = parse_settings("[tracking]\nenabled=1\ncab_gyro=0\n");
    assert(settings.enabled && !settings.cab_gyro);
    TrackingOutput t{};
    t.receiving = t.enabled = true;
    t.accepted_packets = 1;
    t.offset = {2, 5, -3, 19, -8, 4};
    NativeCamera cab{{3, 31.04, 5, 0}, angle(41), angle(-14), 80, angle(6), .05f, 800};
    NativeCamera previous{}, result{};
    assert(apply_camera_offset(cab, camera_offset_from_tracking(t, false), previous));
    // Keep a valid, different horizon sample around when switching off.
    // None of its yaw, pitch, roll correction or damped height may leak through.
    ViewSample view{};
    view.base = {{angle(40), angle(-9)}, 31, true};
    for (bool checked : {false, true, false, true, false}) {
        settings.cab_gyro = checked;
        settings = parse_settings(serialize_settings(settings));
        assert(settings.enabled && settings.cab_gyro == checked);
        view.head = camera_offset_from_tracking(t, settings.cab_gyro);
        assert(view.head.active && view.head.gyro == checked);
        near(view.head.roll_deg, 4);
        assert(compose_cab_view(cab, view, result));
        if (!checked) {
            assert(!std::memcmp(&result, &previous, sizeof(result)));
        } else {
            near(result.preserved, 0);
            assert(result.pitch != previous.pitch && result.position[1] != previous.position[1]);
        }
    }
}

void motion(int fps) {
    int world=1,other=2;
    CabHeight suspension;
    ViewSample s{};
    s.head.active=s.head.gyro=true;
    NativeCamera source{{1,30,3,0},0,0,80,0,.05f,800}, result{};
    double peak=0;
    for (int i=0;i<fps*8;++i) {
        double t=i/double(fps), bump=std::sin(4*3.141592653589793*t);
        CabAim aim{angle(10*t), angle(i>fps*4 ? 6 : -9)};
        source.yaw=aim.yaw+angle(bump);
        source.pitch=aim.pitch+angle(5*bump);
        source.preserved=angle(-6*bump);
        source.position[1]=30+.03*bump;
        s.base=suspension.sample(&world,4,8,t,source.position[1],aim);
        assert(compose_cab_view(source,s,result));
        near(result.yaw,aim.yaw);
        near(result.pitch,aim.pitch);
        near(result.preserved,0);
        if (t>3) peak=std::max(peak,std::abs(result.position[1]-30));
        near(result.position[0],1);
        near(result.position[2],3);
    }
    assert(peak<.007);
    CabAim aim{angle(10),angle(5)};
    for (int i=0;i<fps;++i) {
        double y=30+i/double(fps);
        auto b=suspension.sample(&world,4,8,8+i/double(fps),y,aim);
        assert(b.valid && std::abs(b.height-y)<=.060001);
    }
    near(suspension.sample(&world,5,8,9,31,aim).height,31);
    near(suspension.sample(&world,5,9,9.01,31.02,aim).height,31.02);
    near(suspension.sample(&other,5,9,9.02,31,aim).height,31);
    near(suspension.sample(&other,5,9,9.03,50,aim).height,50);
    near(suspension.sample(&other,5,9,10,50.1,aim).height,50.1);
}
}
int main() {
    switch_with_live_tracking();
    capture(-79.89,-79.304,-9.638,3.727,35.688);
    capture(121.05,121.427,-7.718,2.406,36.015);
    for (int fps : {30,60,120,165,240}) motion(fps);
    std::puts("PASS cab gyro, both R9350 snapshots, 30-240 Hz motion, input, view sharing, invalid data, transitions and off state");
}
