// tapr's DSP for the disting NT (a Cortex-M7): the same chain as src/core/Engine.cpp and the same measured
// shapes (the shelf's table and the constants come from TapeShape.h and CutShape.h), in single precision, with
// no heap, and mono when only one input is patched. tests/nt_tests.cpp holds it to the desktop engine.
//
//   input -> [Cut, Pre] -> 4x up -> Drive -> [leveller, Pre] -> clipper -> [leveller, Post] -> 4x down
//         -> DC blocker -> Speed's shelf -> [Cut, Post] -> Mix -> Output -> Soft Clip, Hard Clip
//
// What differs: the smoothed controls move once a chunk (16 samples at most) with straight ramps between, and
// the clipper's anti-aliasing is the exact mean of the curve between two samples in closed form (the desktop's
// difference of antiderivatives would lose its digits in single precision).
#pragma once

#include "NtMath.h"

#include "../src/core/CutShape.h"
#include "sweepr/src/core/TapeShape.h"

#include <algorithm>

namespace tapr::nt {
inline namespace {

namespace tape = sweepr::tape;

// ---- the curve

// sin (x) / x from x^2, |x| <= pi / 2 (to 9e-7, -121 dB: the least greatest error three terms can have)
inline float sinc2 (float x2)
{
    return 1.0f + x2 * (-1.666594355e-1f + x2 * (8.315430876e-3f + x2 * -1.857542322e-4f));
}

// The sine clipper's mean between the last input and this one.
__attribute__ ((always_inline)) inline float curveMean (float x, float last)
{
    constexpr float L = (float)tape::kClip, inv = (float)(1.0 / tape::kClip), edge = 1.5707963f;
    const float u = x * inv, v = last * inv;
    const float lo = minf (u, v), hi = maxf (u, v);
    if (lo >= edge)
        return L;
    if (hi <= -edge)
        return -L;
    if (lo >= -edge && hi <= edge)
    {
        const float m = 0.5f * (lo + hi), h = 0.5f * (hi - lo);
        return L * m * sinc2 (m * m) * sinc2 (h * h);
    }
    // part on the sine, part on a flat top
    const float a = maxf (lo, -edge), b = minf (hi, edge);
    const float m = 0.5f * (a + b), h = 0.5f * (b - a);
    const float area = (b - a) * m * sinc2 (m * m) * sinc2 (h * h) + (hi - b) - (a - lo);
    return L * area / (hi - lo);
}

// ---- the oversampler: pluginkit's Oversampler4x (the same taps, so the same latency) without the heap

struct HalfbandTaps
{
    static constexpr int kMaxLen = 64;
    float odd[kMaxLen] {};
    float centre = 0.5f;
    int half = 0, len = 0, lat = 0;

    void design (double passEdge, int maxLen)
    {
        auto besselI0 = [] (double x) {
            double sum = 1.0, term = 1.0;
            const double hx = x * 0.5;
            for (int k = 1; k < 64 && term > 1e-14 * sum; ++k)
            {
                term *= (hx / k) * (hx / k);
                sum += term;
            }
            return sum;
        };
        constexpr double atten = 80.0, beta = 0.1102 * (atten - 8.7);
        const double df = std::max (0.005, 0.5 - passEdge);
        const double nf = (atten - 8.0) / (2.285 * 2.0 * kPi * df);
        int n = (int)nf;
        n += (nf > n ? 1 : 0) + 1;
        n = std::clamp (n, 5, 2 * maxLen - 1);
        n = 4 * ((n + 2) / 4) + 1;
        const int M = (n - 1) / 2;
        half = M / 2;
        len = 2 * half;
        lat = M;
        const double i0b = besselI0 (beta);
        // only the centre and the odd taps are not zero; sin (pi t / 2) is +-1 at an odd t
        double sum = 0.5;
        for (int j = 0; j < len; ++j)
        {
            const int t = 2 * j + 1 - M, at = t < 0 ? -t : t;
            const double r = 2.0 * (2 * j + 1) / (n - 1) - 1.0;
            const double w = besselI0 (beta * __builtin_sqrt (std::max (0.0, 1.0 - r * r))) / i0b;
            const double h = 0.5 * ((at & 2) ? -1.0 : 1.0) / (kPi * 0.5 * at) * w;
            odd[len - 1 - j] = (float)h;
            sum += h;
        }
        for (int j = 0; j < len; ++j)
            odd[j] = (float)(odd[j] / sum);
        centre = (float)(0.5 / sum);
    }
    // the taps are the same from both ends: one multiplication for two samples
    inline float dot (const float* w) const
    {
        const float *t = odd, *e = w + len - 1;
        const int n = len / 2;
        float a = 0.0f, b = 0.0f, c = 0.0f;
        int j = 0;
        for (; j + 3 <= n; j += 3, t += 3, w += 3, e -= 3)
        {
            a += t[0] * (w[0] + e[0]);
            b += t[1] * (w[1] + e[-1]);
            c += t[2] * (w[2] + e[-2]);
        }
        for (; j < n; ++j)
            a += *t++ * (*w++ + *e--);
        return a + b + c;
    }
};

// kMax taps, at most kBlock samples (at the lower rate) a call
template <int kMax, int kBlock>
struct Halfband
{
    // the last samples of the call before, then this one's
    float upHist[kMax + kBlock], oddHist[kMax + kBlock], evenHist[kMax / 2 + kBlock];
    float lastOdd;

    void reset () { *this = Halfband {}; }
    void up (const HalfbandTaps& t, const float* in, float* out, int n)
    {
        const int old = t.len - 1;
        float* const x = upHist + old;
        for (int i = 0; i < n; ++i)
            x[i] = 2.0f * in[i];
        const float centre = t.centre;
        const float *w = upHist, *mid = x - t.half;
        for (int i = 0; i < n; ++i)
        {
            out[2 * i] = centre * mid[i];
            out[2 * i + 1] = t.dot (w + i);
        }
        keep (upHist, n, old);
    }
    void down (const HalfbandTaps& t, const float* in, float* out, int n)
    {
        const int old = t.len - 1;
        float *const odd = oddHist + old, *const even = evenHist + t.half;
        odd[0] = lastOdd;
        for (int i = 0; i < n - 1; ++i)
            odd[i + 1] = in[2 * i + 1];
        lastOdd = in[2 * n - 1];
        for (int i = 0; i < n; ++i)
            even[i] = in[2 * i];
        const float centre = t.centre;
        for (int i = 0; i < n; ++i)
            out[i] = centre * evenHist[i] + t.dot (oddHist + i);
        keep (oddHist, n, old);
        keep (evenHist, n, t.half);
    }

private:
    static void keep (float* x, int from, int count)
    {
        for (int i = 0; i < count; ++i)
            x[i] = x[from + i];
    }
};

// ---- the filters (sweepr's Dsp.h in single precision)

struct SvfCoefs
{
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.0f, m1 = 0.0f;
    void set (double g, double damp)
    {
        const double a = 1.0 / (1.0 + g * (g + damp));
        a1 = (float)a;
        a2 = (float)(g * a);
        a3 = (float)(g * g * a);
        k = (float)damp;
    }
};
struct Svf
{
    float ic1, ic2;
    inline float tick (float x, const SvfCoefs& c, float& lp)
    {
        const float v3 = x - ic2;
        const float d1 = c.a2 * v3 + c.a1 * ic1;
        const float d2 = c.a2 * ic1 + c.a3 * v3; // (the low-pass less its state: small, so added last)
        lp = ic2 + d2;
        ic1 = 2.0f * d1 - ic1;
        ic2 += 2.0f * d2;
        return d1;
    }
};

// A Cut bell's shape at rate sr, as cut::prototype has it: g = tan (pi fc / sr) and the two dampings.
struct Bell
{
    double g, poleDamp, zeroDamp;
};
inline Bell bellAt (double hz, double gainDb, double sr)
{
    const double half = kPi * std::clamp (hz, 1.0, 0.49 * sr) / sr;
    double s, c;
    sinCos (half, s, c);
    const double damp = half / (s * c); // w0 / sin (w0): Q 1
    const double gain = dbToGain (gainDb);
    return gainDb >= 0.0 ? Bell {s / c, damp, damp * gain} : Bell {s / c, damp / gain, damp};
}

// Speed's shelf, as tape::shelfAt has it.
inline tape::Shelf shelfAt (double speed)
{
    constexpr int n = (int)(sizeof (tape::kShelfAt) / sizeof (tape::kShelfAt[0]));
    const double s = std::clamp (speed, 0.0, 1.0);
    int i = 0;
    while (i < n - 2 && s > tape::kShelfAt[i + 1][0])
        ++i;
    const double *a = tape::kShelfAt[i], *b = tape::kShelfAt[i + 1];
    const double t = (s - a[0]) / (b[0] - a[0]);
    return {a[1] * exp2d (t * log2d (b[1] / a[1])), a[2] + t * (b[2] - a[2]), a[3] + t * (b[3] - a[3]), a[4] + t * (b[4] - a[4])};
}

inline float softClip (float x)
{
    const float a = absf (x);
    if (a <= 0.5f)
        return x;
    const float s = x < 0.0f ? -1.0f : 1.0f;
    if (a >= 1.5f)
        return s;
    const float u = a - 0.5f;
    return s * (0.5f + u - 0.5f * u * u);
}

// ---- the controls, in plain units (Params.h's)
struct Controls
{
    bool tapeOn = true, compPost = false, cutOn = true, cutPost = true, softClip = false, hardClip = false;
    float drive = 0.75f, speed = 0.8f, comp = 0.35f, mix = 1.0f, outputDb = -4.4f;
    float cutDb[cut::kBands] = {0.0f, 0.0f, 0.0f};
    float cutHz[cut::kBands] = {(float)cut::kCentreHz[0], (float)cut::kCentreHz[1], (float)cut::kCentreHz[2]};
};

class Engine
{
public:
    static constexpr int kChunk = 16; // samples at most a chunk; every chunk is a multiple of 4
    Controls c;                       // the targets: written by the host's parameter calls

    // what the display shows: the highest peak into the curve since it was last cleared, the leveller's gain
    float peak = 0.0f, levelNow = 1.0f;

    void prepare (double sampleRate)
    {
        sr = sampleRate > 1000.0 ? sampleRate : 48000.0;
        const double pass = std::min (20000.0, 0.46 * sr);
        taps1.design (pass / sr, 64);
        taps2.design (pass / (2.0 * sr), kLen2);
        dryDelay = taps1.lat + taps2.lat / 2;
        const double keep = expd (-1.0 / (0.02 * sr)); // 20 ms
        double left = 1.0;
        for (int i = 0; i <= kChunk; ++i, left *= keep)
            smooth[i] = (float)(1.0 - left);
        fadeStep = (float)(1.0 / (0.01 * sr)); // 10 ms
        atk = (float)(1.0 - expd (-1.0 / (tape::kLevelAttack * 4.0 * sr)));
        rel = (float)(1.0 - expd (-1.0 / (tape::kLevelRelease * 4.0 * sr)));
        const double g = tand (kPi * 10.0 / sr);
        dcG = (float)(g / (1.0 + g));
        reset ();
    }
    double sampleRate () const { return sr; }
    int latency () const { return dryDelay; }

    float smoothing (int m) const { return smooth[m]; } // the controls' 20 ms glide over m samples

    // starts again from silence, every control at its target
    void reset ()
    {
        for (auto& s : ch)
            clear (s);
        env = 0.0f;
        levelNow = 1.0f;
        tapeAmt = c.tapeOn ? 1.0f : 0.0f;
        cutAmt = c.cutOn ? 1.0f : 0.0f;
        drive = c.drive;
        comp = c.comp;
        speed = c.speed;
        mix = c.mix;
        gain = driveGain (drive);
        outDb = c.outputDb;
        out = (float)dbToGain (outDb);
        setShelf ();
        for (int b = 0; b < cut::kBands; ++b)
        {
            cutDb[b] = c.cutDb[b];
            cutLog[b] = (float)log2d (c.cutHz[b]);
            setBell (b);
        }
    }

    // m: 4, 8, 12 or 16 samples. inR null: mono (outR is not written). In place is fine.
    // dryL, dryR: what Mix blends with, when it is not the input (sweepr's bells come before this).
    void chunk (const float* inL, const float* inR, float* outL, float* outR, int m, const float* dryL = nullptr, const float* dryR = nullptr)
    {
        const int channels = inR ? 2 : 1;
        if (channels != lastChannels)
        {
            clear (ch[1]);
            lastChannels = channels;
        }
        const float* ins[2] = {inL, inR};
        const float* drys[2] = {dryL ? dryL : inL, dryL ? dryR : inR};
        float* outs[2] = {outL, outR};
        const float per = m == 16 ? 1.0f / 16.0f : 1.0f / (float)m;

        // the controls: each glides to its target; the audio ramps between the chunk's ends
        const float tape0 = tapeAmt, cut0 = cutAmt, gain0 = gain, comp0 = comp, mix0 = mix, out0 = out;
        fade (tapeAmt, c.tapeOn, m);
        fade (cutAmt, c.cutOn, m);
        if (glide (drive, c.drive, smooth[m], 1e-5f))
            gain = driveGain (drive);
        glide (comp, c.comp, smooth[m], 1e-5f);
        if (glide (speed, c.speed, smooth[m], 1e-5f))
            setShelf ();
        glide (mix, c.mix, smooth[m], 1e-5f);
        if (glide (outDb, c.outputDb, smooth[m], 1e-4f))
            out = (float)dbToGain (outDb);
        for (int b = 0; b < cut::kBands; ++b)
        {
            if (c.cutHz[b] != cutHzSeen[b])
            {
                cutHzSeen[b] = c.cutHz[b];
                cutLogT[b] = (float)log2d (c.cutHz[b]);
            }
            const bool movedDb = glide (cutDb[b], c.cutDb[b], smooth[m], 1e-4f);
            const bool movedHz = glide (cutLog[b], cutLogT[b], smooth[m], 1e-5f);
            if (movedDb || movedHz)
                setBell (b);
        }
        const bool tapeOn = tape0 > 0.0f || tapeAmt > 0.0f, cutOn = cut0 > 0.0f || cutAmt > 0.0f;
        const float dTape = (tapeAmt - tape0) * per, dCut = (cutAmt - cut0) * per;

        float x[2][kChunk], up[2][4 * kChunk], mid[2 * kChunk];
        for (int k = 0; k < channels; ++k)
        {
            Channel& s = ch[k];
            for (int i = 0; i < m; ++i)
            {
                x[k][i] = ins[k][i];
                s.dry[(dryPos + i) & kDryMask] = drys[k][i];
            }
            if (cutOn && !c.cutPost)
                bells (s, x[k], m, cut0, dCut);
            s.os1.up (taps1, x[k], mid, m);
            s.os2.up (taps2, mid, up[k], 2 * m);
        }

        if (tapeOn)
        {
            const float dGain = (gain - gain0) * per, kComp = (float)tape::kLevelAmount;
            if (c.compPost)
                channels == 2 ? tapeLoop<2, true> (up, m, tape0, dTape, gain0, dGain, kComp * comp0, kComp * (comp - comp0) * per)
                              : tapeLoop<1, true> (up, m, tape0, dTape, gain0, dGain, kComp * comp0, kComp * (comp - comp0) * per);
            else
                channels == 2 ? tapeLoop<2, false> (up, m, tape0, dTape, gain0, dGain, kComp * comp0, kComp * (comp - comp0) * per)
                              : tapeLoop<1, false> (up, m, tape0, dTape, gain0, dGain, kComp * comp0, kComp * (comp - comp0) * per);
        }
        else
        {
            env = 0.0f;
            levelNow = 1.0f;
            ch[0].lastZ = ch[1].lastZ = (float)tape::kBias;
        }

        bool ok = __builtin_isfinite (env);
        for (int k = 0; k < channels; ++k)
        {
            Channel& s = ch[k];
            float* w = x[k];
            s.os2.down (taps2, up[k], mid, 2 * m);
            s.os1.down (taps1, mid, w, m);
            if (tapeOn)
            {
                float amt = tape0, dc = s.dc;
                const float high = shelfHigh, middle = shelfMid, dcGain = dcG;
                const SvfCoefs co = shelfC;
                Svf shelf = s.shelf;
                for (int i = 0; i < m; ++i)
                {
                    amt += dTape;
                    const float in = w[i];
                    const float v = (in - dc) * dcGain, y = v + dc; // the DC blocker's low-pass
                    dc = y + v;
                    float lp;
                    const float f = in - y, bp = shelf.tick (f, co, lp);
                    const float shelved = high * (f - co.k * bp - lp) + middle * bp + lp;
                    w[i] = in + (shelved - in) * amt;
                }
                s.dc = dc;
                s.shelf = shelf;
            }
            if (cutOn && c.cutPost)
                bells (s, w, m, cut0, dCut);

            float mx = mix0, o = out0;
            const float dMix = (mix - mix0) * per, dOut = (out - out0) * per;
            for (int i = 0; i < m; ++i)
            {
                mx += dMix;
                o += dOut;
                const float dry = s.dry[(dryPos + i - dryDelay) & kDryMask];
                float y = (dry + (w[i] - dry) * mx) * o;
                if (c.softClip)
                    y = softClip (y);
                if (c.hardClip)
                    y = std::clamp (y, -1.0f, 1.0f);
                outs[k][i] = y;
            }
            ok = ok && __builtin_isfinite (outs[k][m - 1]) && __builtin_isfinite (s.shelf.ic2) && __builtin_isfinite (s.dc);
            for (const auto& f : s.cutF)
                ok = ok && __builtin_isfinite (f.ic2);
        }
        dryPos = (dryPos + m) & kDryMask;
        if (!ok) // (a NaN or an overflow at the input: start again)
        {
            reset ();
            for (int k = 0; k < channels; ++k)
                for (int i = 0; i < m; ++i)
                    outs[k][i] = 0.0f;
        }
    }

private:
    static constexpr int kLen2 = 16, kDry = 128, kDryMask = kDry - 1;
    struct Channel
    {
        Halfband<HalfbandTaps::kMaxLen, kChunk> os1;
        Halfband<kLen2, 2 * kChunk> os2;
        float dry[kDry];
        Svf shelf, cutF[cut::kBands];
        float dc, lastZ;
    };

    static void clear (Channel& s)
    {
        s.os1.reset ();
        s.os2.reset ();
        for (float& v : s.dry)
            v = 0.0f;
        s.shelf = {};
        for (auto& f : s.cutF)
            f = {};
        s.dc = 0.0f;
        s.lastZ = (float)tape::kBias;
    }
    static float driveGain (double d) { return (float)dbToGain (tape::driveDb (d)); }
    // moves x towards t; false when it was there already
    static bool glide (float& x, float t, float k, float eps)
    {
        if (x == t)
            return false;
        x += (t - x) * k;
        const float d = t - x;
        if (d < eps && d > -eps)
            x = t;
        return true;
    }
    void fade (float& amt, bool on, int m) const
    {
        const float step = fadeStep * (float)m;
        amt = on ? std::min (1.0f, amt + step) : std::max (0.0f, amt - step);
    }
    void setShelf ()
    {
        const tape::Shelf s = shelfAt (speed);
        shelfC.set (tand (kPi * std::min (s.corner, 0.45 * sr) / sr), s.a1);
        shelfHigh = (float)dbToGain (s.gainDb);
        shelfMid = (float)s.b1;
    }
    void setBell (int b)
    {
        const Bell p = bellAt (exp2d (cutLog[b]), cutDb[b], sr);
        cutC[b].set (p.g, p.poleDamp);
        cutC[b].m1 = (float)(p.zeroDamp - p.poleDamp);
    }
    void bells (Channel& s, float* x, int m, float amt, float dAmt)
    {
        const bool whole = amt == 1.0f && dAmt == 0.0f;
        float in[kChunk];
        for (int i = 0; i < m && !whole; ++i)
            in[i] = x[i];
        for (int b = 0; b < cut::kBands; ++b)
        {
            if (cutC[b].m1 == 0.0f) // (0 dB)
            {
                s.cutF[b] = {};
                continue;
            }
            const SvfCoefs co = cutC[b];
            Svf f = s.cutF[b];
            float lp;
            for (int i = 0; i < m; ++i)
                x[i] += co.m1 * f.tick (x[i], co, lp);
            s.cutF[b] = f;
        }
        for (int i = 0; i < m && !whole; ++i)
        {
            amt += dAmt;
            x[i] = in[i] + (x[i] - in[i]) * amt;
        }
    }
    template <int N, bool kLevelPost>
    void tapeLoop (float (*up)[4 * kChunk], int m, float amt, float dAmt, float g, float dG, float cmp, float dCmp)
    {
        constexpr float bias = (float)tape::kBias, rest = (float)tape::kBias; // (sin (x) = x to 1e-9 here)
        // (all of it in locals: the compiler can not know that up is not a part of this)
        const float attack = atk, release = rel;
        float pk = peak, follow = env, now = levelNow, last[N];
        for (int k = 0; k < N; ++k)
            last[k] = ch[k].lastZ;
        auto level = [&] (float a) {
            follow += (a - follow) * (a > follow ? attack : release);
            now = 1.0f / (1.0f + cmp * follow);
        };
        for (int i = 0; i < m; ++i)
        {
            amt += dAmt;
            g += dG;
            cmp += dCmp;
            for (int j = 4 * i; j < 4 * i + 4; ++j)
            {
                float z[N], y[N], a = 0.0f;
                for (int k = 0; k < N; ++k)
                {
                    z[k] = g * up[k][j];
                    a = maxf (a, absf (z[k]));
                }
                if (!kLevelPost)
                {
                    level (a);
                    a *= now;
                    for (int k = 0; k < N; ++k)
                        z[k] *= now;
                }
                pk = maxf (pk, a);
                a = 0.0f;
                for (int k = 0; k < N; ++k)
                {
                    const float zb = z[k] + bias;
                    y[k] = curveMean (zb, last[k]) - rest;
                    last[k] = zb;
                    a = maxf (a, absf (y[k]));
                }
                if (kLevelPost)
                {
                    level (a);
                    for (int k = 0; k < N; ++k)
                        y[k] *= now;
                }
                for (int k = 0; k < N; ++k)
                    up[k][j] += (y[k] - up[k][j]) * amt;
            }
        }
        peak = pk;
        env = follow;
        levelNow = now;
        for (int k = 0; k < N; ++k)
            ch[k].lastZ = last[k];
    }

    double sr = 48000.0;
    HalfbandTaps taps1, taps2;
    float smooth[kChunk + 1] {};
    float fadeStep = 0.0f, atk = 0.0f, rel = 0.0f, dcG = 0.0f;
    // the controls as they are now
    float tapeAmt = 1.0f, cutAmt = 1.0f, drive = 0.75f, gain = 1.0f, comp = 0.35f, speed = 0.8f, mix = 1.0f, outDb = 0.0f, out = 1.0f;
    float cutDb[cut::kBands] {}, cutLog[cut::kBands] {}, cutLogT[cut::kBands] {}, cutHzSeen[cut::kBands] {};
    SvfCoefs shelfC, cutC[cut::kBands];
    float shelfHigh = 1.0f, shelfMid = 1.0f;
    float env = 0.0f;
    int dryPos = 0, dryDelay = 0, lastChannels = 0;
    Channel ch[2];
};

} // namespace
} // namespace tapr::nt
