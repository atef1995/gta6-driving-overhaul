#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace drivingoverhaul {

// Which camera a saved placement belongs to. The value is part of the ini key
// (cam_hood_..., cam_seat_...), so the names never change even if more are added
// on the end.
// kCameraInterior is the GoPro view the driver tunes by hand: anywhere inside the
// car, in its own saved placement. It switches the game's first-person mode on
// like the seat view does - that is what makes the dashboard draw its dials -
// and hides the driver's head, but it does not move the eye to the seat.
enum CameraKind {
    kCameraHood = 0,
    kCameraSeat = 1,
    kCameraInterior = 2,
    // Behind and above the car: a chase view that turns with the heading and
    // ignores the body's roll, so a bump does not throw the picture with it.
    kCameraFollow = 3
};
inline constexpr int kCameraKindCount = 4;

// A placement in the vehicle's own frame: forward along the nose, side to its
// right, up in the world. Metres.
struct CameraOffsets {
    float forward = 0.0f;
    float side = 0.0f;
    float up = 0.0f;
};

// What the hood camera uses for a model nobody has tuned (the two global
// hood_offset_* settings mirror this), and where the seat view starts before the
// driver nudges it: a hand's width right of centre, a quarter metre forward of
// the middle, a metre up.
inline constexpr CameraOffsets kHoodDefaults{0.05f, 0.00f, 0.15f};
inline constexpr CameraOffsets kSeatDefaults{0.25f, -0.35f, 0.95f};
// Middle of the cabin at head height - the same eye line as the seat view, a
// shoulder's width across and a little further back. Lower placements put most of
// the frame on the dashboard.
inline constexpr CameraOffsets kInteriorDefaults{0.0f, 0.0f, 0.95f};
// The chase view's distances, measured from the car's own tail (its boot or bumper
// bone), not from the middle: a long saloon and a short hatchback both get a
// camera the same way behind their rear end instead of one of them sitting inside
// the boot. Four steps, because one distance never suits both a tight lane and an
// open motorway, and nudging by hand from a bad starting point was the complaint.
enum FollowDistance { kFollowClose = 0, kFollowNormal = 1, kFollowFar = 2, kFollowLong = 3 };
inline constexpr int kFollowDistanceCount = 4;

inline constexpr CameraOffsets kFollowDistances[kFollowDistanceCount] = {
    {-2.5f, 0.0f, 1.5f},   // Close: the boot fills the bottom of the frame
    {-4.5f, 0.0f, 2.2f},   // Normal: the car and the road ahead
    {-7.5f, 0.0f, 3.2f},   // Far: a wider look at the car's attitude
    {-11.0f, 0.0f, 4.5f},  // Long: watching from above and behind
};

// What Normal is: the placement used when nothing else is asked for.
inline constexpr CameraOffsets kFollowDefaults = kFollowDistances[kFollowNormal];

inline CameraOffsets followDistancePlacement(int mode) {
    if (mode < 0 || mode >= kFollowDistanceCount)
        mode = kFollowNormal;
    return kFollowDistances[mode];
}

// A placement beyond this is not inside any car, so the value is a typo rather
// than an intent; the seat anchor in particular must never leave the bodywork.
inline constexpr float kCameraForwardLimit = 3.0f;
inline constexpr float kCameraSideLimit = 3.0f;
inline constexpr float kCameraUpLow = -1.0f;
inline constexpr float kCameraUpHigh = 3.0f;

// The seat view cannot go behind the seat's back: the player's chest is there and
// the lens would sit inside it, which no bone scaling fixes without also shrinking
// the arms. So a seat placement has a forward floor, and moving back stops at it.
inline constexpr float kSeatForwardMin = 0.0f;

// Where a view starts on a car nobody has tuned. The bonnet view uses the two
// global hood_offset_* settings the player can edit; the others have their own
// built-in starting point, and every caller must use this rather than the globals,
// or the first nudge on a chase view reads 0.05 m and lands the camera on the car.
inline CameraOffsets defaultPlacement(CameraKind kind, CameraOffsets hoodGlobals,
                                      int followMode = kFollowNormal) {
    switch (kind) {
    case kCameraSeat:
        return kSeatDefaults;
    case kCameraInterior:
        return kInteriorDefaults;
    case kCameraFollow:
        return followDistancePlacement(followMode);
    case kCameraHood:
    default:
        return hoodGlobals;
    }
}

