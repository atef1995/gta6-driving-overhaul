#pragma once

namespace drivingoverhaul {

// What a mod's own cost takes away from the frame rate. The measured frame time
// already includes the mod's work, so "without us" is that frame minus our cost.
inline float fpsFromFrameMs(float frameMs) {
    return frameMs > 0.0f ? 1000.0f / frameMs : 0.0f;
}

// Frames per second the game would gain if this plugin did nothing. Zero when the
// numbers cannot say anything (no frame time yet, or a cost larger than the frame,
// which would mean the frame time was not measuring what it claims).
inline float fpsLostTo(float frameMs, float overheadMs) {
    if (frameMs <= 0.0f || overheadMs <= 0.0f || overheadMs >= frameMs)
        return 0.0f;
    return 1000.0f / (frameMs - overheadMs) - 1000.0f / frameMs;
}

}  // namespace drivingoverhaul