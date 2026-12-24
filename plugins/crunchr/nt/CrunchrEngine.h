// crunchr's DSP: three bands, each into its own tape curve and then its Level, and one soft clipper on their sum. No
// heap and no maths library (tapr/nt/NtMath.h), for the disting NT's Cortex-M7.
//
//   input -> 4x up -> crossover -+-> low:  Drive -> tape -> Mix -> Level -+
//                                +-> mid:  Drive -> tape -> Mix -> Level -+-> sum -> soft clipper -> Mix -> 4x down -> Output
//                                +-> high: Drive -> tape -> Mix -> Level -+
//
// Level comes after the band's own curve, so it does not saturate that band any harder; it pushes the sum into the
// clipper, which every band goes through together. The crossover is Linkwitz-Riley (24 dB/oct), and the low band goes
// round the upper split's phase too: the bands add up flat. Mix's dry side is their plain sum, so it stays in phase.
// Both curves are tapr's (tapr/nt/NtEngine.h, curveMean): straight for quiet sounds, flat at a ceiling.
#pragma once

#include "tapr/nt/NtEngine.h"

namespace crunchr::nt {
inline namespace {

using namespace tapr::nt;

enum
{
    kLow,
    kMid,
    kHigh,
    kBands,
    kSplits = kBands - 1
};
constexpr double kFreqMin = 20.0, kFreqOctaves = 9.96578428466209; // 20 Hz .. 20 kHz
constexpr float kSilent = -60.0f, kLevelMax = 36.0f, kDriveMax = 36.0f; // dB (kSilent and below: off)
// Drive's makeup keeps a band that peaks here (-9 dB) as loud as it was: more drive, not more level.
constexpr double kDriveRef = 0.35;

struct BandControls
{
    float driveDb = 0.0f, levelDb = 0.0f, mix = 1.0f;
};
// what the CV inputs add
struct Mods
{
    float drive[kBands] {}, level[kBands] {}, split[kSplits] {}, mix = 0.0f; // dB, dB, octaves, 0 .. 1
};

class CrunchrEngine
{
public:
    static constexpr int kChunk = 16;
    BandControls c[kBands];
    double splitLog2[kSplits] = {6.9, 11.3};
    float mix = 1.0f, outputDb = 0.0f;
    Mods mod;

    // for the display: the splits now, and falling peaks of each band after its Level and of the sum into the clipper (1: its ceiling)
    float hzNow[kSplits] {}, levelNow[kBands] {}, bandPeak[kBands] {}, sumPeak = 0.0f;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const double pass = std::min (20000.0, 0.46 * sr);
        taps1.design (pass / sr, HalfbandTaps::kMaxLen);
        taps2.design (pass / (2.0 * sr), kLen2);
        const double knob = expd (-1.0 / (0.020 * sr)), cv = expd (-1.0 / (0.002 * sr));
        double a = 1.0, b = 1.0;
        for (int i = 0; i <= kChunk; ++i, a *= knob, b *= cv)
        {
            smooth[i] = 1.0 - a;
            modSmooth[i] = 1.0 - b;
        }
        const double g = tand (kPi * 5.0 / (4.0 * sr));
        dcG = (float)(g / (1.0 + g));
        fall = (float)expd (-(double)kChunk / (0.25 * sr));
        reset ();
    }
    double sampleRate () const { return sr; }
    int latency () const { return taps1.lat + taps2.lat / 2; }

    void reset ()
    {
        for (auto& s : ch)
            clear (s);
        for (int b = 0; b < kBands; ++b)
        {
            drive[b] = {c[b].driveDb, 0.0};
            level[b] = {c[b].levelDb, 0.0};
            bandMix[b] = c[b].mix;
            bandPeak[b] = 0.0f;
        }
        for (int i = 0; i < kSplits; ++i)
            split[i] = {splitLog2[i], 0.0};
        mixNow = {mix, 0.0};
        outDb = outputDb;
        sumPeak = 0.0f;
        now = target ();
    }

    // m: 4, 8, 12 or 16 samples of 1 or 2 channels. In place is fine.
    void chunk (const float* const* in, float* const* out, int channels, int m)
    {
        if (channels != lastChannels)
        {
            clear (ch[1]);
            lastChannels = channels;
        }
        for (int b = 0; b < kBands; ++b)
        {
            move (drive[b], c[b].driveDb, mod.drive[b], m);
            move (level[b], c[b].levelDb, mod.level[b], m);
            glide (bandMix[b], c[b].mix, smooth[m]);
        }
        for (int i = 0; i < kSplits; ++i)
            move (split[i], splitLog2[i], mod.split[i], m);
        move (mixNow, mix, mod.mix, m);
        glide (outDb, outputDb, smooth[m]);

        const Values from = now, to = target ();
        now = to;
        const float per = 1.0f / (float)m;
        // the splits' coefficients: once when they stand still, else at each sample from a ramped g
        const bool moving = from.g[0] != to.g[0] || from.g[1] != to.g[1];
        SvfCoefs co[kSplits][kChunk];
        for (int j = 0; j < kSplits; ++j)
            for (int i = 0; i < (moving ? m : 1); ++i)
                co[j][i].set (moving ? from.g[j] + (to.g[j] - from.g[j]) * per * (float)(i + 1) : to.g[j], kDamp);

        float peaks[kBands + 1] {};
        bool ok = true;
        for (int k = 0; k < channels; ++k)
        {
            Channel& s = ch[k];
            float mid[2 * kChunk], up[4 * kChunk];
            s.os1.up (taps1, in[k], mid, m);
            s.os2.up (taps2, mid, up, 2 * m);
            Values v = from, d;
            for (int i = 0; i < kRamps; ++i)
                d.ramp[i] = (to.ramp[i] - from.ramp[i]) * per;
            for (int i = 0; i < m; ++i)
            {
                for (int j = 0; j < kRamps; ++j)
                    v.ramp[j] += d.ramp[j];
                const SvfCoefs &c1 = co[0][moving ? i : 0], &c2 = co[1][moving ? i : 0];
                for (int j = 4 * i; j < 4 * i + 4; ++j)
                {
                    float x[kBands], rest;
                    cross (s.f, up[j] * kCeiling, c1, x[kLow], rest);
                    cross (s.f + 3, rest, c2, x[kMid], x[kHigh]);
                    float lp;
                    x[kLow] -= 2.0f * c2.k * s.f[6].tick (x[kLow], c2, lp); // (the upper split's all-pass)

                    const float dry = x[kLow] + x[kMid] + x[kHigh];
                    float sum = 0.0f;
                    for (int b = 0; b < kBands; ++b)
                    {
                        const float z = x[b] * v.gain[b] + kBias;
                        const float tape = (curveMean (z, s.last[b]) - kBias) * v.makeup[b];
                        s.last[b] = z;
                        const float clean = 0.5f * (x[b] + s.lastClean[b]); // (as late as the curve: half a sample)
                        s.lastClean[b] = x[b];
                        float y = clean + (tape - clean) * v.mix[b];
                        // no DC into the clipper (a lopsided wave has some once it is clipped, and Level would raise it)
                        const float t = (y - s.dc[b]) * dcG, low = t + s.dc[b];
                        s.dc[b] = low + t;
                        y = (y - low) * v.amp[b];
                        peaks[b] = std::max (peaks[b], y < 0.0f ? -y : y);
                        sum += y;
                    }
                    peaks[kBands] = std::max (peaks[kBands], sum < 0.0f ? -sum : sum);
                    const float wet = curveMean (sum, s.lastSum);
                    s.lastSum = sum;
                    up[j] = s.lastDry + (wet - s.lastDry) * v.wet; // (the dry side a sample late, as the two curves are)
                    s.lastDry = dry;
                }
            }
            s.os2.down (taps2, up, mid, 2 * m);
            float y[kChunk];
            s.os1.down (taps1, mid, y, m);
            float o = from.out;
            for (int i = 0; i < m; ++i)
            {
                o += d.out;
                out[k][i] = y[i] * o;
            }
            ok = ok && __builtin_isfinite (y[m - 1]) && __builtin_isfinite (s.lastSum);
            for (const auto& f : s.f)
                ok = ok && __builtin_isfinite (f.ic1) && __builtin_isfinite (f.ic2);
            for (float dc : s.dc)
                ok = ok && __builtin_isfinite (dc);
        }
        if (!ok) // (a NaN or an overflow at the input: start again)
        {
            reset ();
            for (int k = 0; k < channels; ++k)
                for (int i = 0; i < m; ++i)
                    out[k][i] = 0.0f;
            return;
        }
        constexpr float toFull = (float)(1.0 / tape::kClip);
        for (int b = 0; b < kBands; ++b)
            bandPeak[b] = std::max (peaks[b] * toFull, bandPeak[b] * fall);
        sumPeak = std::max (peaks[kBands] * toFull, sumPeak * fall);
    }

private:
    static constexpr int kLen2 = 16;
    static constexpr float kBias = (float)tape::kBias, kCeiling = (float)tape::kClip; // (full scale is the curves' ceiling)
    static constexpr double kDamp = 1.41421356237309505; // (Butterworth, twice: Linkwitz-Riley)
    struct Channel
    {
        Halfband<HalfbandTaps::kMaxLen> os1;
        Halfband<kLen2> os2;
        Svf f[7];
        float last[kBands], lastClean[kBands], dc[kBands], lastSum, lastDry;
    };
    // everything that ramps over a chunk
    static constexpr int kRamps = 4 * kBands + 2;
    struct Values
    {
        union
        {
            struct
            {
                float gain[kBands], makeup[kBands], mix[kBands], amp[kBands], wet, out;
            };
            float ramp[kRamps];
        };
        float g[kSplits];
    };
    struct Moved // a control and what the CVs add, each smoothed
    {
        double at = 0.0, by = 0.0;
    };

    static void clear (Channel& s)
    {
        s.os1.reset ();
        s.os2.reset ();
        for (auto& f : s.f)
            f = {};
        for (int b = 0; b < kBands; ++b)
        {
            s.last[b] = kBias;
            s.lastClean[b] = s.dc[b] = 0.0f;
        }
        s.lastSum = s.lastDry = 0.0f;
    }
    __attribute__ ((always_inline)) static void cross (Svf* f, float x, const SvfCoefs& c, float& low, float& high)
    {
        float lp, unused;
        const float bp = f[0].tick (x, c, lp), hp = x - c.k * bp - lp;
        f[1].tick (lp, c, low);
        const float bp2 = f[2].tick (hp, c, unused);
        high = hp - c.k * bp2 - unused;
    }
    static void glide (double& x, double t, double k)
    {
        x += (t - x) * k;
        const double d = t - x;
        if (d < 1e-6 && d > -1e-6)
            x = t;
    }
    void move (Moved& x, double t, double by, int m)
    {
        glide (x.at, t, smooth[m]);
        glide (x.by, by, modSmooth[m]);
    }
    Values target ()
    {
        Values v;
        for (int b = 0; b < kBands; ++b)
        {
            const double db = std::clamp (drive[b].at + drive[b].by, 0.0, (double)kDriveMax);
            if (db != driveSeen[b])
            {
                driveSeen[b] = db;
                gainAt[b] = (float)dbToGain (db);
                double s0, s1, unused;
                sinCos (kDriveRef, s0, unused);
                sinCos (std::min (kDriveRef * dbToGain (db), 0.5 * kPi), s1, unused);
                makeupAt[b] = (float)(s0 / s1);
            }
            v.gain[b] = gainAt[b];
            v.makeup[b] = makeupAt[b];
            v.mix[b] = (float)bandMix[b];
            const double level_ = std::min (level[b].at + level[b].by, (double)kLevelMax);
            levelNow[b] = (float)std::max (level_, (double)kSilent);
            v.amp[b] = level_ <= kSilent ? 0.0f : (float)dbToGain (level_);
        }
        double hz[kSplits];
        for (int i = 0; i < kSplits; ++i)
            hz[i] = std::clamp (exp2d (split[i].at + split[i].by), kFreqMin, 20000.0);
        hz[1] = std::max (hz[0], hz[1]); // (they meet, and do not cross)
        for (int i = 0; i < kSplits; ++i)
        {
            hzNow[i] = (float)hz[i];
            v.g[i] = (float)tand (kPi * hz[i] / (4.0 * sr));
        }
        v.wet = (float)std::clamp (mixNow.at + mixNow.by, 0.0, 1.0);
        v.out = (float)(dbToGain (outDb) / tape::kClip);
        return v;
    }

    double sr = 48000.0, smooth[kChunk + 1] {}, modSmooth[kChunk + 1] {};
    HalfbandTaps taps1, taps2;
    float dcG = 0.0f, fall = 0.9f;
    Moved drive[kBands], level[kBands], split[kSplits], mixNow;
    double bandMix[kBands] {}, outDb = 0.0, driveSeen[kBands] = {-1.0, -1.0, -1.0};
    float gainAt[kBands] {}, makeupAt[kBands] {};
    Values now {};
    int lastChannels = 0;
    Channel ch[2];
};

} // namespace
} // namespace crunchr::nt
