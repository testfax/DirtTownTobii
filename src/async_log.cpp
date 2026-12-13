#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "async_log.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>

namespace dirt_town_tobii {
namespace {
constexpr std::size_t queue_capacity = 256;
constexpr std::size_t message_capacity = 2048;
constexpr std::size_t batch_capacity = 32;

struct LogRecord {
    SYSTEMTIME time{};
    std::size_t size = 0;
    std::array<char, message_capacity> message{};
};

struct LoggerState {
    std::wstring path;
    HANDLE wake_event = nullptr;
    DWORD process_id = 0;
    std::mutex mutex;
    std::array<LogRecord, queue_capacity> records{};
    std::size_t head = 0;
    std::size_t count = 0;
    std::atomic<std::uint64_t> dropped{0};
    std::atomic<bool> accepting{true};

    // This destructor is used only if initialization fails before a worker is
    // started. Successful instances deliberately live until process termination.
    ~LoggerState() {
        if (wake_event) CloseHandle(wake_event);
    }
};

std::atomic<LoggerState*> state{nullptr};
std::atomic_flag initializing = ATOMIC_FLAG_INIT;

void append_line(std::string& text, const SYSTEMTIME& time, DWORD process_id,
                 const char* message, std::size_t size) {
    char prefix[96]{};
    const int length = std::snprintf(prefix, sizeof(prefix),
        "%04u-%02u-%02u %02u:%02u:%02u [pid %lu] ",
        static_cast<unsigned>(time.wYear), static_cast<unsigned>(time.wMonth),
        static_cast<unsigned>(time.wDay), static_cast<unsigned>(time.wHour),
        static_cast<unsigned>(time.wMinute), static_cast<unsigned>(time.wSecond),
        static_cast<unsigned long>(process_id));
    if (length > 0)
        text.append(prefix, std::min<std::size_t>(static_cast<std::size_t>(length), sizeof(prefix) - 1));
    text.append(message, size);
    text.append("\r\n");
}

bool write_batch(HANDLE file, const std::string& text) {
    std::size_t offset = 0;
    while (offset < text.size()) {
        const DWORD requested = static_cast<DWORD>(std::min<std::size_t>(text.size() - offset, MAXDWORD));
        DWORD written = 0;
        if (!WriteFile(file, text.data() + offset, requested, &written, nullptr) || written == 0)
            return false;
        offset += written;
    }
    return FlushFileBuffers(file) != 0;
}

DWORD WINAPI logger_worker(void* argument) noexcept {
    auto& logger = *static_cast<LoggerState*>(argument);
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    HANDLE file = INVALID_HANDLE_VALUE;
    try {
        std::array<LogRecord, batch_capacity> batch;
        std::string text;
        text.reserve(batch_capacity * (message_capacity + 100));
        bool file_error_reported = false;
        for (;;) {
            if (WaitForSingleObject(logger.wake_event, INFINITE) != WAIT_OBJECT_0)
                break;
            for (;;) {
                std::size_t count = 0;
                {
                    std::lock_guard<std::mutex> guard(logger.mutex);
                    count = std::min(logger.count, batch.size());
                    for (std::size_t index = 0; index < count; ++index) {
                        batch[index] = logger.records[logger.head];
                        logger.head = (logger.head + 1) % queue_capacity;
                    }
                    logger.count -= count;
                }
                const auto dropped = logger.dropped.exchange(0, std::memory_order_relaxed);
                if (!count && !dropped) break;
                text.clear();
                for (std::size_t index = 0; index < count; ++index)
                    append_line(text, batch[index].time, logger.process_id,
                                batch[index].message.data(), batch[index].size);
                if (dropped) {
                    char warning[144]{};
                    const int length = std::snprintf(warning, sizeof(warning),
                        "Async logger dropped %llu messages rather than delay the game.",
                        static_cast<unsigned long long>(dropped));
                    SYSTEMTIME time{}; GetLocalTime(&time);
                    if (length > 0)
                        append_line(text, time, logger.process_id, warning,
                            std::min<std::size_t>(static_cast<std::size_t>(length), sizeof(warning) - 1));
                }
                if (file == INVALID_HANDLE_VALUE) {
                    file = CreateFileW(logger.path.c_str(), FILE_APPEND_DATA,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
                }
                if (file == INVALID_HANDLE_VALUE || !write_batch(file, text)) {
                    if (file != INVALID_HANDLE_VALUE) { CloseHandle(file); file = INVALID_HANDLE_VALUE; }
                    if (!file_error_reported) {
                        OutputDebugStringA("DirtTownTobii: asynchronous log write failed; game rendering is unaffected.\n");
                        file_error_reported = true;
                    }
                } else {
                    file_error_reported = false;
                }
            }
        }
    } catch (...) {
        OutputDebugStringA("DirtTownTobii: asynchronous logger stopped after an internal error.\n");
    }
    logger.accepting.store(false, std::memory_order_release);
    if (file != INVALID_HANDLE_VALUE) CloseHandle(file);
    return 1;
}
} // namespace

bool initialize_async_log(const std::wstring& directory) noexcept {
    if (const auto* existing = state.load(std::memory_order_acquire))
        return existing->accepting.load(std::memory_order_acquire);
    if (directory.empty() || initializing.test_and_set(std::memory_order_acquire))
        return false;
    struct InitializeScope { ~InitializeScope() { initializing.clear(std::memory_order_release); } } scope;
    try {
        auto logger = std::make_unique<LoggerState>();
        logger->path = directory;
        if (logger->path.back() != L'\\' && logger->path.back() != L'/')
            logger->path.push_back(L'\\');
        logger->path.append(L"DirtTownTobii.log");
        logger->process_id = GetCurrentProcessId();
        logger->wake_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!logger->wake_event) return false;
        HANDLE worker = CreateThread(nullptr, 0, logger_worker, logger.get(), 0, nullptr);
        if (!worker) return false;
        // Nothing after successful CreateThread can throw. The worker waits for
        // the first enqueue, and every published handle/path remains immutable.
        state.store(logger.release(), std::memory_order_release);
        CloseHandle(worker);
        return true;
    } catch (...) {
        return false;
    }
}

void async_log(const char* message) noexcept {
    auto* logger = state.load(std::memory_order_acquire);
    if (!logger || !logger->accepting.load(std::memory_order_acquire)) return;
    try {
        LogRecord record;
        GetLocalTime(&record.time);
        if (message) {
            while (record.size < message_capacity - 1 && message[record.size]) ++record.size;
            std::memcpy(record.message.data(), message, record.size);
        }
        {
            // A preempted worker must not make the render thread wait, even for
            // a normally short critical section. Overload is deliberately lossy.
            std::unique_lock<std::mutex> guard(logger->mutex, std::try_to_lock);
            if (!guard.owns_lock() || logger->count == queue_capacity) {
                logger->dropped.fetch_add(1, std::memory_order_relaxed);
            } else {
                const auto tail = (logger->head + logger->count) % queue_capacity;
                logger->records[tail] = record;
                ++logger->count;
            }
        }
        SetEvent(logger->wake_event);
    } catch (...) {
        // Never redirect failures to synchronous disk logging on the caller.
        logger->dropped.fetch_add(1, std::memory_order_relaxed);
        SetEvent(logger->wake_event);
    }
}

} // namespace dirt_town_tobii
