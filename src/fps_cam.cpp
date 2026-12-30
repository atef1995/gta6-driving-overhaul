#include "fps_cam.h"

#include "fps_probe.h"
#include "natives.h"  // CAM:: and logLine
#include "plugin_state.h"

#include <cstdio>

// Two calls could switch this game into its first-person vehicle view and
// neither is documented for build 1.0.2.1. The plain switch is tried first
// because it takes no arguments and cannot be misused; the forced call with the
// two numbers is the fallback, and a drive showed those two numbers steer the
// free look rather than the position, so they stay at zero.
//
// The one thing that must not happen is this experiment holding keys that the
// camera needs: it owns F8 and nothing else.

std::atomic<bool> g_fpsCamRequest{false};

namespace {

constexpr unsigned long long kSetHash = 0xF800DCFF50A3EC2Bull;
constexpr unsigned long long kForceHash = 0x85DD325BCE8D9E28ull;
constexpr unsigned long long kModeHash = 0x6BA55EF6A2A154F5ull;
constexpr unsigned long long kInteriorHash = 0x7A1B32DF74B52D9Aull;

drivingoverhaul::FpsProbeState state = drivingoverhaul::kFpsOff;
unsigned long long stateSince = 0;
bool availabilityLogged = false;
bool setAvailable = false;
bool forceAvailable = false;
bool modeAvailable = false;
bool interiorAvailable = false;

bool modeIsFirstPerson() {
    return modeAvailable && CAM::VI_IS_FIRST_PERSON_VIEW_MODE() != 0;
}

void applySet(bool on) {
    if (setAvailable)
        _UNNAMED::VI_SET_GAMEPLAY_CAM_FIRST_PERSON(on ? TRUE : FALSE);
}

void applyForce(bool on) {
    if (forceAvailable)
        _UNNAMED::VI_FORCE_FIRST_PERSON_VIEW(on ? TRUE : FALSE, 0.0f, 0.0f);
}

bool interiorRendering() {
    return interiorAvailable &&
           CAM::IS_CINEMATIC_FIRST_PERSON_VEHICLE_INTERIOR_CAM_RENDERING() != 0;
}

// One line with the game's answer and the numbers a drive needs to judge it.
void logState(const char* what) {
    const Vector3 cam = CAM::GET_GAMEPLAY_CAM_COORD();
    const Vector3 rot = CAM::GET_GAMEPLAY_CAM_ROT(2);
    char message[256];
    std::snprintf(
        message, sizeof(message),
        "Driving Overhaul: fps %s: first-person=%d interior=%d cam-rendering=%d "
        "cam=(%.2f, %.2f, %.2f) rot=(%.0f, %.0f, %.0f)",
        what, modeIsFirstPerson() ? 1 : 0, interiorRendering() ? 1 : 0,
        CAM::IS_GAMEPLAY_CAM_RENDERING() != 0 ? 1 : 0, cam.x, cam.y, cam.z,
        rot.x, rot.y, rot.z);
    logLine(message);
}

}  // namespace

namespace drivingoverhaul {

void updateFpsCam(bool seated) {
    if (!availabilityLogged) {
        availabilityLogged = true;
        setAvailable = nativeExists(kSetHash) != 0;
        forceAvailable = nativeExists(kForceHash) != 0;
        modeAvailable = nativeExists(kModeHash) != 0;
        interiorAvailable = nativeExists(kInteriorHash) != 0;
        char message[192];
        std::snprintf(message, sizeof(message),
                      "Driving Overhaul: fps experiment ready (F8): set=%d "
                      "force=%d mode=%d interior=%d. The two numbers only steer "
                      "the free look, so they are passed as zero.",
                      setAvailable ? 1 : 0, forceAvailable ? 1 : 0,
                      modeAvailable ? 1 : 0, interiorAvailable ? 1 : 0);
        logLine(message);
    }

    const bool request =
        g_fpsCamRequest.exchange(false, std::memory_order_relaxed);
    const unsigned long long now = GetTickCount64();

    if (request && !seated) {
        logLine("Driving Overhaul: fps: sit in a vehicle first");
        return;
    }
    if (request && g_hoodCamActive) {
        logLine("Driving Overhaul: fps: turn the hood camera off first");
        return;
    }
    if (state == kFpsOff && !request)
        return;

    const unsigned long long elapsed = now - stateSince;
    const FpsProbeStep step =
        fpsProbeStep(state, request, modeIsFirstPerson(), elapsed);

    if (step.callSetOn) {
        logState("before the plain switch");
        applySet(true);
        logState("asked for the plain switch");
    }
    if (step.callForceOn) {
        logState("before the forced call");
        applyForce(true);
        logState("asked for the forced call");
    }
    if (step.callSetOff)
        applySet(false);
    if (step.callForceOff)
        applyForce(false);
    if (step.logEntered)
        logState("on");
    if (step.logFallback)
        logState("plain switch did nothing after a second");
    if (step.logGaveUp)
        logState("gave up: no call moved the view");
    if (step.logLeft)
        logState("off");

    if (step.state != state) {
        state = step.state;
        stateSince = now;
    }
}

}  // namespace drivingoverhaul