// The chase view lives outside the car, so the inside limits do not fit it: it
// may sit up to twelve metres back and six up, and never in front of the car it
// is following.
inline constexpr float kFollowBackLimit = -12.0f;
inline constexpr float kFollowUpHigh = 6.0f;

inline CameraOffsets clampCameraOffsets(CameraOffsets value) {
    if (!(value.forward > -kCameraForwardLimit))
        value.forward = -kCameraForwardLimit;
    if (value.forward > kCameraForwardLimit)
        value.forward = kCameraForwardLimit;
    if (!(value.side > -kCameraSideLimit))
        value.side = -kCameraSideLimit;
    if (value.side > kCameraSideLimit)
        value.side = kCameraSideLimit;
    if (!(value.up > kCameraUpLow))
        value.up = kCameraUpLow;
    if (value.up > kCameraUpHigh)
        value.up = kCameraUpHigh;
    return value;
}

// "0.05,-0.35,1.10" -> offsets, clamped. False when the text is not three
// numbers; the caller then keeps whatever it had.
inline bool parseCameraOffsets(const char* text, CameraOffsets& out) {
    if (text == nullptr)
        return false;
    float values[3] = {0.0f, 0.0f, 0.0f};
    const char* cursor = text;
    for (int i = 0; i < 3; ++i) {
        char* end = nullptr;
        const float parsed = std::strtof(cursor, &end);
        if (end == cursor)
            return false;
        values[i] = parsed;
        cursor = end;
        if (i < 2) {
            while (*cursor == ' ' || *cursor == '\t')
                ++cursor;
            if (*cursor != ',')
                return false;
            ++cursor;
        }
    }
    out = clampCameraOffsets(CameraOffsets{values[0], values[1], values[2]});
    return true;
}

// Writes "0.05,-0.35,1.10" and returns what the whole line needs, like snprintf.
inline int formatCameraOffsets(char* out, int capacity, CameraOffsets value) {
    return std::snprintf(out, capacity > 0 ? static_cast<std::size_t>(capacity)
                                           : 0,
                         "%.3f,%.3f,%.3f", value.forward, value.side, value.up);
}

// The name a kind is saved under. The parser below reads the same three, so the two
// cannot drift apart - they did once, and the interior view was written as "seat",
// which overwrote the seat placement every time the plugin unloaded.
inline const char* cameraKindName(CameraKind kind) {
    switch (kind) {
    case kCameraSeat:
        return "seat";
    case kCameraInterior:
        return "interior";
    case kCameraFollow:
        return "follow";
    case kCameraHood:
    default:
        return "hood";
    }
}

// "cam_hood_0x1A2B3C4D" -> kind and model. False for any other key, including a
// key whose model part is not a number, so a typo in the ini is ignored rather
// than stored under model 0.
inline bool parseCameraKey(const char* key, CameraKind& kind,
                           std::uint32_t& model) {
    if (key == nullptr || std::strncmp(key, "cam_", 4) != 0)
        return false;
    const char* rest = key + 4;
    if (std::strncmp(rest, "hood_", 5) == 0) {
        kind = kCameraHood;
        rest += 5;
    } else if (std::strncmp(rest, "seat_", 5) == 0) {
        kind = kCameraSeat;
        rest += 5;
    } else if (std::strncmp(rest, "interior_", 9) == 0) {
        kind = kCameraInterior;
        rest += 9;
    } else if (std::strncmp(rest, "follow_", 7) == 0) {
        kind = kCameraFollow;
        rest += 7;
    } else {
        return false;
    }

    const char* digits = rest;
    if (digits[0] == '0' && (digits[1] == 'x' || digits[1] == 'X'))
        digits += 2;
    if (*digits == '\0')
        return false;
    char* end = nullptr;
    const unsigned long parsed = std::strtoul(digits, &end, 16);
    if (end == digits || *end != '\0' || parsed == 0)
        return false;
    model = static_cast<std::uint32_t>(parsed);
    return true;
}

