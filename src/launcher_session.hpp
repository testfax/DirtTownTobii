#pragma once

#include <exception>

namespace launch {

// Starting the game and keeping its Steam session alive are independent of
// optional mod initialization. A compatibility refusal must never skip the
// lifetime wait or replace the game's exit code with a mod error.
template<class StartGame, class LoadMod, class FinishGame, class ReportFailure>
int runSession(StartGame startGame, LoadMod loadMod, FinishGame finishGame,
               ReportFailure reportFailure) {
    startGame();
    bool modInitialized = false;
    try {
        loadMod();
        modInitialized = true;
    } catch (const std::exception& error) {
        // Logging is optional too; even a failed diagnostic must not abandon
        // the running game or Steam's lifetime tracking.
        try { reportFailure(error.what()); } catch (...) {}
    } catch (...) {
        try { reportFailure("Unexpected mod initialization failure."); } catch (...) {}
    }
    return finishGame(modInitialized);
}

} // namespace launch
