// The few maths functions the disting NT build needs, written out: a plug-in is loaded by linking its
// undefined symbols against the module's firmware, so the fewer it asks for the better. They run when a
// control moves, not per sample, and are good to about 1e-9 (checked in tests).
#pragma once

#include <cstdint>
#include <cstring>

namespace tapr::nt {
inline namespace { // (local to the one file that includes it: one .text section, as the module's own examples have)

constexpr double kPi = 3.14159265358979323846;

inline double exp2d (double x)
{
    if (x < -1000.0)
        return 0.0;
    if (x > 1000.0)
        x = 1000.0;
    const int n = (int)(x < 0.0 ? x - 0.5 : x + 0.5);
    const double f = (x - n) * 0.69314718055994530942; // -0.35 .. 0.35
    double y = 1.0;
    for (int k = 11; k >= 1; --k)
        y = 1.0 + y * f / k;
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
    double s = 0.0;
    for (int k = 13; k >= 1; k -= 2)
        s = s * t2 + 1.0 / k;
    return e + 2.0 * t * s * 1.44269504088896340736;
}

inline double expd (double x) { return exp2d (x * 1.44269504088896340736); }
inline double dbToGain (double db) { return exp2d (db * 0.16609640474436811739); }

// 0 <= x <= pi / 2
inline void sinCos (double x, double& s, double& c)
{
    const double x2 = x * x;
    s = c = 1.0;
    for (int k = 18; k >= 2; k -= 2)
    {
        s = 1.0 - s * x2 / (double)(k * (k + 1));
        c = 1.0 - c * x2 / (double)(k * (k - 1));
    }
    s *= x;
}
inline double tand (double x)
{
    double s, c;
    sinCos (x, s, c);
    return s / c;
}

} // namespace
} // namespace tapr::nt
