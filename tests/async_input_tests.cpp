#include "async_input.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <iostream>
#include <mutex>
#include <thread>

using namespace dirt_town_tobii;
using namespace std::chrono_literals;
namespace {
unsigned checks = 0;
void check(bool condition, const char* description) {
    ++checks;
    if (!condition) { std::cerr << "FAIL: " << description << '\n'; std::exit(1); }
}
double now() {
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
}
struct Source {
    std::mutex mutex;
    std::condition_variable wake;
    bool blocked = false;
    bool entered = false;
    std::atomic<bool> button{false};
    std::atomic<int> pov{-1};
    std::atomic<unsigned> calls{0};
    std::atomic<bool> other_thread{false};
    const std::thread::id ui_thread = std::this_thread::get_id();
    ControllerReadResult read(double) {
        other_thread = std::this_thread::get_id() != ui_thread;
        ++calls;
        {
            std::unique_lock<std::mutex> lock(mutex);
            entered = true; wake.notify_all();
            wake.wait(lock, [&] { return !blocked; });
        }
        ControllerState device;
        device.device_id = "{11111111-2222-3333-4444-555555555555}";
        device.name = "Simulated controller";
        device.connected = true; device.button_count = 1; device.pov_count = 1;
        device.buttons[0] = button.load(); device.pov_directions[0] = pov.load();
        return {{device}, {}};
    }
    void block() {
        std::lock_guard<std::mutex> lock(mutex); blocked = true; entered = false;
    }
    bool wait_blocked() {
        std::unique_lock<std::mutex> lock(mutex);
        return wake.wait_for(lock, 2s, [&] { return entered; });
    }
    void release() {
        std::lock_guard<std::mutex> lock(mutex); blocked = false; wake.notify_all();
    }
};
template<class Predicate> bool eventually(Predicate predicate) {
    const double end = now() + 2;
    while (now() < end) {
        if (predicate()) return true;
        std::this_thread::sleep_for(2ms);
    }
    return false;
}
bool button(const InputSnapshot& snapshot) {
    return !snapshot.controllers.empty() && snapshot.controllers[0].connected && snapshot.controllers[0].buttons[0];
}
bool connected(const InputSnapshot& snapshot) {
    return !snapshot.controllers.empty() && snapshot.controllers[0].connected;
}

void test_render_fallback_bindings() {
    // Exercise saved bindings through the same nonblocking poll + BindingEdge
    // path used by the camera provider when no native menu callback exists.
    auto source = std::make_shared<Source>();
    source->button = true; // A control already held at startup must not fire.
    std::array<bool, 256> keys{};
    AsyncInputManager manager(
        [source](double time) { return source->read(time); },
        [&keys](auto& output) { output = keys; }, now);
    check(manager.initialize(), "fallback input worker starts without a UI callback");
    const auto stick = *parse_binding("joy:{11111111-2222-3333-4444-555555555555}:button:0");
    const auto hat = *parse_binding("joy:{11111111-2222-3333-4444-555555555555}:pov:0:2");
    const auto key = *parse_binding("key:120:0");
    std::array<BindingEdge, 3> edges;
    bool focused = true;
    const auto frame = [&] {
        const auto& snapshot = manager.poll(now(), true);
        return std::array<bool, 3>{
            edges[0].update(binding_down(stick, snapshot), focused),
            edges[1].update(binding_down(hat, snapshot), focused),
            edges[2].update(binding_down(key, snapshot), focused)};
    };
    const auto release_controls = [&] {
        source->button = false;
        source->pov = -1;
        const auto prior = source->calls.load();
        return eventually([&] {
            frame();
            return source->calls > prior + 1 && connected(manager.snapshot()) &&
                !manager.down(stick) && !manager.down(hat);
        });
    };
    check(eventually([&] { frame(); return connected(manager.snapshot()); }),
          "camera-style polling receives controller packets without native menu activity");
    check(!manager.down(stick) && !frame()[0], "startup-held joystick binding requires release in fallback");
    check(release_controls(), "fallback sees the physical startup release");
    source->button = true;
    check(eventually([&] { return frame()[0]; }), "saved joystick button triggers in fallback");
    check(!frame()[0], "held joystick button does not repeatedly trigger in fallback");

    focused = false;
    check(!frame()[0], "fallback suppresses joystick actions outside game focus");
    focused = true;
    check(!frame()[0] && manager.down(stick), "returning focus with joystick held requires a new release");
    check(release_controls(), "focus recovery observes physical release");
    source->button = true;
    check(eventually([&] { return frame()[0]; }), "fresh joystick press works after focus recovery");
    source->pov = 2;
    check(eventually([&] { return frame()[1]; }), "saved joystick POV binding works in fallback");

    source->block();
    check(source->wait_blocked(), "controller worker is blocked while fallback stays responsive");
    const auto blocked_calls = source->calls.load();
    keys[120] = true;
    check(frame()[2], "keyboard binding remains responsive during fallback controller stall");
    check(source->calls == blocked_calls && source->other_thread,
          "fallback polling never enters the controller driver on the calling thread");
    std::this_thread::sleep_for(280ms);
    frame();
    check(!manager.down(stick) && !manager.down(hat) && !connected(manager.snapshot()),
          "fallback discards stale joystick button and POV state");
    source->release();
    bool spurious_edge = false;
    check(eventually([&] {
        const auto pressed = frame();
        spurious_edge = spurious_edge || pressed[0] || pressed[1];
        return connected(manager.snapshot());
    }), "fallback controller stream reconnects after stall");
    check(!spurious_edge && !manager.down(stick) && !manager.down(hat),
          "held joystick controls cannot retrigger when fallback stream recovers");
    check(release_controls(), "recovered fallback sees release before rearming");
    source->button = true;
    source->pov = 2;
    bool button_seen = false, hat_seen = false;
    check(eventually([&] {
        const auto pressed = frame();
        button_seen = button_seen || pressed[0];
        hat_seen = hat_seen || pressed[1];
        return button_seen && hat_seen;
    }), "button and POV bindings both resume after recovery release");
}
}

