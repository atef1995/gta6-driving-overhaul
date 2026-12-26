#include "settings.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace drivingoverhaul {
namespace {

float parseFloat(const char* text, float fallback) {
    char* end = nullptr;
    const float value = std::strtof(text, &end);
    return end != text ? value : fallback;
}

int parseInt(const char* text, int fallback) {
    char* end = nullptr;
    const long value = std::strtol(text, &end, 10);
    return end != text ? static_cast<int>(value) : fallback;
}

bool parseBool(const char* text, bool fallback) {
    if (std::strcmp(text, "1") == 0 || std::strcmp(text, "true") == 0 ||
        std::strcmp(text, "yes") == 0 || std::strcmp(text, "on") == 0)
        return true;
    if (std::strcmp(text, "0") == 0 || std::strcmp(text, "false") == 0 ||
        std::strcmp(text, "no") == 0 || std::strcmp(text, "off") == 0)
        return false;
    return fallback;
}

float clampNumber(float value, float low, float high) {
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

int clampInteger(int value, int low, int high) {
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

const SettingDescriptor* findSetting(const SettingTable& table,
                                     const char* key) {
    for (int i = 0; i < table.count; ++i) {
        if (std::strcmp(table.items[i].key, key) == 0)
            return &table.items[i];
    }
    return nullptr;
}

void applyDefault(const SettingDescriptor& setting) {
    switch (setting.kind) {
    case SettingKind::Float:
        setting.number->store(setting.numberDefault);
        break;
    case SettingKind::Integer:
        setting.integer->store(setting.integerDefault);
        break;
    case SettingKind::Boolean:
        setting.flag->store(setting.integerDefault != 0);
        break;
    case SettingKind::Text:
        std::snprintf(setting.text, setting.textSize, "%s",
                      setting.textDefault != nullptr ? setting.textDefault
                                                     : "");
        break;
    }
}

void applyValue(const SettingDescriptor& setting, const char* value) {
    switch (setting.kind) {
    case SettingKind::Float: {
        const float current = setting.number->load();
        const float parsed = clampNumber(parseFloat(value, current),
                                         setting.numberMin, setting.numberMax);
        setting.number->store(parsed);
        break;
    }
    case SettingKind::Integer: {
        const int current = setting.integer->load();
        const int parsed = clampInteger(parseInt(value, current),
                                        setting.integerMin, setting.integerMax);
        setting.integer->store(parsed);
        break;
    }
    case SettingKind::Boolean:
        setting.flag->store(parseBool(value, setting.flag->load()));
        break;
    case SettingKind::Text:
        if (value[0] != '\0')
            std::snprintf(setting.text, setting.textSize, "%s", value);
        break;
    }
}

}  // namespace

bool settingsTableValid(const SettingTable& table, std::string* why) {
    auto fail = [why](const char* message, const char* key) {
        if (why != nullptr) {
            *why = std::string(message) + " '" + (key != nullptr ? key : "?") +
                   "'";
        }
        return false;
    };

    if (table.items == nullptr || table.count <= 0)
        return fail("empty settings table", nullptr);

    for (int i = 0; i < table.count; ++i) {
        const SettingDescriptor& setting = table.items[i];
        if (setting.key == nullptr || setting.key[0] == '\0')
            return fail("setting without a key at index", nullptr);
        switch (setting.kind) {
        case SettingKind::Float:
            if (setting.number == nullptr)
                return fail("float setting has no target:", setting.key);
            if (setting.numberMin > setting.numberMax)
                return fail("float setting has min above max:", setting.key);
            break;
        case SettingKind::Integer:
            if (setting.integer == nullptr)
                return fail("integer setting has no target:", setting.key);
            if (setting.integerMin > setting.integerMax)
                return fail("integer setting has min above max:", setting.key);
            break;
        case SettingKind::Boolean:
            if (setting.flag == nullptr)
                return fail("bool setting has no target:", setting.key);
            break;
        case SettingKind::Text:
            if (setting.text == nullptr || setting.textSize == 0)
                return fail("text setting has no buffer:", setting.key);
            break;
        }
        for (int j = 0; j < i; ++j) {
            if (std::strcmp(table.items[j].key, setting.key) == 0)
                return fail("duplicate setting key:", setting.key);
        }
    }
    return true;
}

void resetSettings(const SettingTable& table) {
    for (int i = 0; i < table.count; ++i)
        applyDefault(table.items[i]);
}

bool loadSettings(const SettingTable& table, const char* path,
                  SettingUnknownKey onUnknown) {
    if (path == nullptr || path[0] == '\0')
        return false;

    std::ifstream file(path);
    if (!file)
        return false;

    std::string line;
    while (std::getline(file, line)) {
        const std::string::size_type equals = line.find('=');
        if (equals == std::string::npos)
            continue;

        const std::string key = line.substr(0, equals);
        const std::string value = line.substr(equals + 1);
        const SettingDescriptor* setting = findSetting(table, key.c_str());
        if (setting != nullptr)
            applyValue(*setting, value.c_str());
        else if (onUnknown != nullptr)
            onUnknown(key.c_str(), value.c_str());
    }
    return true;
}

bool saveSettings(const SettingTable& table, const char* path,
                  SettingExtraLines extraLines) {
    if (path == nullptr || path[0] == '\0')
        return false;

    // Write beside the live file, then replace it, so a crash or a runner
    // closing mid-write cannot leave a truncated settings file.
    const std::string temporary = std::string(path) + ".tmp";
    std::ofstream file(temporary, std::ios::trunc);
    if (!file)
        return false;

    for (int i = 0; i < table.count; ++i) {
        const SettingDescriptor& setting = table.items[i];
        switch (setting.kind) {
        case SettingKind::Float:
            file << setting.key << "=" << setting.number->load() << "\n";
            break;
        case SettingKind::Integer:
            file << setting.key << "=" << setting.integer->load() << "\n";
            break;
        case SettingKind::Boolean:
            file << setting.key << "=" << (setting.flag->load() ? 1 : 0)
                 << "\n";
            break;
        case SettingKind::Text:
            file << setting.key << "=" << setting.text << "\n";
            break;
        }
    }
    if (extraLines != nullptr)
        file << extraLines();
    file.flush();
    const bool written = file.good();
    file.close();

    if (!written ||
        !MoveFileExA(temporary.c_str(), path,
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileA(temporary.c_str());
        return false;
    }
    return true;
}

}  // namespace drivingoverhaul
