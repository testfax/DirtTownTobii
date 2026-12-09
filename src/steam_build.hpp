#pragma once
#include <cctype>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>

namespace dirt_town_tobii {
namespace steam_build_detail {
inline constexpr std::size_t manifest_limit = 256 * 1024;

inline bool equal_ascii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
        if (lower(a[i]) != lower(b[i])) return false;
    }
    return true;
}
inline bool component_equal(const std::filesystem::path& a, const std::filesystem::path& b) {
    // The game runs on Windows; Steam's directory components are case-insensitive.
    const auto& x = a.native();
    const auto& y = b.native();
    if (x.size() != y.size()) return false;
    for (std::size_t i = 0; i < x.size(); ++i) {
        const auto lower = [](auto c) { return c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c; };
        if (lower(x[i]) != lower(y[i])) return false;
    }
    return true;
}

struct Token {
    enum Kind { Invalid, End, Text, Open, Close } kind = Invalid;
    std::string text;
};
class Reader {
    std::string_view input;
    std::size_t pos = 0;
public:
    explicit Reader(std::string_view text) : input(text) {
        if (input.substr(0, 3) == "\xef\xbb\xbf") pos = 3;
    }
    Token next() {
        for (;;) {
            while (pos < input.size() && std::isspace(static_cast<unsigned char>(input[pos]))) ++pos;
            if (input.substr(pos, 2) != "//") break;
            while (pos < input.size() && input[pos] != '\n') ++pos;
        }
        if (pos == input.size()) return {Token::End, {}};
        const char first = input[pos++];
        if (first == '{') return {Token::Open, {}};
        if (first == '}') return {Token::Close, {}};
        Token result{Token::Text, {}};
        if (first == '"') {
            while (pos < input.size()) {
                char c = input[pos++];
                if (c == '"') return result;
                if (c == '\\') {
                    if (pos == input.size()) return {};
                    c = input[pos++];
                    if (c != '\\' && c != '"') return {};
                }
                result.text += c;
            }
            return {};
        }
        result.text += first;
        while (pos < input.size() && !std::isspace(static_cast<unsigned char>(input[pos])) &&
               input[pos] != '{' && input[pos] != '}' && input[pos] != '"')
            result.text += input[pos++];
        return result;
    }
};
struct Manifest {
    std::string appid, install, build;
    unsigned fields = 0;
};
inline bool object(Reader& reader, Manifest& manifest, unsigned depth) {
    if (depth > 16) return false;
    for (;;) {
        const auto key = reader.next();
        if (key.kind == Token::Close) return true;
        if (key.kind != Token::Text) return false;
        const auto value = reader.next();
        unsigned field = 0;
        if (depth == 1) {
            if (equal_ascii(key.text, "appid")) field = 1;
            else if (equal_ascii(key.text, "installdir")) field = 2;
            else if (equal_ascii(key.text, "buildid")) field = 4;
        }
        if (value.kind == Token::Open) {
            if (field || !object(reader, manifest, depth + 1)) return false;
        } else if (value.kind != Token::Text) {
            return false;
        } else if (field) {
            if (manifest.fields & field) return false;
            manifest.fields |= field;
            (field == 1 ? manifest.appid : field == 2 ? manifest.install : manifest.build) = value.text;
        }
    }
}
inline std::string read_build(const std::filesystem::path& file, std::string_view appid,
                              const std::filesystem::path& installation) {
    std::ifstream stream(file, std::ios::binary);
    if (!stream) return {};
    std::string bytes(manifest_limit + 1, '\0');
    stream.read(bytes.data(), static_cast<std::streamsize>(bytes.size()));
    if (stream.bad() || (stream.fail() && !stream.eof()) ||
        stream.gcount() > static_cast<std::streamsize>(manifest_limit)) return {};
    bytes.resize(static_cast<std::size_t>(stream.gcount()));
    Reader reader(bytes);
    const auto root = reader.next();
    if (root.kind != Token::Text || !equal_ascii(root.text, "AppState") ||
        reader.next().kind != Token::Open) return {};
    Manifest manifest;
    if (!object(reader, manifest, 1) || reader.next().kind != Token::End ||
        manifest.fields != 7 || manifest.appid != appid || manifest.install.empty() ||
        manifest.install.find_first_of("/\\") != std::string::npos ||
        !component_equal(std::filesystem::path(std::u8string(manifest.install.begin(), manifest.install.end())), installation) ||
        manifest.build.empty() || manifest.build.size() > 20 ||
        manifest.build.find_first_not_of("0123456789") != std::string::npos) return {};
    return manifest.build;
}
} // namespace steam_build_detail

// Read only the manifest beside the running executable's own Steam installation.
// Unknown layouts or incomplete/malformed manifests must never affect startup.
inline std::string steam_build_number(const std::filesystem::path& executable) noexcept {
    try {
        if (!executable.is_absolute() || executable.filename().empty()) return "unknown";
        auto installation = executable.lexically_normal().parent_path();
        for (unsigned depth = 0; depth < 64 && !installation.empty(); ++depth) {
            const auto common = installation.parent_path();
            const auto steamapps = common.parent_path();
            if (steam_build_detail::component_equal(common.filename(), "common") &&
                steam_build_detail::component_equal(steamapps.filename(), "steamapps")) {
                std::string result;
                for (const auto appid : {"5275590", "5471710"}) {
                    auto build = steam_build_detail::read_build(
                        steamapps / (std::string("appmanifest_") + appid + ".acf"), appid,
                        installation.filename());
                    if (build.empty()) continue;
                    if (!result.empty()) return "unknown";
                    result = std::move(build);
                }
                return result.empty() ? "unknown" : result;
            }
            if (common == installation) break;
            installation = common;
        }
    } catch (...) {}
    return "unknown";
}
} // namespace dirt_town_tobii
