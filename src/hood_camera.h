#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#include "types.h"

namespace drivingoverhaul {

struct HoodCamSetup {
    Vector3 offset;
    float fov;
};

inline HoodCamSetup hoodCamSetup() {
    // Vehicle-local: x right, y forward, z up.
    return HoodCamSetup{Vector3{0.0f, 1.05f, 0.82f}, 60.0f};
}

// One bone the hood camera may mount on, in priority order.
struct HoodBoneCandidate {
    const char* name;
    // True for names that also exist at the back of a car: "boot" and "trunk"
    // are the front lid on a rear-engined model (the engine is where the
    // bonnet used to be) but the rear lid on every front-engined one, so the
    // bone is only usable when it sits in front of the car's centre.
    bool mustBeForward;
};

// A rear-engined car carries its luggage lid at the front, and some of those
// models expose no bonnet bone at all, so the boot/trunk names are the hood on
// those cars. windscreen is the unconditional last resort (it is inside the
// greenhouse, which is in front of the centre on every model).
inline constexpr HoodBoneCandidate kHoodBones[] = {
    {"bonnet", true},  {"hood", true},       {"front_lid", true},
    {"boot", true},    {"trunk", true},      {"trunklid", true},
    {"bootlid", true}, {"engine_lid", true}, {"windscreen", false},
};

inline constexpr int kHoodBoneCount =
    static_cast<int>(sizeof(kHoodBones) / sizeof(kHoodBones[0]));

struct HoodBoneSample {
    const char* name;
    bool mustBeForward;
    Vector3 position;
};

// A two-wheeler has no lid, no roof and none of the car skeleton's names, so the
// car table finds nothing and the camera lands on the fixed offset. These are the
// names a two-wheeler exposes at the front of its chassis, in priority order: the
// screen first (the point a rider looks over), the bars next, the top of the
// forks last. The shop names come from the GTA-era skeletons; dev mode logs which
// of them this build actually has, so one drive confirms or extends the list.
inline constexpr HoodBoneCandidate kBikeBones[] = {
    {"windscreen", true},
    {"windshield", true},
    {"screen", true},
    {"handlebars", true},
    {"handlebar", true},
    {"handlebar_dummy", true},
    {"forks_front", true},
    {"fork_front", true},
    {"front_fork", true},
};

inline constexpr int kBikeBoneCount =
    static_cast<int>(sizeof(kBikeBones) / sizeof(kBikeBones[0]));

// Bones only a two-wheeler carries. Their presence is the evidence that the car
// table cannot mount anything; "windscreen" is deliberately absent because a car
// carries that bone too, and classifying on it would send a car to the bike table.
inline constexpr const char* kBikeMarkers[] = {
    "handlebars", "handlebar", "handlebar_dummy",
    "forks_front", "fork_front", "front_fork",
};

inline constexpr int kBikeMarkerCount =
    static_cast<int>(sizeof(kBikeMarkers) / sizeof(kBikeMarkers[0]));

// The caller fills one sample buffer whichever table it uses.
inline constexpr int kBoneTableCapacity =
    kBikeBoneCount > kHoodBoneCount ? kBikeBoneCount : kHoodBoneCount;

// True when any marker bone is among the samples the caller collected.
inline bool bikeSkeletonPresent(const HoodBoneSample* samples, int count) {
    for (int i = 0; i < count; ++i) {
        for (int m = 0; m < kBikeMarkerCount; ++m) {
            if (std::strcmp(samples[i].name, kBikeMarkers[m]) == 0)
                return true;
        }
    }
    return false;
}

// The mount table for this vehicle. A two-wheeler mounts on the screen/bars/
// forks; everything else keeps the lid names.
struct HoodBoneTable {
    const HoodBoneCandidate* bones;
    int count;
};

inline HoodBoneTable hoodBoneTable(bool bike) {
    return bike ? HoodBoneTable{kBikeBones, kBikeBoneCount}
                : HoodBoneTable{kHoodBones, kHoodBoneCount};
}

// Metres the point lies ahead of the car's centre along its forward axis.
inline float longitudinalOffset(const Vector3& point, const Vector3& centre,
                                const Vector3& forward) {
    return (point.x - centre.x) * forward.x + (point.y - centre.y) * forward.y;
}

// A hood camera belongs in front of the car's own centre: a "boot" bone behind
// the centre is a front-engined car's rear lid, and mounting there points the
// view over the roof.
inline bool boneIsFrontLid(bool mustBeForward, float ahead) {
    return !mustBeForward || ahead > 0.0f;
}

// Index of the bone the camera mounts on, or -1 when no sample qualifies.
// Samples are passed in priority order.
inline int chooseHoodBone(const HoodBoneSample* samples, int count,
                          const Vector3& centre, const Vector3& forward) {
    for (int i = 0; i < count; ++i) {
        if (boneIsFrontLid(
                samples[i].mustBeForward,
                longitudinalOffset(samples[i].position, centre, forward)))
            return i;
    }
    return -1;
}

// The rear view mounts where the luggage lid is at the BACK of the car: the
// mirror of the hood rule over the same skeleton names, because a rear-engined
// car keeps its engine cover under "bonnet" while its "boot" is the front lid.
inline constexpr HoodBoneCandidate kRearBones[] = {
    {"boot", true},    {"trunk", true},      {"trunklid", true},
    {"bootlid", true}, {"engine_lid", true}, {"bonnet", true},
    {"hood", true},    {"front_lid", true},
};

inline constexpr int kRearBoneCount =
    static_cast<int>(sizeof(kRearBones) / sizeof(kRearBones[0]));

// Index of the bone behind the car's centre, or -1 when nothing qualifies.
// `mustBeForward == false` marks a name that exists only at the front
// (windscreen), so it can never be the rear mount.
inline int chooseRearBone(const HoodBoneSample* samples, int count,
                          const Vector3& centre, const Vector3& forward) {
    for (int i = 0; i < count; ++i) {
        if (!samples[i].mustBeForward)
            continue;
        if (longitudinalOffset(samples[i].position, centre, forward) < 0.0f)
            return i;
    }
    return -1;
}

// Where the script camera points. The rear view moves the camera to the car's
// rear lid and turns it round; the turn itself is still a rotation.
struct HoodCamRotation {
    float pitch;  // GTA rotation x
    float roll;   // GTA rotation y
    float yaw;    // GTA rotation z
};

// A full turn, and half of one, in the unit GTA uses for rotations: RADIANS.
// GET_ENTITY_ROTATION returns radians and SET_CAM_ROT takes them, with rotation
// order 2 = YXZ, so nothing in this file is ever in degrees.
inline constexpr float kHoodFullTurn = 6.283185307179586f;
inline constexpr float kHoodHalfTurn = 3.141592653589793f;

// Free look: the right stick's X axis pans the rear view either side of straight
// back. thumbRX arrives as an XInput SHORT, so full deflection is 32767; the
// deadzone stops a drifting stick steering the view, and the range past it is
// linear so the pan does not jump the moment the stick leaves centre.
inline constexpr float kHoodStickDeadzone = 0.15f;
inline constexpr float kHoodStickYawLimit = 1.0471976f;  // 60 degrees

inline float hoodCamStickYaw(short stickX) {
    const float raw = static_cast<float>(stickX) / 32767.0f;
    const float magnitude = std::fabs(raw);
    if (magnitude <= kHoodStickDeadzone)
        return 0.0f;
    const float span =
        (magnitude - kHoodStickDeadzone) / (1.0f - kHoodStickDeadzone);
    const float scale = span > 1.0f ? 1.0f : span;
    // Positive is right: GTA's yaw grows clockwise, which is the way the stick
    // leans. If the drive shows it mirrored, negate here and nothing else.
    return (raw < 0.0f ? -1.0f : 1.0f) * scale * kHoodStickYawLimit;
}

// How fast the free look follows the stick, and how fast it drifts back when the
// stick is released. Following the thumb has to feel immediate; centring has to
// not, or the view snaps back the moment the stick passes through the middle.
inline constexpr float kHoodPanAttackSeconds = 0.05f;
inline constexpr float kHoodPanReleaseSeconds = 0.35f;
// How long the "the player got out" verdict has to hold before the hood camera is
// torn down. The ped-state natives hand back a stray false/true frame under load,
// and a camera that dies on one stray frame reads in game as the view breaking and
// coming back. Long enough to outlast a stutter, short enough that walking away
// hands the normal camera back at once.
inline constexpr std::uint64_t kHoodCamLeaveGraceMs = 400;

// One frame of the pan easing: exponential approach, quick when the stick asks
// for more turn than the view has, slow when it is letting go. Snaps to the target
// once the remainder is a rounding error so it settles instead of creeping.
inline float hoodCamPanStep(float current, float target, float dtSeconds) {
    if (dtSeconds > 0.10f)
        dtSeconds = 0.10f;  // a stalled fiber must not teleport the view
    if (!(dtSeconds > 0.0f))
        return current;

    const float outward = std::fabs(target) > std::fabs(current);
    const float tau = outward ? kHoodPanAttackSeconds : kHoodPanReleaseSeconds;
    const float alpha = 1.0f - std::exp(-dtSeconds / tau);
    const float next = current + (target - current) * alpha;
    return std::fabs(target - next) < 0.005f ? target : next;
}

// Half a turn added to the car's yaw while the look-back is held, plus the free
// look the stick asks for. The turn is exactly 180 degrees about the world up
// axis, so the car's pitch and roll carry over unchanged and the horizon stays as
// level as it is looking forward. The result is wrapped into one turn so a logged
// or compared angle is one number.
//
// The stick offset flips between the two views: it is measured from whichever way
// the camera faces, and a left flick has to show the left of the screen in both.
// Driving it showed the front view mirrored against the rear one, so the front is
// negated here - not at the call site - and the sign tests below pin it down.
inline HoodCamRotation hoodCamRotation(const Vector3& vehicleRotation,
                                       bool lookBack, float yawOffset = 0.0f) {
    const float pan = lookBack ? yawOffset : -yawOffset;
    HoodCamRotation out{vehicleRotation.x, vehicleRotation.y,
                        vehicleRotation.z + (lookBack ? kHoodHalfTurn : 0.0f) +
                            pan};
    while (out.yaw >= kHoodFullTurn)
        out.yaw -= kHoodFullTurn;
    while (out.yaw < 0.0f)
        out.yaw += kHoodFullTurn;
    return out;
}

// GTA's JOAAT32. Kept pure so the camera hash is testable.
inline std::uint32_t joaat(const char* text) {
    std::uint32_t hash = 0;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text);
         *p != 0; ++p) {
        hash +=
            static_cast<std::uint32_t>(*p >= 'A' && *p <= 'Z' ? *p + 32 : *p);
        hash += hash << 10;
        hash ^= hash >> 6;
    }
    hash += hash << 3;
    hash ^= hash >> 11;
    hash += hash << 15;
    return hash;
}

}  // namespace drivingoverhaul
