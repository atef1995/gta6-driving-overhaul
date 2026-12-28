#include "vehicle_probe.h"

#include "natives.h"
#include "vicehook_exports.h"

#include <cmath>
#include <cstring>

// Vehicle reads and input overrides, in one place so the assist, brake, telemetry
// and camera modules cannot disagree about which native or field answers.
namespace drivingoverhaul {

typedef BOOL (*GameFieldGetFn)(Entity, const char*, double*);

GameFieldGetFn gameFieldGetProc() {
    static GameFieldGetFn proc = []() -> GameFieldGetFn {
        HMODULE module = GetModuleHandleW(L"ViceHook.dll");
        if (module == nullptr)
            return nullptr;
        return reinterpret_cast<GameFieldGetFn>(
            GetProcAddress(module, "gameFieldGet"));
    }();
    return proc;
}

bool readVehicleField(Entity vehicle, const char* name, float& out) {
    const GameFieldGetFn proc = gameFieldGetProc();
    if (proc == nullptr)
        return false;
    double value = 0.0;
    if (!proc(vehicle, name, &value))
        return false;
    out = static_cast<float>(value);
    return true;
}

// VISE 1.0.2.1 research (docs/re-deep/vehicles-driving-traffic-1.0.2.1.md):
// setting a driver's control input directly. Held every frame, the written
// value replaces the pad's, so the limiter can dip the throttle while the
// driver still has RT down. The keys are the same ones vehicleControl() reads:
// brake 0x0E83633C, throttle 0xEA0151DC.
bool setVehicleControlInput(Entity vehicle, std::uint32_t key, float value) {
    static const bool available = nativeExists(0x67ECBD982B3D09A5ull) != 0;
    if (!available)
        return false;
    vh::invoke<void>(0x67ECBD982B3D09A5ull, vehicle, key, value, 0);
    return true;
}

bool setVehicleControlOverride(Entity vehicle, bool on) {
    static const bool available = nativeExists(0x25E1A7CCE49C0CF5ull) != 0;
    if (!available)
        return false;
    vh::invoke<void>(0x25E1A7CCE49C0CF5ull, vehicle, on ? TRUE : FALSE);
    return true;
}

// VISE 1.0.2.1 research: VEHICLE::_GET_VEHICLE_WHEEL_TRACTION. The SDK does
// not name it; it takes an entity and returns a float. Its exact range is
// calibrated in-game before the value is trusted (see assists.h).
float wheelTraction(Entity vehicle) {
    static const bool available = nativeExists(0x44D7211106D733B8ull) != 0;
    if (!available)
        return NAN;
    return vh::invoke<float>(0x44D7211106D733B8ull, vehicle);
}

// The loader's per-instance handling record. vehicleHandlingSet/Get arrived in
// ViceHook 0.22 and the chassis fields (low-speed traction loss among them) in
// 0.29.2, so both are resolved by name and are simply absent on an older
// loader: the launch then behaves exactly as it did before.
typedef BOOL (*HandlingGetFn)(Entity, std::uint32_t, float*);
typedef BOOL (*HandlingSetFn)(Entity, std::uint32_t, float);

HandlingGetFn handlingGetProc() {
    static HandlingGetFn proc =
        viceHookExport<HandlingGetFn>("vehicleHandlingGet");
    return proc;
}

HandlingSetFn handlingSetProc() {
    static HandlingSetFn proc =
        viceHookExport<HandlingSetFn>("vehicleHandlingSet");
    return proc;
}

bool readVehicleHandlingField(Entity vehicle, std::uint32_t field, float& out) {
    const HandlingGetFn proc = handlingGetProc();
    if (proc == nullptr || !vehicle.valid())
        return false;
    float value = 0.0f;
    if (!proc(vehicle, field, &value) || !std::isfinite(value))
        return false;
    out = value;
    return true;
}

bool writeVehicleHandlingField(Entity vehicle, std::uint32_t field,
                               float value) {
    const HandlingSetFn proc = handlingSetProc();
    if (proc == nullptr || !vehicle.valid() || !std::isfinite(value))
        return false;
    return proc(vehicle, field, value) != 0;
}

// The loader's per-wheel record. vehicleWheels arrived in ViceHook 0.29.2, so
// it is resolved by name: an older loader reports no wheels and the rpm/speed
// differential stays the only signal.
typedef int (*VehicleWheelsFn)(Entity, void*, int);

// ViceHook's own VhWheel, spelled out so this file does not depend on the SDK
// version it was built against (the struct is append-only, this is its shape).
struct VhWheelRaw {
    float radius;
    float rotationSpeed;
    float load;
    float driveShare;
    std::uint32_t driven;
};

int readVehicleWheels(Entity vehicle, WheelSample* out, int cap) {
    static VehicleWheelsFn proc =
        viceHookExport<VehicleWheelsFn>("vehicleWheels");
    if (proc == nullptr || out == nullptr || cap <= 0 || !vehicle.valid())
        return 0;
    const int room = cap < kWheelSlipMaxWheels ? cap : kWheelSlipMaxWheels;
    VhWheelRaw raw[kWheelSlipMaxWheels] = {};
    const int count = proc(vehicle, raw, room);
    if (count <= 0)
        return 0;
    const int wheels = count < room ? count : room;
    for (int i = 0; i < wheels; ++i) {
        out[i].radius = raw[i].radius;
        out[i].rotationSpeed = raw[i].rotationSpeed;
        out[i].driven = raw[i].driven != 0;
    }
    return wheels;
}

bool handlingFieldsAvailable() {
    return handlingGetProc() != nullptr && handlingSetProc() != nullptr;
}

// gameState arrived in ViceHook 0.32.0. A loader without it reports 0, which
// reads as "driving", so nothing is hidden that used to be shown.
typedef std::uint32_t (*GameStateFn)(std::uint32_t*);
typedef BOOL (*PhoneScreenOpenFn)();

std::uint32_t gameStateNow() {
    static GameStateFn proc = viceHookExport<GameStateFn>("gameState");
    if (proc == nullptr)
        return 0;
    // gameState only reports PHONE from the first time the phone has been seen
    // after phoneScreenOpen has been called: until then the phone is invisible
    // to it. Arm the watch on the first read (0.24+), once.
    static bool phoneWatchArmed = false;
    if (!phoneWatchArmed) {
        phoneWatchArmed = true;
        if (PhoneScreenOpenFn phone =
                viceHookExport<PhoneScreenOpenFn>("phoneScreenOpen"))
            phone();
    }
    return proc(nullptr);
}

// GET_ENTITY_SPEED_VECTOR. The generated wrapper types the first parameter as
// a Vector3 by mistake; call the native by id with the entity instead.
Vector3 speedVector(Entity vehicle) {
    static const bool available = nativeExists(0x95BE623A0D24F67Eull) != 0;
    if (!available)
        return Vector3{};
    return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, vehicle, FALSE);
}

