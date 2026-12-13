#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <span>

namespace dirt_town_tobii {

// Relative to Mod Loader's camera controller, not the rendered camera.
// resolve_cab_center checks each displacement, store width and zero value
// against the game's own short-tap path before enabling this event.
struct CabCenter {
    static constexpr uint32_t behind = 0x10, follow = 0x24, look = 0x174,
                              smooth = 0x274, elapsed = 0x2cc, size = elapsed + 4;

    void request() noexcept { pending.store(true, std::memory_order_release); }
    bool requested() const noexcept { return pending.load(std::memory_order_acquire); }

    // Only called on the camera thread. Defer while the driver holds Look
    // Behind. Leave the vehicle's configured cab pose and optics to the game.
    bool apply(std::span<unsigned char> controller) noexcept {
        if (controller.size() < size || controller[behind] != 0) return false;
        uint32_t mode;
        std::memcpy(&mode, controller.data(), sizeof(mode));
        if (mode != 1 || !pending.exchange(false, std::memory_order_acq_rel)) return false;
        std::memset(controller.data() + look, 0, 8);
        controller[follow] = 0;
        controller[smooth] = 0;
        std::memset(controller.data() + elapsed, 0, 4);
        return true;
    }

private:
    std::atomic<bool> pending{false};
};
}
