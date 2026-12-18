#include "tracking_input.hpp"
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>

using namespace dirt_town_tobii;

namespace {
Pose vertical(double pitch, double height) {
    Pose p;
    p.pitch_deg = pitch;
    p.y_cm = height;
    return p;
}

void tiny_reversals(TrackingSource source, int fps, double sign) {
    TrackingSettings s;
    s.gains[4] *= sign;
    s.gains[1] *= sign;
    TrackingSourceSelector input(s);
    const double dt = 1.0 / fps;
    double t = 0;
    auto take = [&](Pose p) {
        t += dt;
        assert(input.submit(source, p, t));
        auto o = input.tick(t, dt);
        assert(o.receiving && input.active_source() == source);
        assert(o.offset.yaw_deg == 0 && o.offset.roll_deg == 0);
        return o.offset;
    };
    take({});
    Pose last;
    for (int i = 0; i < fps; ++i) last = take(vertical(12, 3));
    assert(std::abs(last.pitch_deg * sign - 22) < .001);
    // Switch direction by less than the legacy .35 degree floating width.
    for (double delta : {-.20, .20, -.20, .20}) {
        const auto initial = last;
        const auto goal = vertical(12 + delta, 3 + delta);
        for (int i = 0; i < fps / 2; ++i) {
            const auto next = take(goal);
            assert((next.pitch_deg - last.pitch_deg) * sign * delta >= -1e-9);
            assert((next.y_cm - last.y_cm) * sign * delta >= -1e-9);
            last = next;
        }
        assert(std::abs(last.pitch_deg - initial.pitch_deg) > .39);
        assert(std::abs(last.y_cm - initial.y_cm) > .19);
    }
    // A manual reset while moving must clear both intermediate stages.
    take(vertical(-5,-7));
    input.recenter();
    for (int i = 0; i < fps; ++i) {
        auto p = take(vertical(-5,-7));
        assert(p.pitch_deg == 0 && p.y_cm == 0);
    }
    for (int i = 0; i < fps; ++i) {
        auto p = take(vertical(-5.9,-6.8));
        assert(p.pitch_deg == 0 && p.y_cm == 0);
    }
    take(vertical(18,5));
    input.set_enabled(false);
    auto before = take(vertical(18,5));
    auto after = take(vertical(18,5));
    assert(std::abs(after.pitch_deg) < std::abs(before.pitch_deg));
    assert(std::abs(after.y_cm) < std::abs(before.y_cm));
    input.set_enabled(true);
    input.recenter();
    t += .6;
    auto gap = input.tick(t,.01);
    assert(!gap.receiving && gap.offset.pitch_deg == 0 && gap.offset.y_cm == 0);
    last = take(vertical(20,4));
    assert(last.pitch_deg == 0 && last.y_cm == 0);
}

void slow_and_delayed_frames() {
    TrackingSettings s;
    s.jitter_reduction_degrees = 0;
    PoseFilter f(s);
    f.accept({}, 0);
    f.step(0,0);
    for (int i=1;i<=30;++i) {
        f.accept({}, i*.005);
        f.step(i*.005, .005);
    }
    // Isolated frame delays after fast callbacks are bounded. Repeated
    // slow callbacks must then use elapsed time, even at low frame rates.
    double now = .15, integrated = 0;
    for (double dt : {.049228, .032626, .033, .033}) {
        now += dt;
        f.accept(vertical(11,10.3), now);
        const auto out = f.step(now,dt).offset;
        integrated += integrated == 0 ? 1.0/60 : dt;
        const double x = 2*integrated/s.smoothing_seconds;
        const double k = 1 - (1+x)*std::exp(-x);
        assert(std::abs(out.pitch_deg - k*20) < 1e-9);
        assert(std::abs(out.y_cm - k*10) < 1e-9);
    }
    s.translation_enabled = false;
    f.set_settings(s);
    assert(f.step(now+.01, .01).offset.y_cm == 0);
    s.translation_enabled = true;
    f.set_settings(s);
    f.accept(vertical(11,0),now+.02);
    assert(f.step(now+.02,.01).offset.y_cm == 0);
}

void off_center_noise() {
    PoseFilter f;
    f.accept({},0);
    f.step(0,0);
    for (int i=1; i<=600; ++i) {
        const double t = i/60.;
        f.accept(vertical(-12 + (i%2 ? -.10 : .10),0),t);
        auto p = f.step(t,1./60).offset;
        if (i>120) assert(std::abs(p.pitch_deg + 22) < .003);
    }
}
}
int main() {
    for (int rate : {30,60,120,165,240})
        for (auto source : {TrackingSource::Udp, TrackingSource::FreeTrack})
            for (double sign : {-1.,1.}) tiny_reversals(source,rate,sign);
    slow_and_delayed_frames();
    off_center_noise();
    std::puts("PASS vertical reversal, rest noise, center, timeout, transport, stall, inversion and height checks at 30-240 Hz");
}
