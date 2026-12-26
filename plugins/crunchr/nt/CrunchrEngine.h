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
        for (double& hz : hzSeen)
            hz = 0.0; // (they hold the sample rate)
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
        bool changed = false;
        for (int b = 0; b < kBands; ++b)
        {
            changed |= move (drive[b], c[b].driveDb, mod.drive[b], m);
            changed |= move (level[b], c[b].levelDb, mod.level[b], m);
            changed |= glide (bandMix[b], c[b].mix, smooth[m]);
        }
        for (int i = 0; i < kSplits; ++i)
            changed |= move (split[i], splitLog2[i], mod.split[i], m);
        changed |= move (mixNow, mix, mod.mix, m);
        changed |= glide (outDb, outputDb, smooth[m]);

        const Values from = now;
        if (changed)
            now = target ();
        const Values& to = now;
        const float per = 1.0f / (float)m;
        // the splits' coefficients: once when they stand still, else at each sample from a ramped g
        const bool moving = from.g[0] != to.g[0] || from.g[1] != to.g[1];
        SvfCoefs co[kSplits][kChunk];
        for (int j = 0; j < kSplits && moving; ++j)
            for (int i = 0; i < m; ++i)
                co[j][i].set (from.g[j] + (to.g[j] - from.g[j]) * per * (float)(i + 1), kDamp);

        float peaks[kBands + 1] {};
        bool ok = true;
        for (int k = 0; k < channels; ++k)
        {
            Channel& s = ch[k];
            float mid[2 * kChunk], up[4 * kChunk];
            s.os1.up (taps1, in[k], mid, m);
            s.os2.up (taps2, mid, up, 2 * m);
            const int n = 4 * m;
            // One thing at a time over the whole chunk, its state in locals: each loop then fits the processor's registers.
            float bands[kBands][4 * kChunk];
            split1 (s.f, up, bands[kLow], bands[kMid], co[0], moving, m);
            split2 (s.f + 3, bands[kMid], bands[kMid], bands[kHigh], bands[kLow], co[1], moving, m);
            float sum[4 * kChunk], lastDry = s.lastDry;
            for (int j = 0; j < n; ++j)
            {
                // (the dry side a sample late, as the two curves are)
                up[j] = lastDry;
                lastDry = bands[kLow][j] + bands[kMid][j] + bands[kHigh][j];
                sum[j] = 0.0f;
            }
            s.lastDry = lastDry;
            for (int b = 0; b < kBands; ++b)
            {
                float gain = from.gain[b], makeup = from.makeup[b], tapeMix = from.mix[b], amp = from.amp[b];
                const float dGain = (to.gain[b] - gain) * per, dMakeup = (to.makeup[b] - makeup) * per, dMix = (to.mix[b] - tapeMix) * per, dAmp = (to.amp[b] - amp) * per;
                float last = s.last[b], lastClean = s.lastClean[b], dc = s.dc[b], peak = peaks[b];
                const float dcGain = dcG;
                const float* x = bands[b];
                for (int j = 0; j < n; ++j)
                {
                    if ((j & 3) == 0)
                    {
                        gain += dGain;
                        makeup += dMakeup;
                        tapeMix += dMix;
                        amp += dAmp;
                    }
                    const float z = x[j] * gain + kBias;
                    const float tape = (curveMean (z, last) - kBias) * makeup;
                    last = z;
                    const float clean = 0.5f * (x[j] + lastClean); // (as late as the curve: half a sample)
                    lastClean = x[j];
                    float y = clean + (tape - clean) * tapeMix;
                    // no DC into the clipper (a lopsided wave has some once it is clipped, and Level would raise it)
                    const float t = (y - dc) * dcGain, low = t + dc;
                    dc = low + t;
                    y = (y - low) * amp;
                    peak = maxf (peak, absf (y));
                    sum[j] += y;
                }
                s.last[b] = last;
                s.lastClean[b] = lastClean;
                s.dc[b] = dc;
                peaks[b] = peak;
            }
            float lastSum = s.lastSum, peak = peaks[kBands], wetMix = from.wet;
            const float dWet = (to.wet - wetMix) * per;
            for (int j = 0; j < n; ++j)
            {
                if ((j & 3) == 0)
                    wetMix += dWet;
                peak = maxf (peak, absf (sum[j]));
                const float wet = curveMean (sum[j], lastSum);
                lastSum = sum[j];
                up[j] += (wet - up[j]) * wetMix;
            }
            s.lastSum = lastSum;
            peaks[kBands] = peak;
            s.os2.down (taps2, up, mid, 2 * m);
            float y[kChunk];
            s.os1.down (taps1, mid, y, m);
            float o = from.out;
            const float dOut = (to.out - o) * per;
            for (int i = 0; i < m; ++i)
            {
                o += dOut;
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
        Halfband<HalfbandTaps::kMaxLen, kChunk> os1;
        Halfband<kLen2, 2 * kChunk> os2;
        Svf f[7];
        float last[kBands], lastClean[kBands], dc[kBands], lastSum, lastDry;
    };
    struct Values // everything that ramps over a chunk
    {
        float gain[kBands], makeup[kBands], mix[kBands], amp[kBands], wet, out;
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
    // The lower split (Linkwitz-Riley, 24 dB an octave): f three filters, x at the ceiling's scale from here on.
    void split1 (Svf* f, const float* x, float* low, float* high, const SvfCoefs* co, bool moving, int m) const
    {
        Svf a = f[0], b = f[1], d = f[2];
        SvfCoefs c = still[0];
        for (int i = 0; i < 4 * m; ++i)
        {
            if (moving && (i & 3) == 0)
                c = co[i >> 2];
            cross (a, b, d, x[i] * kCeiling, c, low[i], high[i]);
        }
        f[0] = a;
        f[1] = b;
        f[2] = d;
    }
    // The upper one, and its all-pass on the band below, which has not been through it.
    void split2 (Svf* f, const float* x, float* low, float* high, float* below, const SvfCoefs* co, bool moving, int m) const
    {
        Svf a = f[0], b = f[1], d = f[2], e = f[3];
        SvfCoefs c = still[1];
        for (int i = 0; i < 4 * m; ++i)
        {
            if (moving && (i & 3) == 0)
                c = co[i >> 2];
            cross (a, b, d, x[i], c, low[i], high[i]);
            float lp;
            below[i] -= 2.0f * c.k * e.tick (below[i], c, lp);
        }
        f[0] = a;
        f[1] = b;
        f[2] = d;
        f[3] = e;
    }
    __attribute__ ((always_inline)) static void cross (Svf& a, Svf& b, Svf& d, float x, const SvfCoefs& c, float& low, float& high)
    {
        float lp, l, unused;
        const float bp = a.tick (x, c, lp), hp = x - c.k * bp - lp;
        b.tick (lp, c, l);
        const float bp2 = d.tick (hp, c, unused);
        low = l;
        high = hp - c.k * bp2 - unused;
    }
    // true when it has moved
    static bool glide (double& x, double t, double k)
    {
        if (x == t)
            return false;
        x += (t - x) * k;
        const double d = t - x;
        if (d < 1e-6 && d > -1e-6)
            x = t;
        return true;
    }
    bool move (Moved& x, double t, double by, int m)
    {
        const bool a = glide (x.at, t, smooth[m]), b = glide (x.by, by, modSmooth[m]);
        return a || b;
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
            if (level_ != levelSeen[b])
                ampAt[b] = (float)dbToGain (levelSeen[b] = level_);
            v.amp[b] = level_ <= kSilent ? 0.0f : ampAt[b];
        }
        for (int i = 0; i < kSplits; ++i)
        {
            const double oct = split[i].at + split[i].by;
            if (oct != splitSeen[i])
                splitHz[i] = std::clamp (exp2d (splitSeen[i] = oct), kFreqMin, 20000.0);
            const double hz = i ? std::max (splitHz[0], splitHz[i]) : splitHz[i]; // (they meet, and do not cross)
            if (hz != hzSeen[i])
            {
                hzSeen[i] = hz;
                hzNow[i] = (float)hz;
                gAt[i] = (float)tand (kPi * hz / (4.0 * sr));
                still[i].set (gAt[i], kDamp);
            }
            v.g[i] = gAt[i];
        }
        v.wet = (float)std::clamp (mixNow.at + mixNow.by, 0.0, 1.0);
        if (outDb != outSeen)
            outAt = (float)(dbToGain (outSeen = outDb) / tape::kClip);
        v.out = outAt;
        return v;
    }

    double sr = 48000.0, smooth[kChunk + 1] {}, modSmooth[kChunk + 1] {};
    HalfbandTaps taps1, taps2;
    float dcG = 0.0f, fall = 0.9f;
    Moved drive[kBands], level[kBands], split[kSplits], mixNow;
    double bandMix[kBands] {}, outDb = 0.0, driveSeen[kBands] = {-1.0, -1.0, -1.0};
    double levelSeen[kBands] = {1e9, 1e9, 1e9}, splitSeen[kSplits] = {1e9, 1e9}, splitHz[kSplits] {}, hzSeen[kSplits] {}, outSeen = 1e9;
    float gainAt[kBands] {}, makeupAt[kBands] {}, ampAt[kBands] {}, gAt[kSplits] {}, outAt = 1.0f; // (worked out when what they come from moves)
    SvfCoefs still[kSplits];
    Values now {};
    int lastChannels = 0;
    Channel ch[2];
};

} // namespace
} // namespace crunchr::nt
