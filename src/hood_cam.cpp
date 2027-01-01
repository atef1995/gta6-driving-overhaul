#include "hood_cam.h"

#include "hood_camera.h"
#include "natives.h"  // CAM::/ENTITY:: and logLine
#include "plugin_state.h"

#include <cmath>
#include <cstdio>
#include <cstring>

// A hood camera is a script camera, not a game camera mode: the native table
// exposes camera creation but the camera-type hash is not published, so the
// lifecycle treats creation as a capability check and destroys anything that
// does not render.
// Camera state, at global scope to match hood_cam.h; the shell only polls it.
std::atomic<bool> g_hoodCamRequest{false};
std::atomic<bool> g_seatCamRequest{false};
std::atomic<bool> g_interiorCamRequest{false};
std::atomic<bool> g_followCamRequest{false};
static unsigned long long g_hoodCamSwitches = 0;
int g_hoodCam = -1;
Entity g_hoodCamVehicle{};
// Mount table in use: set when the camera starts on a two-wheeler.
static bool g_hoodCamBike = false;
// The mount resolved when the camera started: a bone index per end, or -1 for
// the fixed offset. Re-resolving them every frame cost the plugin a table's
// worth of native calls and dropped the view onto the fixed offset for a frame
// whenever a lookup came back empty under load.
// The model the camera was started on: its saved placement wins over the global
// hood_offset_* settings, and it is what the nudging keys edit.
static std::uint32_t g_hoodCamModel = 0;
// The current body's length, for the first-person look-back's rear window.
static float g_hoodCamBodyLength = 4.4f;
// What the camera is bolted to. Decided once at activation: a plane's outside
// view is a nose, a boat's a bow, and neither has a bonnet bone to find.
static drivingoverhaul::VehicleKind g_vehicleKind =
    drivingoverhaul::kVehicleKindCar;

// The game's own first-person flag. It is what hides the player's head and what
// draws the hands on the wheel: a script camera placed in the seat sits in front
// of the head otherwise, which reads as the player model blocking the view.
// Turning it on is harmless while our camera renders, because ours is the one on
// screen.
constexpr unsigned long long kGameFirstPersonHash = 0xF800DCFF50A3EC2Bull;
bool gameFirstPersonSet = false;

void setGameFirstPerson(bool on) {
    if (nativeExists(kGameFirstPersonHash) == 0)
        return;
    _UNNAMED::VI_SET_GAMEPLAY_CAM_FIRST_PERSON(on ? TRUE : FALSE);
    gameFirstPersonSet = on;
}

// A head that leans into the lens when the car brakes is the last of the seat
// view's problems: the game's own first-person mode hides the head at rest, but
// the braking animation brings it forward. Scaling that one bone keeps the hands
// and shrinks the head out of the way.
//
// Two different numbers name a bone. GET_PED_BONE_INDEX takes a TAG and answers
// an INDEX (this build answers 218 for "SKEL_Head"), while pedBoneTransformSet
// takes the TAG and refuses anything else: handing it the index 218 gets
// "the ped has no such bone". So the tag is found by asking GET_PED_BONE_INDEX
// for each candidate tag and keeping the one that answers the head's index.
// The head's tag on this build, found by asking the game which tag answers the
// index "SKEL_Head" gives (218): every GTA-era tag answered -1 and 21030 answered
// 218. One tag only, so the log says one line per activation instead of seven.
constexpr int kHeadCandidateTags[] = {21030};
constexpr int kHeadCandidateTagCount =
    static_cast<int>(sizeof(kHeadCandidateTags) /
                     sizeof(kHeadCandidateTags[0]));
int headBoneTag = -1;
Entity headBonePed{};

void hideHead(Entity ped, bool hide) {
    if (!hide) {
        if (headBoneTag > 0) {
            pedBoneTransformClear(headBonePed, headBoneTag);
            headBoneTag = -1;
            headBonePed = Entity{};
        }
        return;
    }

    ped = PLAYER::PLAYER_PED_ID();
    if (!ped.valid())
        return;
    const int headIndex =
        PED::GET_PED_BONE_INDEX(ped, static_cast<int>(drivingoverhaul::joaat("SKEL_Head")));
    if (headIndex <= 0)
        return;

    char message[160];
    for (int i = 0; i < kHeadCandidateTagCount && headBoneTag <= 0; ++i) {
        const int tag = kHeadCandidateTags[i];
        const int index = PED::GET_PED_BONE_INDEX(ped, tag);
        std::snprintf(message, sizeof(message),
                      "Driving Overhaul: seat camera: tag %d -> index %d (head is "
                      "%d)",
                      tag, index, headIndex);
        logLine(message);
        if (index != headIndex)
            continue;
        // 0.2, not 0.1: the loader's floor is 0.1 and a value on the floor is
        // the one thing that might be refused. Small enough to leave the lens
        // clear.
        const BOOL scaled =
            pedBoneTransformSet(ped, tag, 0.0f, 0.0f, 0.0f, 0.2f, 0.2f, 0.2f);
        std::snprintf(message, sizeof(message),
                      "Driving Overhaul: seat camera: head tag %d scaled to 0.2 -> "
                      "%s",
                      tag, scaled ? "done" : "refused");
        logLine(message);
        if (scaled) {
            headBoneTag = tag;
            headBonePed = ped;
        }
    }
}