// A placement is in the car's own frame, so the eye has to ride the body: with
// the suspension the nose dips and the roof leans, and a camera bolted to the car
// goes with it while one placed from the flat heading stays behind and reads as
// floating. PITCH and ROLL are the vehicle's own, in degrees.
inline CameraOffsets followBody(CameraOffsets value, float pitchDegrees,
                                float rollDegrees) {
    constexpr float kDeg = 3.14159265358979f / 180.0f;
    const float pitch = pitchDegrees * kDeg;
    const float roll = rollDegrees * kDeg;

    // Pitch tips the placement about the car's right axis: forward and up trade.
    const float forward =
        value.forward * std::cos(pitch) - value.up * std::sin(pitch);
    const float upAfterPitch =
        value.forward * std::sin(pitch) + value.up * std::cos(pitch);

    // Roll tips it about the car's forward axis: side and up trade.
    const float side =
        value.side * std::cos(roll) - upAfterPitch * std::sin(roll);
    const float up =
        value.side * std::sin(roll) + upAfterPitch * std::cos(roll);

    return CameraOffsets{forward, side, up};
}

// The same clamp, with the one rule that belongs to a single view: the seat camera
// stops where the seat's back is.
inline CameraOffsets clampCameraOffsets(CameraKind kind, CameraOffsets value) {
    if (kind == kCameraFollow) {
        if (!(value.forward > kFollowBackLimit))
            value.forward = kFollowBackLimit;
        if (value.forward > 0.0f)
            value.forward = 0.0f;
        if (!(value.side > -kCameraSideLimit))
            value.side = -kCameraSideLimit;
        if (value.side > kCameraSideLimit)
            value.side = kCameraSideLimit;
        if (!(value.up > kCameraUpLow))
            value.up = kCameraUpLow;
        if (value.up > kFollowUpHigh)
            value.up = kFollowUpHigh;
        return value;
    }

    value = clampCameraOffsets(value);
    if (kind == kCameraSeat && value.forward < kSeatForwardMin)
        value.forward = kSeatForwardMin;
    return value;
}

// Where the seated driver's head actually is, in the vehicle's own frame. The
// seat and interior views are anchored on that point rather than on a fixed
// guess at the middle of a generic car: the head is exact for a right-hand-drive
// car, a truck, a bike or a body this mod has never seen, where one constant is
// right for none of them but the car it was tuned in.
struct CameraAnchor {
    float forward = 0.0f;
    float side = 0.0f;
    float up = 0.0f;
};

// The anchor turned into a placement. The nudges keep the relationship the
// built-in defaults were picked for - a little ahead of the head bone, the GoPro
// a hand lower on the cabin's centreline - instead of hanging the lens off the
// bone itself.
inline CameraOffsets anchorPlacement(CameraKind kind, CameraAnchor anchor) {
    CameraOffsets value{anchor.forward, anchor.side, anchor.up};
    if (kind == kCameraSeat) {
        value.forward += 0.06f;
    } else if (kind == kCameraInterior) {
        value.forward -= 0.10f;
        value.side = 0.0f;
        // Head level, a hair below the seat view's eye: the interior camera is
        // the same eye line, moved to the middle of the cabin.
        value.up -= 0.05f;
    }
    return clampCameraOffsets(kind, value);
}

// A bone the game has not placed yet reads as the origin, and a ped somewhere
// else on the map must never become a placement, so only a head at seat height
// and close to the car counts as the driver's.
inline bool anchorIsPlausible(CameraAnchor anchor) {
    return std::fabs(anchor.forward) <= 2.0f &&
           std::fabs(anchor.side) <= 2.0f && anchor.up > 0.20f &&
           anchor.up < 2.50f;
}

