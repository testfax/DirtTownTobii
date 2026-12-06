#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <commdlg.h>
#include <bcrypt.h>
#include <algorithm>
#include <array>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include "launcher_options.hpp"

namespace fs = std::filesystem;
namespace {
constexpr wchar_t kExecutable[] = L"dirttown.exe";
constexpr wchar_t kDll[] = L"DirtTownTobii.dll";
constexpr char kSupportedSha256[] = "2c00bcf74f0c00ba3afa26fb5290cf8ffe9e77e64d12885ad0e3b2d5cff731ee";

struct Handle {
    HANDLE value = nullptr;
    explicit Handle(HANDLE v = nullptr) : value(v) {}
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
    ~Handle() { if (value && value != INVALID_HANDLE_VALUE) CloseHandle(value); }
    bool valid() const { return value && value != INVALID_HANDLE_VALUE; }
};

Handle launcherLog;

void print(const std::wstring& value) {
    const std::wstring line = value + L"\r\n";
    DWORD written = 0;
    const HANDLE output = GetStdHandle(STD_OUTPUT_HANDLE);
    if (!WriteConsoleW(output, line.data(), static_cast<DWORD>(line.size()), &written, nullptr)) {
        const int length = WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), nullptr, 0, nullptr, nullptr);
        std::string utf8(length, '\0');
        WideCharToMultiByte(CP_UTF8, 0, line.data(), static_cast<int>(line.size()), utf8.data(), length, nullptr, nullptr);
        WriteFile(output, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    }
    if (launcherLog.valid()) {
        const std::wstring entry = L"[" + std::to_wstring(GetCurrentProcessId()) + L"] " + line;
        const int length = WideCharToMultiByte(CP_UTF8, 0, entry.data(), static_cast<int>(entry.size()), nullptr, 0, nullptr, nullptr);
        std::string utf8(length, '\0');
        WideCharToMultiByte(CP_UTF8, 0, entry.data(), static_cast<int>(entry.size()), utf8.data(), length, nullptr, nullptr);
        WriteFile(launcherLog.value, utf8.data(), static_cast<DWORD>(utf8.size()), &written, nullptr);
    }
}

std::wstring wide(const std::string& value) {
    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, value.data(), static_cast<int>(value.size()), nullptr, 0);
    if (!length && !value.empty()) throw std::runtime_error("Invalid UTF-8 path in Steam configuration.");
    std::wstring result(length, L'\0');
    if (length) MultiByteToWideChar(CP_UTF8, 0, value.data(), static_cast<int>(value.size()), result.data(), length);
    return result;
}

std::string winError(const char* operation) {
    return std::string(operation) + " failed (Windows error " + std::to_string(GetLastError()) + ").";
}

fs::path modulePath() {
    std::wstring buffer(32768, L'\0');
    DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) throw std::runtime_error(winError("Reading launcher location"));
    buffer.resize(length);
    return fs::path(buffer);
}

std::wstring normalizedPath(const fs::path& path) {
    std::error_code error;
    auto result = fs::weakly_canonical(fs::absolute(path), error).wstring();
    if (error) result = fs::absolute(path).lexically_normal().wstring();
    if (result.starts_with(L"\\\\?\\")) result.erase(0, 4);
    return result;
}

bool samePath(const fs::path& a, const fs::path& b) {
    return _wcsicmp(normalizedPath(a).c_str(), normalizedPath(b).c_str()) == 0;
}

std::optional<fs::path> processPath(DWORD pid) {
    Handle process(OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid));
    if (!process.valid()) return std::nullopt;
    std::wstring path(32768, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    if (!QueryFullProcessImageNameW(process.value, 0, path.data(), &length)) return std::nullopt;
    path.resize(length);
    return fs::path(path);
}

struct GameProcess { DWORD pid; fs::path path; };