// Which camera this is: the bonnet view or the seat view. Both are the same
// script camera; only where it sits differs.
static drivingoverhaul::CameraKind g_hoodCamKind =
    drivingoverhaul::kCameraHood;

// The car's position and heading, with the last good ones kept. A frame where the
// game hands back an empty vector, or a position kilometres from the previous one,
// would fling every view across the map for that frame: the "breaks for a split
// second" that no hand-back counter explains. FILTERED counts those frames, so the
// dev panel can say whether it happens at all.
static Vector3 g_lastCentre{};
static Vector3 g_lastForward{};
static bool g_haveFrame = false;
// Which vehicle the kept frame belongs to. Without this, switching to a car across
// the map looks like an impossible jump and the guard keeps the old car's place,
// which leaves the new camera somewhere else entirely.
static Entity g_frameVehicle{};
static unsigned g_filteredFrames = 0;

struct VehicleFrame {
    Vector3 centre;
    Vector3 forward;
};

static VehicleFrame readVehicleFrame(Entity vehicle) {
    const Vector3 readCentre = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);
    const Vector3 readForward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
    const bool empty =
        std::fabs(readCentre.x) + std::fabs(readCentre.y) +
                std::fabs(readCentre.z) <
            0.001f ||
        (readForward.x == 0.0f && readForward.y == 0.0f);
    bool jumped = false;
    if (!empty && g_haveFrame && g_frameVehicle == vehicle) {
        const float dx = readCentre.x - g_lastCentre.x;
        const float dy = readCentre.y - g_lastCentre.y;
        jumped = dx * dx + dy * dy > 60.0f * 60.0f;
    }
    if ((empty || jumped) && g_haveFrame) {
        ++g_filteredFrames;
        return VehicleFrame{g_lastCentre, g_lastForward};
    }
    g_lastCentre = readCentre;
    g_lastForward = readForward;
    g_haveFrame = true;
    g_frameVehicle = vehicle;
    return VehicleFrame{readCentre, readForward};
}

// Where the car's tail is, in the car's own frame, measured once when the chase
// view starts. Reading the bone every frame and falling back to the car's middle
// when a read came back empty is what made the view jump for a frame.
static float g_followTailAlong = 0.0f;
static float g_followTailSide = 0.0f;
static bool g_followTailKnown = false;
// The chase view is eased toward its target instead of snapped to it. The script
// runs on about 25 ticks a second while the game draws 30, so one frame in ten
// carries no plugin code at all: the camera cannot be moved in that frame and the
// car drives on. Snapping makes that a visible jump backwards into the car; easing
// turns the same gap into a slightly soft follow.
static Vector3 g_followSmoothed{};
static bool g_followSmoothedValid = false;

static int g_hoodCamFrontBone = -1;
static int g_hoodCamRearBone = -1;
// How often the game handed the view back while the camera was on.
static unsigned g_hoodCamReasserts = 0;
// Diagnostics: the three ways the follow can stop working, counted and logged
// every couple of seconds while any of them happened. A hood view that "breaks
// and comes back" is one of these paths, and the log line names it instead of
// another guess at the thresholds.
static unsigned g_hoodCamTicks = 0;
static unsigned g_hoodCamSkips = 0;
static unsigned g_hoodCamFallbacks = 0;
static unsigned long long g_hoodCamLastReportMs = 0;
// When the shell first reported the player out of the vehicle; 0 while still in
// it. A stray frame at a low frame rate must not end the camera.
static unsigned long long g_hoodCamLeftAtMs = 0;

// The pan actually on screen: the stick sets a target every frame and this eases
// toward it, so releasing the stick drifts the view back instead of snapping it.
static float panYaw = 0.0f;
static unsigned long long panLastMs = 0;