int main() {
    auto source = std::make_shared<Source>();
    std::array<bool, 256> keys{};
    auto manager = std::make_unique<AsyncInputManager>(
        [source](double time) { return source->read(time); },
        [&keys](auto& output) { output = keys; }, now);
    check(manager->initialize(), "worker starts without accessing controller synchronously");
    manager->poll(now(), false);
    std::this_thread::sleep_for(20ms);
    check(source->calls == 0, "controller worker stays idle without demand");
    check(eventually([&] { return connected(manager->poll(now(), true)); }), "controller result is published");
    check(source->other_thread, "controller reader runs on another thread");
    check(!button(manager->snapshot()), "released button starts inactive");

    source->button = true;
    check(eventually([&] { return button(manager->poll(now(), true)); }), "normal button press is delivered");
    source->block();
    check(source->wait_blocked(), "simulated driver is blocked in a read");
    const unsigned calls_while_blocked = source->calls;

    keys[121] = true;
    const double before = now();
    for (unsigned i = 0; i < 1000; ++i) manager->poll(now(), true);
    check(now() - before < .150, "1000 UI polls do not wait behind a blocked driver");
    check(source->calls == calls_while_blocked, "driver remains blocked while UI keeps polling");
    check(manager->snapshot().keys[121], "toggle keyboard state remains immediate during driver stall");

    manager->begin_capture();
    keys[120] = true;
    manager->poll(now(), true);
    const auto captured = manager->take_captured_binding();
    check(captured && captured->kind == BindingKind::Key && captured->key == 120,
          "keyboard binding capture works while controller driver is blocked");
    keys.fill(false);
    manager->poll(now(), true);
    manager->begin_capture();
    keys[27] = true;
    manager->poll(now(), true);
    check(!manager->capturing() && !manager->take_captured_binding(), "Escape cancels capture during driver stall");
    keys.fill(false);

    std::this_thread::sleep_for(280ms);
    manager->poll(now(), true);
    check(!connected(manager->snapshot()), "controller snapshot expires after 250ms");
    check(!button(manager->snapshot()), "stale held button is cleared");
    check(!manager->last_error().empty(), "stale controller status is exposed");
    source->release();
    check(eventually([&] { return connected(manager->poll(now(), true)); }), "controller snapshot recovers");
    check(!button(manager->snapshot()), "held button after a stalled read cannot retrigger");
    source->button = false;
    const unsigned before_release = source->calls;
    check(eventually([&] {
        manager->poll(now(), true);
        return source->calls > before_release + 1 && !button(manager->snapshot());
    }), "release reaches the recovered controller stream");
    source->button = true;
    check(eventually([&] { return button(manager->poll(now(), true)); }), "fresh press works after recovery release");

    source->pov = 2;
    check(eventually([&] {
        const auto& snapshot = manager->poll(now(), true);
        return connected(snapshot) && snapshot.controllers[0].pov_directions[0] == 2;
    }), "POV direction is delivered");
    manager->poll(now(), false);
    check(manager->snapshot().controllers.empty(), "removing controller demand clears UI controller state");
    check(eventually([&] { return connected(manager->poll(now(), true)); }), "controller demand restarts");
    check(!button(manager->snapshot()) && manager->snapshot().controllers[0].pov_directions[0] == -1,
          "held button and POV must release after demand restarts");

    source->block();
    check(source->wait_blocked(), "reader blocked before manager destruction");
    const double before_destroy = now();
    manager.reset();
    check(now() - before_destroy < .100, "destructor never joins a blocked driver");
    source->release();
    std::this_thread::sleep_for(20ms);
    test_render_fallback_bindings();
    std::cout << "PASS: " << checks << " async input checks (blocked driver, responsive UI/keyboard, stale input, recovery, lifetime and UI-independent saved joystick bindings)\n";
}