std::vector<GameProcess> findGames(const std::optional<fs::path>& expected = std::nullopt) {
    Handle snapshot(CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0));
    if (!snapshot.valid()) throw std::runtime_error(winError("Listing game processes"));
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    std::vector<GameProcess> found;
    if (Process32FirstW(snapshot.value, &entry)) do {
        if (_wcsicmp(entry.szExeFile, kExecutable) != 0) continue;
        auto path = processPath(entry.th32ProcessID);
        if (!path) throw std::runtime_error("Dirt Town is running but its path is inaccessible. Start the game and this launcher with the same Windows permissions.");
        if (!expected || samePath(*path, *expected)) found.push_back({entry.th32ProcessID, *path});
    } while (Process32NextW(snapshot.value, &entry));
    return found;
}

std::optional<fs::path> registryPath(HKEY root, const wchar_t* key, const wchar_t* value, REGSAM view = 0) {
    HKEY opened = nullptr;
    if (RegOpenKeyExW(root, key, 0, KEY_READ | view, &opened) != ERROR_SUCCESS) return std::nullopt;
    DWORD type = 0, bytes = 0;
    const auto status = RegQueryValueExW(opened, value, nullptr, &type, nullptr, &bytes);
    if (status != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || bytes < 2 || bytes > 65536) {
        RegCloseKey(opened); return std::nullopt;
    }
    std::wstring data(bytes / sizeof(wchar_t) + 1, L'\0');
    const auto read = RegQueryValueExW(opened, value, nullptr, &type, reinterpret_cast<BYTE*>(data.data()), &bytes);
    RegCloseKey(opened);
    if (read != ERROR_SUCCESS) return std::nullopt;
    data.resize(wcsnlen(data.c_str(), data.size()));
    if (type == REG_EXPAND_SZ) {
        std::wstring expanded(32768, L'\0');
        DWORD needed = ExpandEnvironmentStringsW(data.c_str(), expanded.data(), static_cast<DWORD>(expanded.size()));
        if (!needed || needed > expanded.size()) return std::nullopt;
        expanded.resize(needed - 1); data = std::move(expanded);
    }
    return fs::path(data);
}

std::string readText(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return {};
    stream.seekg(0, std::ios::end);
    const auto size = stream.tellg();
    if (size < 0 || size > 8 * 1024 * 1024) return {};
    stream.seekg(0, std::ios::beg);
    return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
}

// Quoted KeyValues tokens; comments and escaped quotes/backslashes are supported.
std::vector<std::string> vdfTokens(const std::string& text) {
    std::vector<std::string> tokens;
    for (size_t i = 0; i < text.size();) {
        if (text[i] == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            const auto end = text.find('\n', i); i = end == std::string::npos ? text.size() : end + 1;
        } else if (text[i] == '"') {
            std::string token;
            ++i;
            bool closed = false;
            while (i < text.size()) {
                const char c = text[i++];
                if (c == '"') { closed = true; break; }
                if (c == '\\' && i < text.size() && (text[i] == '\\' || text[i] == '"')) token.push_back(text[i++]);
                else token.push_back(c);
            }
            if (closed) tokens.push_back(std::move(token));
        } else ++i;
    }
    return tokens;
}

std::optional<std::string> vdfValue(const std::vector<std::string>& tokens, const std::string& key) {
    for (size_t i = 0; i + 1 < tokens.size(); ++i) if (tokens[i] == key) return tokens[i + 1];
    return std::nullopt;
}

