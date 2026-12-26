// sweepr's DSP for the disting NT: two bells, each with an LFO on its frequency and its gain, into tapr's tape
// stage (tapr/nt/NtEngine.h, its Cut off). The bells' shape is the desktop's (src/core/BellShape.h);
// tests/nt_tests.cpp holds the whole to the desktop engine.
//
// What differs from src/core/Engine.cpp: the LFOs and the bells' shapes are worked out once a chunk (16 samples at
// most) with straight ramps between, the bells run in single precision, there is a second depth from the same LFO
// to the band's gain, and the song position comes from a clock (Clock in Lfo.h) instead of a host.
#pragma once

#include "Lfo.h"
#include "tapr/nt/NtEngine.h"

#include "../src/core/BellShape.h"

namespace sweepr::nt {
inline namespace {

using namespace tapr::nt;
constexpr int kBands = 2;

// ---- a bell (bell::prototype): from the frequency, the poles' Q of a boost and the gain
inline Bell bellFor (double hz, double poleQ, double gainDb, double gain, double narrowest, double sr)
{
    double s, c;
    const double half = kPi * hz / sr;
    sinCos (half, s, c);
    const double damp = half / (s * c) / poleQ;
    const double poles = gainDb >= 0.0 ? damp : damp * std::max (-gainDb, narrowest) / bell::kCutWidth;
    return {s / c, poles, poles * gain};
}
inline Bell bellFor (double hz, double poleQ, double gainDb, double narrowest, double sr) { return bellFor (hz, poleQ, gainDb, dbToGain (gainDb), narrowest, sr); }
// the Q knob's position (0 .. 1) as the poles' Q, log2
inline double log2PoleQ (double knob)
{
    const double pos = std::clamp (knob, 0.0, 1.0) * bell::kSteps;
    const int i = std::min ((int)pos, bell::kSteps - 1);
    const double a = log2d (bell::kPoleQ[i]);
    return a + (pos - i) * (log2d (bell::kPoleQ[i + 1]) - a);
}

struct BandControls : LfoControls
{
    double log2Hz = 7.0, log2Q = 0.0; // (the poles' Q: log2PoleQ)
    float gainDb = 0.0f;
    float octaves = 1.0f, gainDepth = 0.0f; // the LFO's reach: octaves of frequency, dB of gain
};

// what the CV inputs add to a band's controls
struct BandMod
{
    float octaves = 0.0f, q = 0.0f, db = 0.0f, rate = 0.0f; // q, rate: octaves
    float freqDepth = 0.0f, gainDepth = 0.0f;               // octaves, dB
};

class SweeprEngine : public Lfos
{
public:
    static constexpr int kChunk = Engine::kChunk;
    BandControls c[kBands];
    BandMod mod[kBands];
    Engine tape; // (its Controls: the tape, Mix, Output and the clips)

    // for the display: each bell and its frequency and gain as swept now
    Bell now[kBands] {};
    float hzNow[kBands] {}, dbNow[kBands] {};

    void prepare (double sampleRate)
    {
        tape.c.cutOn = false;
        tape.prepare (sampleRate);
        lfoSampleRate = tape.sampleRate ();
        const double keep = expd (-1.0 / (0.002 * tape.sampleRate ())); // 2 ms
        double left = 1.0;
        for (int i = 0; i <= kChunk; ++i, left *= keep)
            modSmooth[i] = 1.0 - left;
        lowestQ = log2PoleQ (0.0);
        highestQ = log2PoleQ (1.0);
        reset ();
    }
    double sampleRate () const { return tape.sampleRate (); }
    void reset ()
    {
        tape.reset ();
        resetLfos ();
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
    // m: 4, 8, 12 or 16 samples; inR null: mono
    void chunk (const float* inL, const float* inR, float* outL, float* outR, int m)
    {
        const double sr = sampleRate ();
        const int channels = inR ? 2 : 1;
        if (channels != lastChannels)
        {
            for (auto& s : band)
                s.svf[1] = {};
            lastChannels = channels;
        }

        double v[kBands];
        const LfoControls* const lfos[kBands] = {&c[0], &c[1]};
        const float rates[kBands] = {mod[0].rate, mod[1].rate};
        runLfos (lfos, rates, m, v);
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
            shape (b);

            const float dg = (float)((now[b].g - s.g) * per), dk = (float)((now[b].poleDamp - s.k) * per);
            const float dm = (float)((now[b].zeroDamp - now[b].poleDamp - s.m1) * per);
            if (s.m1 == 0.0f && dm == 0.0f) // (0 dB: nothing to do)
            {
                s.g = (float)now[b].g;
                s.k = (float)now[b].poleDamp;
                s.svf[0] = s.svf[1] = {};
                continue;
            }
            float g = s.g, damp = s.k, m1 = s.m1;
            Svf left = s.svf[0], right = s.svf[1];
            for (int i = 0; i < m; ++i)
            {
                // the coefficients each sample from the ramped g and damping: a valid filter at every step
                g += dg;
                damp += dk;
                m1 += dm;
                SvfCoefs co;
                co.a1 = 1.0f / (1.0f + g * (g + damp));
                co.a2 = g * co.a1;
                co.a3 = g * co.a2;
                float lp;
                x[0][i] += m1 * left.tick (x[0][i], co, lp);
                if (channels == 2)
                    x[1][i] += m1 * right.tick (x[1][i], co, lp);
            }
            s.g = g;
            s.k = damp;
            s.m1 = m1;
            s.svf[0] = left;
            s.svf[1] = right;
        }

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
    struct Band
    {
        double logHz = 0.0, logQ = 0.0, gainDb = 0.0, modOct = 0.0, modDb = 0.0, modQ = 0.0;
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
        const double q = s.modQ != 0.0 ? std::clamp (s.logQ + s.modQ, lowestQ, highestQ) : s.logQ;
        if (q != qSeen[b])
            qAt[b] = exp2d (qSeen[b] = q);
        if (db != dbSeen[b])
            gainAt[b] = dbToGain (dbSeen[b] = db);
        now[b] = bellFor (hz, qAt[b], db, gainAt[b], moving ? bell::kCutWidth : 0.01 + (bell::kCutWidth - 0.01) * s.cvGain, sr);
        hzNow[b] = (float)hz;
        dbNow[b] = (float)db;
    }

    Band band[kBands];
    double modSmooth[kChunk + 1] {}, lowestQ = 0.0, highestQ = 0.0;
    double qSeen[kBands] = {1e9, 1e9}, qAt[kBands] {}, dbSeen[kBands] = {1e9, 1e9}, gainAt[kBands] {}; // (what was worked out last)
    int lastChannels = 0;
};

} // namespace
} // namespace sweepr::nt
