// lfr's six LFOs: each picks a new random voltage at its own rate and glides to it (a sample and hold with slew). No
// maths library (tapr/nt/NtMath.h).
#pragma once

#include "tapr/nt/NtMath.h"

#include <algorithm>
#include <cstdint>

namespace lfr::nt {
inline namespace {

using namespace tapr::nt;

constexpr int kLfos = 6;
// how far each rate is from Rate, in octaves, at the full Spread. The last four, which are the ones in use at first, go from
// the slowest to the fastest. (Uneven, so that they do not fall back into step.)
constexpr float kApart[kLfos] = {-0.57f, 0.61f, -1.0f, -0.19f, 0.23f, 1.0f};
constexpr float kMostVolts = 10.0f;

// Rate's 0 .. 1000 as new voltages a second: 0.01 to 20 Hz
inline double rateAt (int v) { return 0.01 * exp2d (11.0 * v / 1000); }

struct Controls
{
    double rateHz = 0.3;
    float spread = 0.2f, slew = 1.0f, amplitude = 5.0f, offset = 0.0f; // (the last two: volts)
};
// what the CV inputs add
struct Mods
{
    float octaves = 0.0f, amplitude = 0.0f, offset = 0.0f;
};

class LfrEngine
{
public:
    static constexpr int kChunk = 16, kPoints = 40; // (the display's trace)
    Controls c;
    Mods mod;
    float now[kLfos] {}; // volts
    int8_t trace[kLfos][kPoints] {}; // the last few cycles, 12 steps a volt; the oldest is at oldest
    int oldest = 0;

    LfrEngine ()
    {
        for (int l = 0; l < kLfos; ++l)
        {
            from[l] = random ();
            to[l] = random ();
            phase[l] = (float)l / (float)kLfos; // (they do not all turn at once)
        }
        amplitude = c.amplitude;
        offset = c.offset;
        slew = c.slew;
        for (int l = 0; l < kLfos; ++l)
            now[l] = volts (l);
    }

    // m samples, at most kChunk, of all six
    void chunk (float (*y)[kChunk], int m, double sampleRate)
    {
        const float k = std::min (1.0f, (float)(m / (0.005 * sampleRate))); // (the controls glide over 5 ms)
        amplitude += (std::clamp (c.amplitude + mod.amplitude, 0.0f, kMostVolts) - amplitude) * k;
        offset += (std::clamp (c.offset + mod.offset, -kMostVolts, kMostVolts) - offset) * k;
        slew += (c.slew - slew) * k;
        const double each = std::clamp (c.rateHz * exp2d (mod.octaves), 0.001, 50.0) * m / sampleRate;
        if (c.spread != spreadFor)
        {
            spreadFor = c.spread;
            for (int l = 0; l < kLfos; ++l)
                ratio[l] = (float)exp2d (kApart[l] * spreadFor);
        }
        const float per = 1.0f / (float)m;
        for (int l = 0; l < kLfos; ++l)
        {
            phase[l] += each * ratio[l]; // (a double: at 0.001 Hz a float would stand still)
            if (phase[l] >= 1.0)
            {
                phase[l] -= 1.0;
                from[l] = to[l];
                to[l] = random ();
            }
            const float next = volts (l), step = (next - now[l]) * per;
            float v = now[l];
            for (int i = 0; i < m; ++i)
                y[l][i] = v += step;
            now[l] = next;
        }
        drawn += each;
        if (drawn >= 0.1)
        {
            drawn = 0.0;
            for (int l = 0; l < kLfos; ++l)
                trace[l][oldest] = (int8_t)(now[l] * 12.0f);
            oldest = oldest + 1 < kPoints ? oldest + 1 : 0;
        }
    }

private:
    float volts (int l) const
    {
        // the glide takes the first part of the cycle (all of it at a Slew of 1), with a soft start and end
        float s = 1.0f;
        if ((float)phase[l] < slew)
        {
            double a, b;
            sinCos (0.5 * kPi * (phase[l] / (double)slew), a, b);
            s = (float)(a * a);
        }
        return std::clamp (offset + amplitude * (from[l] + (to[l] - from[l]) * s), -kMostVolts, kMostVolts);
    }
    // -1 .. 1, evenly (xorshift)
    float random ()
    {
        state ^= state << 13;
        state ^= state >> 17;
        state ^= state << 5;
        return (float)(int32_t)state * (1.0f / 2147483648.0f);
    }

    uint32_t state = 0x1F2E3D4Cu;
    double phase[kLfos] {}, drawn = 0.0;
    float from[kLfos] {}, to[kLfos] {}, ratio[kLfos] {}, spreadFor = -1.0f, amplitude = 0.0f, offset = 0.0f, slew = 1.0f;
};

} // namespace
} // namespace lfr::nt