std::optional<fs::path> findInstallation(const fs::path& launcherDirectory) {
    if (fs::is_regular_file(launcherDirectory / kExecutable)) return launcherDirectory / kExecutable;
    std::vector<fs::path> steamRoots;
    auto add = [&](const std::optional<fs::path>& path) {
        if (path && std::none_of(steamRoots.begin(), steamRoots.end(), [&](const fs::path& p) { return samePath(p, *path); })) steamRoots.push_back(*path);
    };
    add(registryPath(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath"));
    add(registryPath(HKEY_LOCAL_MACHINE, L"Software\\Valve\\Steam", L"InstallPath", KEY_WOW64_32KEY));
    add(registryPath(HKEY_LOCAL_MACHINE, L"Software\\Valve\\Steam", L"InstallPath", KEY_WOW64_64KEY));
    if (const wchar_t* programFiles = _wgetenv(L"ProgramFiles(x86)")) add(fs::path(programFiles) / L"Steam");
    std::vector<fs::path> libraries = steamRoots;
    for (const auto& root : steamRoots) {
        const auto tokens = vdfTokens(readText(root / L"steamapps/libraryfolders.vdf"));
        for (size_t i = 0; i + 1 < tokens.size(); ++i) {
            if (tokens[i] == "path") libraries.emplace_back(wide(tokens[i + 1]));
        }
    }
    for (const auto& library : libraries) {
        const auto tokens = vdfTokens(readText(library / L"steamapps/appmanifest_5275590.acf"));
        const auto installDir = vdfValue(tokens, "installdir");
        const auto appId = vdfValue(tokens, "appid");
        if (!installDir || !appId || *appId != "5275590") continue;
        const auto relative = fs::path(wide(*installDir));
        if (relative.is_absolute() || relative.has_parent_path() || relative == L".." || relative.empty()) continue;
        const auto candidate = library / L"steamapps/common" / relative / kExecutable;
        if (fs::is_regular_file(candidate)) return candidate;
    }
    return std::nullopt;
}

std::optional<fs::path> browseGame() {
    std::wstring selected(32768, L'\0');
    OPENFILENAMEW dialog{};
    dialog.lStructSize = sizeof(dialog);
    dialog.hwndOwner = GetConsoleWindow();
    dialog.lpstrFilter = L"Dirt Town (dirttown.exe)\0dirttown.exe\0Executable files\0*.exe\0\0";
    dialog.lpstrFile = selected.data();
    dialog.nMaxFile = static_cast<DWORD>(selected.size());
    dialog.lpstrTitle = L"Select Dirt Town's dirttown.exe";
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&dialog)) return std::nullopt;
    selected.resize(wcsnlen(selected.c_str(), selected.size()));
    return fs::path(selected);
}

std::string sha256(const fs::path& file) {
    Handle input(CreateFileW(file.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr));
    if (!input.valid()) throw std::runtime_error(winError("Opening the game executable"));
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0) throw std::runtime_error("Windows SHA-256 initialization failed.");
    struct Cleanup { BCRYPT_ALG_HANDLE& algorithm; BCRYPT_HASH_HANDLE& hash; ~Cleanup() { if (hash) BCryptDestroyHash(hash); if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0); } } cleanup{algorithm, hash};
    if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) < 0) throw std::runtime_error("Windows SHA-256 creation failed.");
    std::array<UCHAR, 65536> block{};
    DWORD count = 0;
    while (true) {
        if (!ReadFile(input.value, block.data(), static_cast<DWORD>(block.size()), &count, nullptr)) throw std::runtime_error(winError("Reading the game executable"));
        if (!count) break;
        if (BCryptHashData(hash, block.data(), count, 0) < 0) throw std::runtime_error("Windows SHA-256 update failed.");
    }
    std::array<UCHAR, 32> digest{};
    if (BCryptFinishHash(hash, digest.data(), static_cast<ULONG>(digest.size()), 0) < 0) throw std::runtime_error("Windows SHA-256 finalization failed.");
    std::ostringstream text;
    for (const auto byte : digest) text << std::hex << std::setfill('0') << std::setw(2) << static_cast<unsigned>(byte);
    return text.str();
}

std::vector<MODULEENTRY32W> modules(DWORD pid, bool allowInitializing = false) {
    HANDLE raw = INVALID_HANDLE_VALUE;
    for (int retry = 0; retry < 8; ++retry) {
        raw = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, pid);
        if (raw != INVALID_HANDLE_VALUE || GetLastError() != ERROR_BAD_LENGTH) break;
        Sleep(50);
    }
    Handle snapshot(raw);
    if (!snapshot.valid()) {
        const DWORD error = GetLastError();
        if (allowInitializing && (error == ERROR_BAD_LENGTH || error == ERROR_PARTIAL_COPY)) return {};
        if (error == ERROR_ACCESS_DENIED)
            throw std::runtime_error("Windows denied access to Dirt Town (error 5). If Steam runs as administrator, right-click DirtTownTobii.exe and choose Run as administrator. Leave the game at its main menu and try again.");
        SetLastError(error);
        throw std::runtime_error(winError("Reading the game's loaded modules"));
    }
    MODULEENTRY32W entry{}; entry.dwSize = sizeof(entry);
    std::vector<MODULEENTRY32W> result;
    if (Module32FirstW(snapshot.value, &entry)) {
        do { result.push_back(entry); } while (Module32NextW(snapshot.value, &entry));
    } else {
        const DWORD error = GetLastError();
        if (error != ERROR_NO_MORE_FILES && !(allowInitializing && (error == ERROR_BAD_LENGTH || error == ERROR_PARTIAL_COPY))) {
            SetLastError(error);
            throw std::runtime_error(winError("Reading the first game module"));
        }
    }
    return result;
}