namespace drivingoverhaul {

void stopHoodCam() {
    ++g_hoodCamSwitches;
    // The game's first-person mode is ours to give back: leaving it on after an
    // inside camera ends would hand the player a first-person car they did not
    // ask for.
    if (gameFirstPersonSet)
        setGameFirstPerson(false);
    hideHead(Entity{}, false);
    g_hoodCamBike = false;
    g_hoodCamModel = 0;
    g_hoodCamKind = drivingoverhaul::kCameraHood;
    g_hoodCamBodyLength = 4.4f;
    g_hoodCamFrontBone = -1;
    g_hoodCamRearBone = -1;
    g_hoodCamReasserts = 0;
    g_hoodCamTicks = 0;
    g_hoodCamSkips = 0;
    g_hoodCamFallbacks = 0;
    g_hoodCamLastReportMs = 0;
    g_hoodCamLeftAtMs = 0;
    panYaw = 0.0f;
    panLastMs = 0;
    if (g_hoodCam >= 0) {
        CAM::SET_CAM_ACTIVE(g_hoodCam, FALSE);
        CAM::DESTROY_CAM(g_hoodCam, FALSE);
        g_hoodCam = -1;
    }
    g_hoodCamActive = false;
    g_hoodCamVehicle = Entity{};
    CAM::RENDER_SCRIPT_CAMS(FALSE, TRUE, 250, TRUE, FALSE, 0);
}

void logHoodPlacement(const char* key, const char* detail) {
    static char logged[96] = {};
    if (std::strcmp(logged, key) == 0)
        return;
    std::snprintf(logged, sizeof(logged), "%s", key);

    char message[160];
    std::snprintf(message, sizeof(message), "Driving Overhaul: hood camera %s",
                  detail);
    logLine(message);
}

// Which skeleton the vehicle has decides the mount table: a two-wheeler carries
// bars and forks where a car carries a bonnet. Resolved once per camera
// activation (the answer cannot change while the camera is on this vehicle) and
// logged, because a silent fallback to the car table looks exactly like a bike
// whose bones are named differently.
static bool twoWheelerSkeleton(Entity vehicle) {
    for (int i = 0; i < drivingoverhaul::kBikeMarkerCount; ++i) {
        const int bone = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(
            vehicle,
            static_cast<int>(
                drivingoverhaul::joaat(drivingoverhaul::kBikeMarkers[i])));
        if (bone < 0)
            continue;
        char detail[96];
        std::snprintf(detail, sizeof(detail),
                      "two-wheeler skeleton (marker bone %s); mounting on the "
                      "screen/bars/forks table",
                      drivingoverhaul::kBikeMarkers[i]);
        logHoodPlacement("bike", detail);
        return true;
    }
    logHoodPlacement("car", "car skeleton; mounting on the lid table");
    return false;
}

// Dev mode only: one line per candidate bone, so a single drive on an unknown
// model names the mount instead of the next build being another guess. Runs once
// per camera activation (18 bone lookups), never per frame.
static void logHoodBoneProbe(Entity vehicle) {
    if (!g_devMode.load(std::memory_order_relaxed))
        return;
    const Vector3 forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
    const Vector3 centre = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);

    const drivingoverhaul::HoodBoneTable tables[] = {
        drivingoverhaul::hoodBoneTable(false),
        drivingoverhaul::hoodBoneTable(true)};
    for (const drivingoverhaul::HoodBoneTable& table : tables) {
        for (int i = 0; i < table.count; ++i) {
            const char* name = table.bones[i].name;
            const int bone = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(
                vehicle, static_cast<int>(drivingoverhaul::joaat(name)));
            char message[192];
            if (bone < 0) {
                std::snprintf(message, sizeof(message),
                              "Driving Overhaul: hood camera probe: %s missing",
                              name);
            } else {
                const Vector3 position =
                    ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(vehicle, bone);
                std::snprintf(
                    message, sizeof(message),
                    "Driving Overhaul: hood camera probe: %s at %+.2f m forward, "
                    "%+.2f m up",
                    name,
                    drivingoverhaul::longitudinalOffset(position, centre, forward),
                    position.z - centre.z);
            }
            logLine(message);
        }
    }
}

// Logs the mount and returns the bone index the camera will follow, or -1 when
// this model has no usable bone for that end and the fixed offset must be used.
// Called once per activation: re-resolving every frame was both the expensive
// part of the per-frame work and a visible bug, because a single name lookup
// coming back empty under load dropped the view onto the fixed offset for a
// frame, which reads in game as the hood camera breaking and coming back.
static int resolveMount(Entity vehicle, bool rear) {
    const Vector3 forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
    const Vector3 centre = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);

    // The same skeleton names serve both ends: which of them is a lid depends on
    // where the engine is, so each end is resolved by where the bone sits relative
    // to the centre. A two-wheeler gets its own table instead (screen, bars, fork
    // tops), decided once when the camera starts.
    const drivingoverhaul::HoodBoneTable mount =
        rear ? drivingoverhaul::HoodBoneTable{drivingoverhaul::kRearBones,
                                              drivingoverhaul::kRearBoneCount}
             : drivingoverhaul::hoodBoneTable(g_hoodCamBike);

    drivingoverhaul::HoodBoneSample samples[drivingoverhaul::kBoneTableCapacity];
    int sampleCount = 0;
    for (int i = 0; i < mount.count; ++i) {
        const auto& candidate = mount.bones[i];
        const int bone = ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(
            vehicle, static_cast<int>(drivingoverhaul::joaat(candidate.name)));
        if (bone < 0)
            continue;
        samples[sampleCount] = drivingoverhaul::HoodBoneSample{
            candidate.name, candidate.mustBeForward,
            ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(vehicle, bone)};
        ++sampleCount;
    }

    const int chosen = rear ? drivingoverhaul::chooseRearBone(
                                  samples, sampleCount, centre, forward)
                            : drivingoverhaul::chooseHoodBone(
                                  samples, sampleCount, centre, forward);

    if (chosen < 0) {
        // Fallback for models without a usable bone at this end.
        if (rear) {
            logHoodPlacement("rear:none", "rear mount bone missing; using the "
                                          "fixed offset behind the vehicle");
        } else {
            logHoodPlacement("none", "no front mount bone; using the fixed "
                                     "offset");
        }
        return -1;
    }

    // Logged once per bone so a drive names the mount.
    char detail[96];
    std::snprintf(
        detail, sizeof(detail), "%s bone %s (%+.2f m from centre)",
        rear ? "rear" : "hood", samples[chosen].name,
        drivingoverhaul::longitudinalOffset(samples[chosen].position, centre,
                                            forward));
    logHoodPlacement(samples[chosen].name, detail);

    return ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME(
        vehicle,
        static_cast<int>(drivingoverhaul::joaat(samples[chosen].name)));
}

