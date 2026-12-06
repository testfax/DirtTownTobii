#pragma once

#include <cstddef>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace launch {

struct Options {
    bool attachOnly = false;
    bool noPause = false;
    bool help = false;
    std::optional<std::wstring> requestedGame;
    std::vector<std::wstring> gameCommand;
};

namespace detail {

inline void rejectNull(const std::wstring& value) {
    if (value.find(L'\0') != std::wstring::npos)
        throw std::invalid_argument("A launch argument contains an embedded null character.");
}

// Interpret both Windows path separators even when these helpers are tested on
// another operating system. Only the fixed ASCII executable name is folded.
inline bool isGameExecutable(std::wstring_view value) {
    const auto separator = value.find_last_of(L"\\/");
    if (separator != std::wstring_view::npos) value.remove_prefix(separator + 1);
    constexpr std::wstring_view expected = L"dirttown.exe";
    if (value.size() != expected.size()) return false;
    for (std::size_t i = 0; i < value.size(); ++i) {
        wchar_t c = value[i];
        if (c >= L'A' && c <= L'Z') c += L'a' - L'A';
        if (c != expected[i]) return false;
    }
    return true;
}

} // namespace detail

// arguments excludes the launcher's argv[0]. Once dirttown.exe is encountered,
// the complete remaining argument sequence belongs to the game, not the mod.
inline Options parseOptions(const std::vector<std::wstring>& arguments) {
    for (const auto& arg : arguments) detail::rejectNull(arg);
    Options options;
    for (std::size_t i = 0; i < arguments.size(); ++i) {
        const auto& arg = arguments[i];
        if (arg == L"--no-pause") options.noPause = true;
        else if (arg == L"--attach") options.attachOnly = true;
        else if (arg == L"--help" || arg == L"-h") options.help = true;
        else if (arg == L"--game") {
            if (i + 1 == arguments.size() || arguments[i + 1].empty() ||
                arguments[i + 1].starts_with(L"--") || arguments[i + 1] == L"-h")
                throw std::invalid_argument("--game requires a game executable or installation folder.");
            options.requestedGame = arguments[++i];
        } else {
            if (arg == L"--") {
                ++i;
                if (i == arguments.size())
                    throw std::invalid_argument("Expected dirttown.exe after --.");
            }
            if (!detail::isGameExecutable(arguments[i]))
                throw std::invalid_argument("Unknown or incomplete option. Use --help. Steam must pass dirttown.exe.");
            if (options.requestedGame || options.attachOnly)
                throw std::invalid_argument("A Steam game command cannot be combined with --game or --attach.");
            options.gameCommand.assign(arguments.begin() + static_cast<std::ptrdiff_t>(i), arguments.end());
            break;
        }
    }
    return options;
}

// Produce a mutable command line suitable for CreateProcessW. All arguments
// are quoted; runs of backslashes are doubled before a quote or the closing
// delimiter, so empty arguments and trailing directory separators survive.
// The first argument in production is the validated dirttown.exe path, which
// cannot contain a quote or end in a separator (argv[0] has special CRT rules).
inline std::wstring windowsCommandLine(const std::vector<std::wstring>& arguments) {
    constexpr std::size_t maxCharacters = 32766; // CreateProcessW limit includes the final null.
    std::wstring result;
    auto append = [&](std::size_t count, wchar_t c) {
        if (count > maxCharacters - result.size())
            throw std::length_error("The game command line exceeds the Windows 32767-character limit.");
        result.append(count, c);
    };
    for (std::size_t index = 0; index < arguments.size(); ++index) {
        const auto& arg = arguments[index];
        detail::rejectNull(arg);
        if (arg.size() > maxCharacters)
            throw std::length_error("The game command line exceeds the Windows 32767-character limit.");
        if (index != 0) append(1, L' ');
        append(1, L'"');
        std::size_t backslashes = 0;
        for (const wchar_t c : arg) {
            if (c == L'\\') {
                ++backslashes;
            } else {
                append(c == L'"' ? backslashes * 2 + 1 : backslashes, L'\\');
                append(1, c);
                backslashes = 0;
            }
        }
        append(backslashes * 2, L'\\');
        append(1, L'"');
    }
    return result;
}

} // namespace launch