// VISE 1.0.2.1 research: VEHICLE::_TRY_GET_VEHICLE_CONTROL_INPUT_VALUE.
// The throttle key is 0xEA0151DC; the brake trigger reads as negative.
// This works for keyboard and pad drivers and does not depend on ViceHook's
// getPadState bridge, which some VISE builds do not populate.
float vehicleControl(Entity vehicle, std::uint32_t key) {
    static const bool available = nativeExists(0x2FB102F52A8CC950ull) != 0;
    if (!available)
        return NAN;
    float value = 0.0f;
    const BOOL ok = vh::invoke<BOOL>(0x2FB102F52A8CC950ull, vehicle, key,
                                     reinterpret_cast<std::uint64_t>(&value));
    if (!ok || !std::isfinite(value))
        return NAN;
    return value;
}

float vehicleThrottle(Entity vehicle) {
    const float value = vehicleControl(vehicle, 0xEA0151DCu);
    return std::isfinite(value) ? std::fmax(value, 0.0f) : NAN;
}

float vehicleBrake(Entity vehicle) {
    const float value = vehicleControl(vehicle, 0x0E83633Cu);
    return std::isfinite(value) ? std::fmax(value, 0.0f) : NAN;
}

float vehicleHandbrake(Entity vehicle) {
    const float value = vehicleControl(vehicle, 0x281E61A5u);
    return std::isfinite(value) ? std::fmax(value, 0.0f) : NAN;
}

float vehicleSteering(Entity vehicle) {
    static const bool available = nativeExists(0x44C7D18B3358FD04ull) != 0;
    if (!available || !VEHICLE::GET_PED_IN_VEHICLE_SEAT(vehicle, -1).valid())
        return NAN;
    return vh::invoke<float>(0x44C7D18B3358FD04ull, vehicle);
}


}  // namespace drivingoverhaul