// The car's own size, measured once when a first-person view starts: the longest
// side of the model's box is its length, whichever axis this build calls forward.
// Used only by the look-back, to put the eye behind the rear window of whatever
// body this is instead of at one distance that only suits a saloon.
static float measureBodyLength(Entity vehicle) {
    alignas(16) float low[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    alignas(16) float high[4] = {0.0f, 0.0f, 0.0f, 0.0f};
    const std::uint32_t model = ENTITY::GET_ENTITY_MODEL(vehicle);
    if (model == 0)
        return 4.4f;
    MISC::GET_MODEL_DIMENSIONS(model, reinterpret_cast<Any>(&low[0]),
                               reinterpret_cast<Any>(&high[0]));
    const float x = std::fabs(high[0] - low[0]);
    const float y = std::fabs(high[1] - low[1]);
    const float z = std::fabs(high[2] - low[2]);
    const float longest = x > y ? (x > z ? x : z) : (y > z ? y : z);
    // A car is between 2 m and 12 m long: anything else is the native not
    // answering, and a guessed 4.4 m beats a camera thrown across the map.
    return longest > 2.0f && longest < 12.0f ? longest : 4.4f;
}

// Per-frame placement from the bone resolved at activation. Two natives per tick
// (forward vector and the bone's world position) instead of a whole table's worth
// of name lookups, which is what the plugin's frame budget affords at 20 fps.
Vector3 hoodCamPosition(Entity vehicle, bool rear) {
    const VehicleFrame frame = readVehicleFrame(vehicle);
    const Vector3 forward = frame.forward;
    const Vector3 centre = frame.centre;
    const Vector3 right{forward.y, -forward.x, 0.0f};
    // This car's saved placement when it has one, the built-in or global one
    // otherwise: a model nobody has tuned behaves as it always did.
    const drivingoverhaul::CameraOffsets fallback =
        drivingoverhaul::defaultPlacement(
            g_hoodCamKind,
            drivingoverhaul::CameraOffsets{g_hoodOffsetForward.load(),
                                           g_hoodOffsetSide.load(),
                                           g_hoodOffsetUp.load()},
            g_followDistance.load(std::memory_order_relaxed));
    const drivingoverhaul::CameraOffsets placement =
        drivingoverhaul::cameraOffsetsFor(g_cameraBook, g_hoodCamModel,
                                          g_hoodCamKind, fallback);
    const float forwardOffset = placement.forward;
    const float sideOffset = placement.side;
    const float upOffset = placement.up;

    // The offsets push the mount away from the centre, so the forward key moves
    // the hood camera onwards and the rear camera further back.
    const float alongCentre = rear ? -forwardOffset : forwardOffset;

    // The chase view hangs off the heading in the world: it must not inherit the
    // body's pitch and roll, or every bump would move the whole picture and the
    // car would swim inside the frame.
    if (g_hoodCamKind == drivingoverhaul::kCameraFollow) {
        // Looking back turns the view, it does not move the camera to the other
        // side of the car: the chase view keeps its place behind the boot.
        //
        // The distance is measured from the car's tail, so a long saloon and a
        // short hatchback both get a camera the same way behind their rear end.
        // The height is measured from the car's centre line, because the tail
        // bone sits low on most models and a height off that would ride the
        // bumper.
        // The tail was measured once at activation, in the car's own frame, so no
        // reading of it happens per frame and none can fail. A model with no tail
        // bone (a bike, a plane) measures zero and the view hangs off the middle.
        const float along = g_followTailAlong + placement.forward;
        const float side = g_followTailSide + placement.side;
        const Vector3 target{centre.x + forward.x * along + right.x * side,
                             centre.y + forward.y * along + right.y * side,
                             centre.z + placement.up};
        if (!g_followSmoothedValid) {
            g_followSmoothed = target;
            g_followSmoothedValid = true;
            return target;
        }
        // Half the distance each tick: stiff enough to sit behind the car, soft
        // enough that a missing tick is a nudge instead of a jump.
        const Vector3 eased{g_followSmoothed.x + (target.x - g_followSmoothed.x) * 0.5f,
                            g_followSmoothed.y + (target.y - g_followSmoothed.y) * 0.5f,
                            g_followSmoothed.z + (target.z - g_followSmoothed.z) * 0.5f};
        g_followSmoothed = eased;
        return eased;
    }

    // The seat and interior views sit at their offset from the vehicle centre, and
    // that offset rides the body: the suspension's pitch and the car's roll move
    // the eye with the chassis instead of leaving it on the road's plane.
    if (g_hoodCamKind != drivingoverhaul::kCameraHood) {
        // Looking back from a first-person view means turning round behind the
        // rear window, not pivoting in the seat: the eye moves to the glass and
        // the half turn in hoodCamRotation does the rest.
        const drivingoverhaul::CameraOffsets view =
            rear && drivingoverhaul::lookBackMovesEye(g_vehicleKind)
                ? drivingoverhaul::rearWindowPlacement(placement,
                                                       g_hoodCamBodyLength)
                : placement;
        const Vector3 rotation = ENTITY::GET_ENTITY_ROTATION(vehicle, 2);
        const drivingoverhaul::CameraOffsets riding =
            drivingoverhaul::followBody(view, rotation.x, rotation.y);
        return Vector3{
            centre.x + forward.x * riding.forward + right.x * riding.side,
            centre.y + forward.y * riding.forward + right.y * riding.side,
            centre.z + riding.up};
    }

    // A plane, a helicopter and a boat have no bonnet or boot bone, so the mount
    // is "ahead of the driver's own seat": the nose or the bow, lower than the eye
    // and on the centreline. The seat placement is used as the anchor because it
    // is the one point every one of them has.
    if (g_vehicleKind == drivingoverhaul::kVehicleKindPlane ||
        g_vehicleKind == drivingoverhaul::kVehicleKindHeli ||
        g_vehicleKind == drivingoverhaul::kVehicleKindBoat) {
        const drivingoverhaul::CameraOffsets eye =
            drivingoverhaul::cameraOffsetsFor(
                g_cameraBook, g_hoodCamModel,
                drivingoverhaul::kCameraSeat,
                drivingoverhaul::kSeatDefaults);
        const drivingoverhaul::CameraOffsets mount =
            drivingoverhaul::noseMountPlacement(eye, g_vehicleKind,
                                                g_hoodCamBodyLength);
        const Vector3 rotation = ENTITY::GET_ENTITY_ROTATION(vehicle, 2);
        const drivingoverhaul::CameraOffsets riding =
            drivingoverhaul::followBody(mount, rotation.x, rotation.y);
        return Vector3{
            centre.x + forward.x * riding.forward + right.x * riding.side,
            centre.y + forward.y * riding.forward + right.y * riding.side,
            centre.z + riding.up};
    }

    const int bone = rear ? g_hoodCamRearBone : g_hoodCamFrontBone;
    if (bone >= 0) {
        const Vector3 mount =
            ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(vehicle, bone);
        // A bone without a position yet reads as the origin; using it would
        // throw the view across the map for that frame, so the fixed offset
        // covers it instead.
        if (std::fabs(mount.x) + std::fabs(mount.y) + std::fabs(mount.z) >
            0.001f) {
            return Vector3{
                mount.x + forward.x * alongCentre + right.x * sideOffset,
                mount.y + forward.y * alongCentre + right.y * sideOffset,
                mount.z + upOffset};
        }
    }

    ++g_hoodCamFallbacks;
    // Fixed offset for models without a usable bone. The configured offsets are
    // applied to this base too, so dev mode still has an effect.
    const auto setup = drivingoverhaul::hoodCamSetup();
    const float along = setup.offset.y + alongCentre;
    return Vector3{centre.x + forward.x * along + right.x * sideOffset,
                   centre.y + forward.y * along + right.y * sideOffset,
                   centre.z + setup.offset.z + upOffset};
}

CameraKind hoodCamKind() {
    return g_hoodCamKind;
}

unsigned long long hoodCamSwitches() {
    return g_hoodCamSwitches;
}

unsigned hoodCamHandBacks() {
    return g_hoodCamReasserts;
}

unsigned hoodCamFilteredFrames() {
    return g_filteredFrames;
}

void setGameFirstPersonMode(bool on) {
    setGameFirstPerson(on);
}

bool gameFirstPersonMode() {
    return gameFirstPersonSet;
}

std::uint32_t hoodCamModel() {
    return g_hoodCamModel;
}

bool cameraNativesAvailable() {
    static const bool available = nativeExists(0x15B993B9A8320786ull) != 0 &&
                                  nativeExists(0x9EC7FF3778D6A435ull) != 0 &&
                                  nativeExists(0x611B6219061182BEull) != 0 &&
                                  nativeExists(0xF52878E69C20597Eull) != 0 &&
                                  nativeExists(0x1B6BD1B0CCD7EE98ull) != 0 &&
                                  nativeExists(0x2802AEBAB1981F49ull) != 0;
    return available;
}

// The seat and interior views start from the driver rather than from a number
// picked on one car: the seated ped's head, expressed in the vehicle's own frame,
// is the one anchor every model has - right-hand drive, a truck's high cab, a
// bike, a body this mod has never seen. Runs once per activation, while the head
// is still at full size (the seat view scales it out of the way afterwards), and
// only for a model with nothing saved: a placement the driver tuned always wins.
// The result is written to the camera book, so dev-mode nudges start from it and
// the ini remembers it.
static bool autoPlaceCamera(Entity vehicle, CameraKind kind,
                            drivingoverhaul::CameraOffsets* placed) {
    const drivingoverhaul::CameraProfile* profile =
        drivingoverhaul::cameraProfile(g_cameraBook, g_hoodCamModel);
    if (profile != nullptr && profile->has[kind])
        return false;

    const Entity ped = PLAYER::PLAYER_PED_ID();
    if (!ped.valid())
        return false;
    // The index, not the tag: the world-position native takes what
    // GET_PED_BONE_INDEX answers, which is what the bone table resolution above
    // also hands it.
    const int headIndex = PED::GET_PED_BONE_INDEX(
        ped, static_cast<int>(drivingoverhaul::joaat("SKEL_Head")));
    if (headIndex <= 0)
        return false;

    const Vector3 eye = ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(ped, headIndex);
    const Vector3 centre = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);
    const Vector3 forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
    const Vector3 right{forward.y, -forward.x, 0.0f};
    const Vector3 delta{eye.x - centre.x, eye.y - centre.y, eye.z - centre.z};

    const drivingoverhaul::CameraAnchor anchor{
        delta.x * forward.x + delta.y * forward.y,
        delta.x * right.x + delta.y * right.y, delta.z};
    if (!drivingoverhaul::anchorIsPlausible(anchor)) {
        logLine("Driving Overhaul: camera: the ped's head is not in this car; "
                "keeping the default placement");
        return false;
    }

    const drivingoverhaul::CameraOffsets value =
        drivingoverhaul::anchorPlacement(kind, anchor);
    if (drivingoverhaul::setCameraOffsets(g_cameraBook, g_hoodCamModel, kind,
                                          value))
        return false;
    g_configDirty.store(true);
    *placed = value;
    return true;
}

