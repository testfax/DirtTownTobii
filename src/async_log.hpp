#pragma once

#include <string>

namespace dirt_town_tobii {

// Call once on the initialization thread, before enabling game hooks. Starts a
// process-lifetime worker; true means the worker is available, not that a later
// filesystem write is guaranteed to succeed. There is no DllMain cleanup.
bool initialize_async_log(const std::wstring& directory) noexcept;

// Bounded, nonblocking enqueue. No file I/O, formatting, allocation, or waiting
// for the logger mutex occurs on this caller. Long messages are truncated;
// overload drops messages instead of delaying the game. Calls made before
// successful initialization are discarded.
void async_log(const char* message) noexcept;

} // namespace dirt_town_tobii