LPTHREAD_START_ROUTINE remoteLoadLibrary(DWORD pid, bool allowInitializing = false) {
    const auto localAddress = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "LoadLibraryW");
    if (!localAddress) throw std::runtime_error(winError("Locating LoadLibraryW"));
    HMODULE owner = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(localAddress), &owner)) throw std::runtime_error(winError("Locating the Windows loader module"));
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(owner, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) throw std::runtime_error("Could not identify the Windows loader module.");
    path.resize(length);
    const std::wstring name = fs::path(path).filename().wstring();
    const auto offset = reinterpret_cast<uintptr_t>(localAddress) - reinterpret_cast<uintptr_t>(owner);
    for (const auto& entry : modules(pid, allowInitializing)) {
        if (_wcsicmp(entry.szModule, name.c_str()) == 0 && offset < entry.modBaseSize) {
            return reinterpret_cast<LPTHREAD_START_ROUTINE>(reinterpret_cast<uintptr_t>(entry.modBaseAddr) + offset);
        }
    }
    if (allowInitializing) return nullptr;
    throw std::runtime_error("The matching Windows loader module was not found in the game.");
}

void waitForLoader(const GameProcess& game, HANDLE process) {
    const ULONGLONG deadline = GetTickCount64() + 15000;
    for (;;) {
        const DWORD status = WaitForSingleObject(process, 0);
        if (status == WAIT_OBJECT_0) throw std::runtime_error("Dirt Town exited before its Windows loader was ready.");
        if (status == WAIT_FAILED) throw std::runtime_error(winError("Checking game startup"));
        if (remoteLoadLibrary(game.pid, true)) return;
        if (GetTickCount64() >= deadline) throw std::runtime_error("Dirt Town's Windows loader was not ready within 15 seconds. Read DirtTownTobii-launcher.log.");
        Sleep(50);
    }
}

// A standalone launch can ask Steam to start this launcher again through the
// configured Launch Options. Serialize the check and injection for that PID.
class InjectionLock {
    Handle mutex_;
    bool owned_ = false;
public:
    explicit InjectionLock(DWORD pid)
        : mutex_(CreateMutexW(nullptr, FALSE, (L"Local\\DirtTownTobiiInject-" + std::to_wstring(pid)).c_str())) {
        if (!mutex_.valid()) throw std::runtime_error(winError("Creating the mod startup lock"));
        const DWORD status = WaitForSingleObject(mutex_.value, 60000);
        owned_ = status == WAIT_OBJECT_0 || status == WAIT_ABANDONED;
        if (status == WAIT_ABANDONED) {
            ReleaseMutex(mutex_.value);
            owned_ = false;
            throw std::runtime_error("Another launcher exited during mod startup. Restart Dirt Town before trying again.");
        }
        if (!owned_) {
            if (status == WAIT_FAILED) throw std::runtime_error(winError("Waiting for the mod startup lock"));
            throw std::runtime_error("Another launcher is still loading the mod. Close the extra launcher and restart Dirt Town.");
        }
    }
    ~InjectionLock() { if (owned_) ReleaseMutex(mutex_.value); }
};

bool alreadyLoaded(DWORD pid, const fs::path& dll) {
    for (const auto& entry : modules(pid)) {
        if (_wcsicmp(entry.szModule, kDll) != 0) continue;
        if (samePath(fs::path(entry.szExePath), dll)) return true;
        throw std::runtime_error("A different copy of DirtTownTobii.dll is already loaded. Close Dirt Town, then run this launcher again.");
    }
    return false;
}