bool startHoodCam(Entity vehicle, CameraKind kind) {
    if (!cameraNativesAvailable()) {
        logLine("Driving Overhaul: camera natives unavailable; hood camera "
                "disabled");
        return false;
    }
    if (!vehicle.valid() || !ENTITY::DOES_ENTITY_EXIST(vehicle))
        return false;

    g_hoodCamKind = kind;
    ++g_hoodCamSwitches;

    // The seat view has no bone to hang from: it is the vehicle centre plus the
    // model's saved seat placement, which is the one thing every model shares.
    // A hood view keeps the bone hunt, the bike table and the probe.
    g_hoodCamModel = ENTITY::GET_ENTITY_MODEL(vehicle);
    // What this is: a car or bike have bone tables, a plane, helicopter or boat
    // have neither and are placed from the driver's seat instead.
    g_vehicleKind = drivingoverhaul::vehicleKindFrom(
        VEHICLE::IS_THIS_MODEL_A_BOAT(g_hoodCamModel) != 0,
        VEHICLE::IS_THIS_MODEL_A_PLANE(g_hoodCamModel) != 0,
        VEHICLE::IS_THIS_MODEL_A_HELI(g_hoodCamModel) != 0,
        static_cast<int>(VEHICLE::GET_VEHICLE_CLASS(vehicle)));

    // The look-back and the nose mount are both shares of this body's length,
    // so measure it once here rather than every frame the stick is held.
    g_hoodCamBodyLength = measureBodyLength(vehicle);
    {
        char body[160];
        std::snprintf(body, sizeof(body),
                      "Driving Overhaul: %s (body %.1f m): %s",
                      drivingoverhaul::vehicleKindName(g_vehicleKind),
                      g_hoodCamBodyLength,
                      g_vehicleKind == drivingoverhaul::kVehicleKindCar ||
                              g_vehicleKind == drivingoverhaul::kVehicleKindBike
                          ? "bone mounts"
                          : "outside view on the nose");
        logLine(body);
    }
    if (kind != kCameraHood) {
    }
    if (kind == kCameraHood) {
        g_hoodCamBike = g_vehicleKind == drivingoverhaul::kVehicleKindBike &&
                        twoWheelerSkeleton(vehicle);
        logHoodBoneProbe(vehicle);
    } else {
        g_hoodCamBike = false;
    }

    {
        // The seat and interior views anchor on the driver before anything is
        // hidden or logged, so a model nobody has tuned opens near its own seat
        // instead of at the default for a different car.
        bool autoPlaced = false;
        drivingoverhaul::CameraOffsets anchored{};
        if (kind != kCameraHood)
            autoPlaced = kind != kCameraFollow &&
                         autoPlaceCamera(vehicle, kind, &anchored);

        const drivingoverhaul::CameraProfile* profile =
            drivingoverhaul::cameraProfile(g_cameraBook, g_hoodCamModel);
        const char* which = drivingoverhaul::cameraKindName(kind);
        char message[192];
        if (kind == kCameraFollow) {
        char tail[128];
        std::snprintf(tail, sizeof(tail),
                      "Driving Overhaul: follow camera: tail %s (%.2f m back of "
                      "centre)",
                      g_followTailKnown ? "measured" : "not found, using the centre",
                      -g_followTailAlong);
        logLine(tail);
    }
    if (autoPlaced) {
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: %s camera: auto placement for "
                          "model 0x%08X, anchored on the driver (%.2f, %.2f, "
                          "%.2f)",
                          which, g_hoodCamModel, anchored.forward,
                          anchored.side, anchored.up);
        } else if (profile != nullptr && profile->has[kind]) {
            const drivingoverhaul::CameraOffsets& saved = profile->offsets[kind];
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: %s camera: saved placement for "
                          "model 0x%08X (%.2f, %.2f, %.2f)",
                          which, g_hoodCamModel, saved.forward, saved.side,
                          saved.up);
        } else {
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: %s camera: default placement for "
                          "model 0x%08X",
                          which, g_hoodCamModel);
        }
        logLine(message);
    }
    if (kind == kCameraSeat || kind == kCameraInterior) {
        // Both inside views need the game's own first-person mode: that is what
        // draws the dashboard - the dials and the displays are interior parts the
        // game only renders from inside - and what hides the head.
        setGameFirstPerson(true);
        // Only the seat view scales the head bone as well: its eye is where the
        // head is, so the braking animation would bring it into the lens. The
        // interior view sits across the cabin from it and leaves the head alone.
        if (kind == kCameraSeat)
            hideHead(PLAYER::PLAYER_PED_ID(), true);
        const char* which = kind == kCameraSeat ? "seat" : "interior";
        char message[176];
        std::snprintf(message, sizeof(message),
                      gameFirstPersonSet
                          ? "Driving Overhaul: %s camera: first-person on, "
                            "dials render, head left to the game"
                          : "Driving Overhaul: %s camera: this loader has no "
                            "first-person switch; the dials stay off",
                      which);
        logLine(message);
    } else if (gameFirstPersonSet) {
        setGameFirstPerson(false);
    }

    g_hoodCamFrontBone = kind == kCameraHood ? resolveMount(vehicle, false) : -1;
    // The chase view hangs off the car's tail, and the rear bone is exactly that:
    // the same lookup the look-back view uses, so a model whose tail bone has a
    // surprising name is already covered by the log line it writes.
    g_hoodCamRearBone =
        kind == kCameraHood || kind == kCameraFollow ? resolveMount(vehicle, true)
                                                     : -1;
    g_followTailKnown = false;
    g_followSmoothedValid = false;
    g_followTailAlong = 0.0f;
    g_followTailSide = 0.0f;
    if (kind == kCameraFollow && g_hoodCamRearBone >= 0) {
        const Vector3 bone =
            ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(vehicle, g_hoodCamRearBone);
        if (std::fabs(bone.x) + std::fabs(bone.y) + std::fabs(bone.z) > 0.001f) {
            const Vector3 centre = ENTITY::GET_ENTITY_COORDS(vehicle, TRUE);
            const Vector3 forward = ENTITY::GET_ENTITY_FORWARD_VECTOR(vehicle);
            const Vector3 right{forward.y, -forward.x, 0.0f};
            const Vector3 fromCentre{bone.x - centre.x, bone.y - centre.y, 0.0f};
            g_followTailAlong = fromCentre.x * forward.x + fromCentre.y * forward.y;
            g_followTailSide = fromCentre.x * right.x + fromCentre.y * right.y;
            g_followTailKnown = true;
        }
    }

    const char* candidates[] = {"DEFAULT_SCRIPTED_CAMERA",
                                "DEFAULT_SCRIPTED_FLY_CAMERA"};
    const auto setup = drivingoverhaul::hoodCamSetup();

    for (const char* name : candidates) {
        const int cam = CAM::CREATE_CAMERA(drivingoverhaul::joaat(name), FALSE);
        if (cam < 0)
            continue;

        CAM::SET_CAM_COORD(cam, hoodCamPosition(vehicle, false), FALSE);
        CAM::SET_CAM_ROT(cam, ENTITY::GET_ENTITY_ROTATION(vehicle, 2), 2,
                         FALSE);
        CAM::SET_CAM_FOV(cam, setup.fov);
        CAM::SET_CAM_ACTIVE(cam, TRUE);
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);

        // A bad camera hash returns a handle that never renders, so the camera is
        // given a window and then rejected rather than left as a black screen.
        // The window is walked in short steps, re-placing the camera each one:
        // a single long wait leaves the view behind the car and then snaps it
        // forward when the fibre resumes, which reads as a broken switch.
        BOOL rendering = FALSE;
        for (int step = 0; step < 8 && !rendering; ++step) {
            CAM::SET_CAM_COORD(cam, hoodCamPosition(vehicle, false), FALSE);
            CAM::SET_CAM_ROT(cam, ENTITY::GET_ENTITY_ROTATION(vehicle, 2), 2, FALSE);
            WAIT(50);
            rendering = CAM::IS_CAM_RENDERING(cam);
        }
        if (rendering) {
            g_hoodCam = cam;
            g_hoodCamActive = true;
            g_hoodCamVehicle = vehicle;
            // The placement calls made while setting the camera up are not
            // per-frame fallbacks; start the counters clean.
            g_hoodCamTicks = 0;
            g_hoodCamSkips = 0;
            g_hoodCamFallbacks = 0;
            g_hoodCamReasserts = 0;
            g_hoodCamLastReportMs = 0;
            g_hoodCamLeftAtMs = 0;
            return true;
        }

        CAM::SET_CAM_ACTIVE(cam, FALSE);
        CAM::DESTROY_CAM(cam, FALSE);
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    }

    return false;
}

