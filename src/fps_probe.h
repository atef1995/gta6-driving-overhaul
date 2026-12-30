#pragma once

namespace drivingoverhaul {

// The first-person experiment as a state machine that runs without a game: ask
// the game for its first-person view, watch whether the mode actually changed,
// fall back to the other call when it did not, and say so once either way.
//
// Two calls are in the running and neither is documented for this build:
//   SET_GAMEPLAY_CAM_FIRST_PERSON(bool)          - turns the mode on or off
//   FORCE_FIRST_PERSON_VIEW(bool, float, float)  - the same, with two numbers
// Nobody knows what those two numbers do, so the first drive is about finding
// out whether either call moves the view at all.
enum FpsProbeState {
    kFpsOff = 0,
    // The plain switch was sent, and the mode has not answered yet.
    kFpsAskSet = 1,
    // The plain switch did nothing, so the forced call has been sent.
    kFpsAskForce = 2,
    // The game is in its first-person view.
    kFpsOn = 3,
};

// How long each call is given to take effect before the next one is tried.
inline constexpr unsigned long long kFpsSetSettleMs = 1000;
inline constexpr unsigned long long kFpsForceSettleMs = 2500;

// What one tick does: which calls to make, and which single log lines to write.
struct FpsProbeStep {
    FpsProbeState state = kFpsOff;
    bool callSetOn = false;
    bool callSetOff = false;
    bool callForceOn = false;
    bool callForceOff = false;
    // The game's answer arrived: the mode is first person.
    bool logEntered = false;
    // The answer did not arrive in time; the next call is being tried.
    bool logFallback = false;
    // No call moved the view, so the experiment is over.
    bool logGaveUp = false;
    // The player turned it off again.
    bool logLeft = false;
};

// `request` is a fresh key press this tick, `modeIsFirstPerson` the game's own
// answer, and `msInState` how long the current state has been held.
inline FpsProbeStep fpsProbeStep(FpsProbeState state, bool request,
                                 bool modeIsFirstPerson,
                                 unsigned long long msInState) {
    FpsProbeStep step;
    step.state = state;

    // Turning it off works from any state, including one that never answered:
    // a half-applied view must never be left behind for the player to fix.
    if (request && state != kFpsOff) {
        step.state = kFpsOff;
        step.callSetOff = true;
        step.callForceOff = true;
        step.logLeft = true;
        return step;
    }

    switch (state) {
        case kFpsOff:
            if (request) {
                step.state = kFpsAskSet;
                step.callSetOn = true;
            }
            break;

        case kFpsAskSet:
            if (modeIsFirstPerson) {
                step.state = kFpsOn;
                step.logEntered = true;
            } else if (msInState >= kFpsSetSettleMs) {
                step.state = kFpsAskForce;
                step.callForceOn = true;
                step.logFallback = true;
            }
            break;

        case kFpsAskForce:
            if (modeIsFirstPerson) {
                step.state = kFpsOn;
                step.logEntered = true;
            } else if (msInState >= kFpsForceSettleMs) {
                step.state = kFpsOff;
                step.callSetOff = true;
                step.callForceOff = true;
                step.logGaveUp = true;
            }
            break;

        case kFpsOn:
            if (!modeIsFirstPerson) {
                // The game dropped the view on its own (a cutscene, a camera
                // reset): stop believing it is ours.
                step.state = kFpsOff;
                step.logGaveUp = true;
            }
            break;
    }
    return step;
}

}  // namespace drivingoverhaul