void inject(const GameProcess& game, const fs::path& dll) {
    const std::wstring suffix = std::to_wstring(game.pid);
    Handle ready(CreateEventW(nullptr, TRUE, FALSE, (L"Local\\DirtTownTobiiReady-" + suffix).c_str()));
    Handle failed(CreateEventW(nullptr, TRUE, FALSE, (L"Local\\DirtTownTobiiFailed-" + suffix).c_str()));
    if (!ready.valid() || !failed.valid()) throw std::runtime_error(winError("Creating startup status events"));
    ResetEvent(ready.value); ResetEvent(failed.value);
    Handle process(OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ | SYNCHRONIZE, FALSE, game.pid));
    if (!process.valid()) throw std::runtime_error("Could not open Dirt Town. Start the game and this launcher with the same Windows permissions; this program does not request administrator rights.");
    BOOL wow64 = FALSE;
    if (!IsWow64Process(process.value, &wow64) || wow64) throw std::runtime_error("The target is not the supported 64-bit Dirt Town process.");
    const auto currentPath = processPath(game.pid);
    if (!currentPath || !samePath(*currentPath, game.path)) throw std::runtime_error("The game process changed while preparing the mod. Try again.");
    const auto loader = remoteLoadLibrary(game.pid);
    const std::wstring dllPath = fs::absolute(dll).wstring();
    const SIZE_T bytes = (dllPath.size() + 1) * sizeof(wchar_t);
    void* remote = VirtualAllocEx(process.value, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) throw std::runtime_error(winError("Allocating the DLL path in the game"));
    SIZE_T written = 0;
    if (!WriteProcessMemory(process.value, remote, dllPath.c_str(), bytes, &written) || written != bytes) {
        VirtualFreeEx(process.value, remote, 0, MEM_RELEASE);
        throw std::runtime_error(winError("Writing the DLL path"));
    }
    Handle thread(CreateRemoteThread(process.value, nullptr, 0, loader, remote, 0, nullptr));
    if (!thread.valid()) {
        VirtualFreeEx(process.value, remote, 0, MEM_RELEASE);
        throw std::runtime_error(winError("Loading the camera DLL"));
    }
    const DWORD result = WaitForSingleObject(thread.value, 15000);
    if (result != WAIT_OBJECT_0) {
        // The Windows loader may still be reading the allocated path; leave it until process exit.
        throw std::runtime_error("Windows did not finish loading the camera DLL within 15 seconds. Restart Dirt Town before trying again.");
    }
    VirtualFreeEx(process.value, remote, 0, MEM_RELEASE);
    if (!alreadyLoaded(game.pid, dll)) throw std::runtime_error("Windows could not load DirtTownTobii.dll. Keep the DLL beside the launcher and use the 64-bit package.");
    const HANDLE events[]{ready.value, failed.value, process.value};
    const DWORD status = WaitForMultipleObjects(3, events, FALSE, 15000);
    if (status == WAIT_OBJECT_0) return;
    if (status == WAIT_OBJECT_0 + 1) throw std::runtime_error("The DLL refused to enable its camera hook. Read DirtTownTobii.log beside this launcher for the exact reason.");
    if (status == WAIT_OBJECT_0 + 2) throw std::runtime_error("Dirt Town exited before the camera hook was ready. Read DirtTownTobii.log.");
    throw std::runtime_error("The DLL loaded but did not confirm its camera hook within 15 seconds. Read DirtTownTobii.log; do not assume tracking is active.");
}

bool launchedAlone() {
    DWORD ids[2]{};
    return GetConsoleProcessList(ids, 2) == 1;
}
bool controlsReady(DWORD pid) {
    const auto name = L"Local\\DirtTownTobiiControlsReady-" + std::to_wstring(pid);
    Handle event(OpenEventW(SYNCHRONIZE, FALSE, name.c_str()));
    return event.valid() && WaitForSingleObject(event.value, 0) == WAIT_OBJECT_0;
}
} // namespace