// The camera dies with the car it belongs to: leaving it active on a vehicle that
// no longer exists leaves the player without a gameplay camera.
void keepHoodCam(Entity vehicle, bool seated) {
    if (g_hoodCam < 0 && !g_hoodCamActive)
        return;

    const bool stillIn =
        seated && vehicle.valid() && g_hoodCamVehicle == vehicle &&
        ENTITY::DOES_ENTITY_EXIST(vehicle);
    if (stillIn) {
        g_hoodCamLeftAtMs = 0;
        return;
    }

    // A low frame rate delivers a stray "not seated" frame now and then (the ped
    // state natives flap under load), and one frame is not a player getting out.
    // The camera only goes when the verdict has held for the grace period.
    const unsigned long long now = GetTickCount64();
    if (g_hoodCamLeftAtMs == 0) {
        g_hoodCamLeftAtMs = now;
        return;
    }
    if (now - g_hoodCamLeftAtMs < drivingoverhaul::kHoodCamLeaveGraceMs)
        return;

    // Why the camera went away: a hood view that vanishes mid-drive is one of
    // these, and the numbers name it.
    char message[160];
    std::snprintf(message, sizeof(message),
                  "Driving Overhaul: hood camera off: seated=%d valid=%d "
                  "exists=%d same=%d",
                  seated ? 1 : 0, vehicle.valid() ? 1 : 0,
                  ENTITY::DOES_ENTITY_EXIST(vehicle) ? 1 : 0,
                  (g_hoodCamVehicle == vehicle) ? 1 : 0);
    logLine(message);
    stopHoodCam();
}

