#include "tracking_clock.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>

using namespace dirt_town_tobii;

namespace {
unsigned checks = 0;
void require(bool condition, const char* reason) {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", reason);
        std::exit(1);
    }
}
void near(double actual, double expected, const char* reason, double epsilon = 1e-12) {
    require(std::abs(actual - expected) <= epsilon, reason);
}

void initial_and_invalid() {
    TrackingClock clock;
    require(!clock.initialized(), "clock starts uninitialized");
    require(!clock.advance(-1).should_step, "negative initial timestamp ignored");
    require(!clock.advance(std::numeric_limits<double>::quiet_NaN()).should_step,
        "NaN timestamp ignored");
    require(!clock.advance(std::numeric_limits<double>::infinity()).should_step,
        "infinite timestamp ignored");
    require(!clock.initialized(), "invalid initial timestamps do not initialize clock");
    const auto first = clock.advance(0);
    require(first.should_step && clock.initialized(), "zero is a valid initial timestamp");
    near(first.now_seconds, 0, "initial wall time retained");
    near(first.dt_seconds, 1.0 / 60.0, "initial integration uses one nominal frame");
    require(!first.resumed_after_stall, "initial step is not a recovery");
    near(clock.last_step_seconds(), 0, "initial timestamp stored");

    const auto next = clock.advance(.02);
    near(next.dt_seconds, .02, "normal frame uses actual elapsed time");
    require(!clock.advance(.02).should_step, "duplicate callback does not step twice");
    require(!clock.advance(.01).should_step, "late callback cannot rewind clock");
    require(!clock.advance(std::numeric_limits<double>::quiet_NaN()).should_step,
        "invalid subsequent callback ignored");
    near(clock.last_step_seconds(), .02, "invalid and late callbacks retain the latest timestamp");
    near(clock.advance(.03).dt_seconds, .01, "elapsed time follows the latest accepted callback");
    clock.reset();
    require(!clock.initialized(), "reset clears initialization");
    near(clock.advance(50).dt_seconds, 1.0 / 60.0, "reset starts a fresh nominal frame");
}

void interleaved_callbacks() {
    TrackingClock clock;
    clock.advance(10);
    double total = 0;
    const double timestamps[] = {10.004, 10.016, 10.016, 10.020, 10.032, 10.028,
        10.036, 10.048};
    for (double now : timestamps) {
        const auto step = clock.advance(now);
        if (step.should_step) total += step.dt_seconds;
    }
    near(total, .048, "UI and renderer together consume only actual elapsed time");
    near(clock.last_step_seconds(), 10.048, "late callback leaves the shared clock monotonic");

    // A late UI callback carries its old timestamp after the renderer advanced.
    require(!clock.advance(10.040).should_step, "out-of-order UI callback is discarded");
    near(clock.advance(10.064).dt_seconds, .016,
        "renderer resumes without counting the UI interval twice");
}

double response(bool split_callbacks) {
    TrackingClock clock;
    clock.advance(100);
    double output = 0;
    constexpr double target = 12;
    constexpr double tau = .06;
    auto update = [&](double now) {
        const auto step = clock.advance(now);
        if (step.should_step)
            output += -std::expm1(-step.dt_seconds / tau) * (target - output);
    };
    for (unsigned frame = 1; frame <= 12; ++frame) {
        const double start = 100.0 + (frame - 1) / 60.0;
        if (split_callbacks) update(start + .004);
        const double finish = 100.0 + frame / 60.0;
        update(finish);
        if (split_callbacks) update(finish); // Duplicate primary UI pass.
    }
    return output;
}

void smoothing_equivalence() {
    const double expected = 12 * (1 - std::exp(-.2 / .06));
    near(response(false), expected, "single callback EMA follows actual elapsed time", 1e-10);
    near(response(true), expected, "interleaved callbacks preserve the same EMA response", 1e-10);
    near(response(true), response(false), "extra callbacks do not accelerate the filter", 1e-10);
}

void recovery() {
    TrackingClock clock;
    clock.advance(0);
    const auto at_limit = clock.advance(.1);
    require(!at_limit.resumed_after_stall, "exactly 100ms is an ordinary interval");
    near(at_limit.dt_seconds, .1, "ordinary interval is not silently shortened");

    const auto after_gap = clock.advance(1);
    require(after_gap.resumed_after_stall, "long gap is recognized as a stall");
    near(after_gap.dt_seconds, 1.0 / 60.0, "recovery does not integrate a large catch-up step");
    near(after_gap.now_seconds, 1, "real time remains available for packet-age checks");
    require(after_gap.now_seconds - .1 > .4, "a pre-stall packet remains expired");
    const double alpha = -std::expm1(-after_gap.dt_seconds / .06);
    require(alpha < .25, "default smoothing advances less than one-quarter after a stall");
    require(-std::expm1(-.25 / .06) > .98, "old 250ms catch-up would jump almost to target");

    require(!clock.advance(1).should_step, "duplicate recovery callback cannot jump again");
    const auto resumed = clock.advance(1 + 1.0 / 60.0);
    require(!resumed.resumed_after_stall, "normal frames resume immediately after recovery");
    near(resumed.dt_seconds, 1.0 / 60.0, "recovery leaves no elapsed-time backlog");
    const auto second_gap = clock.advance(10000);
    near(second_gap.dt_seconds, 1.0 / 60.0, "very long pause also resumes with one small step");
    near(second_gap.now_seconds, 10000, "long-pause packet age uses real time");
}
} // namespace

int main() {
    initial_and_invalid();
    interleaved_callbacks();
    smoothing_equivalence();
    recovery();
    std::printf("PASS: %u tracking-clock checks (shared time, interleaved callbacks, EMA and stall recovery)\n", checks);
}