// Where the first-person look-back sits: behind the car's rear window, inside the
// cabin, rather than at the seat looking over a shoulder. Derived from the body's
// own length so a coupe, a van and a truck each land behind their own glass: a
// share of the length back, on the centreline, a little above the eye.
inline constexpr float kRearWindowShare = 0.30f;
inline constexpr float kRearWindowSideShare = 0.33f;
inline constexpr float kRearWindowRise = 0.04f;

// What the camera is bolted to. A car and a bike have bone tables; a plane, a
// helicopter and a boat have neither, so they get a mount derived from the
// driver's own seat instead of a name lookup that can only miss.
enum VehicleKind {
    kVehicleKindCar = 0,
    kVehicleKindBike = 1,
    kVehicleKindBoat = 2,
    kVehicleKindPlane = 3,
    kVehicleKindHeli = 4
};

// CLASS is the game's own vehicle class (8 motorcycles, 13 cycles); the model
// flags are the ones a class cannot tell apart, since a boat and a plane can both
// be in a catch-all class on this build.
inline VehicleKind vehicleKindFrom(bool isBoat, bool isPlane, bool isHeli,
                                   int gameClass) {
    if (isBoat)
        return kVehicleKindBoat;
    if (isPlane)
        return kVehicleKindPlane;
    if (isHeli)
        return kVehicleKindHeli;
    if (gameClass == 8 || gameClass == 13)
        return kVehicleKindBike;
    return kVehicleKindCar;
}

// A name for the log line, so a placement on a boat can be told from one on a
// plane without guessing from the offsets.
inline const char* vehicleKindName(VehicleKind kind) {
    switch (kind) {
    case kVehicleKindBike:
        return "bike";
    case kVehicleKindBoat:
        return "boat";
    case kVehicleKindPlane:
        return "plane";
    case kVehicleKindHeli:
        return "helicopter";
    case kVehicleKindCar:
    default:
        return "car";
    }
}

// How far ahead of the seat the outside view reaches, and how low it sits: enough
// of a plane's nose or a boat's bow to look like a mount, not enough to float off
// the model. A body's longest side is the hull for a boat and the wingspan for a
// plane, so the cap matters more there than the share.
inline constexpr float kNoseReachShare = 0.28f;
inline constexpr float kNoseReachMin = 1.0f;
inline constexpr float kNoseReachCapBoat = 6.0f;
inline constexpr float kNoseReachCapPlane = 2.5f;

inline float noseReachFor(VehicleKind kind, float bodyLength) {
    const float cap =
        kind == kVehicleKindBoat ? kNoseReachCapBoat : kNoseReachCapPlane;
    const float reach = bodyLength * kNoseReachShare;
    if (reach < kNoseReachMin)
        return kNoseReachMin;
    return reach > cap ? cap : reach;
}

// The outside view for something with no bonnet: ahead of the driver, on the
// centreline, lower than the eye - the nose of a plane, the bow of a boat.
// A bow sits further from the helm than any car's bonnet does from its driver,
// and the generic +-3 m clamp is there to refuse hand-typed nonsense in a
// saved placement. This mount is derived, so it gets its own, wider limits.
inline constexpr float kNoseMountForwardMax = 8.0f;
inline constexpr float kNoseMountUpLow = -1.0f;
inline constexpr float kNoseMountUpHigh = 4.0f;

inline CameraOffsets noseMountPlacement(CameraOffsets eye, VehicleKind kind,
                                        float bodyLength) {
    CameraOffsets value = eye;
    value.forward = eye.forward + noseReachFor(kind, bodyLength);
    value.side = 0.0f;
    value.up = eye.up * 0.65f;
    if (value.forward > kNoseMountForwardMax)
        value.forward = kNoseMountForwardMax;
    if (value.up < kNoseMountUpLow)
        value.up = kNoseMountUpLow;
    if (value.up > kNoseMountUpHigh)
        value.up = kNoseMountUpHigh;
    return value;
}

// Looking back means different things by kind: through a car's rear window, along
// a boat's aft deck, and from a plane or helicopter - where there is no glass
// behind the seat - the eye stays where it is and only the aim turns.
inline bool lookBackMovesEye(VehicleKind kind) {
    return kind == kVehicleKindCar || kind == kVehicleKindBoat;
}

