#include "natives.h"  // includes main.h, types.h and nativecaller.h
#include "MinHook.h"
#include "policy.h"

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>

namespace {

constexpr uintptr_t kGearboxUpdateRva = 0x5199c60;
constexpr uint32_t kGameTimestamp = 1794606036u;

constexpr int kEngagedOffset = 0xc4;
constexpr int kWantedOffset = 0xcc;
constexpr int kHighestOffset = 0xd8;
constexpr int kFirstOffset = 0xe8;

constexpr uint32_t kNeeded = 20;
constexpr int kMaxCandidates = 256;

using GearboxUpdate = void (*)(void*, float, float, float, float,
                               uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t, uint64_t, uint64_t, uint64_t,
                               uint64_t);

GearboxUpdate g_original = nullptr;
void* g_target = nullptr;
bool g_hookEnabled = false;
bool g_installFailed = false;

std::atomic<int> g_mode{0};  // 0 Normal, 1 Sport
std::atomic<float> g_rightTrigger{0.0f};
std::atomic<bool> g_inVehicle{false};
std::atomic<bool> g_notify{false};

struct Candidate {
    void* gearbox;
    uint32_t score;
    uint64_t seen;
};

Candidate g_candidates[kMaxCandidates];
int g_candidateCount = 0;
void* g_playerGearbox = nullptr;
uint64_t g_lastHoldLog = 0;

template <typename T>
T loadValue(const void* base, int offset) {
    T value;
    std::memcpy(&value,
                static_cast<const unsigned char*>(base) + offset,
                sizeof(T));
    return value;
}

template <typename T>
void storeValue(void* base, int offset, T value) {
    std::memcpy(static_cast<unsigned char*>(base) + offset,
                &value,
                sizeof(T));
}

// The player's gearbox is the one whose update throttle follows the pad's RT.
// This is the same signal Manual-6 uses; it is distinctive at part throttle.
bool seeGearbox(void* gearbox, float throttle, float rt, bool cut) {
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

void hookGearbox(void* gearbox, float throttle, float idle,
                 float redline, float engineSpeed,
                 uint64_t arg6, uint64_t arg7, uint64_t arg8,
                 uint64_t arg9, uint64_t arg10, uint64_t arg11,
                 uint64_t arg12, uint64_t arg13, uint64_t arg14) {
    int savedHighest = 0;
    bool patched = false;

    if (gearbox != nullptr) {
        const int engaged = loadValue<int>(gearbox, kEngagedOffset);
        const int wanted = loadValue<int>(gearbox, kWantedOffset);
        const int highest = loadValue<int>(gearbox, kHighestOffset);
        const int first = loadValue<int>(gearbox, kFirstOffset);

        const bool cut = engaged != wanted ||
                         (redline > 0.0f && engineSpeed >= 0.95f * redline);

        const bool player = seeGearbox(
            gearbox, throttle, g_rightTrigger.load(std::memory_order_relaxed), cut);

        if (player &&
            g_mode.load(std::memory_order_relaxed) == 1 &&
            g_inVehicle.load(std::memory_order_relaxed)) {

            sportshifts::ShiftInput in;
            in.engagedGear = engaged;
            in.firstGear = first;
            in.rpmShare = redline > 0.0f ? engineSpeed / redline : NAN;
            in.throttle = throttle;
            in.shiftUnderway = cut;

            // Do not touch first gear or a car that is still at idle: that is
            // where the game engages the clutch from a standstill.
            const bool movingForward = engaged > first && engineSpeed > idle * 1.2f;
            if (movingForward &&
                sportshifts::shouldHoldGear(in) &&
                highest >= engaged) {
                savedHighest = highest;
                storeValue<int>(gearbox, kHighestOffset, engaged);
                patched = true;

                const uint64_t now = GetTickCount64();
                if (now - g_lastHoldLog >= 1000) {
                    g_lastHoldLog = now;
                    char message[160];
                    std::snprintf(message, sizeof(message),
                                  "SportShifts: hold gear=%d rpm=%.2f throttle=%.2f",
                                  engaged, in.rpmShare, throttle);
                    logLine(message);
                }
            }
        }
    }

    if (g_original != nullptr) {
        g_original(gearbox, throttle, idle, redline, engineSpeed,
                   arg6, arg7, arg8, arg9, arg10, arg11, arg12, arg13, arg14);
    }

    // Put the game's own limit back before the drivetrain update reads it.
    if (patched)
        storeValue<int>(gearbox, kHighestOffset, savedHighest);
}

bool installHook() {
    if (getGameVersion() != kGameTimestamp) {
        logLine("SportShifts: unsupported game build; hook not installed");
        return false;
    }

    void* base = getGameBase();
    if (base == nullptr)
        return false;

    auto* target = static_cast<unsigned char*>(base) + kGearboxUpdateRva;
    static const unsigned char prologue[8] = {
        0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54
    };

    if (std::memcmp(target, prologue, sizeof(prologue)) != 0) {
        logLine("SportShifts: gearbox prologue mismatch; hook not installed");
        return false;
    }

    if (MH_Initialize() != MH_OK) {
        logLine("SportShifts: MH_Initialize failed");
        return false;
    }

    if (MH_CreateHook(target,
                      reinterpret_cast<LPVOID>(&hookGearbox),
                      reinterpret_cast<LPVOID*>(&g_original)) != MH_OK) {
        MH_Uninitialize();
        logLine("SportShifts: MH_CreateHook failed");
        return false;
    }

    if (g_original == nullptr) {
        MH_RemoveHook(target);
        MH_Uninitialize();
        logLine("SportShifts: MH_CreateHook gave no trampoline");
        return false;
    }

    if (MH_EnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        MH_Uninitialize();
        logLine("SportShifts: MH_EnableHook failed");
        return false;
    }

    char message[160];
    std::snprintf(message, sizeof(message),
                  "SportShifts: gearbox hook installed (original %p)", g_original);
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
    logLine("SportShifts: gearbox hook removed");
}

void onUnload() {
    removeHook();
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (isUpNow || wasDownBefore)
        return;
    if (key != VK_F12)
        return;

    const int next = g_mode.load(std::memory_order_relaxed) == 0 ? 1 : 0;
    g_mode.store(next, std::memory_order_relaxed);
    g_notify.store(true, std::memory_order_relaxed);
}

void scriptMain() {
    for (;;) {
        const int mode = g_mode.load(std::memory_order_relaxed);

        if (mode == 1 && !g_hookEnabled && !g_installFailed) {
            if (getGameBase() == nullptr) {
                WAIT(100);
                continue;
            }
            if (!installHook()) {
                g_installFailed = true;
                g_mode.store(0, std::memory_order_relaxed);
                showNotification("SportShifts: hook failed; see ViceHook.log");
            }
        } else if (mode == 0 && g_hookEnabled) {
            removeHook();
        }

        VhPad pad{};
        if (getPadState(&pad))
            g_rightTrigger.store(static_cast<float>(pad.rightTrigger) / 255.0f);
        else
            g_rightTrigger.store(0.0f);

        const Ped player = PLAYER::PLAYER_PED_ID();
        const bool seated = PED::IS_PED_SITTING_IN_ANY_VEHICLE(player) &&
                            !PED::IS_PED_ON_FOOT(player);
        g_inVehicle.store(seated, std::memory_order_relaxed);

        if (g_notify.exchange(false, std::memory_order_relaxed)) {
            showNotification(g_mode.load(std::memory_order_relaxed) == 1
                                 ? "SportShifts: Sport"
                                 : "SportShifts: Normal");
        }

        WAIT(0);
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        unloadHandlerRegister(module, onUnload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
        removeHook();
    }
    return TRUE;
}
