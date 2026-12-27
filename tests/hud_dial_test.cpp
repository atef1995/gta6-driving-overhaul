#include "hud_dial.h"
#include "hud_layout.h"

#include <cmath>
#include <cstdio>

static int failures = 0;

#define CHECK(expr)                                                            \
    do {                                                                       \
        if (!(expr)) {                                                         \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #expr);        \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static bool near(float a, float b, float tol = 0.003f) {
    return std::fabs(a - b) <= tol;
}

static float degOf(float kmh) {
    return drivingoverhaul::dialNeedleAngle(kmh) * 180.0f / 3.1415926535f +
           90.0f;
}

static float degOfScale(const drivingoverhaul::DialScale& scale, float value) {
    return drivingoverhaul::scaleAngle(scale, value) * 180.0f / 3.1415926535f +
           90.0f;
}

int main() {
    using namespace drivingoverhaul;

    // Every printed number lands exactly on its measured angle. This is the test
    // that matters: a needle pointing at the wrong label is the whole bug. The
    // table already stores the sweep unwrapped past twelve o'clock.
    for (std::size_t i = 0; i < kDialPointCount; ++i) {
        const ScalePoint& point = kDialPoints[i];
        CHECK(near(degOf(point.value), point.degFromTwelve, 0.01f));
    }

    // Between two printed numbers the needle is halfway, which is how the dial
    // reads: 100 km/h is not printed but sits between 80 and 120.
    CHECK(near(degOf(100.0f), (307.4f + 328.6f) * 0.5f, 0.01f));
    CHECK(near(degOf(200.0f), 33.3f + 360.0f + (58.8f - 33.3f) * 0.5f, 0.01f));

    // Standing still and past full scale both clamp to the ends.
    CHECK(near(degOf(0.0f), 227.4f, 0.01f));
    CHECK(near(degOf(-40.0f), 227.4f, 0.01f));
    CHECK(near(degOf(900.0f), 129.2f + 360.0f, 0.01f));
    CHECK(near(degOf(std::nanf("")), 227.4f, 0.01f));

    // The needle only ever sweeps clockwise as speed rises.
    float previous = degOf(0.0f);
    for (float kmh = 5.0f; kmh <= 300.0f; kmh += 5.0f) {
        const float angle = degOf(kmh);
        CHECK(angle >= previous);
        previous = angle;
    }

    // The cluster's four scales: each starts bottom left, passes twelve o'clock
    // mid- sweep and ends at the bottom right, so the needle only ever turns
    // clockwise as the value rises.
    auto sweepIsClockwise = [](const DialScale& scale) {
        const float start = scaleAngle(scale, scale.points[0].value);
        const float end =
            scaleAngle(scale, scale.points[scale.count - 1].value);
        if (!(end > start))
            return false;
        float previous = start;
        const float maxValue = scale.points[scale.count - 1].value;
        for (int i = 1; i <= 40; ++i) {
            const float a =
                scaleAngle(scale, maxValue * static_cast<float>(i) / 40.0f);
            if (a < previous)
                return false;
            previous = a;
        }
        return true;
    };
    CHECK(sweepIsClockwise(kClusterSpeed));
    CHECK(sweepIsClockwise(kClusterRpm));
    CHECK(sweepIsClockwise(kClusterFuel));
    CHECK(sweepIsClockwise(kClusterTemp));

    // The cluster's tacho, fuel and temp gauges pass twelve o'clock mid-sweep;
    // the speedo does not - it starts 11 degrees further round than the tacho
    // beside it, so 90 mph sits just before the top, not on it.
    CHECK(near(degOfScale(kClusterSpeed, 90.0f), 348.15f, 0.01f));
    CHECK(near(degOfScale(kClusterRpm, 4.0f), 360.0f, 0.01f));
    CHECK(near(degOfScale(kClusterFuel, 0.5f), 360.0f, 0.01f));

    // Full and empty clamp to the printed ends rather than overshooting: the
    // fuel E/F glyphs are at 281 and 439 degrees, so a full tank must not run
    // past F.
    CHECK(near(degOfScale(kClusterSpeed, 400.0f), 485.8f, 0.01f));
    CHECK(near(degOfScale(kClusterFuel, -1.0f), 281.0f, 0.01f));
    CHECK(near(degOfScale(kClusterFuel, 2.0f), 439.0f, 0.01f));

    // Every printed number on all three speedometers lands on its own measured
    // angle. This is the regression that made the needles disagree with the
    // digital readout: a table whose entries are one label out of step still
    // sweeps clockwise and still looks plausible.
    struct NamedScale {
        const char* name;
        DialScale scale;
    };
    const NamedScale speedScales[] = {
        {"cluster", kClusterSpeed},
        {"amg", kAmgSpeed},
        {"amg2", kAmg2Speed},
    };
    for (const NamedScale& named : speedScales) {
        for (std::size_t i = 0; i < named.scale.count; ++i) {
            const ScalePoint& point = named.scale.points[i];
            const float measured = degOfScale(named.scale, point.value);
            CHECK(near(measured, point.degFromTwelve, 0.01f));
        }
    }

    // The Audi-style tacho: eleven printed numbers, no needle. Each one must land
    // on its own measured angle for the fill to sit under the right digit, and the
    // sweep must only ever go clockwise as the engine revs.
    {
        using drivingoverhaul::kAudiFuelEmptyDeg;
        using drivingoverhaul::kAudiFuelFullDeg;
        using drivingoverhaul::kAudiRedline;
        using drivingoverhaul::kAudiRpm;
        float previous = degOfScale(kAudiRpm, 0.0f);
        for (std::size_t i = 0; i < kAudiRpm.count; ++i) {
            const ScalePoint& point = kAudiRpm.points[i];
            CHECK(near(degOfScale(kAudiRpm, point.value), point.degFromTwelve,
                       0.01f));
        }
        for (float rpm = 0.0f; rpm <= 10.0f; rpm += 0.25f) {
            const float angle = degOfScale(kAudiRpm, rpm);
            CHECK(angle >= previous);
            previous = angle;
        }
        // Past the top of the scale it clamps rather than wrapping.
        CHECK(near(degOfScale(kAudiRpm, 12.0f), 416.3f, 0.01f));
        // The red zone starts at 9, where the artwork prints 9 in red.
        CHECK(near(kAudiRedline, 9.0f));
        CHECK(degOfScale(kAudiRpm, kAudiRedline) > degOfScale(kAudiRpm, 8.0f));

        // The fuel gauge sweeps the other way round (full at 25, empty at 180), so
        // it is not a DialScale: the ends are constants the draw code interpolates.
        CHECK(kAudiFuelEmptyDeg > kAudiFuelFullDeg);
        CHECK(near(kAudiFuelEmptyDeg, 180.0f));
        CHECK(near(kAudiFuelFullDeg, 25.0f));
    }

    // A dev placement is tuned at one cluster size and must keep its position
    // relative to the artwork at any other: the artwork's own offsets are scaled
    // by the drawn width, so the tuned offset has to be scaled by the same factor.
    {
        const Placement tuned{0.050f, -0.020f, 1.40f, -34.5f};

        // 0.75 is the menu default and the size every offset was tuned at, so it
        // is the reference: nothing may move there.
        CHECK(near(kPlacementReferenceScale, 0.75f));
        const ScaledPlacement same = scaledPlacement(tuned, 0.75f);
        CHECK(near(same.x, 0.050f));
        CHECK(near(same.y, -0.020f));
        CHECK(near(same.size, 1.40f));
        CHECK(near(same.rot, -34.5f));

        const ScaledPlacement bigger = scaledPlacement(tuned, 1.50f);
        CHECK(near(bigger.x, 0.100f));
        CHECK(near(bigger.y, -0.040f));
        // Size multiplies an already scaled length and rot is degrees: neither may
        // grow again here.
        CHECK(near(bigger.size, 1.40f));
        CHECK(near(bigger.rot, -34.5f));

        CHECK(near(scaledPlacement(tuned, 0.375f).x, 0.025f));

        // A zero or negative scale (a corrupt INI) must not collapse the offsets
        // onto the anchor or mirror them.
        const float floorOffset = 0.050f * (0.05f / kPlacementReferenceScale);
        CHECK(near(scaledPlacement(tuned, 0.0f).x, floorOffset));
        CHECK(near(scaledPlacement(tuned, -1.0f).x, floorOffset));
    }

    return failures == 0 ? 0 : 1;
}
