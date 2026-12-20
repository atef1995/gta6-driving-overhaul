#pragma once

#include <string>
#include <string_view>

namespace drivingoverhaul {

inline constexpr const char* kCurrentVersion = "0.2.0";

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

bool parseVersion(std::string_view text, Version& out);
bool isNewer(std::string_view candidate, std::string_view current);
std::string tagFromReleaseJson(std::string_view json);

// Background GitHub release check. The worker writes the tag before setting
// the checked flag, and the script fiber reads it only after seeing that flag.
void startUpdateCheck();
bool updateCheckFinished();
bool updateAvailable();
const char* updateTag();
void stopUpdateCheck();

}  // namespace drivingoverhaul
