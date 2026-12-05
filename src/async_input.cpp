#include "async_input.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace dirt_town_tobii {
namespace {
double monotonic_seconds() {
#ifdef _WIN32
    static const double frequency = [] {
        LARGE_INTEGER value{};
        return QueryPerformanceFrequency(&value) && value.QuadPart > 0 ?
            static_cast<double>(value.QuadPart) : 0.0;
    }();
    LARGE_INTEGER value{};
    if (frequency > 0 && QueryPerformanceCounter(&value))
        return static_cast<double>(value.QuadPart) / frequency;
    return static_cast<double>(GetTickCount64()) / 1000.0;
#else
    return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
#endif
}
void keyboard_state(std::array<bool, 256>& keys) {
    keys.fill(false);
#ifdef _WIN32
    for (unsigned key = 1; key < keys.size(); ++key)
        keys[key] = (GetAsyncKeyState(static_cast<int>(key)) & 0x8000) != 0;
#endif
}
void clear_controls(ControllerState& device) {
    device.connected = false;
    device.buttons.fill(false);
    device.pov_directions.fill(-1);
}
}

struct AsyncInputManager::Impl {
    struct Packet {
        ControllerReadResult data;
        double completed_at = 0;
        std::uint64_t sequence = 0;
    };
    struct Shared {
        std::atomic<bool> stop{false};
        std::atomic<bool> demand{false};
        std::atomic<bool> running{false};
        // Publication holds this mutex only long enough to swap two pointers.
        // The UI uses try_lock and retains its old immutable packet if busy.
        // Driver calls, allocation and packet destruction happen outside it.
        std::mutex packet_mutex;
        std::shared_ptr<const Packet> packet;
        std::mutex sleep_mutex;
        std::condition_variable wake;
        ControllerReader reader;
        Clock clock;
        void* owner_window = nullptr;
    };
    struct Armed {
        std::array<bool, 128> buttons{};
        std::array<bool, 4> povs{};
        bool seen = false;
    };

    std::shared_ptr<Shared> shared = std::make_shared<Shared>();
    KeyboardReader keyboard;
    std::map<std::string, Armed> armed;
    bool started = false;
    bool previous_demand = false;
    double demand_since = 0;
    std::uint64_t consumed_sequence = 0;
    std::shared_ptr<const Packet> latest_seen;
    std::vector<ControllerState> cached_controllers;

    Impl(ControllerReader reader, KeyboardReader keyboard_reader, Clock clock) {
        shared->reader = std::move(reader);
        shared->clock = clock ? std::move(clock) : Clock(monotonic_seconds);
        keyboard = keyboard_reader ? std::move(keyboard_reader) : KeyboardReader(keyboard_state);
    }

    static void run(const std::shared_ptr<Shared>& state) noexcept {
        state->running.store(true, std::memory_order_release);
        try {
            // Construct and destroy all DirectInput state on its owning worker.
            std::unique_ptr<InputManager> native;
            std::uint64_t sequence = 0;
            while (!state->stop.load(std::memory_order_acquire)) {
                if (!state->demand.load(std::memory_order_acquire)) {
                    std::unique_lock<std::mutex> sleep(state->sleep_mutex);
                    state->wake.wait_for(sleep, std::chrono::milliseconds(50), [&] {
                        return state->stop.load(std::memory_order_acquire) ||
                            state->demand.load(std::memory_order_acquire);
                    });
                    continue;
                }
                ControllerReadResult result;
                try {
                    const double before = state->clock();
                    if (state->reader) result = state->reader(before);
                    else {
                        if (!native) {
                            native = std::make_unique<InputManager>();
                            native->initialize(state->owner_window);
                        }
                        result.controllers = native->poll(before, true).controllers;
                        result.error = native->last_error();
                    }
                } catch (const std::exception& error) {
                    result.error = std::string("Controller input error: ") + error.what();
                } catch (...) {
                    result.error = "Controller input failed. Keyboard controls remain available.";
                }
                if (state->stop.load(std::memory_order_acquire)) break;
                const bool failed = !result.error.empty();
                auto packet = std::make_shared<Packet>();
                packet->data = std::move(result);
                packet->completed_at = state->clock();
                packet->sequence = ++sequence;
                std::shared_ptr<const Packet> immutable = std::move(packet);
                {
                    std::lock_guard<std::mutex> publish(state->packet_mutex);
                    state->packet.swap(immutable);
                }
                std::unique_lock<std::mutex> sleep(state->sleep_mutex);
                state->wake.wait_for(sleep, std::chrono::milliseconds(failed ? 200 : 8), [&] {
                    return state->stop.load(std::memory_order_acquire) ||
                        !state->demand.load(std::memory_order_acquire);
                });
            }
        } catch (...) {
            // Allocation failure or a failing injected clock ends only this
            // worker. Its last snapshot expires; keyboard input stays live.
        }
        state->running.store(false, std::memory_order_release);
    }

