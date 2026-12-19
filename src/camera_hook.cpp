#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include "native_menu.hpp"
#include "pose_cache.hpp"
#include <MinHook.h>
#include <modloader.h>
#include "camera_hook.hpp"
#include "camera_math.hpp"
#include "roll_math.hpp"
#include "camera_profile.hpp"
#include "cab_center.hpp"
#include "cab_gyro.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#define DTT_CALLER _ReturnAddress()
#else
#define DTT_CALLER __builtin_return_address(0)
#endif

namespace dirt_town_tobii {
namespace {
using NativeRender = void (*)(void*, void*, void*, const void*, float, void*);
using NativeProjection = void* (*)(void*, const void*, float, float);
using NativeUniform = void (*)(void*, std::uint32_t, const void*, std::uint32_t);
NativeRender original_render = nullptr;
RenderChain render_chain;
NativeProjection original_projection = nullptr;
NativeUniform original_vertex_uniform = nullptr, original_fragment_uniform = nullptr;
std::array<void*, 5> hook_targets{};
CameraProvider pose_provider = nullptr;
void* provider_context = nullptr;
CameraLogger logger = nullptr;
std::atomic<bool> ready{false};
std::atomic<bool> center_enabled{false};
CabCenter* cab_center = nullptr;
using NameDraw = void (*)(void*, void*, const void*);
using Occupied = void* (*)(void*);
using Blocked = unsigned char (*)(void*);
NameDraw original_name = nullptr;
Occupied occupied = nullptr;
Blocked blocked = nullptr;
PoseCache<ViewSample> poses;
CabHeight suspension;
std::mutex suspension_mutex;
bool roll_enabled = false, names_enabled = false;
thread_local bool nested = false;
std::atomic<std::uint64_t> applied_frames{0};
std::atomic<std::uint64_t> roll_projections{0}, roll_views{0};
CameraAddresses addresses{};
uintptr_t module_base = 0;
double counter_frequency = 1;
struct RollRenderContext {
    NativeCamera* render_camera = nullptr;
    alignas(32) NativeCamera projection_camera{};
    double roll_deg = 0;
    RollMatrices matrices{};
    bool matrices_valid = false;
};
thread_local RollRenderContext* active_roll = nullptr;
struct RollScope {
    RollRenderContext* previous;
    explicit RollScope(RollRenderContext* next) : previous(active_roll) { active_roll = next; }
    ~RollScope() { active_roll = previous; }
};

void log(const std::string& text) noexcept {
    try { if (logger) logger(text.c_str()); } catch (...) {}
}
bool copy_readable(const void* source, void* destination, size_t bytes) {
    SIZE_T copied = 0;
    return source && ReadProcessMemory(GetCurrentProcess(), source, destination, bytes, &copied) && copied == bytes;
}
template<class T> bool read_world(const void* world, uintptr_t offset, T& value) {
    const auto address = reinterpret_cast<uintptr_t>(world);
    if (!address || offset > std::numeric_limits<uintptr_t>::max() - address) return false;
    return copy_readable(reinterpret_cast<const void*>(address + offset), &value, sizeof(value));
}
std::vector<char> snapshot_module(uintptr_t base) {
    IMAGE_DOS_HEADER dos{};
    if (!copy_readable(reinterpret_cast<const void*>(base), &dos, sizeof(dos)) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 64 || dos.e_lfanew > 1024 * 1024)
        throw std::runtime_error("Invalid game module DOS header");
    IMAGE_NT_HEADERS64 nt{};
    if (!copy_readable(reinterpret_cast<const void*>(base + dos.e_lfanew), &nt, sizeof(nt)) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt.FileHeader.NumberOfSections == 0 || nt.FileHeader.NumberOfSections > 96 ||
        nt.OptionalHeader.SizeOfImage == 0 || nt.OptionalHeader.SizeOfImage > 512u * 1024 * 1024 ||
        nt.OptionalHeader.SizeOfHeaders > nt.OptionalHeader.SizeOfImage)
        throw std::runtime_error("Invalid game module PE header");
    std::vector<char> bytes(nt.OptionalHeader.SizeOfImage, 0);
    if (!copy_readable(reinterpret_cast<const void*>(base), bytes.data(), nt.OptionalHeader.SizeOfHeaders))
        throw std::runtime_error("Cannot read game module headers");
    const size_t table = static_cast<size_t>(dos.e_lfanew) + 24 + nt.FileHeader.SizeOfOptionalHeader;
    if (table > nt.OptionalHeader.SizeOfHeaders ||
        sizeof(IMAGE_SECTION_HEADER) * nt.FileHeader.NumberOfSections > nt.OptionalHeader.SizeOfHeaders - table)
        throw std::runtime_error("Invalid game section table");
    for (unsigned i = 0; i != nt.FileHeader.NumberOfSections; ++i) {
        IMAGE_SECTION_HEADER section{};
        std::memcpy(&section, bytes.data() + table + i * sizeof(section), sizeof(section));
        if (!(section.Characteristics & IMAGE_SCN_MEM_READ) || section.Misc.VirtualSize == 0) continue;
        if (section.VirtualAddress > bytes.size() || section.Misc.VirtualSize > bytes.size() - section.VirtualAddress)
            throw std::runtime_error("Invalid game section bounds");
        // Discardable loader-only sections are not used by the camera resolver.
        if (section.Characteristics & IMAGE_SCN_MEM_DISCARDABLE) continue;
        if (!copy_readable(reinterpret_cast<const void*>(base + section.VirtualAddress),
                           bytes.data() + section.VirtualAddress, section.Misc.VirtualSize))
            throw std::runtime_error("Cannot read game section for camera verification");
    }
    return bytes;
}
bool game_has_focus() {
    HWND fg = GetForegroundWindow(); DWORD pid = 0;
    if (fg) GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId();
}

void* projection_hook(void* output, const void* camera, float aspect, float far_z) {
    auto* context = active_roll;
    if (!context || camera != context->render_camera)
        return original_projection(output, camera, aspect, far_z);
    // The renderer's camera has an enlarged FOV only for CPU culling. Render
    // with the untouched native optics and add roll to that native VP matrix.
    void* result = original_projection(output, &context->projection_camera, aspect, far_z);
    context->matrices_valid = false;
    if (!output || !std::isfinite(aspect) || aspect <= 0) {
        context->render_camera->fov = context->projection_camera.fov;
        return result;
    }
    CameraMatrix native_vp{};
    std::memcpy(native_vp.data(), output, sizeof(native_vp));
    if (prepare_roll_matrices(context->projection_camera, context->roll_deg,
                              native_vp, context->matrices)) {
        std::memcpy(output, context->matrices.view_projection.data(), sizeof(CameraMatrix));
        context->render_camera->fov = std::max(context->render_camera->fov,
            roll_culling_fov(context->projection_camera.fov, context->roll_deg, aspect));
        context->matrices_valid = true;
        roll_projections.fetch_add(1, std::memory_order_relaxed);
    } else context->render_camera->fov = context->projection_camera.fov;
    return result;
}

const void* rolled_uniform(std::uint32_t slot, const void* data, std::uint32_t length,
                           NativeViewBytes& copy) {
    if (!active_roll || !active_roll->matrices_valid) return data;
    const void* adjusted = patch_primary_roll_view(active_roll->matrices, slot, data, length, copy);
    if (adjusted != data) roll_views.fetch_add(1, std::memory_order_relaxed);
    return adjusted;
}

void vertex_uniform_hook(void* command, std::uint32_t slot, const void* data, std::uint32_t length) {
    NativeViewBytes copy;
    original_vertex_uniform(command, slot, rolled_uniform(slot, data, length, copy), length);
}
void fragment_uniform_hook(void* command, std::uint32_t slot, const void* data, std::uint32_t length) {
    NativeViewBytes copy;
    original_fragment_uniform(command, slot, rolled_uniform(slot, data, length, copy), length);
}

bool read_view(void* world, CabView& view) {
    return read_world(world,addresses.camera_mode_offset,view.mode) &&
        (view.mode!=1 || read_world(world,addresses.seat_offset,view.occupant));
}

bool cab_allowed(void* world) {
    return !native_menu_is_open() && game_has_focus() && occupied(world) && !blocked(world);
}

// Both draw paths share the same controller aim, stabilized height and
// tracked pose. Only the camera copy used for drawing is changed.
bool prepare_camera(void* world, const void* camera, bool plate,
                    NativeCamera& copy, CameraOffset& offset) {
    LARGE_INTEGER stamp{};
    QueryPerformanceCounter(&stamp);
    const double now = static_cast<double>(stamp.QuadPart) / counter_frequency;
    uint32_t tick = 0;
    const bool valid_tick = names_enabled && read_world(world,addresses.tick_offset,tick);
    const auto visit = cab_center->entry_number();
    ViewSample sample{};
    const bool cached = valid_tick && !plate && poses.take(world,camera,tick,now,sample,visit);
    if (!cached) {
        thread_local double previous = 0;
        const double dt = previous ? std::clamp(now-previous,0.0,0.1) : 1.0/60.0;
        previous = now;
        sample.head = pose_provider(provider_context,now,dt);
    }
    offset = sample.head;
    CabView view;
    NativeCamera source{};
    if (!offset.active || !read_view(world,view) || !view.first_person() || !cab_allowed(world) ||
        !copy_readable(camera,&source,sizeof(source)) || !valid_native_camera(source)) return false;

    if (!cached && addresses.cab_aim_offset) {
        CabAim aim{};
        unsigned char in_cab = 0;
        const bool usable = offset.gyro &&
            read_world(world, addresses.cab_active_offset, in_cab) && in_cab == 1 &&
            read_world(world, addresses.cab_aim_offset, aim) && aim.valid();
        // Protect only a few arithmetic operations. No game, tracking or
        // logging calls are made while holding the shared height lock.
        std::lock_guard guard(suspension_mutex);
        if (usable)
            sample.base = suspension.sample(world,view.occupant.seat,visit,now,source.position[1],aim);
        else suspension.reset();
    }
    if (plate && valid_tick) poses.save(world,camera,tick,now,sample,visit);
    return compose_cab_view(source,sample,copy);
}

// The loader calls this on the game thread immediately before Dirt Town
// computes its view. Never retain the controller or write from render/UI code.
void before_camera(uintptr_t controller) noexcept {
    if (!ready.load(std::memory_order_acquire) ||
        controller<=addresses.camera_mode_offset || controller%alignof(uint32_t)) return;
    auto* world=reinterpret_cast<void*>(controller-addresses.camera_mode_offset);
    CabView view;
    if (!read_view(world,view) ||
        !cab_center->observe(controller-addresses.camera_mode_offset,view) || !cab_allowed(world)) return;
    MEMORY_BASIC_INFORMATION region{};
    auto* state=reinterpret_cast<unsigned char*>(controller);
    if (!VirtualQuery(state,&region,sizeof(region)) || region.State!=MEM_COMMIT ||
        region.Protect!=PAGE_READWRITE || region.RegionSize<CabCenter::size ||
        controller-reinterpret_cast<uintptr_t>(region.BaseAddress)>region.RegionSize-CabCenter::size)
        return;
    if (cab_center->apply({state,CabCenter::size}, addresses.behind_offset)) {
        static bool reported=false;
        if (!reported) {
            reported=true;
            log("Restored the vehicle's default forward cab view.");
        }
    }
}

struct DrawScope {
    DrawScope() { nested=true; }
    ~DrawScope() { nested=false; }
};

void name_hook(void* ui, void* list, const void* camera) {
    const auto caller = reinterpret_cast<uintptr_t>(DTT_CALLER) - module_base;
    const auto view = reinterpret_cast<uintptr_t>(camera);
    if (nested || !ready.load(std::memory_order_acquire) ||
        caller!=addresses.name_return || view<=addresses.camera_offset) {
        original_name(ui,list,camera);
        return;
    }
    DrawScope scope;
    void* world = reinterpret_cast<void*>(view-addresses.camera_offset);
    alignas(32) NativeCamera copy{};
    const void* final_camera = camera;
    try {
        CameraOffset offset;
        if (prepare_camera(world,camera,true,copy,offset)) {
            // Nameplates consume head roll directly in radians.
            if (roll_enabled) copy.preserved = float(offset.roll_deg * 0.017453292519943295);
            final_camera=&copy;
        }
    } catch (...) { /* pass through to the original draw */ }
    original_name(ui,list,final_camera);
}

void render_with_camera(NativeRender next, bool gameplay, void* renderer, void* command,
                        void* world, const void* camera, float time, void* extra) {
    if (nested || !ready.load(std::memory_order_acquire) || !gameplay) {
        // Nested/auxiliary renders must never inherit a primary roll context.
        RollScope scope(nullptr);
        next(renderer, command, world, camera, time, extra);
        return;
    }
    DrawScope draw;
    alignas(32) NativeCamera copy{};
    RollRenderContext roll_context{};
    bool use_roll = false;
    const void* final_camera = camera;
    try {
        CameraOffset offset;
        if (prepare_camera(world,camera,false,copy,offset)) {
            final_camera = &copy;
            if (roll_enabled && offset.roll_deg != 0) {
                // Verified full-build renderer dimensions: current render
                // width at 0x140, height at 0x144. Read every frame so resize,
                // ultrawide and portrait views get conservative CPU culling.
                std::uint32_t width = 0, height = 0;
                if (read_world(renderer, 0x140, width) && read_world(renderer, 0x144, height) &&
                    width > 0 && height > 0 && width <= 65536 && height <= 65536) {
                    roll_context.render_camera = &copy;
                    roll_context.projection_camera = copy;
                    roll_context.roll_deg = offset.roll_deg;
                    copy.fov = roll_culling_fov(copy.fov, offset.roll_deg,
                                                static_cast<double>(width) / height);
                    use_roll = true;
                }
            }
            applied_frames.fetch_add(1, std::memory_order_relaxed);
        }
    } catch (const std::exception& e) {
        // Fail back to the stock camera, without suppressing the render call.
        ready.store(false, std::memory_order_release);
        log(std::string("Camera tracking stopped: ") + e.what());
    } catch (...) {
        ready.store(false, std::memory_order_release);
        log("Camera tracking stopped after an unexpected provider error");
    }
    RollScope scope(use_roll ? &roll_context : nullptr);
    next(renderer, command, world, final_camera, time, extra);
}

template<unsigned Index>
void gameplay_hook(void* renderer, void* command, void* world, const void* camera, float time, void* extra) {
    // The loader scopes this callback to a verified gameplay call site.
    // Another mod may be between this callback and the stock renderer.
    render_with_camera(reinterpret_cast<NativeRender>(render_chain.next[Index]), true,
                       renderer, command, world, camera, time, extra);
}

void render_hook(void* renderer, void* command, void* world, const void* camera, float time, void* extra) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(DTT_CALLER) - module_base;
    const bool gameplay = caller==addresses.gameplay_callers[0] || caller==addresses.gameplay_callers[1];
    render_with_camera(original_render, gameplay, renderer, command, world, camera, time, extra);
}

bool any_camera_hooks() {
    if (render_chain.next[0] || render_chain.next[1]) return true;
    for (void* target : hook_targets) if (target) return true;
    return false;
}

// Never use MH_ALL_HOOKS or uninitialize MinHook: another mod or our menu may
// own hooks in the same process. Live trampolines remain resident until exit.
void disable_camera_hooks(bool remove_unused) {
    for (void*& target : hook_targets) {
        if (!target) continue;
        const MH_STATUS disabled = MH_DisableHook(target);
        if (remove_unused && (disabled == MH_OK || disabled == MH_ERROR_DISABLED)) {
            if (MH_RemoveHook(target) == MH_OK) target = nullptr;
        }
    }
}
}

