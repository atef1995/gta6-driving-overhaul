#include "vehicle_probe.h"

#include "natives.h"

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
    static const bool available =
        nativeExists(0x44D7211106D733B8ull) != 0;
    if (!available)
        return NAN;
    return vh::invoke<float>(0x44D7211106D733B8ull, vehicle);
}

// GET_ENTITY_SPEED_VECTOR. The generated wrapper types the first parameter as
// a Vector3 by mistake; call the native by id with the entity instead.
Vector3 speedVector(Entity vehicle) {
    static const bool available =
        nativeExists(0x95BE623A0D24F67Eull) != 0;
    if (!available)
        return Vector3{};
    return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, vehicle, FALSE);
}

// VISE 1.0.2.1 research: VEHICLE::_TRY_GET_VEHICLE_CONTROL_INPUT_VALUE.
// The throttle key is 0xEA0151DC; the brake trigger reads as negative.
// This works for keyboard and pad drivers and does not depend on ViceHook's
// getPadState bridge, which some VISE builds do not populate.
float vehicleControl(Entity vehicle, std::uint32_t key) {
    static const bool available =
        nativeExists(0x2FB102F52A8CC950ull) != 0;
    if (!available)
        return NAN;
    float value = 0.0f;
    const BOOL ok = vh::invoke<BOOL>(
        0x2FB102F52A8CC950ull, vehicle, key,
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
    static const bool available =
        nativeExists(0x44C7D18B3358FD04ull) != 0;
    if (!available || !VEHICLE::GET_PED_IN_VEHICLE_SEAT(vehicle, -1).valid())
        return NAN;
    return vh::invoke<float>(0x44C7D18B3358FD04ull, vehicle);
}



}  // namespace drivingoverhaul