    void invalidate() {
        armed.clear();
        consumed_sequence = 0;
        for (auto& device : cached_controllers) clear_controls(device);
    }

    void consume(const Packet& packet) {
        if (consumed_sequence == packet.sequence) return;
        consumed_sequence = packet.sequence;
        cached_controllers = packet.data.controllers;
        for (auto& [id, state] : armed) { (void)id; state.seen = false; }
        for (auto& device : cached_controllers) {
            auto& state = armed[device.device_id];
            state.seen = true;
            if (!device.connected) {
                state.buttons.fill(false); state.povs.fill(false);
                clear_controls(device); continue;
            }
            for (unsigned i = 0; i < device.buttons.size(); ++i) {
                const bool down = i < device.button_count && device.buttons[i];
                if (!down) state.buttons[i] = true;
                device.buttons[i] = down && state.buttons[i];
            }
            for (unsigned i = 0; i < device.pov_directions.size(); ++i) {
                const int direction = i < device.pov_count ? device.pov_directions[i] : -1;
                if (direction < 0) state.povs[i] = true;
                device.pov_directions[i] = state.povs[i] ? direction : -1;
            }
        }
        for (auto it = armed.begin(); it != armed.end();) {
            if (!it->second.seen) it = armed.erase(it);
            else ++it;
        }
    }
};

AsyncInputManager::AsyncInputManager(ControllerReader reader, KeyboardReader keyboard, Clock clock)
    : impl_(std::make_unique<Impl>(std::move(reader), std::move(keyboard), std::move(clock))) {}

AsyncInputManager::~AsyncInputManager() {
    // Never join a possibly stalled hardware driver from the game thread. The
    // detached worker retains its shared state until the read returns, then
    // cleans up on its own thread. The mod DLL is process-resident by design.
    impl_->shared->stop.store(true, std::memory_order_release);
    impl_->shared->wake.notify_one();
}

bool AsyncInputManager::initialize(void* owner_window) {
    if (impl_->started) return true;
    impl_->shared->owner_window = owner_window;
    try {
        std::thread worker([state = impl_->shared] { Impl::run(state); });
        worker.detach();
        impl_->started = true;
        return true;
    } catch (const std::exception& error) {
        last_error_ = std::string("Could not start controller worker: ") + error.what();
        return false;
    }
}

const InputSnapshot& AsyncInputManager::poll(double now_seconds, bool include_joysticks) {
    // This call intentionally performs no DirectInput operation and takes no
    // mutex that the controller driver can hold.
    impl_->keyboard(snapshot_.keys);
    const bool wanted = include_joysticks || capturing_;
    if (wanted != impl_->previous_demand) {
        impl_->invalidate();
        impl_->demand_since = now_seconds;
        impl_->shared->demand.store(wanted, std::memory_order_release);
        impl_->shared->wake.notify_one();
        impl_->previous_demand = wanted;
    }
    if (wanted && impl_->started) {
        std::shared_ptr<const Impl::Packet> incoming;
        {
            std::unique_lock<std::mutex> published(impl_->shared->packet_mutex, std::try_to_lock);
            if (published.owns_lock()) incoming = impl_->shared->packet;
        }
        if (incoming) impl_->latest_seen.swap(incoming);
        const auto& packet = impl_->latest_seen;
        // A completed read may be a fraction of a millisecond newer than the
        // render callback's timestamp. Do not treat that harmless ordering as
        // stale. Both clocks are the same QPC time base in production.
        const bool fresh = packet && std::isfinite(now_seconds) &&
            std::isfinite(packet->completed_at) && packet->completed_at >= impl_->demand_since &&
            now_seconds - packet->completed_at <= .250 && packet->completed_at - now_seconds <= .100;
        if (fresh) {
            impl_->consume(*packet);
            last_error_ = packet->data.error;
        } else {
            impl_->invalidate();
            last_error_ = packet ? "Controller input is delayed; keyboard controls remain available." :
                "Connecting controller inputs...";
        }
        snapshot_.controllers = impl_->cached_controllers;
    } else {
        snapshot_.controllers.clear();
        if (impl_->started) last_error_.clear();
    }
    if (capturing_) {
        const auto result = capture_.advance(snapshot_);
        if (result.status == CaptureStatus::Captured) {
            captured_ = result.binding; capturing_ = false;
        } else if (result.status == CaptureStatus::Cancelled) capturing_ = false;
    }
    return snapshot_;
}

void AsyncInputManager::begin_capture() {
    captured_.reset(); capture_.begin(snapshot_); capturing_ = true;
}
void AsyncInputManager::cancel_capture() noexcept { captured_.reset(); capturing_ = false; }
std::optional<InputBinding> AsyncInputManager::take_captured_binding() {
    auto result = std::move(captured_); captured_.reset(); return result;
}

} // namespace dirt_town_tobii
