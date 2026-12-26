#include "update.h"

#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

int main() {
    using drivingoverhaul::isNewer;
    using drivingoverhaul::parseVersion;
    using drivingoverhaul::Version;

    CHECK(isNewer("v0.1.1", "0.1.0"));
    CHECK(isNewer("0.2.0", "v0.1.9"));
    CHECK(!isNewer("v0.1.0", "0.1.0"));
    CHECK(!isNewer("v0.0.9", "0.1.0"));
    CHECK(!isNewer("garbage", "0.1.0"));
    CHECK(isNewer("v1.0.0-beta", "0.9.9"));

    Version version{};
    CHECK(parseVersion("v0.3.4", version));
    CHECK(version.major == 0 && version.minor == 3 && version.patch == 4);

    const std::string json =
        "{\n  \"tag_name\": \"v0.2.1\",\n  \"name\": \"Release\"\n}";
    CHECK(drivingoverhaul::tagFromReleaseJson(json) == "v0.2.1");
    CHECK(drivingoverhaul::tagFromReleaseJson("{}").empty());

    return failures == 0 ? 0 : 1;
}
