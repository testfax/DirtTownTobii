#include "../src/steam_build.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
using dirt_town_tobii::steam_build_number;
namespace {
unsigned checks = 0;
void expect(const fs::path& executable, std::string_view expected, const char* description) {
    ++checks;
    if (steam_build_number(executable) != expected) throw std::runtime_error(description);
}
void write(const fs::path& file, std::string_view contents) {
    fs::create_directories(file.parent_path());
    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
    if (!stream) throw std::runtime_error("Cannot create manifest fixture");
}
std::string manifest(std::string_view fields, std::string_view appid = "5275590",
                     std::string_view installation = "Dirt Town") {
    return "\"AppState\" { \"appid\" \"" + std::string(appid) +
           "\" \"installdir\" \"" + std::string(installation) + "\" " + std::string(fields) + " }";
}
struct Fixture {
    fs::path root = fs::temp_directory_path() /
        ("dirttown-steam-build-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    ~Fixture() { std::error_code error; fs::remove_all(root, error); }
};
}
int main() {
    try {
        Fixture fixture;
        const auto steamapps = fixture.root / "AlternateLibrary" / "steamapps";
        const auto game = steamapps / "common" / "Dirt Town" / "dirttown.exe";
        const auto acf = steamapps / "appmanifest_5275590.acf";
        write(game, "fixture");
        expect(game, "unknown", "Missing manifest was not unknown");
        write(acf, manifest("\"buildid\" \"27184849\""));
        expect(game, "27184849", "Full-game build was not found in the actual library");
        const auto nested = game.parent_path() / "bin" / "x64" / "dirttown.exe";
        write(nested, "fixture");
        expect(nested, "27184849", "Nested executable did not match its installation");
        expect(fixture.root / "Elsewhere" / "dirttown.exe", "unknown", "Unrelated game path borrowed a library manifest");
        expect(fs::path("steamapps/common/Dirt Town/dirttown.exe"), "unknown", "Relative path accepted");

        write(acf, manifest("\"TargetBuildID\" \"99999999\" \"InstalledDepots\" { \"123\" { \"buildid\" \"88888888\" } } \"buildid\" \"27184849\""));
        expect(game, "27184849", "Target/depot build displaced the direct buildid");
        write(acf, manifest("\"TargetBuildID\" \"99999999\" \"InstalledDepots\" { \"buildid\" \"88888888\" }"));
        expect(game, "unknown", "Missing direct buildid borrowed a nested/target number");
        write(acf, manifest("\"buildid\" \"27184849\"", "5471710"));
        expect(game, "unknown", "Wrong appid accepted in full-game manifest");
        write(acf, manifest("\"buildid\" \"27184849\"", "5275590", "Other Installation"));
        expect(game, "unknown", "Different installdir accepted");
        write(acf, manifest("\"buildid\" \"27184849\"", "5275590", "DIRT TOWN"));
        expect(game, "27184849", "Windows installation-name case was not handled");
        write(acf, manifest("\"buildid\" \"27184849\"", "5275590", "../Dirt Town"));
        expect(game, "unknown", "Non-component installdir accepted");

        for (const auto fields : {
                "\"buildid\" \"27184849\" \"buildid\" \"99999999\"",
                "\"buildid\" \"27184849\" \"appid\" \"5275590\"",
                "\"buildid\" \"27184849\" \"installdir\" \"Dirt Town\"",
                "\"buildid\" { \"value\" \"27184849\" }",
                "\"buildid\" \"27184849oops\"", "\"buildid\" \"-1\"",
                "\"buildid\" \"\"", "\"buildid\" \"123456789012345678901\""}) {
            write(acf, manifest(fields));
            expect(game, "unknown", "Invalid or ambiguous build field accepted");
        }
        for (const auto content : {
                "", "\"AppState\" {", "\"AppState\" { \"buildid\" \"27184849",
                "\"OtherRoot\" { \"appid\" \"5275590\" \"installdir\" \"Dirt Town\" \"buildid\" \"27184849\" }"}) {
            write(acf, content);
            expect(game, "unknown", "Malformed/truncated manifest accepted");
        }
        write(acf, manifest("\"buildid\" \"27184849\"") + manifest("\"buildid\" \"99999999\""));
        expect(game, "unknown", "Duplicate AppState accepted");
        write(acf, "\xef\xbb\xbf// fixture\n" + manifest("\"buildid\" \"27184849\" // comment\n"));
        expect(game, "27184849", "BOM/comment manifest rejected");
        write(acf, std::string(dirt_town_tobii::steam_build_detail::manifest_limit + 1, ' '));
        expect(game, "unknown", "Oversized manifest accepted");
        std::string deep;
        for (unsigned i = 0; i < 20; ++i) deep += "\"nested\" { ";
        deep += std::string(20, '}');
        write(acf, manifest("\"buildid\" \"27184849\" " + deep));
        expect(game, "unknown", "Excessively nested manifest accepted");

        fs::remove(acf);
        const auto demo_acf = steamapps / "appmanifest_5471710.acf";
        const auto demo = steamapps / "common" / "Dirt Town Demo" / "dirttown.exe";
        write(demo, "fixture");
        write(demo_acf, manifest("\"buildid\" \"27100001\"", "5471710", "Dirt Town Demo"));
        expect(demo, "27100001", "Demo build was not detected");
        expect(game, "unknown", "Full game borrowed the demo build");
        write(acf, manifest("\"buildid\" \"27184849\""));
        expect(game, "27184849", "Separate full/demo installations conflicted");
        write(demo_acf, manifest("\"buildid\" \"27100001\"", "5471710"));
        expect(game, "unknown", "Two manifests claiming the same installation were accepted");

        const auto case_steamapps = fixture.root / "SecondLibrary" / "SteamApps";
        const auto case_game = case_steamapps / "COMMON" / "Dirt Town" / "dirttown.exe";
        write(case_game, "fixture");
        write(case_steamapps / "appmanifest_5275590.acf", manifest("\"buildid\" \"27140130\""));
        expect(case_game, "27140130", "Windows Steam-library directory case was not handled");
        std::cout << "PASS: " << checks << " Steam build checks (installation/app identity, direct buildid, malformed and bounded manifests).\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
