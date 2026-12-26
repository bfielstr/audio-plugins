// The few maths functions the disting NT build needs, written out: a plug-in is loaded by linking its
// undefined symbols against the module's firmware, so the fewer it asks for the better. They run when a
// control moves, not per sample, and are good to about 1e-9 (checked in tests).
#pragma once

#include <cstdint>
#include <cstring>

namespace tapr::nt {
inline namespace { // (local to the one file that includes it: one .text section, as the module's own examples have)

constexpr double kPi = 3.14159265358979323846;

// Single instructions on the Cortex-M7, where a comparison and a branch cost several cycles.
#ifdef __wasm__ // (the simulation: no maths library to ask)
inline float minf (float a, float b) { return __builtin_wasm_min_f32 (a, b); }
inline float maxf (float a, float b) { return __builtin_wasm_max_f32 (a, b); }
#else
inline float minf (float a, float b) { return __builtin_fminf (a, b); }
inline float maxf (float a, float b) { return __builtin_fmaxf (a, b); }
#endif
inline float absf (float a) { return __builtin_fabsf (a); }

inline double exp2d (double x)
{
    if (x < -1000.0)
        return 0.0;
    if (x > 1000.0)
        x = 1000.0;
    const int n = (int)(x < 0.0 ? x - 0.5 : x + 0.5);
    const double f = (x - n) * 0.69314718055994530942; // -0.35 .. 0.35
    // (e^f's series; every divisor a constant: a division takes this processor some 30 cycles)
    static constexpr double c[] = {1.0, 1.0, 1.0 / 2, 1.0 / 6, 1.0 / 24, 1.0 / 120, 1.0 / 720, 1.0 / 5040, 1.0 / 40320, 1.0 / 362880};
    double y = c[9];
    for (int k = 8; k >= 0; --k)
        y = y * f + c[k];
    const uint64_t bits = (uint64_t)(n + 1023) << 52;
    double scale;
    std::memcpy (&scale, &bits, sizeof scale);
    return y * scale;
}

// x > 0 (and normal)
inline double log2d (double x)
{
    uint64_t bits;
    std::memcpy (&bits, &x, sizeof bits);
    int e = (int)(bits >> 52) - 1023;
    bits = (bits & 0xFFFFFFFFFFFFFull) | (1023ull << 52);
    double m;
    std::memcpy (&m, &bits, sizeof m);
    if (m > 1.41421356237309505)
    {
        m *= 0.5;
        ++e;
    }
    const double t = (m - 1.0) / (m + 1.0), t2 = t * t; // |t| < 0.172
    static constexpr double c[] = {1.0, 1.0 / 3, 1.0 / 5, 1.0 / 7, 1.0 / 9, 1.0 / 11, 1.0 / 13};
    double s = c[6];
    for (int k = 5; k >= 0; --k)
        s = s * t2 + c[k];
    return e + 2.0 * t * s * 1.44269504088896340736;
}

inline double expd (double x) { return exp2d (x * 1.44269504088896340736); }
inline double dbToGain (double db) { return exp2d (db * 0.16609640474436811739); }

// 0 <= x <= pi / 2
inline void sinCos (double x, double& s, double& c)
{
    const double x2 = x * x;
    static constexpr double a[] = {1.0 / 6, 1.0 / 20, 1.0 / 42, 1.0 / 72, 1.0 / 110, 1.0 / 156, 1.0 / 210, 1.0 / 272};
    static constexpr double b[] = {1.0 / 2, 1.0 / 12, 1.0 / 30, 1.0 / 56, 1.0 / 90, 1.0 / 132, 1.0 / 182, 1.0 / 240};
    double y = 1.0, z = 1.0; // (locals: s and c may be anywhere in memory)
    for (int k = 7; k >= 0; --k)
    {
        y = 1.0 - y * x2 * a[k];
        z = 1.0 - z * x2 * b[k];
    }
    s = y * x;
    c = z;
}
inline double tand (double x)
{
    double s, c;
    sinCos (x, s, c);
    return s / c;
}

} // namespace
} // namespace tapr::nt
