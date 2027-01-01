#include "camera_profiles.h"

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

    // ---- Reading a saved placement ------------------------------------------
    CameraOffsets parsed{};
    CHECK(parseCameraOffsets("0.05,-0.35,1.10", parsed));
    CHECK(parsed.forward > 0.049f && parsed.forward < 0.051f);
    CHECK(parsed.side < -0.349f && parsed.side > -0.351f);
    CHECK(parsed.up > 1.099f && parsed.up < 1.101f);

    // Spaces around a number are how a hand edit looks, and still read.
    CHECK(parseCameraOffsets(" 1 , 2 , 3 ", parsed));
    CHECK(parsed.forward > 0.99f && parsed.forward < 1.01f);

    // Two numbers, one number, junk, an empty value, a null: all refused, so the
    // caller keeps what it had instead of getting zeroes.
    CHECK(!parseCameraOffsets("0.05,-0.35", parsed));
    CHECK(!parseCameraOffsets("0.05", parsed));
    CHECK(!parseCameraOffsets("banana", parsed));
    CHECK(!parseCameraOffsets("", parsed));
    CHECK(!parseCameraOffsets(nullptr, parsed));

    // A hand edit beyond what fits inside a car is clamped, not trusted.
    CHECK(parseCameraOffsets("99,-99,99", parsed));
    CHECK(parsed.forward == kCameraForwardLimit);
    CHECK(parsed.side == -kCameraSideLimit);
    CHECK(parsed.up == kCameraUpHigh);
    CHECK(parseCameraOffsets("0,0,-99", parsed));
    CHECK(parsed.up == kCameraUpLow);

    // Writing it back gives exactly what reads in again.
    char text[64] = {};
    const int written = formatCameraOffsets(text, sizeof(text), CameraOffsets{0.05f, -0.35f, 1.1f});
    CHECK(written > 0);
    CameraOffsets again{};
    CHECK(parseCameraOffsets(text, again));
    CHECK(again.forward > 0.049f && again.forward < 0.051f);
    CHECK(again.up > 1.099f && again.up < 1.101f);

    // ---- Reading a key -------------------------------------------------------
    CameraKind kind = kCameraHood;
    std::uint32_t model = 0;
    CHECK(parseCameraKey("cam_hood_0x1A2B3C4D", kind, model));
    CHECK(kind == kCameraHood);
    CHECK(model == 0x1A2B3C4Du);

    CHECK(parseCameraKey("cam_seat_0x00ABCDEF", kind, model));
    CHECK(kind == kCameraSeat);
    CHECK(model == 0x00ABCDEFu);

    // The 0x is optional, and lowercase hex reads the same.
    CHECK(parseCameraKey("cam_hood_1a2b3c4d", kind, model));
    CHECK(model == 0x1A2B3C4Du);

    // Everything else is somebody else's key.
    CHECK(!parseCameraKey("hood_offset_forward", kind, model));
    CHECK(!parseCameraKey("cam_cabin_0x10", kind, model));
    CHECK(!parseCameraKey("cam_hood_", kind, model));
    CHECK(!parseCameraKey("cam_hood_0x", kind, model));
    CHECK(!parseCameraKey("cam_hood_banana", kind, model));
    CHECK(!parseCameraKey("cam_hood_0", kind, model));
    CHECK(!parseCameraKey("cam_hood_0x10zz", kind, model));
    CHECK(!parseCameraKey(nullptr, kind, model));

    // ---- The book of saved profiles -----------------------------------------
    CameraBook book{};
    CHECK(book.count == 0);
    CHECK(cameraProfile(book, 0x100u) != nullptr);
    CHECK(book.count == 1);
    // Asked for the same model twice, the same entry comes back.
    CHECK(cameraProfile(book, 0x100u) == cameraProfile(book, 0x100u));
    CHECK(book.count == 1);
    // Model 0 is "no vehicle", never a profile.
    CHECK(cameraProfile(book, 0u) == nullptr);
    CHECK(book.count == 1);

    // A model nobody has tuned keeps whatever the caller offers.
    const CameraOffsets fallback = kHoodDefaults;
    const CameraOffsets untouched = cameraOffsetsFor(book, 0x200u, kCameraHood, fallback);
    CHECK(untouched.forward == kHoodDefaults.forward);
    CHECK(untouched.side == kHoodDefaults.side);
    CHECK(untouched.up == kHoodDefaults.up);

    // Setting one stores it, clamped, and reports that it changed.
    CHECK(!setCameraOffsets(book, 0x100u, kCameraHood, CameraOffsets{1.2f, -0.2f, 0.6f}));
    const CameraOffsets hood = cameraOffsetsFor(book, 0x100u, kCameraHood, fallback);
    CHECK(hood.forward > 1.19f && hood.forward < 1.21f);
    CHECK(hood.side < -0.19f && hood.side > -0.21f);
    CHECK(hood.up > 0.59f && hood.up < 0.61f);

    // The same value again is not a change, so nothing is saved.
    CHECK(setCameraOffsets(book, 0x100u, kCameraHood, CameraOffsets{1.2f, -0.2f, 0.6f}));

    // The other camera on the same model is still unsaved.
    const CameraOffsets seat = cameraOffsetsFor(book, 0x100u, kCameraSeat, kSeatDefaults);
    CHECK(seat.forward == kSeatDefaults.forward);
    CHECK(seat.side == kSeatDefaults.side);
    CHECK(seat.up == kSeatDefaults.up);

    // A value outside the car is clamped on the way in, not on the way out.
    CHECK(!setCameraOffsets(book, 0x100u, kCameraSeat, CameraOffsets{9.0f, 9.0f, 9.0f}));
    const CameraOffsets clampedSeat = cameraOffsetsFor(book, 0x100u, kCameraSeat, kSeatDefaults);
    CHECK(clampedSeat.forward == kCameraForwardLimit);
    CHECK(clampedSeat.side == kCameraSideLimit);
    CHECK(clampedSeat.up == kCameraUpHigh);

    // A placement rides the body: with no pitch or roll it is unchanged, and a
    // quarter turn of pitch trades forward for up instead of losing the distance.
    {
        const CameraOffsets still = followBody(CameraOffsets{1.0f, 0.5f, 2.0f}, 0.0f, 0.0f);
        CHECK(still.forward > 0.99f && still.side > 0.49f && still.up > 1.99f);

        const CameraOffsets pitched = followBody(CameraOffsets{1.0f, 0.0f, 0.0f}, 90.0f, 0.0f);
        CHECK(pitched.forward < 0.01f && pitched.forward > -0.01f);
        CHECK(pitched.up > 0.99f && pitched.up < 1.01f);

        const CameraOffsets rolled = followBody(CameraOffsets{0.0f, 1.0f, 0.0f}, 0.0f, 90.0f);
        CHECK(rolled.side < 0.01f && rolled.side > -0.01f);
        CHECK(rolled.up > 0.99f && rolled.up < 1.01f);

        // Smaller angles keep the distance and only tilt it.
        const CameraOffsets bump = followBody(CameraOffsets{1.0f, 0.0f, 0.0f}, 5.0f, 0.0f);
        const float length = bump.forward * bump.forward + bump.up * bump.up;
        CHECK(length > 0.99f && length < 1.01f);
    }

    // The key carries the third view under its own name.
    CHECK(parseCameraKey("cam_interior_0x1A2B3C4D", kind, model));
    CHECK(kind == kCameraInterior);
    CHECK(model == 0x1A2B3C4Du);
    CHECK(kCameraKindCount == 4);
    // Each view starts from its own point: the bonnet from the player's global
    // offsets, the others from their built-in ones. Sharing the globals is what
    // dropped the chase camera onto the car when it was first nudged.
    CHECK(defaultPlacement(kCameraFollow, kHoodDefaults).forward < -2.49f);
    // Four distance steps, each further back and higher than the last, and every
    // one of them behind the car rather than inside it.
    CHECK(kFollowDistanceCount == 4);
    for (int mode = 0; mode < kFollowDistanceCount; ++mode) {
        const CameraOffsets step = followDistancePlacement(mode);
        CHECK(step.forward < 0.0f);
        CHECK(std::fabs(step.side) < 0.001f);
        if (mode > 0) {
            CHECK(step.forward < followDistancePlacement(mode - 1).forward);
            CHECK(step.up > followDistancePlacement(mode - 1).up);
        }
        CHECK(cameraOffsetsFor(CameraBook{}, 0x500u, kCameraFollow,
                               defaultPlacement(kCameraFollow, kHoodDefaults, mode))
                  .forward == step.forward);
    }
    // A bad step falls back to Normal instead of reading past the table.
    CHECK(followDistancePlacement(-1).forward == kFollowDefaults.forward);
    CHECK(followDistancePlacement(kFollowDistanceCount).forward ==
          kFollowDefaults.forward);
    CHECK(defaultPlacement(kCameraSeat, kHoodDefaults).side < -0.3f);
    CHECK(defaultPlacement(kCameraInterior, kHoodDefaults).forward == 0.0f);
    CHECK(defaultPlacement(kCameraHood, kHoodDefaults).forward == kHoodDefaults.forward);
    // The chase view has its own key name, and its placement lives behind the
    // car, so it must not be pulled forward to the seat's back limit.
    CHECK(std::strcmp(cameraKindName(kCameraFollow), "follow") == 0);
    CHECK(parseCameraKey("cam_follow_0x1A2B3C4D", kind, model));
    CHECK(kind == kCameraFollow);
    {
        CameraBook chase{};
        CHECK(!setCameraOffsets(chase, 0x400u, kCameraFollow, kFollowDefaults));
        const CameraOffsets stored = cameraOffsetsFor(chase, 0x400u, kCameraFollow,
                                                      kFollowDefaults);
        // Distances are from the car's tail, not its middle, and the default step
        // is Normal: 4.5 m back.
        CHECK(stored.forward < -4.49f && stored.forward > -4.51f);
        CHECK(stored.up > 1.9f);
    }

    // The seat view stops at the seat's back: a placement that would sit inside
    // the player's chest is pulled forward to the floor instead, on the way in
    // and on the way out, so a hand-edited ini cannot do it either.
    CHECK(!setCameraOffsets(book, 0x300u, kCameraSeat, CameraOffsets{-0.80f, 0.0f, 0.9f}));
    CHECK(cameraOffsetsFor(book, 0x300u, kCameraSeat, kSeatDefaults).forward ==
          kSeatForwardMin);
    CHECK(cameraOffsetsFor(book, 0x300u, kCameraSeat, CameraOffsets{-1.0f, 0.0f, 1.0f})
              .forward == kSeatForwardMin);
    // The bonnet view has no such floor: its offsets are in front of the car.
    CHECK(!setCameraOffsets(book, 0x300u, kCameraHood, CameraOffsets{-0.80f, 0.0f, 0.5f}));
    CHECK(cameraOffsetsFor(book, 0x300u, kCameraHood, kHoodDefaults).forward < -0.79f);

    // Forgetting one camera leaves the other, and forgetting nothing reports it.
    CHECK(clearCameraOffsets(book, 0x100u, kCameraSeat));
    CHECK(!clearCameraOffsets(book, 0x100u, kCameraSeat));
    CHECK(cameraOffsetsFor(book, 0x100u, kCameraHood, fallback).forward > 1.19f);
    CHECK(cameraOffsetsFor(book, 0x100u, kCameraSeat, kSeatDefaults).up == kSeatDefaults.up);

    // Bad kind indices are refused rather than writing past the array.
    CHECK(setCameraOffsets(book, 0x100u, static_cast<CameraKind>(-1), CameraOffsets{}));
    CHECK(setCameraOffsets(book, 0x100u, static_cast<CameraKind>(kCameraKindCount), CameraOffsets{}));
    CHECK(!clearCameraOffsets(book, 0x100u, static_cast<CameraKind>(kCameraKindCount)));

    // ---- What the camera is bolted to --------------------------------------
    // A car and a bike have bone tables; a plane, helicopter and boat do not, so
    // the class decides which mount the outside view uses.
    {
        CHECK(vehicleKindFrom(true, false, false, 0) == kVehicleKindBoat);
        CHECK(vehicleKindFrom(false, true, false, 0) == kVehicleKindPlane);
        CHECK(vehicleKindFrom(false, false, true, 0) == kVehicleKindHeli);
        CHECK(vehicleKindFrom(false, false, false, 8) == kVehicleKindBike);
        CHECK(vehicleKindFrom(false, false, false, 13) == kVehicleKindBike);
        CHECK(vehicleKindFrom(false, false, false, 6) == kVehicleKindCar);
        // A model the game marks as a boat wins over its class: classes do not
        // separate these reliably on this build.
        CHECK(vehicleKindFrom(true, false, false, 6) == kVehicleKindBoat);

        CHECK(std::strcmp(vehicleKindName(kVehicleKindBoat), "boat") == 0);
        CHECK(std::strcmp(vehicleKindName(kVehicleKindPlane), "plane") == 0);
        CHECK(std::strcmp(vehicleKindName(kVehicleKindHeli), "helicopter") ==
              0);
        CHECK(std::strcmp(vehicleKindName(kVehicleKindBike), "bike") == 0);
        CHECK(std::strcmp(vehicleKindName(kVehicleKindCar), "car") == 0);
    }

    // ---- The outside view on a plane or a boat ------------------------------
    // Ahead of the driver's seat, on the centreline, lower than the eye - and the
    // reach is capped, because a plane's longest side is its wingspan.
    {
        const CameraOffsets eye = CameraOffsets{0.30f, -0.35f, 1.00f};
        const CameraOffsets plane =
            noseMountPlacement(eye, kVehicleKindPlane, 12.0f);
        CHECK(plane.forward > 2.79f && plane.forward < 2.81f);  // capped at 2.5
        CHECK(plane.side == 0.0f);
        CHECK(plane.up > 0.649f && plane.up < 0.651f);

        // A boat's hull is its length, so the bow mount may reach further.
        const CameraOffsets boat =
            noseMountPlacement(eye, kVehicleKindBoat, 11.0f);
        CHECK(boat.forward > 3.37f && boat.forward < 3.39f);

        // Even a tiny model gets a mount in front of the seat, not on it.
        CHECK(noseReachFor(kVehicleKindPlane, 1.0f) >= kNoseReachMin);
        CHECK(noseReachFor(kVehicleKindPlane, 100.0f) <= kNoseReachCapPlane);
        CHECK(noseReachFor(kVehicleKindBoat, 100.0f) <= kNoseReachCapBoat);

        // Looking back only moves the eye where there is something behind the seat
        // to look through: a rear window, or a boat's aft deck.
        CHECK(lookBackMovesEye(kVehicleKindCar));
        CHECK(lookBackMovesEye(kVehicleKindBoat));
        CHECK(!lookBackMovesEye(kVehicleKindPlane));
        CHECK(!lookBackMovesEye(kVehicleKindHeli));
    }

    // ---- The first-person look-back -----------------------------------------

    // Behind the rear window, not over the driver's shoulder: a share of the body's
    // length back, on the centreline, just above the eye. The seat clamp must not
    // apply here - it floors forward at 0, which would put the eye back in the seat.
    {
        const CameraOffsets eye = CameraOffsets{0.00f, -0.38f, 0.87f};
        const CameraOffsets back = rearWindowPlacement(eye, 4.4f);
        CHECK(back.forward < -1.31f && back.forward > -1.33f);
        CHECK(back.side > -0.13f && back.side < -0.12f);
        CHECK(back.up > 0.909f && back.up < 0.911f);

        // A long body puts the glass further back; a short one closer.
        CHECK(rearWindowPlacement(eye, 6.0f).forward < back.forward);
        CHECK(rearWindowPlacement(eye, 3.2f).forward > back.forward);

        // The plain clamp still catches nonsense, but never floors it at zero.
        CHECK(rearWindowPlacement(eye, 100.0f).forward >= -kCameraForwardLimit);
        CHECK(rearWindowPlacement(eye, 4.4f).side >= -kCameraSideLimit);
    }

    // ---- Saving a kind's name ------------------------------------------------

    // The writer used to name only two kinds, so the interior view was saved as
    // "seat" and overwrote the seat placement on every unload. Name and parser
    // must agree for all three, or the file cannot be read back as it was written.
    {
        const CameraKind kinds[] = {kCameraHood, kCameraSeat, kCameraInterior};
        bool seen[3] = {false, false, false};
        for (CameraKind kind : kinds) {
            const char* name = cameraKindName(kind);
            CHECK(name != nullptr && name[0] != '\0');
            CHECK(!seen[kind]);
            seen[kind] = true;

            char key[64];
            std::snprintf(key, sizeof(key), "cam_%s_0x%08X", name, 0x1234u);
            CameraKind parsedKind = kCameraHood;
            std::uint32_t parsedModel = 0;
            CHECK(parseCameraKey(key, parsedKind, parsedModel));
            CHECK(parsedKind == kind);
            CHECK(parsedModel == 0x1234u);
        }
        // Every kind has its own name: two kinds sharing one is the bug above.
        CHECK(std::strcmp(cameraKindName(kCameraSeat), "seat") == 0);
        CHECK(std::strcmp(cameraKindName(kCameraInterior), "interior") == 0);
        CHECK(std::strcmp(cameraKindName(kCameraHood),
                          cameraKindName(kCameraInterior)) != 0);
    }

    // ---- Anchoring on the driver ---------------------------------------------

    // The seat view is the driver's head plus a nudge, not a fixed placement: a
    // right-hand-drive car or a truck's high cab then starts at its own seat.
    {
        const CameraOffsets seat =
            anchorPlacement(kCameraSeat, CameraAnchor{0.30f, -0.35f, 1.00f});
        CHECK(seat.side < -0.349f && seat.side > -0.351f);
        CHECK(seat.up > 0.999f && seat.up < 1.001f);
        CHECK(seat.forward > 0.359f && seat.forward < 0.361f);

        // The GoPro sits on the cabin centreline a hand under the head, whatever
        // seat the driver is in.
        const CameraOffsets interior = anchorPlacement(
            kCameraInterior, CameraAnchor{0.30f, -0.35f, 1.00f});
        CHECK(interior.side == 0.0f);
        CHECK(interior.forward > 0.199f && interior.forward < 0.201f);
        // Under the rear-view mirror, not on the console: the interior view was
        // raised after driving it, and the default has to match the anchor.
        CHECK(interior.up > 0.949f && interior.up < 0.951f);
        CHECK(std::fabs(kInteriorDefaults.up - interior.up) < 0.001f);

        // The seat's forward floor still applies to an anchor behind the centre.
        CHECK(anchorPlacement(kCameraSeat, CameraAnchor{-0.50f, 0.0f, 1.0f})
                  .forward == kSeatForwardMin);
        // The bonnet view is placed from bones, so the anchor passes through.
        const CameraOffsets hood =
            anchorPlacement(kCameraHood, CameraAnchor{0.05f, 0.0f, 0.15f});
        CHECK(hood.forward > 0.049f && hood.up > 0.149f);

        // A head the game has not placed yet, and one elsewhere on the map, are
        // not placements.
        CHECK(anchorIsPlausible(CameraAnchor{0.30f, -0.35f, 1.00f}));
        CHECK(!anchorIsPlausible(CameraAnchor{}));
        CHECK(!anchorIsPlausible(CameraAnchor{3.0f, 0.0f, 1.0f}));
        CHECK(!anchorIsPlausible(CameraAnchor{0.3f, -2.5f, 1.0f}));
        CHECK(!anchorIsPlausible(CameraAnchor{0.3f, 0.0f, 3.0f}));
    }

    // ---- Capacity ------------------------------------------------------------
    CameraBook small{};
    for (int i = 0; i < kCameraProfileCapacity; ++i) {
        CHECK(cameraProfile(small, static_cast<std::uint32_t>(0x1000 + i)) != nullptr);
    }
    CHECK(small.count == kCameraProfileCapacity);
    // The book is full: a stranger is refused, and one already in it still answers.
    CHECK(cameraProfile(small, 0x9999u) == nullptr);
    CHECK(small.count == kCameraProfileCapacity);
    CHECK(cameraProfile(small, 0x1000u) != nullptr);
    CHECK(findCameraProfile(small, 0x9999u) == -1);
    CHECK(findCameraProfile(small, 0x1000u) == 0);

    // A refused model still reports the fallback rather than a made-up zero.
    CHECK(cameraOffsetsFor(small, 0x9999u, kCameraHood, kHoodDefaults).up ==
          kHoodDefaults.up);

    return failures == 0 ? 0 : 1;
}
