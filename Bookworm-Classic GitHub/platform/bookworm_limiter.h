// bookworm_limiter.h - peak limiter for the final sound mix (interleaved stereo floats in 16-bit units). Plain C++, host-testable.
// A boosted effect on top of the music can exceed full scale; instead of flattening those peaks, the grain is turned down smoothly and
// brought back over the next few grains. Audio that fits is left untouched.
#pragma once

// returns true when this grain was turned down; `gain` is carried from grain to grain (start it at 1)
inline bool bookworm_limit(float* mix, int frames, float& gain)
{
    const float kFull = 32767.0f;
    const float kRelease = 0.05f;   // per grain of ~21 ms
    float peak = 0.0f;
    int firstOver = -1;             // first frame that would exceed full scale at the current gain
    for (int i = 0; i < frames * 2; i++) {
        float a = mix[i] < 0.0f ? -mix[i] : mix[i];
        if (a > peak) peak = a;
        if (firstOver < 0 && a * gain > kFull) firstOver = i / 2;
    }
    const float need = peak > kFull ? kFull / peak : 1.0f;
    if (need >= 1.0f && gain >= 1.0f) return false;
    float end;
    int ramp;
    if (need < gain) { end = need; ramp = firstOver > 0 ? firstOver : 0; }               // attack: reach `need` before the first loud frame
    else { end = gain + kRelease < need ? gain + kRelease : need; ramp = frames; }        // release: never above what this grain allows
    const float start = gain;
    for (int i = 0; i < frames; i++) {
        const float g = i < ramp ? start + (end - start) * ((float)i / (float)ramp) : end;
        mix[i * 2] *= g;
        mix[i * 2 + 1] *= g;
    }
    gain = end > 0.9999f ? 1.0f : end;
    return true;
}
