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

    return failures == 0 ? 0 : 1;
}
