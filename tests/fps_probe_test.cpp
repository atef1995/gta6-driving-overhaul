#include "fps_probe.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

int main() {
    using namespace drivingoverhaul;

    // Nothing happens until the key is pressed.
    {
        const FpsProbeStep step = fpsProbeStep(kFpsOff, false, false, 0);
        CHECK(step.state == kFpsOff);
        CHECK(!step.callSetOn && !step.callSetOff && !step.callForceOn &&
              !step.callForceOff);
        CHECK(!step.logEntered && !step.logFallback && !step.logGaveUp &&
              !step.logLeft);
    }

    // The first press sends the plain switch, and nothing else.
    {
        const FpsProbeStep step = fpsProbeStep(kFpsOff, true, false, 0);
        CHECK(step.state == kFpsAskSet);
        CHECK(step.callSetOn);
        CHECK(!step.callForceOn);
        CHECK(!step.logEntered && !step.logFallback && !step.logGaveUp);
    }

    // While it settles, ticks do nothing at all.
    {
        const FpsProbeStep step =
            fpsProbeStep(kFpsAskSet, false, false, kFpsSetSettleMs - 1);
        CHECK(step.state == kFpsAskSet);
        CHECK(!step.callSetOn && !step.callForceOn && !step.logFallback);
    }

    // The mode answering first ends it: that is the call that works.
    {
        const FpsProbeStep step = fpsProbeStep(kFpsAskSet, false, true, 0);
        CHECK(step.state == kFpsOn);
        CHECK(step.logEntered);
        CHECK(!step.callForceOn && !step.logFallback);
    }

    // No answer in time: the forced call is tried once, and that is logged.
    {
        const FpsProbeStep step =
            fpsProbeStep(kFpsAskSet, false, false, kFpsSetSettleMs);
        CHECK(step.state == kFpsAskForce);
        CHECK(step.callForceOn);
        CHECK(step.logFallback);
    }

    // The forced call is given longer, then the experiment gives up and both
    // calls are turned off so no half-applied view is left behind.
    {
        const FpsProbeStep waiting =
            fpsProbeStep(kFpsAskForce, false, false, kFpsForceSettleMs - 1);
        CHECK(waiting.state == kFpsAskForce);
        CHECK(!waiting.logGaveUp);

        const FpsProbeStep step =
            fpsProbeStep(kFpsAskForce, false, false, kFpsForceSettleMs);
        CHECK(step.state == kFpsOff);
        CHECK(step.callSetOff);
        CHECK(step.callForceOff);
        CHECK(step.logGaveUp);
    }

    // The forced call answering ends it the same way.
    {
        const FpsProbeStep step = fpsProbeStep(kFpsAskForce, false, true, 0);
        CHECK(step.state == kFpsOn);
        CHECK(step.logEntered);
    }

    // Once on, it stays on while the game answers first person, and drops the
    // whole thing when the game takes the view away.
    {
        const FpsProbeStep step = fpsProbeStep(kFpsOn, false, true, 5000);
        CHECK(step.state == kFpsOn);
        CHECK(!step.callSetOff && !step.callForceOff && !step.logGaveUp);

        const FpsProbeStep dropped = fpsProbeStep(kFpsOn, false, false, 0);
        CHECK(dropped.state == kFpsOff);
        CHECK(dropped.logGaveUp);
        CHECK(!dropped.callForceOn);
    }

    // The key turns it off from any live state, and both calls are undone.
    {
        const FpsProbeState live[3] = {kFpsAskSet, kFpsAskForce, kFpsOn};
        for (const FpsProbeState each : live) {
            const FpsProbeStep step = fpsProbeStep(each, true, false, 0);
            CHECK(step.state == kFpsOff);
            CHECK(step.logLeft);
            CHECK(!step.callSetOn && !step.callForceOn);
        }
    }

    return failures == 0 ? 0 : 1;
}