int wmain(int argc, wchar_t** argv) {
    const bool ownConsole = launchedAlone();
    bool pauseAtEnd = ownConsole;
    bool steamCommand = false;
    int code = 1;
    try {
        // Steam supplies the game's working directory and environment. Capture
        // the directory before any UI and never replace it with the mod folder.
        const fs::path launchDirectory = fs::current_path();
        const fs::path ownDirectory = modulePath().parent_path();
        launcherLog.value = CreateFileW((ownDirectory / L"DirtTownTobii-launcher.log").c_str(),
            FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        const std::vector<std::wstring> arguments(argv + 1, argv + argc);
        const auto options = launch::parseOptions(arguments);
        steamCommand = !options.gameCommand.empty();
        if (options.noPause || steamCommand) pauseAtEnd = false;
        if (options.help) {
            print(L"DirtTownTobii.exe [--game <dirttown.exe or folder>] [--attach] [--no-pause]");
            print(L"Steam Launch Options: \"<path to DirtTownTobii.exe>\" %command%");
            print(L"A positional dirttown.exe starts Steam mode; all following arguments go to the game.");
            print(L"Supported game: Dirt Town full Steam build 27140130. Game settings are not edited.");
            return 0;
        }
        SYSTEMTIME started{};
        GetLocalTime(&started);
        std::wostringstream timestamp;
        timestamp << std::setfill(L'0') << started.wYear << L'-' << std::setw(2) << started.wMonth
                  << L'-' << std::setw(2) << started.wDay << L' ' << std::setw(2) << started.wHour
                  << L':' << std::setw(2) << started.wMinute << L':' << std::setw(2) << started.wSecond;
        print(L"Dirt Town Tobii launcher 1.1.0 - " + timestamp.str());
        print(steamCommand ? L"Launch mode: Steam game command." : L"Launch mode: standalone / attach.");
        const bool attachOnly = options.attachOnly;
        std::optional<fs::path> requested;
        if (options.requestedGame) requested = fs::path(*options.requestedGame);
        if (steamCommand) requested = fs::path(options.gameCommand.front());
        if (requested) *requested = fs::absolute(*requested);
        const fs::path dll = ownDirectory / kDll;
        if (!fs::is_regular_file(dll)) throw std::runtime_error("DirtTownTobii.dll is missing. Extract the whole ZIP before running the launcher.");
        if (requested && fs::is_directory(*requested)) *requested /= kExecutable;
        if (requested && (!fs::is_regular_file(*requested) || _wcsicmp(requested->filename().c_str(), kExecutable) != 0)) throw std::runtime_error("--game must select Dirt Town's dirttown.exe or its installation folder.");
        auto games = findGames(requested);
        if (games.size() > 1) throw std::runtime_error("More than one Dirt Town process is running. Close the extra instance and try again.");
        std::optional<fs::path> gamePath = requested;
        if (!gamePath && !games.empty()) gamePath = games.front().path;
        if (!gamePath) gamePath = findInstallation(ownDirectory);
        if (!gamePath && !attachOnly) {
            print(L"Steam did not identify the game folder. Select dirttown.exe in the file picker.");
            gamePath = browseGame();
        }
        if (!gamePath) throw std::runtime_error("Dirt Town could not be found. Start the game first, or use --game to select its executable.");
        if (_wcsicmp(gamePath->filename().c_str(), kExecutable) != 0) throw std::runtime_error("The selected file must be dirttown.exe.");
        print(L"Checking game build...");
        const auto digest = sha256(*gamePath);
        if (digest != kSupportedSha256) {
            print(L"Executable SHA-256: " + wide(digest));
            throw std::runtime_error("This game executable does not match supported full Steam build 27140130. The mod was not loaded; this version needs an updated camera profile.");
        }
        print(L"Verified Dirt Town full Steam build 27140130.");
        Handle gameLifetime;
        if (games.empty()) {
            if (attachOnly) throw std::runtime_error("Dirt Town is not running. Start it, then run this launcher again.");
            if (steamCommand) {
                print(L"Starting Steam's supplied game executable directly...");
                print(L"Game executable: " + gamePath->wstring());
                print(L"Game working directory: " + launchDirectory.wstring());
                std::wstring commandLine = launch::windowsCommandLine(options.gameCommand);
                STARTUPINFOW startup{};
                startup.cb = sizeof(startup);
                PROCESS_INFORMATION child{};
                // No shell, environment overrides, or Steam URI here. The
                // explicit application name also avoids path ambiguity.
                // CREATE_NO_WINDOW is ignored for GUI games; console games do
                // not inherit this launcher console's close events.
                if (!CreateProcessW(gamePath->c_str(), commandLine.data(), nullptr, nullptr,
                        FALSE, CREATE_NO_WINDOW, nullptr, launchDirectory.c_str(), &startup, &child)) {
                    throw std::runtime_error(winError("Starting Steam's game executable"));
                }
                gameLifetime.value = child.hProcess;
                CloseHandle(child.hThread);
                games.push_back({child.dwProcessId, *gamePath});
            } else {
                print(L"Starting Dirt Town through Steam...");
                const auto result = reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", L"steam://rungameid/5275590", nullptr, nullptr, SW_SHOWNORMAL));
                if (result <= 32) throw std::runtime_error("Steam could not start the game. Open Dirt Town in Steam, then run this launcher again.");
                const ULONGLONG deadline = GetTickCount64() + 120000;
                while (games.empty() && GetTickCount64() < deadline) { Sleep(500); games = findGames(gamePath); }
                if (games.empty()) throw std::runtime_error("Dirt Town did not start within two minutes. Start it manually, then run this launcher again.");
                if (games.size() != 1) throw std::runtime_error("More than one matching game process is running.");
            }
        }
        const auto game = games.front();
        if (!gameLifetime.valid()) gameLifetime.value = OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, game.pid);
        if (!gameLifetime.valid()) throw std::runtime_error(winError("Opening the game startup handle"));
        {
            InjectionLock startupLock(game.pid);
            waitForLoader(game, gameLifetime.value);
            if (alreadyLoaded(game.pid, dll)) {
                print(L"This copy of the mod is already loaded. Read DirtTownTobii.log for tracking status.");
            } else {
                print(L"Loading the camera mod...");
                inject(game, dll);
                print(L"Camera hook initialized. Tracking will move the view when valid tracking data arrives.");
            }
        }
        if (!steamCommand) print(L"You can close this launcher. The mod stays loaded until Dirt Town exits.");
        if (controlsReady(game.pid)) {
            print(L"Controls panel initialized. Press Esc and click tobii beside Settings, or press Ctrl+F8.");
            print(L"Default actions: F9 = re-center, F10 = tracking toggle. Rebind them in Tobii controls.");
        } else {
            print(L"The controls panel was not confirmed. Read DirtTownTobii.log for details.");
            print(L"If an older mod was already loaded, close Dirt Town and run this launcher again.");
        }
        if (steamCommand) {
            print(L"Dirt Town is running. This launcher will close automatically when the game exits.");
            if (ownConsole) ShowWindow(GetConsoleWindow(), SW_SHOWMINNOACTIVE);
            if (WaitForSingleObject(gameLifetime.value, INFINITE) != WAIT_OBJECT_0)
                throw std::runtime_error(winError("Waiting for Dirt Town to exit"));
            DWORD gameExitCode = 0;
            if (!GetExitCodeProcess(gameLifetime.value, &gameExitCode)) throw std::runtime_error(winError("Reading the game exit code"));
            print(L"Dirt Town exited (code " + std::to_wstring(gameExitCode) + L").");
            code = static_cast<int>(gameExitCode);
        } else code = 0;
    } catch (const std::exception& error) {
        const std::wstring message = L"ERROR: " + wide(error.what());
        print(message);
        if (steamCommand && ownConsole) {
            MessageBoxW(nullptr, (message + L"\n\nDetails: DirtTownTobii-launcher.log beside DirtTownTobii.exe.").c_str(),
                L"Dirt Town Tobii launcher", MB_OK | MB_ICONERROR | MB_SETFOREGROUND);
        }
    }
    if (pauseAtEnd) { print(L"Press Enter to close."); std::wstring line; std::getline(std::wcin, line); }
    return code;
}
