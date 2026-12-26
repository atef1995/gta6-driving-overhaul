#pragma once

#include <atomic>
#include <cstddef>
#include <string>

namespace drivingoverhaul {

// One persisted setting: its INI key, where the live value lives, and the range a
// loaded value is clamped to. load and save iterate the same table, so a value
// cannot be written and then not read back — the drift that once rewrote
// hud_style=6 to Bar on every restart.
enum class SettingKind { Float, Integer, Boolean, Text };

struct SettingDescriptor {
    const char* key = "";
    SettingKind kind = SettingKind::Integer;
    // Exactly one of these is non-null, matching `kind`.
    std::atomic<float>* number = nullptr;
    std::atomic<int>* integer = nullptr;
    std::atomic<bool>* flag = nullptr;
    char* text = nullptr;
    std::size_t textSize = 0;
    float numberDefault = 0.0f;
    float numberMin = 0.0f;
    float numberMax = 0.0f;
    int integerDefault = 0;
    int integerMin = 0;
    int integerMax = 0;
    const char* textDefault = "";
};

struct SettingTable {
    const SettingDescriptor* items = nullptr;
    int count = 0;
};

// Builders, so the plugin's table reads as a list of settings instead of a list
// of member orders, and a float can never be pointed at an int.
inline SettingDescriptor numberSetting(const char* key,
                                       std::atomic<float>* target, float fallback,
                                       float low, float high) {
    SettingDescriptor descriptor;
    descriptor.key = key;
    descriptor.kind = SettingKind::Float;
    descriptor.number = target;
    descriptor.numberDefault = fallback;
    descriptor.numberMin = low;
    descriptor.numberMax = high;
    return descriptor;
}

inline SettingDescriptor integerSetting(const char* key,
                                        std::atomic<int>* target, int fallback,
                                        int low, int high) {
    SettingDescriptor descriptor;
    descriptor.key = key;
    descriptor.kind = SettingKind::Integer;
    descriptor.integer = target;
    descriptor.integerDefault = fallback;
    descriptor.integerMin = low;
    descriptor.integerMax = high;
    return descriptor;
}

inline SettingDescriptor boolSetting(const char* key, std::atomic<bool>* target,
                                     bool fallback) {
    SettingDescriptor descriptor;
    descriptor.key = key;
    descriptor.kind = SettingKind::Boolean;
    descriptor.flag = target;
    descriptor.integerDefault = fallback ? 1 : 0;
    descriptor.integerMin = 0;
    descriptor.integerMax = 1;
    return descriptor;
}

inline SettingDescriptor textSetting(const char* key, char* target,
                                     std::size_t size, const char* fallback) {
    SettingDescriptor descriptor;
    descriptor.key = key;
    descriptor.kind = SettingKind::Text;
    descriptor.text = target;
    descriptor.textSize = size;
    descriptor.textDefault = fallback;
    return descriptor;
}

// A key the table does not own. The plugin reports these itself: the dev-mode
// placement keys (dev_<slot>_<axis>_<style>) describe per-slot arrays rather
// than one value, so they stay outside the table.
using SettingUnknownKey = void (*)(const char* key, const char* value);

// Lines the plugin appends after the table's own, before the file is replaced.
using SettingExtraLines = std::string (*)();

// Structural check of a table: unique keys, a target that matches its kind, and
// min <= max. Run once at startup so a mis-built table is a log line instead of
// a setting that silently never loads.
bool settingsTableValid(const SettingTable& table, std::string* why);

// Writes every default into the table's targets.
void resetSettings(const SettingTable& table);

// Reads the INI into the table's targets, clamping each value to its range.
// Missing values keep their default; unparsable ones keep the default too.
// Returns true when the file could be opened.
bool loadSettings(const SettingTable& table, const char* path,
                  SettingUnknownKey onUnknown);

// Writes the table, then the plugin's extra lines, to a temporary file and
// replaces the live INI with it.
bool saveSettings(const SettingTable& table, const char* path,
                  SettingExtraLines extraLines);

}  // namespace drivingoverhaul
