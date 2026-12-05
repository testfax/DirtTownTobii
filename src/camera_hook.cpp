#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <bcrypt.h>
#include <MinHook.h>
#include "camera_hook.hpp"
#include "camera_math.hpp"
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
NativeRender original_render = nullptr;
void* hook_target = nullptr;
CameraProvider pose_provider = nullptr;
void* provider_context = nullptr;
CameraLogger logger = nullptr;
std::atomic<bool> ready{false};
std::atomic<std::uint64_t> applied_frames{0};
CameraAddresses addresses{};
uintptr_t module_base = 0;
double counter_frequency = 1;
bool minhook_owned = false;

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
    if (!count || count >= name.size()) throw std::runtime_error("Cannot find game executable path");
    HANDLE file = CreateFileW(name.data(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr,
                              OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (file == INVALID_HANDLE_VALUE) throw std::runtime_error("Cannot read game executable to verify build");
    struct Close { HANDLE h; ~Close(){ CloseHandle(h); } } close{file};
    Hash256 hash;
    unsigned char block[65536];
    for (;;) {
        DWORD count_read = 0;
        if (!ReadFile(file, block, sizeof(block), &count_read, nullptr))
            throw std::runtime_error("Game executable read failed");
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
void render_hook(void* renderer, void* command, void* world, const void* camera, float time, void* extra) {
    const uintptr_t caller = reinterpret_cast<uintptr_t>(DTT_CALLER) - module_base;
    thread_local bool nested = false;
    if (nested || !ready.load(std::memory_order_acquire) ||
        (caller != addresses.gameplay_callers[0] && caller != addresses.gameplay_callers[1])) {
        original_render(renderer, command, world, camera, time, extra);
        return;
    }
    nested = true;
    struct Reset { bool& b; ~Reset(){ b = false; } } reset{nested};
    alignas(32) NativeCamera copy{};
    const void* final_camera = camera;
    try {
        LARGE_INTEGER stamp{}; QueryPerformanceCounter(&stamp);
        const double now = static_cast<double>(stamp.QuadPart) / counter_frequency;
        thread_local double previous = 0;
        const double dt = previous ? std::clamp(now - previous, 0.0, 0.1) : 1.0 / 60.0;
        previous = now;
        const CameraOffset offset = pose_provider(provider_context, now, dt);
        // Verified DirtTown-ModLoader full-build Sim fields: cab mode is 1.
        // The provider still ticks outside the cab so recenter/toggle/status work.
        std::int32_t mode = -1, seat = -1, player_mode = -1;
        NativeCamera source{};
        if (offset.active && game_has_focus() &&
            read_world(world, 0x33ee0, mode) && mode == 1 &&
            read_world(world, 0x15070, player_mode) && player_mode == 2 &&
            read_world(world, 0x1506c, seat) && seat >= 0 && seat < 4096 &&
            copy_readable(camera, &source, sizeof(source)) && apply_camera_offset(source, offset, copy)) {
            final_camera = &copy;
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
    original_render(renderer, command, world, final_camera, time, extra);
}
}

bool install_camera_hook(CameraProvider provider, void* context, CameraLogger log_callback) {
    if (ready.load(std::memory_order_acquire)) return true;
    logger = log_callback;
    if (!provider) { log("Cannot install camera hook: missing tracking provider"); return false; }
    if (hook_target) { log("Camera hook cannot be reinstalled in this process; restart Dirt Town"); return false; }
    try {
        const std::string hash = executable_hash();
        if (hash != kSupportedExecutableSha256)
            throw std::runtime_error("Unsupported Dirt Town executable SHA256: " + hash + "; expected Steam build 27140130");
        module_base = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
        const auto image = snapshot_module(module_base);
        addresses = resolve_camera_addresses({image.data(), image.size()}, module_base, hash_bytes);
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0)
            throw std::runtime_error("High-resolution timer unavailable");
        counter_frequency = static_cast<double>(frequency.QuadPart);
        const MH_STATUS init = MH_Initialize();
        if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED)
            throw std::runtime_error(std::string("MinHook initialization failed: ") + MH_StatusToString(init));
        minhook_owned = init == MH_OK;
        pose_provider = provider; provider_context = context;
        hook_target = reinterpret_cast<void*>(module_base + addresses.renderer);
        const MH_STATUS created = MH_CreateHook(hook_target, reinterpret_cast<void*>(&render_hook),
                                                reinterpret_cast<void**>(&original_render));
        if (created != MH_OK) {
            hook_target = nullptr;
            throw std::runtime_error(std::string("Camera hook creation failed: ") + MH_StatusToString(created));
        }
        ready.store(true, std::memory_order_release);
        const MH_STATUS enabled = MH_EnableHook(hook_target);
        if (enabled != MH_OK) {
            ready.store(false, std::memory_order_release);
            MH_RemoveHook(hook_target); hook_target = nullptr; original_render = nullptr;
            throw std::runtime_error(std::string("Camera hook activation failed: ") + MH_StatusToString(enabled));
        }
        char details[240];
        std::snprintf(details, sizeof(details), "Desktop cab camera hook active: renderer=0x%X; gameplay callers=0x%X,0x%X; Steam build 27140130 verified",
                      addresses.renderer, addresses.gameplay_callers[0], addresses.gameplay_callers[1]);
        log(details);
        return true;
    } catch (const std::exception& e) {
        ready.store(false, std::memory_order_release);
        if (minhook_owned && !hook_target) { MH_Uninitialize(); minhook_owned = false; }
        log(e.what());
        return false;
    }
}
void shutdown_camera_hook() {
    ready.store(false, std::memory_order_release);
    if (hook_target) MH_DisableHook(hook_target);
    // Do not free the trampoline while a render thread may still be inside it.
    // This DLL and its callback context remain resident until normal game exit.
}
bool camera_hook_ready() { return ready.load(std::memory_order_acquire); }
std::uint64_t camera_frames_applied() { return applied_frames.load(std::memory_order_relaxed); }
}
