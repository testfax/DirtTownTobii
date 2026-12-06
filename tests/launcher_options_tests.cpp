#include "launcher_options.hpp"

#include <cstdio>
#include <cstdlib>
#include <string>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#endif

namespace {

unsigned checks = 0;

void require(bool condition, const char* message) {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

template<class Exception, class Function>
void rejects(Function function, const char* message) {
    bool rejected = false;
    try { function(); }
    catch (const Exception&) { rejected = true; }
    require(rejected, message);
}

void testStandalone() {
    const auto defaults = launch::parseOptions({});
    require(!defaults.attachOnly && !defaults.noPause && !defaults.help,
            "standalone defaults retain their behavior");
    require(!defaults.requestedGame && defaults.gameCommand.empty(),
            "standalone defaults do not invent a game command");
    const auto chosen = launch::parseOptions({L"--no-pause", L"--game", LR"(C:\Games\Dirt Town)", L"--attach"});
    require(chosen.attachOnly && chosen.noPause && !chosen.help, "existing options can be combined");
    require(chosen.requestedGame == LR"(C:\Games\Dirt Town)", "requested installation folder is preserved");
    require(chosen.gameCommand.empty(), "--game remains a standalone selection");
    require(launch::parseOptions({L"--help"}).help, "long help is accepted");
    require(launch::parseOptions({L"-h"}).help, "short help is accepted");
    require(launch::parseOptions({L"--no-pause", L"--help"}).noPause, "help retains preceding launcher options");
    const auto repeated = launch::parseOptions({L"--game", L"first", L"--game", L"second"});
    require(repeated.requestedGame == L"second", "repeated --game preserves existing last-value behavior");
}

void testSteamBoundary() {
    const std::vector<std::wstring> paths{
        L"dirttown.exe", L"DIRTTOWN.EXE", LR"(.\dirttown.exe)",
        LR"(C:\Program Files (x86)\Steam\steamapps\common\Dirt Town\dirttown.exe)",
        L"D:/SteamLibrary/steamapps/common/Dirt Town/DiRtToWn.ExE",
        LR"(\\server\games\Dirt Town\dirttown.exe)",
        LR"(\\?\C:\Games\Dirt Town\dirttown.exe)",
        L"C:\\Users\\\u00c9lodie\\\u6e38\u620f\\dirttown.exe"
    };
    for (const auto& path : paths) {
        const auto direct = launch::parseOptions({path});
        require(direct.gameCommand == std::vector<std::wstring>{path}, "positional Windows game path is recognized");
        require(!direct.requestedGame && !direct.attachOnly, "Steam command stays separate from standalone selection");
        const auto separated = launch::parseOptions({L"--", path});
        require(separated.gameCommand == direct.gameCommand, "explicit option boundary preserves the game command");
    }
    const std::vector<std::wstring> game{
        paths[3], L"--help", L"--attach", L"--no-pause", L"--game", L"--",
        L"", L"argument with spaces", LR"(C:\save folder\)", L"a\"b", L"&", L"%APPDATA%"
    };
    auto arguments = game;
    arguments.insert(arguments.begin(), {L"--no-pause", L"--"});
    const auto forwarded = launch::parseOptions(arguments);
    require(forwarded.gameCommand == game, "all game arguments remain opaque after executable boundary");
    require(forwarded.noPause && !forwarded.help && !forwarded.attachOnly && !forwarded.requestedGame,
            "game arguments cannot change launcher options");
    require(launch::parseOptions({L"--help", L"dirttown.exe"}).help,
            "help before the game executable is still launcher help");
}

void testInvalidOptions() {
    const std::vector<std::vector<std::wstring>> invalid{
        {L"--unknown"}, {L"--game"}, {L"--game", L""}, {L"--game", L"--attach"},
        {L"--game", L"--no-pause"}, {L"--game", L"-h"}, {L"--"},
        {L"--", L"--no-pause", L"dirttown.exe"}, {L""}, {L"other.exe"},
        {L"dirttown.exe.old"}, {LR"(C:\Games\Dirt Town\)"}, {L"dirttown.exe/"},
        {L"--attach", L"dirttown.exe"}, {L"--attach", L"--", L"dirttown.exe"},
        {L"--game", L"dirttown.exe", L"dirttown.exe"},
        {L"--game", L"folder", L"--", L"dirttown.exe"},
        {L"DirtTownTobii.exe"}, {L"steam.exe", L"-applaunch", L"5275590"}
    };
    for (const auto& arguments : invalid)
        rejects<std::invalid_argument>([&] { launch::parseOptions(arguments); }, "invalid or conflicting launch options rejected");
    const std::wstring nul(L"x\0y", 3);
    rejects<std::invalid_argument>([&] { launch::parseOptions({L"--game", nul}); }, "embedded null in requested path rejected");
    rejects<std::invalid_argument>([&] { launch::parseOptions({L"dirttown.exe", nul}); }, "embedded null in forwarded game argument rejected");
}

struct QuoteCase {
    std::wstring argument;
    std::wstring expected;
};

const std::vector<QuoteCase>& quotingCases() {
    static const std::vector<QuoteCase> cases{
        {L"", LR"cmd("")cmd"},
        {L"plain", LR"cmd("plain")cmd"},
        {L"two words", LR"cmd("two words")cmd"},
        {L"tab\tvalue", L"\"tab\tvalue\""},
        {L" leading and trailing ", LR"cmd(" leading and trailing ")cmd"},
        {LR"(C:\plain\file)", LR"cmd("C:\plain\file")cmd"},
        {LR"(C:\space folder\)", LR"cmd("C:\space folder\\")cmd"},
        {L"\\", LR"cmd("\\")cmd"},
        {L"\\\\", LR"cmd("\\\\")cmd"},
        {L"\"", LR"cmd("\"")cmd"},
        {L"a\"b", LR"cmd("a\"b")cmd"},
        {LR"arg(a\"b)arg", LR"cmd("a\\\"b")cmd"},
        {LR"arg(a\\"b)arg", LR"cmd("a\\\\\"b")cmd"},
        {LR"arg("already quoted")arg", LR"cmd("\"already quoted\"")cmd"},
        {L"&|<>^()%APPDATA%!", LR"cmd("&|<>^()%APPDATA%!")cmd"},
        {L"\u00c9lodie \u6e38\u620f", L"\"\u00c9lodie \u6e38\u620f\""},
        {L"line\nbreak", L"\"line\nbreak\""}
    };
    return cases;
}

void testQuotedCommandLine() {
    require(launch::windowsCommandLine({}).empty(), "empty vector produces no command line");
    for (const auto& item : quotingCases())
        require(launch::windowsCommandLine({item.argument}) == item.expected, "Windows quoting matches explicit expected string");
    const std::vector<std::wstring> arguments{
        LR"(C:\Program Files\Dirt Town\dirttown.exe)", L"", L"--flag", L"two words", LR"(C:\save data\)"
    };
    require(launch::windowsCommandLine(arguments) ==
            LR"cmd("C:\Program Files\Dirt Town\dirttown.exe" "" "--flag" "two words" "C:\save data\\")cmd",
            "complete command line preserves argument boundaries and empty arguments");
    const std::wstring nul(L"before\0after", 12);
    rejects<std::invalid_argument>([&] { launch::windowsCommandLine({L"dirttown.exe", nul}); },
                                  "null cannot truncate the generated Windows command");
    require(launch::windowsCommandLine({std::wstring(32764, L'a')}).size() == 32766,
            "longest permitted quoted command fits Windows limit including terminator");
    rejects<std::length_error>([] { launch::windowsCommandLine({std::wstring(32765, L'a')}); },
                              "32767 characters plus terminator is rejected");
    rejects<std::length_error>([] { launch::windowsCommandLine({std::wstring(16383, L'\\')}); },
                              "expanded trailing backslashes count toward command length");
    rejects<std::length_error>([] { launch::windowsCommandLine({std::wstring(32763, L'a'), L""}); },
                              "spaces and empty-argument quotes count toward total length");
    rejects<std::length_error>([] { launch::windowsCommandLine({std::wstring(40000, L'a')}); },
                              "oversized individual argument is rejected");
}

#ifdef _WIN32
void nativeRoundTrip(const std::vector<std::wstring>& expected) {
    const auto command = launch::windowsCommandLine(expected);
    int count = 0;
    LPWSTR* decoded = CommandLineToArgvW(command.c_str(), &count);
    require(decoded != nullptr, "Windows parses the generated command line");
    require(count == static_cast<int>(expected.size()), "Windows preserves argument count");
    for (int i = 0; i < count; ++i)
        require(decoded[i] == expected[static_cast<std::size_t>(i)], "Windows preserves each argument value");
    LocalFree(decoded);
}

void testNativeRoundTrips() {
    // argv[0] has different CRT rules; it is always the validated game path.
    const std::wstring executable = LR"(C:\Program Files\Dirt Town\dirttown.exe)";
    for (const auto& item : quotingCases()) nativeRoundTrip({executable, item.argument});
    std::vector<std::wstring> together{executable};
    for (const auto& item : quotingCases()) together.push_back(item.argument);
    nativeRoundTrip(together);
}
#endif

} // namespace

int main() {
    testStandalone();
    testSteamBoundary();
    testInvalidOptions();
    testQuotedCommandLine();
#ifdef _WIN32
    testNativeRoundTrips();
#endif
    std::printf("Launcher options: %u checks passed.\n", checks);
    return 0;
}
