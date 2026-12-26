#include "settings.h"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

std::atomic<float> g_speed{0.0f};
std::atomic<int> g_mode{0};
std::atomic<bool> g_enabled{false};
char g_image[16] = {};

using drivingoverhaul::boolSetting;
using drivingoverhaul::integerSetting;
using drivingoverhaul::numberSetting;
using drivingoverhaul::textSetting;

static const drivingoverhaul::SettingDescriptor kItems[] = {
    numberSetting("speed", &g_speed, 1.5f, 0.0f, 2.0f),
    integerSetting("mode", &g_mode, 1, 0, 3),
    boolSetting("enabled", &g_enabled, false),
    textSetting("image", g_image, sizeof(g_image), "dial.png"),
};
static const drivingoverhaul::SettingTable kTable{kItems, 4};

static int unknownCount = 0;
static char unknownKey[64] = {};

static void onUnknown(const char* key, const char* value) {
    (void)value;
    ++unknownCount;
    std::snprintf(unknownKey, sizeof(unknownKey), "%s", key);
}

static std::string tempPath(const char* name) {
    const char* dir = std::getenv("TEMP");
    if (dir == nullptr || dir[0] == '\0')
        dir = ".";
    return std::string(dir) + "\\" + name;
}

static void writeRaw(const std::string& path, const char* text) {
    std::ofstream file(path, std::ios::trunc);
    file << text;
}

static std::string readAll(const std::string& path) {
    std::ifstream file(path);
    std::string text((std::istreambuf_iterator<char>(file)),
                     std::istreambuf_iterator<char>());
    return text;
}

int main() {
    // A table with a duplicate key, a null target or min > max is a programming
    // error, not a setting that quietly never loads.
    {
        std::string why;
        CHECK(drivingoverhaul::settingsTableValid(kTable, &why));

        const drivingoverhaul::SettingDescriptor duplicated[] = {
            integerSetting("mode", &g_mode, 1, 0, 3),
            integerSetting("mode", &g_mode, 1, 0, 3),
        };
        CHECK(!drivingoverhaul::settingsTableValid({duplicated, 2}, &why));
        CHECK(why.find("duplicate") != std::string::npos);

        const drivingoverhaul::SettingDescriptor missingTarget[] = {
            integerSetting("mode", nullptr, 1, 0, 3),
        };
        CHECK(!drivingoverhaul::settingsTableValid({missingTarget, 1}, &why));

        const drivingoverhaul::SettingDescriptor inverted[] = {
            numberSetting("speed", &g_speed, 1.5f, 2.0f, 0.0f),
        };
        CHECK(!drivingoverhaul::settingsTableValid({inverted, 1}, &why));

        CHECK(!drivingoverhaul::settingsTableValid({nullptr, 0}, &why));
    }

    // Defaults land in the targets, including the text buffer.
    g_speed.store(9.0f);
    g_mode.store(3);
    g_enabled.store(true);
    std::snprintf(g_image, sizeof(g_image), "tuned.png");
    drivingoverhaul::resetSettings(kTable);
    CHECK(g_speed.load() == 1.5f);
    CHECK(g_mode.load() == 1);
    CHECK(!g_enabled.load());
    CHECK(std::strcmp(g_image, "dial.png") == 0);

    // Save, disturb, load: every value comes back. This is the parity the
    // hand-written load/save pairs used to lose.
    const std::string ini = tempPath("drivingoverhaul_settings_test.ini");
    g_speed.store(0.75f);
    g_mode.store(3);
    g_enabled.store(true);
    std::snprintf(g_image, sizeof(g_image), "custom.png");
    CHECK(drivingoverhaul::saveSettings(kTable, ini.c_str(), nullptr));

    const std::string written = readAll(ini);
    const char* keys[] = {"speed=", "mode=", "enabled=", "image="};
    for (const char* key : keys)
        CHECK(written.find(key) != std::string::npos);

    drivingoverhaul::resetSettings(kTable);
    CHECK(drivingoverhaul::loadSettings(kTable, ini.c_str(), onUnknown));
    CHECK(g_speed.load() == 0.75f);
    CHECK(g_mode.load() == 3);
    CHECK(g_enabled.load());
    CHECK(std::strcmp(g_image, "custom.png") == 0);
    CHECK(unknownCount == 0);

    // Out-of-range and unparsable values clamp or keep the default instead of
    // producing a state the menu can never show.
    writeRaw(ini, "speed=99\n"
                  "mode=-4\n"
                  "enabled=maybe\n"
                  "image=\n"
                  "dev_tc_x_3=0.25\n"
                  "junk\n");
    drivingoverhaul::resetSettings(kTable);
    CHECK(drivingoverhaul::loadSettings(kTable, ini.c_str(), onUnknown));
    CHECK(g_speed.load() == 2.0f);
    CHECK(g_mode.load() == 0);
    CHECK(!g_enabled.load());
    CHECK(std::strcmp(g_image, "dial.png") == 0);
    CHECK(unknownCount == 1);
    CHECK(std::strcmp(unknownKey, "dev_tc_x_3") == 0);

    // A zero is a real value now: the old key parser rejected anything outside
    // 1..255, which turned a saved AssistMode::Default back into Normal.
    writeRaw(ini, "mode=0\n");
    g_mode.store(2);
    CHECK(drivingoverhaul::loadSettings(kTable, ini.c_str(), onUnknown));
    CHECK(g_mode.load() == 0);

    // An unreadable file leaves the defaults alone and says so.
    drivingoverhaul::resetSettings(kTable);
    CHECK(!drivingoverhaul::loadSettings(
        kTable, tempPath("drivingoverhaul_missing.ini").c_str(), onUnknown));
    CHECK(g_speed.load() == 1.5f);
    CHECK(!drivingoverhaul::saveSettings(kTable, "", nullptr));

    std::remove(ini.c_str());
    return failures == 0 ? 0 : 1;
}