bool install_camera_hook(CameraProvider provider, void* context, CameraLogger log_callback, CabCenter& center) {
    if (ready.load(std::memory_order_acquire)) return true;
    logger = log_callback;
    if (!provider) { log("Cannot install camera hook: missing tracking provider"); return false; }
    if (any_camera_hooks()) { log("Camera hook cannot be reinstalled in this process; restart Dirt Town"); return false; }
    bool activation_attempted = false;
    try {
        module_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto image = snapshot_module(module_base);
        const auto* loader = MLBind();
        const bool chain = loader && loader->version >= 2 && loader->HookCall;
        addresses = resolve_camera_addresses({image.data(),image.size()},module_base,chain);
        if (!addresses.ui_error.empty()) log("Settings unavailable: " + addresses.ui_error);
        if (!addresses.camera_error.empty()) throw std::runtime_error(addresses.camera_error);
        occupied=reinterpret_cast<Occupied>(module_base+addresses.occupied);
        blocked=reinterpret_cast<Blocked>(module_base+addresses.blocked);
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
            throw std::runtime_error("High-resolution timer unavailable");
        counter_frequency = static_cast<double>(frequency.QuadPart);
        const MH_STATUS init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED)
            throw std::runtime_error(std::string("MinHook initialization failed: ") + MH_StatusToString(init));
        pose_provider = provider; provider_context = context; cab_center = &center;
        auto create = [&](unsigned index, std::uint32_t rva, void* detour, void** original) {
            void* target = reinterpret_cast<void*>(module_base + rva);
            const MH_STATUS status = MH_CreateHook(target, detour, original);
            if (status != MH_OK)
                throw std::runtime_error(std::string("Camera hook creation failed: ") + MH_StatusToString(status));
            hook_targets[index] = target;
        };
        if (chain) {
            if (!render_chain.attach(addresses, loader->HookCall,
                    {reinterpret_cast<void*>(&gameplay_hook<0>), reinterpret_cast<void*>(&gameplay_hook<1>)}))
                throw std::runtime_error("Mod Loader rejected a gameplay render call. See mods/modloader.log.");
            log(addresses.redirected_call >= 0 ? "Gameplay render calls verified. Chained with an existing mod."
                                               : "Gameplay render calls verified by Mod Loader.");
        } else {
            create(0, addresses.renderer, reinterpret_cast<void*>(&render_hook),
                   reinterpret_cast<void**>(&original_render));
        }
        auto enable = [&](unsigned index) {
            activation_attempted = true;
            const auto status = MH_EnableHook(hook_targets[index]);
            if (status != MH_OK)
                throw std::runtime_error(std::string("Hook activation failed: ") + MH_StatusToString(status));
        };
        if (!addresses.roll_error.empty()) log("Roll unavailable: " + addresses.roll_error);
        else try {
            create(1, addresses.projection, reinterpret_cast<void*>(&projection_hook),
                   reinterpret_cast<void**>(&original_projection));
            create(2, addresses.vertex_uniforms, reinterpret_cast<void*>(&vertex_uniform_hook),
                   reinterpret_cast<void**>(&original_vertex_uniform));
            create(3, addresses.fragment_uniforms, reinterpret_cast<void*>(&fragment_uniform_hook),
                   reinterpret_cast<void**>(&original_fragment_uniform));
            for (unsigned i : {1u,2u,3u}) enable(i);
            roll_enabled=true;
            log("Roll projection and uniform hooks ready.");
        } catch (const std::exception& e) {
            for (unsigned i : {1u,2u,3u}) if (hook_targets[i]) MH_DisableHook(hook_targets[i]);
            log(std::string("Roll unavailable: ")+e.what());
        }
        if (!addresses.name_error.empty()) log("Nameplate sync unavailable: " + addresses.name_error);
        else try {
            create(4, addresses.name_draw, reinterpret_cast<void*>(&name_hook),
                   reinterpret_cast<void**>(&original_name));
            enable(4);
            names_enabled=true;
            log("Multiplayer nameplate camera sync enabled.");
        } catch (const std::exception& e) { log(std::string("Nameplate sync unavailable: ")+e.what()); }
        if (!chain) enable(0);
        if (!addresses.center_error.empty()) {
            log("Forward cab reset unavailable: " + addresses.center_error);
        } else if (loader && loader->Subscribe &&
                   loader->Subscribe("DirtTownTobii",ML_CAMERA,reinterpret_cast<void*>(&before_camera))) {
            center_enabled.store(true,std::memory_order_release);
            log("Forward cab reset ready. Automatic recenter on first-person entry enabled.");
        } else {
            log("Forward cab reset unavailable. Check the camera event in mod.toml and update Mod Loader.");
        }
        if (addresses.cab_aim_offset)
            log("Cab gyro ready. Verified native look before machine pitch and roll.");
        else log("Cab gyro unavailable: "+addresses.gyro_error);
        ready.store(true, std::memory_order_release);
        char details[384];
        std::snprintf(details, sizeof(details), "Startup scan passed. Renderer=0x%X, gameplay returns=0x%X/0x%X, mode/player/seat=0x%X/0x%X/0x%X, camera/tick=0x%X/0x%X",
                      addresses.renderer, addresses.gameplay_callers[0], addresses.gameplay_callers[1],
                      addresses.camera_mode_offset, addresses.player_mode_offset, addresses.seat_offset,
                      addresses.camera_offset, addresses.tick_offset);
        log(details);
        return true;
    } catch (const std::exception& e) {
        ready.store(false, std::memory_order_release);
        disable_camera_hooks(!activation_attempted);
        log(e.what());
        return false;
    }
}
void shutdown_camera_hook() {
    ready.store(false, std::memory_order_release);
    disable_camera_hooks(false);
    // Do not free the trampoline while a render thread may still be inside it.
    // This DLL and its callback context remain resident until normal game exit.
}
bool camera_hook_ready() { return ready.load(std::memory_order_acquire); }
bool cab_gyro_ready() { return camera_hook_ready() && addresses.cab_aim_offset != 0; }
bool cab_center_ready() { return camera_hook_ready() && center_enabled.load(std::memory_order_acquire); }
const UiAddresses& native_ui_addresses() { return addresses.ui; }
std::uint64_t camera_frames_applied() { return applied_frames.load(std::memory_order_relaxed); }
std::uint64_t camera_roll_projections_applied() { return roll_projections.load(std::memory_order_relaxed); }
std::uint64_t camera_roll_views_applied() { return roll_views.load(std::memory_order_relaxed); }
}
