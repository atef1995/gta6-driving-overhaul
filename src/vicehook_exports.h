#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

#include <cstdint>

namespace drivingoverhaul {

// Overlay entry points ViceHook gained in 0.16. They are resolved at runtime, so
// a loader without them yields a null function pointer: a fallback, never an
// import that stops the plugin loading.
typedef void (*DrawLineFn)(float, float, float, float, float, std::uint32_t);
typedef void (*DrawPolyFn)(const float*, int, std::uint32_t);
typedef void (*DrawTextFontFn)(const char*, float, float, float, std::uint32_t,
                               int, int);

template <typename T> T viceHookExport(const char* name) {
    const HMODULE module = GetModuleHandleW(L"ViceHook.dll");
    if (module == nullptr)
        return nullptr;
    return reinterpret_cast<T>(GetProcAddress(module, name));
}

DrawLineFn drawLineProc();
DrawPolyFn drawPolyProc();
DrawTextFontFn drawTextFontProc();

}  // namespace drivingoverhaul
