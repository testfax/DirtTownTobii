#include "launcher_session.hpp"

#include <cstdio>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
unsigned checks = 0;
void require(bool condition, const char* message) {
    ++checks;
    if (!condition) throw std::runtime_error(message);
}

void successful_session() {
    std::vector<std::string> events;
    const int result = launch::runSession(
        [&] { events.push_back("game started"); },
        [&] {
            require(events == std::vector<std::string>{"game started"},
                    "Mod initialization ran before the game was started");
            events.push_back("tracking ready");
        },
        [&](bool ready) {
            require(ready, "Successful mod initialization was not reported");
            events.push_back("wait for game exit");
            return 37;
        },
        [&](const char*) { events.push_back("unexpected warning"); });
    require(result == 37, "Game exit code was lost after successful startup");
    require(events == std::vector<std::string>{"game started", "tracking ready", "wait for game exit"},
            "Successful Steam session did not preserve startup/lifetime order");
}

void incompatible_mod_keeps_game_running() {
    bool game_running = false;
    bool warning_reported = false;
    unsigned launches = 0;
    unsigned waits = 0;
    const int result = launch::runSession(
        [&] { game_running = true; ++launches; },
        [&] {
            require(game_running, "A changed game profile was checked before game startup");
            throw std::runtime_error("Camera function profile changed");
        },
        [&](bool ready) {
            ++waits;
            require(!ready, "Incompatible tracking was falsely reported as ready");
            require(game_running, "A tracking failure stopped the running game");
            require(warning_reported, "The tracking refusal was not reported");
            game_running = false;
            return 73;
        },
        [&](const char* reason) {
            warning_reported = std::string(reason) == "Camera function profile changed";
        });
    require(result == 73, "Tracking failure replaced the game's exit code");
    require(launches == 1 && waits == 1, "Tracking failure relaunched or abandoned the game");
    require(!game_running, "Session returned before the simulated game exit");
}

void diagnostic_failure_keeps_lifetime_wait() {
    bool waited = false;
    const int result = launch::runSession(
        [] {},
        [] { throw std::runtime_error("Missing DLL"); },
        [&](bool ready) { require(!ready, "Missing DLL was reported as active"); waited = true; return 11; },
        [](const char*) { throw std::runtime_error("Diagnostic output unavailable"); });
    require(waited && result == 11, "Failed diagnostics abandoned the running game");
}

void unexpected_mod_failure_is_optional() {
    bool reported = false;
    const int result = launch::runSession(
        [] {}, [] { throw 42; },
        [&](bool ready) { require(!ready, "Unexpected mod failure was reported as active"); return 19; },
        [&](const char* reason) { reported = std::string(reason) == "Unexpected mod initialization failure."; });
    require(reported && result == 19, "Unexpected mod failure skipped the game's lifetime handling");
}

void launch_and_wait_errors_remain_errors() {
    bool mod_called = false, wait_called = false, failed = false;
    try {
        launch::runSession(
            [] { throw std::runtime_error("Game executable could not start"); },
            [&] { mod_called = true; },
            [&](bool) { wait_called = true; return 0; }, [](const char*) {});
    } catch (const std::runtime_error&) { failed = true; }
    require(failed && !mod_called && !wait_called, "A genuine game launch failure was swallowed");
    failed = false;
    try {
        launch::runSession([] {}, [] {}, [](bool) -> int {
            throw std::runtime_error("Game lifetime handle failed");
        }, [](const char*) {});
    } catch (const std::runtime_error&) { failed = true; }
    require(failed, "A genuine lifetime failure was swallowed as a mod warning");
}
}

int main() {
    try {
        successful_session();
        incompatible_mod_keeps_game_running();
        diagnostic_failure_keeps_lifetime_wait();
        unexpected_mod_failure_is_optional();
        launch_and_wait_errors_remain_errors();
        std::printf("PASS: %u launcher session checks (launch ordering, optional mod failure, lifetime wait and game exit code)\n", checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
