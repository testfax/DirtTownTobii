#pragma once
#include <atomic>
#include <cstdint>
#include <cstring>
#include <span>

namespace dirt_town_tobii {

struct CabView {
    int32_t mode=-1;
    // The resolver verifies that these two fields are contiguous, in this order.
    struct Occupant { int32_t seat=-1, player=-1; } occupant;
    bool first_person() const noexcept {
        return mode==1 && occupant.player==2 && occupant.seat>=0 && occupant.seat<4096;
    }
};
static_assert(sizeof(CabView::Occupant)==8);

// Relative to Mod Loader's camera controller, not the rendered camera.
// resolve_cab_center checks each displacement, store width and zero value
// against the game's own short-tap path before enabling this event.
struct CabCenter {
    static constexpr uint32_t behind = 0x10, follow = 0x24, look = 0x174,
                              smooth = 0x274, elapsed = 0x2cc, size = elapsed + 4;

    static constexpr bool valid_behind(uint32_t offset) noexcept {
        return offset == behind || offset == behind + 1;
    }

    void request() noexcept { pending.store(true, std::memory_order_release); }
    bool requested() const noexcept { return pending.load(std::memory_order_acquire); }

    void set_tracking(bool enabled) noexcept { tracking.store(enabled,std::memory_order_relaxed); }
    uint64_t entry_number() const noexcept { return entries.load(std::memory_order_acquire); }
    // Only the serialized tracking tick consumes a new neutral reference.
    bool take_entry() noexcept {
        const auto current=entry_number();
        if (current==consumed) return false;
        consumed=current;
        return true;
    }

    // Camera thread only. Observe real view transitions even when no key
    // was pressed. Focus, menus and Look Behind may delay a reset but never
    // count as leaving the vehicle. The world identity is never dereferenced.
    bool observe(uintptr_t world, const CabView& view) noexcept {
        if (!view.first_person()) {
            last_seat=-1;
            entering=false;
            return false;
        }
        if (last_world!=world || last_seat!=view.occupant.seat) {
            last_world=world;
            last_seat=view.occupant.seat;
            entering=tracking.load(std::memory_order_relaxed);
        }
        return entering || requested();
    }

    // Only called on the camera thread. Defer while the driver holds Look
    // Behind. Leave the vehicle's configured cab pose and optics to the game.
    bool apply(std::span<unsigned char> controller, uint32_t flag = behind) noexcept {
        if (controller.size() < size || !valid_behind(flag) || controller[flag] != 0) return false;
        uint32_t mode;
        std::memcpy(&mode, controller.data(), sizeof(mode));
        if (mode != 1) return false;
        const bool automatic=entering && tracking.load(std::memory_order_relaxed);
        entering=false;
        if (!pending.exchange(false, std::memory_order_acq_rel) && !automatic) return false;
        std::memset(controller.data() + look, 0, 8);
        controller[follow] = 0;
        controller[smooth] = 0;
        std::memset(controller.data() + elapsed, 0, 4);
        if (automatic) entries.fetch_add(1,std::memory_order_release);
        return true;
    }

private:
    std::atomic<bool> pending{false};
    std::atomic<bool> tracking{true};
    std::atomic<uint64_t> entries{0};
    uint64_t consumed=0;
    uintptr_t last_world=0;
    int32_t last_seat=-1;
    bool entering=false;
};
}