// Per-frame follow. A bone's world position does not follow the car's rotation,
// so both position and rotation are written every tick while the camera is live.
void updateHoodCam(Entity vehicle, bool lookBack, float yawTarget) {
    if (g_hoodCam < 0 || !g_hoodCamActive)
        return;
    // The camera follows the vehicle it was started on: a frame where the shell
    // cannot name the player's vehicle is not a reason to leave the view behind.
    Entity follow = vehicle;
    if (!follow.valid() || !ENTITY::DOES_ENTITY_EXIST(follow))
        follow = g_hoodCamVehicle;
    if (!(g_hoodCamVehicle == follow) ||
        !ENTITY::DOES_ENTITY_EXIST(follow)) {
        ++g_hoodCamSkips;
        return;
    }

    // A script camera does not survive a frame where the game hands the view back
    // (it happens under load and on some vehicle transitions), and re-asking only
    // after it has lapsed leaves one frame of the game's own camera showing. So the
    // camera is asserted every frame, which costs two calls, and the hand-backs are
    // counted so a flicker can still be pinned on the game rather than on us.
    if (!CAM::IS_CAM_RENDERING(g_hoodCam))
        ++g_hoodCamReasserts;
    CAM::SET_CAM_ACTIVE(g_hoodCam, TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);

    const unsigned long long now = GetTickCount64();
    const float dt =
        panLastMs == 0 ? 0.016f : static_cast<float>(now - panLastMs) / 1000.0f;
    panLastMs = now;
    panYaw = drivingoverhaul::hoodCamPanStep(panYaw, yawTarget, dt);

    CAM::SET_CAM_COORD(g_hoodCam, hoodCamPosition(follow, lookBack), FALSE);
    // The chase view copies the heading and nothing else: inheriting the body's
    // roll would tilt the horizon with the suspension.
    static Vector3 lastRotation{};
    static bool haveRotation = false;
    static Entity rotationVehicle{};
    Vector3 rotationSource = ENTITY::GET_ENTITY_ROTATION(follow, 2);
    if (!(rotationVehicle == follow)) {
        rotationVehicle = follow;
        haveRotation = false;
    }
    {
        // A heading that turns further in one frame than a car can is a bad read,
        // not a corner: keeping the last one stops a one-frame spin.
        const float jump =
            std::fmax(std::fmax(std::fabs(rotationSource.x - lastRotation.x),
                                std::fabs(rotationSource.y - lastRotation.y)),
                      std::fabs(rotationSource.z - lastRotation.z));
        if (haveRotation && jump > 45.0f) {
            ++g_filteredFrames;
            rotationSource = lastRotation;
        } else {
            lastRotation = rotationSource;
            haveRotation = true;
        }
    }
    if (g_hoodCamKind == drivingoverhaul::kCameraFollow)
        rotationSource = Vector3{0.0f, 0.0f, rotationSource.z};
    const drivingoverhaul::HoodCamRotation rotation =
        drivingoverhaul::hoodCamRotation(rotationSource, lookBack, panYaw);
    CAM::SET_CAM_ROT(g_hoodCam,
                     Vector3{rotation.pitch, rotation.roll, rotation.yaw}, 2,
                     FALSE);
    ++g_hoodCamTicks;

    // Two-second summary, only when something actually went wrong: a drive then
    // reports how many ticks arrived (compare with the frame rate), how many were
    // skipped on a vehicle mismatch, how many frames fell back to the fixed
    // offset, and how many times the game took the view back.
    if (g_hoodCamLastReportMs == 0)
        g_hoodCamLastReportMs = now;
    if (now - g_hoodCamLastReportMs >= 2000) {
        if (g_hoodCamSkips > 0 || g_hoodCamFallbacks > 0 ||
            g_hoodCamReasserts > 0) {
            char message[192];
            std::snprintf(message, sizeof(message),
                          "Driving Overhaul: hood camera %u ticks, %u skipped, "
                          "%u fixed-offset frames, %u re-asserts in 2 s",
                          g_hoodCamTicks, g_hoodCamSkips, g_hoodCamFallbacks,
                          g_hoodCamReasserts);
            logLine(message);
        }
        g_hoodCamTicks = 0;
        g_hoodCamSkips = 0;
        g_hoodCamFallbacks = 0;
        g_hoodCamReasserts = 0;
        g_hoodCamLastReportMs = now;
    }
}

}  // namespace drivingoverhaul
