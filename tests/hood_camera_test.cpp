#include "hood_camera.h"

#include <cmath>
#include <cstdio>
#include <cstring>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static bool near(float a, float b, float tolerance = 0.001f) {
    return std::fabs(a - b) <= tolerance;
}

using drivingoverhaul::HoodBoneSample;

static Vector3 at(float x, float y) {
    return Vector3{x, y, 0.0f};
}

// Car facing +y: forward is (0, 1, 0), centre at the origin, so a sample's
// forward position is simply its y.
static const Vector3 kForward{0.0f, 1.0f, 0.0f};
static const Vector3 kCentre{0.0f, 0.0f, 0.0f};

static int choose(const HoodBoneSample* samples, int count) {
    return drivingoverhaul::chooseHoodBone(samples, count, kCentre, kForward);
}

int main() {
    CHECK(drivingoverhaul::joaat("WEAPON_PISTOL") == 0x1B06D571u);
    CHECK(drivingoverhaul::joaat("DEFAULT_SCRIPTED_CAMERA") == 0x019286A9u);
    CHECK(drivingoverhaul::joaat("DEFAULT_SCRIPTED_FLY_CAMERA") == 0xFFE1773Du);

    const auto setup = drivingoverhaul::hoodCamSetup();
    CHECK(setup.offset.x == 0.0f);
    CHECK(setup.offset.y > 1.0f);
    CHECK(setup.offset.z > 0.8f);
    CHECK(setup.fov == 60.0f);

    // The candidate table keeps windscreen last and unconditional, and treats
    // every boot/trunk name as one that has to be ahead of the centre.
    CHECK(drivingoverhaul::kHoodBoneCount == 9);
    for (int i = 0; i < drivingoverhaul::kHoodBoneCount; ++i) {
        const auto& bone = drivingoverhaul::kHoodBones[i];
        const bool isWindscreen = std::strcmp(bone.name, "windscreen") == 0;
        CHECK(isWindscreen == (i == drivingoverhaul::kHoodBoneCount - 1));
        CHECK(bone.mustBeForward == !isWindscreen);
    }

    // A two-wheeler has no lid at all: its skeleton carries bars and forks, which
    // the car table does not look for, so the camera falls through to the fixed
    // offset. The marker bones are the evidence that it is a two-wheeler.
    CHECK(drivingoverhaul::kBikeMarkerCount == 6);
    {
        const HoodBoneSample bikeBones[] = {
            {"handlebars", true, at(0.0f, 0.35f)},
            {"forks_front", true, at(0.0f, 0.62f)},
        };
        CHECK(drivingoverhaul::bikeSkeletonPresent(bikeBones, 2));
    }
    {
        const HoodBoneSample carBones[] = {
            {"bonnet", true, at(0.0f, 1.4f)},
            {"boot", true, at(0.0f, -1.6f)},
            {"windscreen", false, at(0.0f, 0.2f)},
        };
        CHECK(!drivingoverhaul::bikeSkeletonPresent(carBones, 3));
        // A windscreen alone never classifies a vehicle: cars carry it too.
        const HoodBoneSample screenOnly[] = {
            {"windscreen", false, at(0.0f, 0.2f)}};
        CHECK(!drivingoverhaul::bikeSkeletonPresent(screenOnly, 1));
        CHECK(drivingoverhaul::bikeSkeletonPresent(carBones, 0) == false);
    }

    // The table the camera mounts on: cars keep the nine lid names, bikes get the
    // screen/bars/forks names.
    CHECK(drivingoverhaul::hoodBoneTable(false).bones ==
          drivingoverhaul::kHoodBones);
    CHECK(drivingoverhaul::hoodBoneTable(false).count ==
          drivingoverhaul::kHoodBoneCount);
    CHECK(drivingoverhaul::hoodBoneTable(true).bones ==
          drivingoverhaul::kBikeBones);
    CHECK(drivingoverhaul::hoodBoneTable(true).count ==
          drivingoverhaul::kBikeBoneCount);
    // The sample buffer the caller fills has to hold whichever table is used.
    CHECK(drivingoverhaul::kBoneTableCapacity >=
          drivingoverhaul::kHoodBoneCount);
    CHECK(drivingoverhaul::kBoneTableCapacity >=
          drivingoverhaul::kBikeBoneCount);

    // On a bike the screen is the mount when the model has one, the bars next and
    // the forks last, and every bike name has to sit ahead of the centre (a bike
    // screen cannot be behind the rider).
    {
        CHECK(drivingoverhaul::kBikeBoneCount == 9);
        const HoodBoneSample bikeWithScreen[] = {
            {"windscreen", true, at(0.0f, 0.55f)},
            {"handlebars", true, at(0.0f, 0.30f)},
        };
        CHECK(choose(bikeWithScreen, 2) == 0);

        const HoodBoneSample bikeWithoutScreen[] = {
            {"handlebars", true, at(0.0f, 0.30f)},
            {"forks_front", true, at(0.0f, 0.62f)},
        };
        CHECK(choose(bikeWithoutScreen, 2) == 0);

        const HoodBoneSample screenBehindCentre[] = {
            {"windscreen", true, at(0.0f, -0.10f)},
            {"handlebars", true, at(0.0f, 0.30f)},
        };
        CHECK(choose(screenBehindCentre, 2) == 1);

        // A bike whose model carries none of the bike names samples nothing, so
        // the caller's fixed-offset fallback runs.
        const HoodBoneSample bikeWithoutScreen2[] = {
            {"handlebars", true, at(0.0f, 0.30f)}};
        CHECK(choose(bikeWithoutScreen2, 0) == -1);
    }

    CHECK(drivingoverhaul::longitudinalOffset(at(0.0f, 1.2f), kCentre,
                                              kForward) == 1.2f);
    CHECK(drivingoverhaul::longitudinalOffset(at(0.0f, -0.8f), kCentre,
                                              kForward) == -0.8f);
    CHECK(drivingoverhaul::longitudinalOffset(at(3.0f, 0.0f), kCentre,
                                              kForward) == 0.0f);

    // A front-engined car: the bonnet is the hood, its boot bone is the rear lid.
    const HoodBoneSample frontEngined[] = {
        {"bonnet", true, at(0.0f, 1.4f)},
        {"boot", true, at(0.0f, -1.6f)},
    };
    CHECK(choose(frontEngined, 2) == 0);

    // A rear-engined car without a bonnet bone: the luggage lid at the front is
    // the mount, i.e. the trunk, not the rear engine cover.
    const HoodBoneSample rearEngined[] = {
        {"boot", true, at(0.0f, 1.1f)},
        {"trunk", true, at(0.0f, 1.3f)},
        {"engine_lid", true, at(0.0f, -1.5f)},
    };
    CHECK(choose(rearEngined, 3) == 0);

    // A rear-engined model that names the rear engine cover "bonnet": the bone
    // exists but sits behind the centre, so the front lid is used instead.
    const HoodBoneSample misnamedBonnet[] = {
        {"bonnet", true, at(0.0f, -1.7f)},
        {"boot", true, at(0.0f, 1.2f)},
    };
    CHECK(choose(misnamedBonnet, 2) == 1);

    // A car with no front lid at all falls through to the windscreen, which is
    // accepted wherever it sits.
    const HoodBoneSample noFrontLid[] = {
        {"boot", true, at(0.0f, -1.4f)},
        {"windscreen", false, at(0.0f, 0.2f)},
    };
    CHECK(choose(noFrontLid, 2) == 1);

    const HoodBoneSample windscreenOnly[] = {
        {"windscreen", false, at(0.0f, -0.1f)},
    };
    CHECK(choose(windscreenOnly, 1) == 0);

    // Only rear lids: nothing qualifies, so the fixed-offset fallback runs.
    const HoodBoneSample rearOnly[] = {
        {"boot", true, at(0.0f, -1.4f)},
        {"trunklid", true, at(0.0f, -1.2f)},
    };
    CHECK(choose(rearOnly, 2) == -1);
    CHECK(choose(rearEngined, 0) == -1);

    // Holding RS turns the view around: the yaw gains half a turn, pitch and
    // roll are carried over untouched. Rotations here are RADIANS - GTA's
    // GET_ENTITY_ROTATION and SET_CAM_ROT both are, with order 2 = YXZ - so the
    // half turn is pi and a full turn is 2*pi. Treating them as degrees put the
    // camera on the car's flank.
    {
        const Vector3 forwardRot{0.05f, 0.02f, 0.5235988f};  // yaw 30 degrees
        const auto ahead = drivingoverhaul::hoodCamRotation(forwardRot, false);
        CHECK(near(ahead.pitch, 0.05f));
        CHECK(near(ahead.roll, 0.02f));
        CHECK(near(ahead.yaw, 0.5235988f));

        const auto back = drivingoverhaul::hoodCamRotation(forwardRot, true);
        CHECK(near(back.pitch, 0.05f));
        CHECK(near(back.roll, 0.02f));
        CHECK(near(back.yaw, 3.6651914f));  // 210 degrees

        // A yaw near a full turn wraps, and a negative yaw wraps the other way,
        // whether or not the look-back is held.
        CHECK(near(drivingoverhaul::hoodCamRotation(
                       Vector3{0.0f, 0.0f, 5.2359877f}, true)
                       .yaw,
                   2.0943951f, 0.0001f));  // 300 + 180 = 480 -> 120 degrees
        CHECK(near(drivingoverhaul::hoodCamRotation(
                       Vector3{0.0f, 0.0f, -0.1745329f}, true)
                       .yaw,
                   2.9670597f, 0.0001f));  // -10 + 180 = 170 degrees
        CHECK(near(drivingoverhaul::hoodCamRotation(
                       Vector3{0.0f, 0.0f, -0.1745329f}, false)
                       .yaw,
                   6.1086524f, 0.0001f));  // -10 -> 350 degrees
        // A yaw just under a full turn must stay where it is, not be wrapped as
        // though it were degrees (6.1 radians is 349.5 degrees, not 6.1).
        CHECK(near(
            drivingoverhaul::hoodCamRotation(Vector3{0.0f, 0.0f, 6.1f}, false)
                .yaw,
            6.1f));
    }

    // The rear view mounts where the luggage lid is at the BACK of the car: the
    // mirror of the hood rule over the same names, because a rear-engined car
    // keeps its engine cover under the "bonnet" name.
    CHECK(drivingoverhaul::kRearBoneCount == 8);

    // Front-engined: the boot is behind the centre, so it is the mount.
    const HoodBoneSample frontEnginedRear[] = {
        {"bonnet", true, at(0.0f, 1.2f)},
        {"boot", true, at(0.0f, -1.3f)},
    };
    CHECK(drivingoverhaul::chooseRearBone(frontEnginedRear, 2, kCentre,
                                          kForward) == 1);

    // Rear-engined: its "boot" is the front lid and is rejected for looking
    // back; the engine cover at the back is the mount.
    const HoodBoneSample rearEnginedRear[] = {
        {"boot", true, at(0.0f, 1.1f)},
        {"bonnet", true, at(0.0f, -1.5f)},
    };
    CHECK(drivingoverhaul::chooseRearBone(rearEnginedRear, 2, kCentre,
                                          kForward) == 1);

    // Nothing behind the centre, or only the windscreen: no rear mount, so the
    // caller falls back to a fixed offset behind the car.
    const HoodBoneSample onlyFront[] = {{"bonnet", true, at(0.0f, 1.2f)}};
    CHECK(drivingoverhaul::chooseRearBone(onlyFront, 1, kCentre, kForward) ==
          -1);
    const HoodBoneSample windscreenOnlyRear[] = {
        {"windscreen", false, at(0.0f, 0.2f)}};
    CHECK(drivingoverhaul::chooseRearBone(windscreenOnlyRear, 1, kCentre,
                                          kForward) == -1);

    // Free look in the rear view: the right stick's X axis pans the camera either
    // side of straight back. thumbRX is an XInput SHORT, so full deflection is
    // 32767; a deadzone stops a drifting stick steering the view, and the scale
    // is linear from the deadzone edge so it does not jump off centre.
    CHECK(drivingoverhaul::hoodCamStickYaw(0) == 0.0f);
    CHECK(drivingoverhaul::hoodCamStickYaw(2000) ==
          0.0f);  // inside the deadzone
    CHECK(drivingoverhaul::hoodCamStickYaw(-2000) == 0.0f);
    CHECK(near(drivingoverhaul::hoodCamStickYaw(32767), 1.0471976f, 0.001f));
    CHECK(near(drivingoverhaul::hoodCamStickYaw(-32768), -1.0471976f, 0.001f));
    CHECK(drivingoverhaul::hoodCamStickYaw(32767) > 0.0f);
    CHECK(drivingoverhaul::hoodCamStickYaw(-32768) < 0.0f);
    // Half deflection sits between nothing and the limit, and never past it.
    const float halfStick = drivingoverhaul::hoodCamStickYaw(16384);
    CHECK(halfStick > 0.4f && halfStick < 0.7f);
    CHECK(drivingoverhaul::hoodCamStickYaw(32000) <= 1.0471976f);

    // The stick offset is relative to the mounted view, and the front view is
    // mirrored against the rear one: a left flick shows the left of the screen in
    // both, which means the sign of the offset flips with the view.
    {
        // Rear: half turn plus the stick as given.
        const auto rotated = drivingoverhaul::hoodCamRotation(
            Vector3{0.0f, 0.0f, 0.2f}, true, 0.5f);
        CHECK(near(rotated.yaw, 0.2f + 3.1415927f + 0.5f, 0.001f));
        // Front: the same stick value reads the other way round.
        const auto aheadPan = drivingoverhaul::hoodCamRotation(
            Vector3{0.0f, 0.0f, 1.0f}, false, 0.5f);
        CHECK(near(aheadPan.yaw, 0.5f, 0.001f));
        const auto aheadPanLeft = drivingoverhaul::hoodCamRotation(
            Vector3{0.0f, 0.0f, 1.0f}, false, -0.5f);
        CHECK(near(aheadPanLeft.yaw, 1.5f, 0.001f));
        // Rear left flick goes the other way from the front left flick.
        const auto backPanLeft = drivingoverhaul::hoodCamRotation(
            Vector3{0.0f, 0.0f, 1.0f}, true, -0.5f);
        CHECK(near(backPanLeft.yaw, 1.0f + 3.1415927f - 0.5f, 0.001f));
        // Wrapping still holds with a pan that pushes past a full turn.
        const auto wrapped = drivingoverhaul::hoodCamRotation(
            Vector3{0.0f, 0.0f, 6.0f}, false, -0.5f);
        CHECK(near(wrapped.yaw, 6.0f + 0.5f - 6.2831855f, 0.001f));
    }

    // The "player got out" verdict is debounced, so a stray frame at a low frame
    // rate cannot tear the camera down; a real exit still ends it quickly.
    CHECK(drivingoverhaul::kHoodCamLeaveGraceMs >= 250);
    CHECK(drivingoverhaul::kHoodCamLeaveGraceMs <= 1000);

    // Easing the pan: the look follows the stick quickly, but letting go drifts
    // back to centre instead of snapping there.
    {
        // Pushing out: one 16 ms frame moves a useful part of the way.
        const float out = drivingoverhaul::hoodCamPanStep(0.0f, 1.0f, 0.016f);
        CHECK(out > 0.15f && out < 1.0f);

        // Releasing is much slower for the same frame.
        const float back = drivingoverhaul::hoodCamPanStep(1.0f, 0.0f, 0.016f);
        CHECK(back < 0.99f && back > 0.90f);
        CHECK((1.0f - back) < out);

        // A held target converges: repeated frames arrive, and it settles exactly
        // on the target rather than asymptoting forever.
        float yaw = 1.0f;
        for (int frame = 0; frame < 180; ++frame)
            yaw = drivingoverhaul::hoodCamPanStep(yaw, 0.0f, 0.016f);
        CHECK(yaw == 0.0f);

        // No overshoot in either direction.
        float rising = 0.0f;
        for (int frame = 0; frame < 60; ++frame) {
            const float next =
                drivingoverhaul::hoodCamPanStep(rising, 1.0f, 0.016f);
            CHECK(next >= rising && next <= 1.0f);
            rising = next;
        }
        CHECK(near(rising, 1.0f, 0.001f));

        // A zero-length frame must not jump, and a huge one must not explode.
        CHECK(near(drivingoverhaul::hoodCamPanStep(0.5f, 0.0f, 0.0f), 0.5f));
        const float huge = drivingoverhaul::hoodCamPanStep(0.5f, 0.0f, 5.0f);
        CHECK(huge >= 0.0f && huge <= 0.5f);
    }

    return failures == 0 ? 0 : 1;
}
