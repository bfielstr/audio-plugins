// sweepr's DSP for the disting NT: two bells, each with an LFO on its frequency and its gain, into tapr's tape
// stage (tapr/nt/NtEngine.h, its Cut off). The bells' shape is the desktop's (src/core/BellShape.h);
// tests/nt_tests.cpp holds the whole to the desktop engine.
//
// What differs from src/core/Engine.cpp: the LFOs and the bells' shapes are worked out once a chunk (16 samples at
// most) with straight ramps between, the bells run in single precision, there is a second depth from the same LFO
// to the band's gain, and the song position comes from a clock (Clock below) instead of a host.
#pragma once

#include "tapr/nt/NtEngine.h"

#include "../src/core/BellShape.h"

namespace sweepr::nt {
inline namespace {

using namespace tapr::nt;
constexpr int kBands = 2;

// ---- the LFO: sweepr::dsp::lfoShape without the maths library or 64-bit conversions
inline double hashUnit (int32_t n, uint32_t seed)
{
    uint64_t x = (uint64_t)(int64_t)n * 0x9E3779B97F4A7C15ull ^ ((uint64_t)seed << 32 | seed);
    x ^= x >> 30;
    x *= 0xBF58476D1CE4E5B9ull;
    x ^= x >> 27;
    x *= 0x94D049BB133111EBull;
    x ^= x >> 31;
    const uint32_t hi = (uint32_t)(x >> 43), lo = (uint32_t)(x >> 11);
    return ((double)hi * 4294967296.0 + (double)lo) * (2.0 / 9007199254740992.0) - 1.0;
}
inline int32_t floorInt (double x)
{
    const int32_t i = (int32_t)x;
    return i > x ? i - 1 : i;
}
// sin (2 pi f), 0 <= f < 1
inline double sinCycle (double f)
{
    const double half = f < 0.5 ? f : f - 0.5; // 0 .. 0.5, then folded to 0 .. 0.25
    double s, c;
    sinCos (2.0 * kPi * (half < 0.25 ? half : 0.5 - half), s, c);
    return f < 0.5 ? s : -s;
}
inline double lfoShape (int shape, double pos, uint32_t seed)
{
    const int32_t whole = floorInt (pos);
    const double f = pos - whole;
    switch (shape)
    {
        case 0: return sinCycle (f);
        case 1: return f < 0.25 ? 4.0 * f : (f < 0.75 ? 2.0 - 4.0 * f : 4.0 * f - 4.0);
        case 2: return 2.0 * f - 1.0;
        case 3: return 1.0 - 2.0 * f;
        case 4: return f < 0.5 ? 1.0 : -1.0;
        case 5: return hashUnit (whole, seed);
        default:
        {
            const double a = hashUnit (whole, seed), b = hashUnit (whole + 1, seed);
            double h, c; // (1 - cos (pi f)) / 2 = sin^2 (pi f / 2)
            sinCos (0.5 * kPi * f, h, c);
            return a + (b - a) * h * h;
        }
    }
}

// one cycle in beats (Params.cpp's divisionBeats)
constexpr double kDivBeats[] = {0.125, 1.0 / 6.0, 0.25, 0.375, 1.0 / 3.0, 0.5, 0.75, 2.0 / 3.0, 1.0, 1.5, 4.0 / 3.0, 2.0, 3.0, 4.0, 8.0, 16.0};
constexpr int kNumDivs = 16;

// ---- where the synced LFOs are, in beats: the module's own tempo, or pulses (a clock input's or MIDI's). Between
// two pulses it moves at the rate of the last ones and waits at the next one, so it stops with the clock and is
// never off by more than a pulse.
class Clock
{
public:
    bool pulses = false; // follow pulses, else the tempo
    double bpm = 120.0;

    void setPulsesPerBeat (double p) { perBeat = p; }
    void reset (double sr)
    {
        beat = 0.0;
        count = started ? 0 : -1;
        fresh = (int)(0.01 * sr); // (the pulse that comes with a reset, up to 10 ms later, is this same first one)
        since = 0.0;
    }
    // MIDI Start: the next pulse is the first
    void startOnNextPulse ()
    {
        beat = 0.0;
        count = -1;
        fresh = 0;
    }
    // a pulse, ago samples before now
    void pulse (double ago)
    {
        if (fresh > 0 && started)
        {
            fresh = 0;
            since = ago;
            return;
        }
        const double length = since - ago;
        if (started && length > 1.0)
            period = period > 0.0 && length < 2.0 * period && length > 0.5 * period ? period + 0.3 * (length - period) : length;
        started = true;
        fresh = 0;
        ++count;
        since = ago;
    }
    void advance (int m, double sr)
    {
        beat += bpm / 60.0 / sr * m;
        since += m;
        if (fresh > 0)
            fresh -= m;
    }
    // the position, ahead samples from now
    double position (double ahead, double sr) const
    {
        if (!pulses)
            return beat + bpm / 60.0 / sr * ahead;
        if (count < 0)
            return 0.0;
        const double part = period > 0.0 ? std::min (1.0, (since + ahead) / period) : 0.0;
        return (count + std::max (0.0, part)) / perBeat;
    }

private:
    double beat = 0.0, perBeat = 4.0, since = 0.0, period = 0.0;
    int32_t count = -1;
    int fresh = 0;
    bool started = false;
};

// ---- a bell (bell::prototype): from the frequency, the poles' Q of a boost and the gain
inline Bell bellFor (double hz, double poleQ, double gainDb, double narrowest, double sr)
{
    double s, c;
    const double half = kPi * hz / sr;
    sinCos (half, s, c);
    const double damp = half / (s * c) / poleQ;
    const double poles = gainDb >= 0.0 ? damp : damp * std::max (-gainDb, narrowest) / bell::kCutWidth;
    return {s / c, poles, poles * dbToGain (gainDb)};
}
// the Q knob's position (0 .. 1) as the poles' Q, log2
inline double log2PoleQ (double knob)
{
    const double pos = std::clamp (knob, 0.0, 1.0) * bell::kSteps;
    const int i = std::min ((int)pos, bell::kSteps - 1);
    const double a = log2d (bell::kPoleQ[i]);
    return a + (pos - i) * (log2d (bell::kPoleQ[i + 1]) - a);
}

struct BandControls
{
    double log2Hz = 7.0, log2Q = 0.0; // (the poles' Q: log2PoleQ)
    float gainDb = 0.0f;
    bool lfoOn = true, sync = true;
    int div = 8, shape = 0;
    double rateHz = 1.0;
    float octaves = 1.0f, gainDepth = 0.0f; // the LFO's reach: octaves of frequency, dB of gain
    double phase = 0.0;                     // cycles
};

// what the CV inputs add to a band's controls
struct BandMod
{
    float octaves = 0.0f, q = 0.0f, db = 0.0f, rate = 0.0f; // q, rate: octaves
    float freqDepth = 0.0f, gainDepth = 0.0f;               // octaves, dB
};

class SweeprEngine
{
public:
    static constexpr int kChunk = Engine::kChunk;
    BandControls c[kBands];
    BandMod mod[kBands];
    bool link = false;
    Clock clock;
    Engine tape; // (its Controls: the tape, Mix, Output and the clips)

    // for the display: each bell and its frequency and gain as swept now
    Bell now[kBands] {};
    float hzNow[kBands] {}, dbNow[kBands] {};

    void prepare (double sampleRate)
    {
        tape.c.cutOn = false;
        tape.prepare (sampleRate);
        const double keep = expd (-1.0 / (0.002 * tape.sampleRate ())); // 2 ms
        double left = 1.0;
        for (int i = 0; i <= kChunk; ++i, left *= keep)
            modSmooth[i] = 1.0 - left;
        reset ();
    }
    double sampleRate () const { return tape.sampleRate (); }
    void reset ()
    {
        tape.reset ();
        for (int b = 0; b < kBands; ++b)
        {
            Band& s = band[b];
            s = Band {};
            s.logHz = c[b].log2Hz;
            s.logQ = c[b].log2Q;
            s.gainDb = c[b].gainDb;
            shape (b);
            s.g = (float)now[b].g;
            s.k = (float)now[b].poleDamp;
            s.m1 = (float)(now[b].zeroDamp - now[b].poleDamp);
        }
    }
    // a reset pulse or MIDI Start: every LFO from its Phase
    void restartFree ()
    {
        for (auto& s : band)
            s.cycles = 0.0;
    }

    // m: 4, 8, 12 or 16 samples; inR null: mono
    void chunk (const float* inL, const float* inR, float* outL, float* outR, int m)
    {
        const double sr = sampleRate (), middle = 0.5 * (m - 1);
        const int channels = inR ? 2 : 1;
        if (channels != lastChannels)
        {
            for (auto& s : band)
                s.svf[1] = {};
            lastChannels = channels;
        }

        double v[kBands], rate[kBands];
        for (int b = 0; b < kBands; ++b)
            rate[b] = mod[b].rate != 0.0f ? std::clamp (c[b].rateHz * exp2d (mod[b].rate), 0.001, 100.0) : c[b].rateHz;
        for (int b = 0; b < kBands; ++b)
        {
            const int lead = b == 1 && link ? 0 : b;
            const BandControls& l = c[lead];
            const double at = l.sync ? clock.position (middle, sr) / kDivBeats[l.div] : band[lead].cycles + rate[lead] / sr * middle;
            v[b] = lfoShape (l.shape, at + c[b].phase, kSeed[lead]);
        }
        const float* ins[2] = {inL, inR};
        float x[2][kChunk];
        for (int k = 0; k < channels; ++k)
            for (int i = 0; i < m; ++i)
                x[k][i] = ins[k][i];
        const double ks = tape.smoothing (m), per = 1.0 / m;
        for (int b = 0; b < kBands; ++b)
        {
            Band& s = band[b];
            const BandControls& t = c[b];
            glide (s.logHz, t.log2Hz, ks);
            glide (s.logQ, t.log2Q, ks);
            glide (s.gainDb, t.gainDb, ks);
            const BandMod& cv = mod[b];
            glide (s.modQ, cv.q, modSmooth[m]);
            glide (s.modOct, cv.octaves + (t.lfoOn ? (t.octaves + cv.freqDepth) * v[b] : 0.0), modSmooth[m]);
            glide (s.modDb, cv.db + (t.lfoOn ? (t.gainDepth + cv.gainDepth) * v[b] : 0.0), modSmooth[m]);
            // how much a CV has moved the gain in the last seconds, 0 .. 1 (an idle input's few mV do not count)
            const float moved = std::max (cv.db < 0.0f ? -cv.db : cv.db, cv.gainDepth < 0.0f ? -cv.gainDepth : cv.gainDepth);
            s.cvGain = std::max (s.cvGain * (1.0f - 0.5f * m / (float)sr), std::clamp (2.0f * (moved - 0.05f), 0.0f, 1.0f));
            s.cycles += rate[b] / sr * m;
            if (s.cycles >= 1e9)
                s.cycles -= 1e9;
            shape (b);

            const float dg = (float)((now[b].g - s.g) * per), dk = (float)((now[b].poleDamp - s.k) * per);
            const float dm = (float)((now[b].zeroDamp - now[b].poleDamp - s.m1) * per);
            for (int i = 0; i < m; ++i)
            {
                // the coefficients each sample from the ramped g and damping: a valid filter at every step
                s.g += dg;
                s.k += dk;
                s.m1 += dm;
                SvfCoefs co;
                co.a1 = 1.0f / (1.0f + s.g * (s.g + s.k));
                co.a2 = s.g * co.a1;
                co.a3 = s.g * co.a2;
                float lp;
                for (int k = 0; k < channels; ++k)
                    x[k][i] += s.m1 * s.svf[k].tick (x[k][i], co, lp);
            }
        }
        clock.advance (m, sr);

        bool ok = true;
        for (const auto& s : band)
            for (const auto& f : s.svf)
                ok = ok && __builtin_isfinite (f.ic1) && __builtin_isfinite (f.ic2);
        if (!ok) // (a NaN or an overflow at the input: start again)
        {
            reset ();
            for (int i = 0; i < m; ++i)
            {
                outL[i] = 0.0f;
                if (inR)
                    outR[i] = 0.0f;
            }
            return;
        }
        float dry[2][kChunk]; // (the outputs may be the inputs)
        for (int k = 0; k < channels; ++k)
            for (int i = 0; i < m; ++i)
                dry[k][i] = ins[k][i];
        tape.chunk (x[0], inR ? x[1] : nullptr, outL, outR, m, dry[0], dry[1]);
    }

private:
    static constexpr uint32_t kSeed[kBands] = {0x5EED0A11u, 0x5EED0B22u}; // the desktop's
    struct Band
    {
        double logHz = 0.0, logQ = 0.0, gainDb = 0.0, modOct = 0.0, modDb = 0.0, modQ = 0.0, cycles = 0.0;
        float g = 0.0f, k = 1.0f, m1 = 0.0f, cvGain = 0.0f;
        Svf svf[2] {};
    };
    static void glide (double& x, double t, double k)
    {
        x += (t - x) * k;
        const double d = t - x;
        if (d < 1e-9 && d > -1e-9)
            x = t;
    }
    void shape (int b)
    {
        const Band& s = band[b];
        const double sr = sampleRate (), db = std::clamp (s.gainDb + s.modDb, -36.0, 36.0);
        const double hz = std::clamp (exp2d (s.logHz + s.modOct), 10.0, 0.45 * sr);
        // A cut narrows without end towards 0 dB, so a gain swept through 0 would ring as it passes. While the LFO
        // or a CV moves the gain, a cut is never narrower than the boost it turns into (the same at -2.4 dB and deeper).
        const bool moving = c[b].lfoOn && c[b].gainDepth != 0.0f;
        const double q = s.modQ != 0.0 ? std::clamp (s.logQ + s.modQ, log2PoleQ (0.0), log2PoleQ (1.0)) : s.logQ;
        now[b] = bellFor (hz, exp2d (q), db, moving ? bell::kCutWidth : 0.01 + (bell::kCutWidth - 0.01) * s.cvGain, sr);
        hzNow[b] = (float)hz;
        dbNow[b] = (float)db;
    }

    Band band[kBands];
    double modSmooth[kChunk + 1] {};
    int lastChannels = 0;
};

} // namespace
} // namespace sweepr::nt