inline CameraOffsets rearWindowPlacement(CameraOffsets eye, float bodyLength) {
    CameraOffsets value = eye;
    value.forward = -bodyLength * kRearWindowShare;
    value.side = eye.side * kRearWindowSideShare;
    value.up = eye.up + kRearWindowRise;
    // The plain clamp, not the seat one: that floors forward at 0, and the whole
    // point of this placement is that it is behind the seat.
    return clampCameraOffsets(value);
}

// One model's saved placements. A camera the driver never moved keeps
// hasX = false, so the default stays in charge and a fresh install writes
// nothing at all.
struct CameraProfile {
    std::uint32_t model = 0;
    bool has[kCameraKindCount] = {false, false};
    CameraOffsets offsets[kCameraKindCount] = {};
};

// A car park, not a city: the models a player actually drives fit, and past this
// the new one is refused with one log line instead of growing the ini forever.
inline constexpr int kCameraProfileCapacity = 128;

struct CameraBook {
    CameraProfile items[kCameraProfileCapacity] = {};
    int count = 0;
};

inline int findCameraProfile(const CameraBook& book, std::uint32_t model) {
    if (model == 0)
        return -1;
    for (int i = 0; i < book.count; ++i) {
        if (book.items[i].model == model)
            return i;
    }
    return -1;
}

// The profile for this model, made when there is room. Null when the book is
// full and this model is a stranger.
inline CameraProfile* cameraProfile(CameraBook& book, std::uint32_t model) {
    const int index = findCameraProfile(book, model);
    if (index >= 0)
        return &book.items[index];
    if (model == 0 || book.count >= kCameraProfileCapacity)
        return nullptr;
    CameraProfile& added = book.items[book.count++];
    added = CameraProfile{};
    added.model = model;
    return &added;
}

inline const CameraProfile* cameraProfile(const CameraBook& book,
                                          std::uint32_t model) {
    const int index = findCameraProfile(book, model);
    return index >= 0 ? &book.items[index] : nullptr;
}

// The placement to use for this model and camera: the saved one when there is
// one, the fallback (a global setting, or the seat default) otherwise.
inline CameraOffsets cameraOffsetsFor(const CameraBook& book,
                                      std::uint32_t model, CameraKind kind,
                                      CameraOffsets fallback) {
    const CameraProfile* profile = cameraProfile(book, model);
    if (kind < 0 || kind >= kCameraKindCount)
        return clampCameraOffsets(fallback);
    if (profile == nullptr || !profile->has[kind])
        return clampCameraOffsets(kind, fallback);
    return clampCameraOffsets(kind, profile->offsets[kind]);
}

// Stores a placement and reports whether it was the same one already, so the
// caller can save the ini only when something actually moved.
inline bool setCameraOffsets(CameraBook& book, std::uint32_t model,
                             CameraKind kind, CameraOffsets offsets) {
    if (kind < 0 || kind >= kCameraKindCount)
        return true;
    CameraProfile* profile = cameraProfile(book, model);
    if (profile == nullptr)
        return true;
    const CameraOffsets clamped = clampCameraOffsets(kind, offsets);
    if (profile->has[kind]) {
        const CameraOffsets& had = profile->offsets[kind];
        if (had.forward == clamped.forward && had.side == clamped.side &&
            had.up == clamped.up) {
            return true;
        }
    }
    profile->offsets[kind] = clamped;
    profile->has[kind] = true;
    return false;
}

// Forgets one model's placement for one camera. Returns true when there was
// something to forget.
inline bool clearCameraOffsets(CameraBook& book, std::uint32_t model,
                               CameraKind kind) {
    CameraProfile* profile = cameraProfile(book, model);
    if (profile == nullptr || kind < 0 || kind >= kCameraKindCount ||
        !profile->has[kind])
        return false;
    profile->has[kind] = false;
    profile->offsets[kind] = CameraOffsets{};
    return true;
}

}  // namespace drivingoverhaul
