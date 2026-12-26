// splitr's DSP: the input into a high-pass and a low-pass side by side, each with its own frequency, Q, slope and
// volume, each moved by its own LFO (sweepr/nt/Lfo.h), and their sum. No heap and no maths library (tapr/nt/NtMath.h), for the disting NT's Cortex-M7.
//
//   input -+-> high-pass -> Volume -+-> Output -> Soft Clip, Hard Clip
//          +-> low-pass  -> Volume -+
//
// A slope is a Butterworth filter of that order: a one-pole (6 and 18 dB) and two-pole sections. Q scales one
// section, the broadest, so the filter's gain at its frequency is Q at every slope (0.71: -3 dB, no bump).
#pragma once

#include "sweepr/nt/Lfo.h"
#include "tapr/nt/NtEngine.h"

namespace splitr::nt {
inline namespace {

using namespace tapr::nt;
using sweepr::nt::LfoControls, sweepr::nt::Lfos, sweepr::nt::LfoInputs;

enum
{
    kHigh,
    kLow,
    kBands
};
constexpr double kFreqMin = 20.0, kFreqOctaves = 9.96578428466209;     // 20 Hz .. 20 kHz
constexpr double kQMin = 0.3, kQOctaves = 5.73696559416621;            // 0.3 .. 16
constexpr double kButterworth = 0.70710678118654752;
constexpr float kSilent = -60.0f; // dB, and below: off

constexpr int kSlopes = 6, kMaxSections = 4;
struct Slope
{
    bool onePole;
    int sections;
    float q[kMaxSections]; // (the first is the one that Q scales)
};
constexpr Slope kSlopeTable[kSlopes] = {
    {true, 0, {}},                                               // 6 dB an octave
    {false, 1, {0.70710678f}},                                   // 12
    {true, 1, {1.0f}},                                           // 18
    {false, 2, {0.54119610f, 1.30656296f}},                      // 24
    {false, 3, {0.51763809f, 0.70710678f, 1.93185165f}},         // 36
    {false, 4, {0.50979558f, 0.60134489f, 0.89997622f, 2.56291545f}}, // 48
};

struct BandControls : LfoControls
{
    double log2Hz = 10.0, log2Q = -0.5;
    float volumeDb = 0.0f;
    int slope = 1;
    float octaves = 0.0f, qDepth = 0.0f, dbDepth = 0.0f; // the LFO's reach: octaves of frequency and of Q, dB
};
// what the CV inputs add
struct BandMod
{
    float octaves = 0.0f, q = 0.0f, db = 0.0f, rate = 0.0f; // (q, rate: octaves)
    float freqDepth = 0.0f, dbDepth = 0.0f;
};
struct Complex
{
    double re, im;
};
inline Complex times (Complex a, Complex b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
inline Complex over (Complex a, Complex b)
{
    const double d = 1.0 / (b.re * b.re + b.im * b.im);
    return {(a.re * b.re + a.im * b.im) * d, (a.im * b.re - a.re * b.im) * d};
}

class SplitrEngine : public Lfos
{
public:
    static constexpr int kChunk = 16;
    BandControls c[kBands];
    BandMod mod[kBands];
    bool invertHigh = false, softClipOn = true, hardClipOn = false;
    float outputDb = 0.0f;

    // for the display: each band as modulated now
    float hzNow[kBands] {}, dbNow[kBands] {};

    void prepare (double sampleRate)
    {
        sr = lfoSampleRate = sampleRate;
        const double knob = expd (-1.0 / (0.020 * sr)), cv = expd (-1.0 / (0.002 * sr));
        double a = 1.0, b = 1.0;
        for (int i = 0; i <= kChunk; ++i, a *= knob, b *= cv)
        {
            smooth[i] = 1.0 - a;
            modSmooth[i] = 1.0 - b;
        }
        for (Seen& s : seen)
            s = Seen {}; // (they hold the sample rate)
        reset ();
    }
    double sampleRate () const { return sr; }
    void reset ()
    {
        resetLfos ();
        for (int b = 0; b < kBands; ++b)
        {
            Band& s = band[b];
            s = Band {};
            s.logHz = c[b].log2Hz;
            s.logQ = c[b].log2Q;
            s.db = c[b].volumeDb;
            s.slope = c[b].slope;
            s.sign = signOf (b);
            const Target t = target (b);
            s.g = t.g;
            s.k = t.k;
            s.amp = t.amp;
        }
        outDb = outputDb;
        out = (float)dbToGain (outDb);
    }

    // m: 4, 8, 12 or 16 samples of 1 or 2 channels; each band after its Volume into bands, not yet through finish
    void chunk (const float* const* in, int channels, float (*bands)[2][kChunk], int m)
    {
        if (channels != lastChannels)
        {
            for (auto& s : band)
                s.ch[1] = {};
            lastChannels = channels;
        }
        double v[kBands];
        const LfoControls* const lfos[kBands] = {&c[0], &c[1]};
        const float rates[kBands] = {mod[0].rate, mod[1].rate};
        runLfos (lfos, rates, m, v);
        const float per = 1.0f / (float)m;
        bool ok = true;
        for (int b = 0; b < kBands; ++b)
        {
            Band& s = band[b];
            glide (s.logHz, c[b].log2Hz, smooth[m]);
            glide (s.logQ, c[b].log2Q, smooth[m]);
            glide (s.db, c[b].volumeDb, smooth[m]);
            glide (s.sign, signOf (b), smooth[m]);
            const double by = c[b].lfoOn ? v[b] : 0.0;
            glide (s.modOct, mod[b].octaves + (c[b].octaves + mod[b].freqDepth) * by, modSmooth[m]);
            glide (s.modQ, mod[b].q + c[b].qDepth * by, modSmooth[m]);
            // (a filter that is off stays off, unless a CV opens it)
            const bool off = c[b].volumeDb <= kSilent && mod[b].db <= 0.0f;
            glide (s.modDb, mod[b].db + (off ? 0.0 : (c[b].dbDepth + mod[b].dbDepth) * by), modSmooth[m]);
            // another slope: down in 4 ms, change over in silence, and up again
            const float fade = (float)(m / (0.004 * sr));
            if (s.slope != c[b].slope)
            {
                s.gate = std::max (0.0f, s.gate - fade);
                if (s.gate == 0.0f && s.amp == 0.0f)
                {
                    s.slope = c[b].slope;
                    s.ch[0] = s.ch[1] = {};
                }
            }
            else
                s.gate = std::min (1.0f, s.gate + fade);

            const Target t = target (b);
            const float dg = (t.g - s.g) * per, dk = (t.k - s.k) * per, da = (t.amp - s.amp) * per;
            const Slope& shape = kSlopeTable[s.slope];
            const bool still = dg == 0.0f && dk == 0.0f;
            // the coefficients: once when the band stands still, else each sample from the ramped g and damping (a valid
            // filter at every step)
            float gs[kChunk], ks[kChunk];
            const int steps = still ? 1 : m;
            for (int i = 0; i < steps; ++i)
            {
                gs[i] = s.g += dg;
                ks[i] = s.k += dk;
            }
            for (int k = 0; k < channels; ++k)
                for (int i = 0; i < m; ++i)
                    bands[b][k][i] = in[k][i];
            if (shape.onePole)
                for (int k = 0; k < channels; ++k)
                {
                    float *y = bands[b][k], z = s.ch[k].one, a = 0.0f;
                    for (int i = 0; i < m; ++i)
                    {
                        if (i < steps)
                            a = gs[i] / (1.0f + gs[i]);
                        const float v = (y[i] - z) * a, lp = v + z;
                        z = lp + v;
                        y[i] = b == kHigh ? y[i] - lp : lp;
                    }
                    s.ch[k].one = z;
                }
            for (int j = 0; j < shape.sections; ++j)
            {
                SvfCoefs co[kChunk];
                const float fixed = 1.0f / shape.q[j];
                for (int i = 0; i < steps; ++i)
                {
                    co[i].k = j == 0 ? ks[i] : fixed;
                    co[i].a1 = 1.0f / (1.0f + gs[i] * (gs[i] + co[i].k));
                    co[i].a2 = gs[i] * co[i].a1;
                    co[i].a3 = gs[i] * co[i].a2;
                }
                for (int k = 0; k < channels; ++k)
                {
                    float* y = bands[b][k];
                    Svf f = s.ch[k].svf[j];
                    auto run = [&] (auto&& coefs) {
                        float lp;
                        if (b == kHigh)
                            for (int i = 0; i < m; ++i)
                            {
                                const SvfCoefs& c = coefs (i);
                                const float bp = f.tick (y[i], c, lp);
                                y[i] = y[i] - c.k * bp - lp;
                            }
                        else
                            for (int i = 0; i < m; ++i)
                            {
                                f.tick (y[i], coefs (i), lp);
                                y[i] = lp;
                            }
                    };
                    const SvfCoefs one = co[0];
                    if (still)
                        run ([&] (int) -> const SvfCoefs& { return one; });
                    else
                        run ([&] (int i) -> const SvfCoefs& { return co[i]; });
                    s.ch[k].svf[j] = f;
                }
            }
            for (int k = 0; k < channels; ++k)
            {
                float amp = s.amp, *y = bands[b][k];
                for (int i = 0; i < m; ++i)
                {
                    amp += da;
                    y[i] *= amp;
                }
            }
            s.g = t.g; // (no rounding left over)
            s.k = t.k;
            s.amp = t.amp;
            for (int k = 0; k < channels; ++k)
            {
                ok = ok && __builtin_isfinite (s.ch[k].one) && __builtin_isfinite (bands[b][k][m - 1]);
                for (const auto& f : s.ch[k].svf)
                    ok = ok && __builtin_isfinite (f.ic1) && __builtin_isfinite (f.ic2);
            }
        }
        out0 = out;
        if (outDb != outputDb)
        {
            glide (outDb, outputDb, smooth[m]);
            out = (float)dbToGain (outDb);
        }
        if (!ok) // (a NaN or an overflow at the input: start again)
        {
            reset ();
            for (int b = 0; b < kBands; ++b)
                for (int k = 0; k < channels; ++k)
                    for (int i = 0; i < m; ++i)
                        bands[b][k][i] = 0.0f;
        }
    }
    // Output and the clips, over the chunk just made: once for each output that is used
    void finish (float* x, int m) const
    {
        const float d = (out - out0) / (float)m;
        float o = out0;
        for (int i = 0; i < m; ++i)
        {
            o += d;
            float y = x[i] * o;
            if (softClipOn)
                y = softClip (y);
            if (hardClipOn)
                y = std::clamp (y, -1.0f, 1.0f);
            x[i] = y;
        }
    }

    // a band's response at hz, with its volume; as modulated now, or (still) at the settings
    Complex response (int b, double hz, bool still) const
    {
        const Band& s = band[b];
        const double f0 = still ? std::clamp (exp2d (c[b].log2Hz), 10.0, 0.45 * sr) : hzNow[b];
        const double q = exp2d (still ? c[b].log2Q : clampQ (s.logQ + s.modQ)), db = still ? c[b].volumeDb : dbNow[b];
        const Slope& shape = kSlopeTable[c[b].slope];
        const double w = tand (kPi * std::min (hz, 0.49 * sr) / sr) / tand (kPi * f0 / sr), w2 = w * w;
        Complex h {db <= kSilent ? 0.0 : dbToGain (db) * signOf (b), 0.0};
        if (shape.onePole)
            h = over (times (h, b == kHigh ? Complex {0.0, w} : Complex {1.0, 0.0}), {1.0, w});
        for (int j = 0; j < shape.sections; ++j)
            h = over (times (h, {b == kHigh ? -w2 : 1.0, 0.0}), {1.0 - w2, w / (shape.q[j] * (j == 0 ? q / kButterworth : 1.0))});
        return h;
    }

private:
    struct Channel
    {
        float one = 0.0f;
        Svf svf[kMaxSections] {};
    };
    struct Band
    {
        double logHz = 0.0, logQ = 0.0, db = 0.0, sign = 1.0, modOct = 0.0, modQ = 0.0, modDb = 0.0;
        float g = 0.0f, k = 1.0f, amp = 0.0f, gate = 1.0f;
        int slope = 1;
        Channel ch[2];
    };
    struct Target
    {
        float g, k, amp;
    };
    struct Seen
    {
        double oct = 1e9, logQ = 1e9, db = 1e9, q = 1.0, gain = 1.0;
        float g = 0.0f;
    };
    double signOf (int b) const { return b == kHigh && invertHigh ? -1.0 : 1.0; }
    static double clampQ (double log2Q) { return std::clamp (log2Q, -1.73696559416621, 4.0); }
    static void glide (double& x, double t, double k)
    {
        x += (t - x) * k;
        const double d = t - x;
        if (d < 1e-9 && d > -1e-9)
            x = t;
    }
    Target target (int b)
    {
        const Band& s = band[b];
        Seen& was = seen[b];
        const double oct = s.logHz + s.modOct, logQ = clampQ (s.logQ + s.modQ), db = std::min (s.db + s.modDb, 24.0);
        const Slope& shape = kSlopeTable[s.slope];
        // (only what has changed is worked out)
        if (oct != was.oct)
        {
            const double hz = std::clamp (exp2d (was.oct = oct), 10.0, 0.45 * sr);
            hzNow[b] = (float)hz;
            was.g = (float)tand (kPi * hz / sr);
        }
        if (logQ != was.logQ)
            was.q = exp2d (was.logQ = logQ) / kButterworth;
        if (db != was.db)
            was.gain = dbToGain (was.db = db);
        dbNow[b] = (float)std::max (db, (double)kSilent);
        return {was.g, shape.sections ? (float)(1.0 / (shape.q[0] * was.q)) : 1.0f, db <= kSilent ? 0.0f : (float)(was.gain * s.sign) * s.gate};
    }

    Band band[kBands];
    Seen seen[kBands];
    double sr = 48000.0, smooth[kChunk + 1] {}, modSmooth[kChunk + 1] {}, outDb = 0.0;
    float out = 1.0f, out0 = 1.0f;
    int lastChannels = 0;
};

} // namespace
} // namespace splitr::nt
