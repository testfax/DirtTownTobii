#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <MinHook.h>
#include "camera_hook.hpp"
#include "camera_math.hpp"
#include "roll_math.hpp"
#include "camera_profile.hpp"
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
NativeProjection original_projection = nullptr;
NativeUniform original_vertex_uniform = nullptr, original_fragment_uniform = nullptr;
std::array<void*, 4> hook_targets{};
CameraProvider pose_provider = nullptr;
void* provider_context = nullptr;
CameraLogger logger = nullptr;
std::atomic<bool> ready{false};
std::atomic<GameBuild> known_ui_profile{GameBuild::Unknown};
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
class Hash256 {
    BCRYPT_ALG_HANDLE algorithm_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
public:
    Hash256() {
        if (BCryptOpenAlgorithmProvider(&algorithm_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0)
            throw std::runtime_error("Windows SHA256 provider could not open");
        if (BCryptCreateHash(algorithm_, &hash_, nullptr, 0, nullptr, 0, 0) < 0) {
            BCryptCloseAlgorithmProvider(algorithm_, 0);
            algorithm_ = nullptr;
            throw std::runtime_error("Windows SHA256 state could not initialize");
        }
    }
    ~Hash256() {
        if (hash_) BCryptDestroyHash(hash_);
        if (algorithm_) BCryptCloseAlgorithmProvider(algorithm_, 0);
    }
    Hash256(const Hash256&) = delete;
    Hash256& operator=(const Hash256&) = delete;
    void update(const void* data, size_t size) {
        auto* ptr = static_cast<const unsigned char*>(data);
        while (size) {
            const ULONG chunk = static_cast<ULONG>(std::min<size_t>(size, 1024 * 1024));
            if (BCryptHashData(hash_, const_cast<PUCHAR>(ptr), chunk, 0) < 0)
                throw std::runtime_error("Windows SHA256 data update failed");
            ptr += chunk; size -= chunk;
        }
    }
    std::string finish() {
        unsigned char digest[32]{};
        if (BCryptFinishHash(hash_, digest, sizeof(digest), 0) < 0)
            throw std::runtime_error("Windows SHA256 calculation failed");
        constexpr char hex[] = "0123456789abcdef";
        std::string out(64, '0');
        for (size_t i = 0; i != 32; ++i) { out[i * 2] = hex[digest[i] >> 4]; out[i * 2 + 1] = hex[digest[i] & 15]; }
        return out;
    }
};
std::string hash_bytes(std::string_view bytes) {
    Hash256 h; h.update(bytes.data(), bytes.size()); return h.finish();
}
std::string executable_hash() {
    std::vector<wchar_t> name(32768);
    const auto count = GetModuleFileNameW(nullptr, name.data(), static_cast<DWORD>(name.size()));
    if (!count || count >= name.size()) throw std::runtime_error("Cannot find executable path for optional native UI identity");
    HANDLE file = CreateFileW(name.data(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot read executable for optional native UI identity");
    struct Close { HANDLE h; ~Close(){ CloseHandle(h); } } close{file};
    Hash256 hash;
    unsigned char block[65536];
    for (;;) {
        DWORD count_read = 0;
        if (!ReadFile(file, block, sizeof(block), &count_read, nullptr))
            throw std::runtime_error("Executable read failed while checking optional native UI identity");
        if (!count_read) break;
        hash.update(block, count_read);
    }
    return hash.finish();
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

void render_hook(void* renderer, void* command, void* world, const void* camera, float time, void* extra) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(DTT_CALLER) - module_base;
    thread_local bool nested = false;
    if (nested || !ready.load(std::memory_order_acquire) ||
        (caller != addresses.gameplay_callers[0] && caller != addresses.gameplay_callers[1])) {
        // Nested/auxiliary renders must never inherit a primary roll context.
        RollScope scope(nullptr);
        original_render(renderer, command, world, camera, time, extra);
        return;
    }
    nested = true;
    struct Reset { bool& b; ~Reset(){ b = false; } } reset{nested};
    alignas(32) NativeCamera copy{};
    RollRenderContext roll_context{};
    bool use_roll = false;
    const void* final_camera = camera;
    try {
        LARGE_INTEGER stamp{}; QueryPerformanceCounter(&stamp);
        const double now = static_cast<double>(stamp.QuadPart) / counter_frequency;
        thread_local double previous = 0;
        const double dt = previous ? std::clamp(now - previous, 0.0, 0.1) : 1.0 / 60.0;
        previous = now;
        const CameraOffset offset = pose_provider(provider_context, now, dt);
        // Sim fields come from the same verified profile as the renderer.
        // The supported full builds use cab mode 1 and vehicle player mode 2.
        // The provider still ticks outside the cab so recenter/toggle/status work.
        std::int32_t mode = -1, seat = -1, player_mode = -1;
        NativeCamera source{};
        if (offset.active && game_has_focus() &&
            read_world(world, addresses.camera_mode_offset, mode) && mode == 1 &&
            read_world(world, addresses.player_mode_offset, player_mode) && player_mode == 2 &&
            read_world(world, addresses.seat_offset, seat) && seat >= 0 && seat < 4096 &&
            copy_readable(camera, &source, sizeof(source)) && apply_camera_offset(source, offset, copy)) {
            final_camera = &copy;
            if (offset.roll_deg != 0) {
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
    original_render(renderer, command, world, final_camera, time, extra);
}

bool any_camera_hooks() {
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

bool install_camera_hook(CameraProvider provider, void* context, CameraLogger log_callback) {
    if (ready.load(std::memory_order_acquire)) return true;
    logger = log_callback;
    if (!provider) { log("Cannot install camera hook: missing tracking provider"); return false; }
    if (any_camera_hooks()) { log("Camera hook cannot be reinstalled in this process; restart Dirt Town"); return false; }
    known_ui_profile.store(GameBuild::Unknown, std::memory_order_release);
    bool activation_attempted = false;
    try {
        module_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto image = snapshot_module(module_base);
        addresses = resolve_camera_addresses({image.data(), image.size()}, module_base, hash_bytes);
        // Camera compatibility depends on the verified functions above. The
        // UI adapter still uses fixed addresses, so identify it separately
        // without rejecting compatible camera code on a changed executable.
        try {
            const std::string hash = executable_hash();
            const auto identity = known_executable_build(hash);
            if (identity != GameBuild::Unknown && identity == addresses.build) {
                known_ui_profile.store(identity, std::memory_order_release);
            } else {
                if (identity == GameBuild::Unknown)
                    log("Optional native UI profile is unknown for executable SHA256: " + hash);
                else
                    log(std::string("Optional native UI identity for Steam build ") + game_build_name(identity) +
                        " does not match the verified camera profile " + game_build_name(addresses.build) + ".");
                log("Camera function verification passed; continuing camera setup without the native controls panel.");
            }
        } catch (const std::exception& error) {
            log(std::string("Optional native UI identity could not be checked: ") + error.what());
            log("Camera function verification passed; continuing camera setup without the native controls panel.");
        } catch (...) {
            log("Optional native UI identity check failed; continuing verified camera setup without the native controls panel.");
        }
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
            throw std::runtime_error("High-resolution timer unavailable");
        counter_frequency = static_cast<double>(frequency.QuadPart);
        const MH_STATUS init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED)
            throw std::runtime_error(std::string("MinHook initialization failed: ") + MH_StatusToString(init));
        pose_provider = provider; provider_context = context;
        auto create = [&](unsigned index, std::uint32_t rva, void* detour, void** original) {
            void* target = reinterpret_cast<void*>(module_base + rva);
            const MH_STATUS status = MH_CreateHook(target, detour, original);
            if (status != MH_OK)
                throw std::runtime_error(std::string("Camera hook creation failed: ") + MH_StatusToString(status));
            hook_targets[index] = target;
        };
        create(0, addresses.renderer, reinterpret_cast<void*>(&render_hook),
               reinterpret_cast<void**>(&original_render));
        create(1, addresses.projection, reinterpret_cast<void*>(&projection_hook),
               reinterpret_cast<void**>(&original_projection));
        create(2, addresses.vertex_uniforms, reinterpret_cast<void*>(&vertex_uniform_hook),
               reinterpret_cast<void**>(&original_vertex_uniform));
        create(3, addresses.fragment_uniforms, reinterpret_cast<void*>(&fragment_uniform_hook),
               reinterpret_cast<void**>(&original_fragment_uniform));
        // Activate the matrix dependencies before the render hook can publish
        // a roll context. Do not consume another component's queued operations.
        for (unsigned index : {1u, 2u, 3u, 0u}) {
            activation_attempted = true;
            const MH_STATUS enabled = MH_EnableHook(hook_targets[index]);
            if (enabled != MH_OK)
                throw std::runtime_error(std::string("Camera hook activation failed: ") + MH_StatusToString(enabled));
        }
        ready.store(true, std::memory_order_release);
        char details[384];
        std::snprintf(details, sizeof(details), "Desktop cab camera hooks active (yaw/pitch/roll): profile=%s; renderer=0x%X; gameplay callers=0x%X,0x%X; Sim mode/player/seat=0x%X/0x%X/0x%X; native function fingerprints and call graph verified",
                      game_build_name(addresses.build), addresses.renderer,
                      addresses.gameplay_callers[0], addresses.gameplay_callers[1],
                      addresses.camera_mode_offset, addresses.player_mode_offset, addresses.seat_offset);
        log(details);
        return true;
    } catch (const std::exception& e) {
        ready.store(false, std::memory_order_release);
        known_ui_profile.store(GameBuild::Unknown, std::memory_order_release);
        disable_camera_hooks(!activation_attempted);
        log(e.what());
        return false;
    }
}
void shutdown_camera_hook() {
    ready.store(false, std::memory_order_release);
    known_ui_profile.store(GameBuild::Unknown, std::memory_order_release);
    disable_camera_hooks(false);
    // Do not free the trampoline while a render thread may still be inside it.
    // This DLL and its callback context remain resident until normal game exit.
}
bool camera_hook_ready() { return ready.load(std::memory_order_acquire); }
GameBuild native_ui_build() { return known_ui_profile.load(std::memory_order_acquire); }
bool known_native_ui_profile() { return native_ui_build() != GameBuild::Unknown; }
std::uint64_t camera_frames_applied() { return applied_frames.load(std::memory_order_relaxed); }
std::uint64_t camera_roll_projections_applied() { return roll_projections.load(std::memory_order_relaxed); }
std::uint64_t camera_roll_views_applied() { return roll_views.load(std::memory_order_relaxed); }
}
