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
    std::cout << "PASS: " << checks << " async input checks (blocked driver, responsive UI/keyboard, stale input, recovery and lifetime)\n";
}
