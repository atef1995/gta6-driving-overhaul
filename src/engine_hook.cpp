#include "engine_hook.h"

#include "MinHook.h"
#include "assists.h"
#include "launch_control.h"
#include "natives.h"  // getGameVersion/getGameBase/logLine
#include "plugin_state.h"
#include "policy.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

// The gearbox update detour. The RVA and the struct offsets below are locked to
// one game build: installHook() compares the build timestamp and the target's
// prologue bytes and refuses rather than patching a guessed address.
//
// This runs on the physics thread, so it only reads and writes plain fields and
// atomics - never a native, which needs a game script fiber.
// Hook state, written by the functions below and polled by the plugin shell.
using GearboxUpdate = void (*)(void*, float, float, float, float, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t);

GearboxUpdate g_original = nullptr;
void* g_target = nullptr;
bool g_hookEnabled = false;
bool g_installFailed = false;

namespace drivingoverhaul {

constexpr uintptr_t kGearboxUpdateRva = 0x5199c60;
constexpr uint32_t kGameTimestamp = 1794606036u;

constexpr int kEngagedOffset = 0xc4;
constexpr int kWantedOffset = 0xcc;
constexpr int kHighestOffset = 0xd8;
constexpr int kFirstOffset = 0xe8;

constexpr uint32_t kNeeded = 20;
constexpr int kMaxCandidates = 256;

constexpr int kGearsOffset = 0xd4;
constexpr int kLowestOffset = 0xdc;
constexpr int kReverseOffset = 0xe4;
constexpr int kRatiosOffset = 0x28;

using GearboxUpdate = void (*)(void*, float, float, float, float, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t);


struct Candidate {
    void* gearbox;
    uint32_t score;
    uint64_t seen;
};

Candidate g_candidates[kMaxCandidates];
int g_candidateCount = 0;
void* g_playerGearbox = nullptr;
void* g_manualGearbox = nullptr;
uint64_t g_lastHoldLog = 0;

template <typename T> T loadValue(const void* base, int offset) {
    T value;
    std::memcpy(&value, static_cast<const unsigned char*>(base) + offset,
                sizeof(T));
    return value;
}

template <typename T> void storeValue(void* base, int offset, T value) {
    std::memcpy(static_cast<unsigned char*>(base) + offset, &value, sizeof(T));
}

bool seeGearbox(void* gearbox, float throttle, float rt, bool cut) {
    // Launch control clamps the throttle input while it holds the revs, which
    // breaks the "gearbox throttle follows RT" test. Freezing identification
    // keeps the engine-speed feed alive for as long as the launch is active.
    const int launch = g_launchState.load(std::memory_order_relaxed);
    if (launch == static_cast<int>(drivingoverhaul::LaunchState::Armed) ||
        launch == static_cast<int>(drivingoverhaul::LaunchState::Holding) ||
        launch == static_cast<int>(drivingoverhaul::LaunchState::Launched))
        return g_playerGearbox == gearbox;

    const uint64_t now = GetTickCount64();

    int kept = 0;
    for (int i = 0; i < g_candidateCount; ++i) {
        if (now - g_candidates[i].seen < 2000)
            g_candidates[kept++] = g_candidates[i];
    }
    g_candidateCount = kept;

    if (g_playerGearbox != nullptr) {
        bool present = false;
        for (int i = 0; i < g_candidateCount; ++i) {
            if (g_candidates[i].gearbox == g_playerGearbox)
                present = true;
        }
        if (!present)
            g_playerGearbox = nullptr;
    }

    int at = -1;
    for (int i = 0; i < g_candidateCount; ++i) {
        if (g_candidates[i].gearbox == gearbox) {
            at = i;
            break;
        }
    }
    if (at < 0) {
        if (g_candidateCount >= kMaxCandidates)
            return false;
        at = g_candidateCount++;
        g_candidates[at] = {gearbox, 0, now};
    }

    int gain;
    if (rt > 0.05f && rt < 0.95f) {
        gain = std::fabs(throttle - rt) < 0.1f ? 3 : -1;
    } else if (rt <= 0.05f) {
        gain = throttle < 0.05f ? 1 : (throttle > 0.3f ? -1 : 0);
    } else {
        gain = throttle > 0.9f ? 1 : -1;
    }

    // A shut throttle under a pressed trigger is the game shifting or limiting.
    if (gain < 0 && cut && throttle < 0.05f)
        gain = 0;

    Candidate& candidate = g_candidates[at];
    candidate.seen = now;

    const uint32_t cost = (g_playerGearbox == gearbox) ? 4 : kNeeded;
    if (gain > 0) {
        candidate.score += static_cast<uint32_t>(gain);
        if (candidate.score > kNeeded * 4)
            candidate.score = kNeeded * 4;
    } else if (gain < 0) {
        candidate.score = candidate.score > cost ? candidate.score - cost : 0;
    }

    if (g_playerGearbox == gearbox && candidate.score < kNeeded / 2)
        g_playerGearbox = nullptr;

    if (g_playerGearbox == nullptr && candidate.score >= kNeeded) {
        uint32_t best = 0;
        for (int i = 0; i < g_candidateCount; ++i) {
            if (g_candidates[i].score > best)
                best = g_candidates[i].score;
        }
        if (candidate.score >= best)
            g_playerGearbox = gearbox;
    }

    return g_playerGearbox == gearbox;
}

bool validPointer(const void* pointer) {
    const uintptr_t value = reinterpret_cast<uintptr_t>(pointer);
    return value >= 0x10000 && (value >> 47) == 0;
}

bool readRatio(void* gearbox, int index, float& ratio) {
    // The ratio table pointer is a pointer-sized field in the game's struct, so
    // it comes out as an integer and has to be turned back into a pointer; there
    // is no way to express that read without the cast.
    const uintptr_t tableAddress = loadValue<uintptr_t>(gearbox, kRatiosOffset);
    // NOLINTNEXTLINE(performance-no-int-to-ptr)
    const void* table = reinterpret_cast<const void*>(tableAddress);
    if (!validPointer(table) || index < 0)
        return false;

    const float* values = static_cast<const float*>(table);
    std::memcpy(&ratio, values + index, sizeof(ratio));
    return std::isfinite(ratio) && ratio > 0.0f;
}

bool safeDownshift(void* gearbox, int engaged, int target, float engineSpeed,
                   float redline) {
    float currentRatio = 0.0f;
    float targetRatio = 0.0f;
    if (!readRatio(gearbox, engaged, currentRatio) ||
        !readRatio(gearbox, target, targetRatio))
        return true;  // Unknown ratios: let the game's rev limiter decide.

    if (redline <= 0.0f || currentRatio <= 0.0f)
        return true;

    const float after = engineSpeed * targetRatio / currentRatio;
    return after <= 1.15f * redline;
}

void hookGearbox(void* gearbox, float throttle, float idle, float redline,
                 float engineSpeed, uint64_t arg6, uint64_t arg7, uint64_t arg8,
                 uint64_t arg9, uint64_t arg10, uint64_t arg11, uint64_t arg12,
                 uint64_t arg13, uint64_t arg14) {
    int savedHighest = 0;
    int savedLowest = 0;
    bool patchedHighest = false;
    bool patchedLimits = false;

    if (gearbox != nullptr) {
        const int engaged = loadValue<int>(gearbox, kEngagedOffset);
        const int wanted = loadValue<int>(gearbox, kWantedOffset);
        const int highest = loadValue<int>(gearbox, kHighestOffset);
        const int lowest = loadValue<int>(gearbox, kLowestOffset);
        const int first = loadValue<int>(gearbox, kFirstOffset);

        const bool cut = engaged != wanted ||
                         (redline > 0.0f && engineSpeed >= 0.95f * redline);

        const bool player =
            seeGearbox(gearbox, throttle,
                       g_rightTrigger.load(std::memory_order_relaxed), cut);

        if (player && g_inVehicle.load(std::memory_order_relaxed)) {
            const int mode = g_mode.load(std::memory_order_relaxed);
            const float rpmShare = redline > 0.0f ? engineSpeed / redline : NAN;

            g_telemetryGear.store(engaged, std::memory_order_relaxed);
            g_telemetryFirst.store(first, std::memory_order_relaxed);
            g_telemetryRpm.store(rpmShare, std::memory_order_relaxed);
            g_telemetryThrottle.store(throttle, std::memory_order_relaxed);

            if (mode == kModeManual) {
                const int gears = loadValue<int>(gearbox, kGearsOffset);
                const int reverse = loadValue<int>(gearbox, kReverseOffset);
                int top = gears > 0 ? gears - 1 : first;
                if (top > highest)
                    top = highest;
                if (top < first)
                    top = first;

                int manual = g_manualGear.load(std::memory_order_relaxed);
                if (g_manualGearbox != gearbox) {
                    g_manualGearbox = gearbox;
                    manual = engaged >= first ? engaged : first;
                }
                if (manual < first)
                    manual = engaged >= first ? engaged : first;
                if (manual > top)
                    manual = top;
                if (manual < first)
                    manual = first;

                if (manual < engaged && !cut &&
                    !safeDownshift(gearbox, engaged, manual, engineSpeed,
                                   redline)) {
                    manual = engaged;
                    g_manualRefused.store(true, std::memory_order_relaxed);
                }

                g_manualGear.store(manual, std::memory_order_relaxed);

                savedHighest = highest;
                savedLowest = lowest;

                int newLowest = manual;
                if (manual == first && reverse >= 0 && reverse < first)
                    newLowest = lowest < reverse ? lowest : reverse;

                storeValue<int>(gearbox, kHighestOffset, manual);
                storeValue<int>(gearbox, kLowestOffset, newLowest);
                patchedLimits = true;
            } else if (mode == kModeSport) {
                drivingoverhaul::ShiftInput in;
                in.engagedGear = engaged;
                in.firstGear = first;
                in.rpmShare = rpmShare;
                in.throttle = throttle;
                in.shiftUnderway = cut;

                drivingoverhaul::ShiftConfig config;
                config.minRpm = g_minRpm.load(std::memory_order_relaxed);
                config.maxRpm = g_maxRpm.load(std::memory_order_relaxed);
                config.throttleFloor =
                    g_throttleFloor.load(std::memory_order_relaxed);
                config.holdFirstGear =
                    g_holdFirstGear.load(std::memory_order_relaxed);

                // A car that is still at idle is engaging its clutch from a
                // standstill; leave that alone regardless of the gear setting.
                const bool movingForward = engineSpeed > idle * 1.2f;
                if (movingForward &&
                    drivingoverhaul::shouldHoldGear(in, config) &&
                    highest >= engaged) {
                    savedHighest = highest;
                    storeValue<int>(gearbox, kHighestOffset, engaged);
                    patchedHighest = true;

                    const uint64_t now = GetTickCount64();
                    if (now - g_lastHoldLog >= 1000) {
                        g_lastHoldLog = now;
                        char message[160];
                        std::snprintf(message, sizeof(message),
                                      "Driving Overhaul: hold gear=%d rpm=%.2f "
                                      "throttle=%.2f",
                                      engaged, rpmShare, throttle);
                        logLine(message);
                    }
                }
            }
        }
    }

    if (g_original != nullptr) {
        g_original(gearbox, throttle, idle, redline, engineSpeed, arg6, arg7,
                   arg8, arg9, arg10, arg11, arg12, arg13, arg14);
    }

    // Put the game's own limits back before the drivetrain update reads them.
    if (patchedLimits) {
        storeValue<int>(gearbox, kHighestOffset, savedHighest);
        storeValue<int>(gearbox, kLowestOffset, savedLowest);
    } else if (patchedHighest) {
        storeValue<int>(gearbox, kHighestOffset, savedHighest);
    }
}

bool installHook() {
    if (getGameVersion() != kGameTimestamp) {
        logLine("Driving Overhaul: unsupported game build; hook not installed");
        return false;
    }

    void* base = getGameBase();
    if (base == nullptr)
        return false;

    auto* target = static_cast<unsigned char*>(base) + kGearboxUpdateRva;
    static const unsigned char prologue[8] = {0x41, 0x57, 0x41, 0x56,
                                              0x41, 0x55, 0x41, 0x54};

    if (std::memcmp(target, prologue, sizeof(prologue)) != 0) {
        logLine(
            "Driving Overhaul: gearbox prologue mismatch; hook not installed");
        return false;
    }

    if (MH_Initialize() != MH_OK) {
        logLine("Driving Overhaul: MH_Initialize failed");
        return false;
    }

    if (MH_CreateHook(target, reinterpret_cast<LPVOID>(&hookGearbox),
                      reinterpret_cast<LPVOID*>(&g_original)) != MH_OK) {
        MH_Uninitialize();
        logLine("Driving Overhaul: MH_CreateHook failed");
        return false;
    }

    if (g_original == nullptr) {
        MH_RemoveHook(target);
        MH_Uninitialize();
        logLine("Driving Overhaul: MH_CreateHook gave no trampoline");
        return false;
    }

    if (MH_EnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        MH_Uninitialize();
        logLine("Driving Overhaul: MH_EnableHook failed");
        return false;
    }

    char message[160];
    std::snprintf(message, sizeof(message),
                  "Driving Overhaul: gearbox hook installed (original %p)",
                  g_original);
    logLine(message);

    g_target = target;
    g_hookEnabled = true;
    return true;
}

void removeHook() {
    if (!g_hookEnabled)
        return;

    g_hookEnabled = false;
    MH_DisableHook(g_target);
    MH_RemoveHook(g_target);
    MH_Uninitialize();
    logLine("Driving Overhaul: gearbox hook removed");
}


}  // namespace drivingoverhaul
