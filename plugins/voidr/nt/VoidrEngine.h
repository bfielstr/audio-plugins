// voidr's DSP: a huge reverb whose tail can fall away or swell up first. No maths library (tapr/nt/NtMath.h) and no
// heap: the delays are in the memory the module gives it (Memory, in the slower DRAM), the rest in the engine.
//
//   input -> 4 short all-passes -> one long delay, 16 taps a side -> 4 all-passes -+-> 8 delays in a loop -> Tone -> Mix -> Output
//                                  (Predelay; Gravity: the taps' gains)            +-------- early ---------^
//
// Gravity is the shape of the 16 taps: all of it in the first (+100), even (0), or rising to the last (-100), like a
// reverb played backwards. The loop then holds it for Decay. Its matrix is orthogonal (a Hadamard), so without loss
// (Infinite, Freeze) it neither grows nor fades. Shimmer plays four of the eight an octave up or down, so a little more of
// the tail is moved at each trip. All of this runs at half the module's sample rate, which halves what it costs (most of
// that is reaching into the DRAM); the tail then ends at about 11 kHz. The dry sound stays as it is. Every delay is a whole number of samples unless it is moving.
#pragma once

#include "tapr/nt/NtEngine.h"

namespace voidr::nt {
inline namespace {

using namespace tapr::nt;

constexpr int kLines = 8, kTaps = 16, kShort = 4, kSmear = 4;
constexpr int kTapSize = 1 << 16, kLineSize = 1 << 14, kLoopApSize = 1 << 11, kSmearSize = 1 << 11, kShortSize = 1 << 9; // (at half the rate)
// seconds, at the full Size (the short ones never change)
constexpr double kLineSec[kLines] = {0.1913, 0.2339, 0.2791, 0.3307, 0.3893, 0.4583, 0.5419, 0.6463};
constexpr double kLoopApSec[kLines] = {0.0797, 0.0701, 0.0641, 0.0587, 0.0523, 0.0467, 0.0419, 0.0371};
constexpr double kSmearSec[2][kSmear] = {{0.0747, 0.0593, 0.0431, 0.0309}, {0.0767, 0.0563, 0.0453, 0.0287}};
constexpr double kShortSec[2][kShort] = {{0.0113, 0.0079, 0.0047, 0.0031}, {0.0121, 0.0073, 0.0053, 0.0029}};
constexpr int kShifted = 4; // the first lines: short enough to leave room for the heads behind them
constexpr double kWindowSec[kShifted] = {0.083, 0.097, 0.089, 0.103};
constexpr double kSpanSec = 1.5, kPredelayMax = 1.0, kModSec = 0.004;
// where the taps sit in the span (uneven, and not the same on both sides)
constexpr float kTapAt[2][kTaps] = {
    {0.0f, 0.071f, 0.128f, 0.207f, 0.263f, 0.338f, 0.394f, 0.471f, 0.529f, 0.604f, 0.657f, 0.739f, 0.796f, 0.868f, 0.927f, 1.0f},
    {0.0f, 0.059f, 0.141f, 0.193f, 0.279f, 0.324f, 0.409f, 0.458f, 0.546f, 0.589f, 0.673f, 0.724f, 0.811f, 0.853f, 0.941f, 0.993f}};
constexpr float kTapSign[2][kTaps] = {{1, -1, 1, 1, -1, 1, -1, -1, 1, 1, -1, -1, 1, -1, 1, 1}, {1, 1, -1, 1, 1, -1, -1, 1, -1, 1, 1, -1, -1, 1, 1, -1}};

struct Memory
{
    float tap[2][kTapSize], line[kLines][kLineSize], loopAp[kLines][kLoopApSize], smear[2][kSmear][kSmearSize], brief[2][kShort][kShortSize];
};

// Decay's 0 .. 1 as decays a second (1 / RT60): 0.3 s to 60 s, and none at all at the top
constexpr double kDecayMin = 0.3, kDecayOctaves = 7.64385618977472; // (to 60 s)
inline double decayRate (double x) { return exp2d (-kDecayOctaves * x) / kDecayMin * std::clamp ((1.0 - x) * 20.0, 0.0, 1.0); }
// Size's 0 .. 1 as a factor of the lengths above
inline double sizeScale (double x) { return 0.08 * exp2d (3.64385618977472 * x); }
// Gravity's -1 .. 1 as the taps' slope: dB from the first to the last
inline double gravitySlope (double g) { return g < 0.0 ? -40.0 * g : -(30.0 * g + 200.0 * g * g); }

struct Controls
{
    float decay = 0.6f, gravity = 0.4f, tone = 0.0f, size = 0.65f, predelay = 0.0f, damping = 0.35f, modDepth = 0.0f, modHz = 0.5f, shimmer = 0.0f, mix = 0.5f, outputDb = 0.0f;
    bool freeze = false;
};
// what the CV inputs add, in the same units (predelay: seconds)
struct Mods
{
    float decay = 0.0f, gravity = 0.0f, tone = 0.0f, size = 0.0f, predelay = 0.0f, modDepth = 0.0f, shimmer = 0.0f, mix = 0.0f;
    bool freeze = false;
};

// Half the sample rate, and back, for two channels at once (the module's processor would wait between the steps of one):
// two chains of all-passes each, 62 dB down from 14 kHz (at 48 kHz) and flat to 11.
struct HalfBand
{
    static constexpr int kStages = 5, kMost = 16;
    float in[kStages][2] {}, out[kStages][2] {};

    void clear ()
    {
        for (int s = 0; s < kStages; ++s)
            in[s][0] = in[s][1] = out[s][0] = out[s][1] = 0.0f;
    }
    // one chain over n samples: the even stages, or (odd: 1) the others
    void chain (int odd, float* x, float* y, int n)
    {
        static constexpr float k[kStages] = {0.09360402f, 0.31530608f, 0.55752749f, 0.75982722f, 0.92269185f};
        for (int s = odd; s < kStages; s += 2)
        {
            const float g = k[s];
            float a = in[s][0], b = out[s][0], c = in[s][1], d = out[s][1];
            for (int i = 0; i < n; ++i)
            {
                const float v = x[i], w = y[i];
                b = (v - b) * g + a;
                d = (w - d) * g + c;
                a = v;
                c = w;
                x[i] = b;
                y[i] = d;
            }
            in[s][0] = a;
            out[s][0] = b;
            in[s][1] = c;
            out[s][1] = d;
        }
    }
    // 2 n samples to n
    void down (const float (*x)[2 * kMost], float (*y)[kMost], int n)
    {
        float other[2][kMost];
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < n; ++i)
            {
                y[k][i] = x[k][2 * i + 1];
                other[k][i] = x[k][2 * i];
            }
        chain (0, y[0], y[1], n);
        chain (1, other[0], other[1], n);
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < n; ++i)
                y[k][i] = 0.5f * (y[k][i] + other[k][i]);
    }
    // n samples (which are lost) to 2 n
    void up (float (*x)[kMost], float (*y)[2 * kMost], int n)
    {
        float other[2][kMost];
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < n; ++i)
                other[k][i] = x[k][i];
        chain (0, x[0], x[1], n);
        chain (1, other[0], other[1], n);
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < n; ++i)
            {
                y[k][2 * i] = x[k][i];
                y[k][2 * i + 1] = other[k][i];
            }
    }
};

class VoidrEngine
{
public:
    static constexpr int kCore = 16, kChunk = 2 * kCore; // samples at a time: inside, and of the module's
    Controls c;
    Mods mod;

    // for the display: the controls now, and a falling peak of the reverb
    float decayNow = 0.0f, gravityNow = 0.0f, sizeNow = 0.0f, predelayNow = 0.0f, toneNow = 0.0f, mixNow = 0.0f, shimmerNow = 0.0f, wetPeak = 0.0f;
    bool frozen = false;

    explicit VoidrEngine (Memory* memory) : mem (memory) {}

    void prepare (double sampleRate)
    {
        host = sampleRate > 1000.0 ? sampleRate : 48000.0;
        sr = 0.5 * host;
        // (over 48 kHz the delays would outgrow their memory: they stop at what fits)
        longest = std::min (1.0, (kLineSize - 2.0 * kModSec * sr - 64.0) / (kLineSec[kLines - 1] * sr));
        longest = std::min (longest, (kTapSize - 64.0) / ((kSpanSec + kPredelayMax) * sr));
        longest = std::min (longest, (kSmearSize - 64.0) / (kSmearSec[1][0] * sr));
        longest = std::min (longest, (kLoopApSize - 64.0) / (kLoopApSec[0] * sr));
        const double knob = expd (-1.0 / (0.020 * sr)), cv = expd (-1.0 / (0.004 * sr)), move = expd (-1.0 / (0.120 * sr));
        double a = 1.0, b = 1.0, d = 1.0;
        for (int i = 0; i <= kCore; ++i, a *= knob, b *= cv, d *= move)
        {
            smooth[i] = 1.0 - a;
            modSmooth[i] = 1.0 - b;
            glideK[i] = 1.0 - d;
        }
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < kShort; ++i)
                shortLen[k][i] = std::clamp ((int)(kShortSec[k][i] * sr), kCore, kShortSize - kCore);
        const double shelf = tand (kPi * std::min (4200.0 / sr, 0.4));
        shelfG = (float)(shelf / (1.0 + shelf));
        dcK = (float)(1.0 - expd (-2.0 * kPi * 12.0 / sr));
        fall = (float)expd (-(double)kCore / (0.3 * sr));
        for (int l = 0; l < kShifted; ++l)
            window[l] = (float)(kWindowSec[l] * sr);
        shiftLp = (float)(1.0 - expd (-2.0 * kPi * std::min (6000.0, 0.3 * sr) / sr));
        shiftHp = (float)(1.0 - expd (-2.0 * kPi * 70.0 / sr));
        reset ();
    }
    double sampleRate () const { return host; }
    bool gliding () const { return lengthsMove; } // a delay is still on its way to its length (which costs more)

    void reset ()
    {
        std::memset ((void*)mem, 0, sizeof (Memory));
        pos = 0;
        for (int i = 0; i < kLines; ++i)
        {
            lp[i] = 0.0f;
            phase[i] = (float)i / (float)kLines;
        }
        for (int l = 0; l < kShifted; ++l)
        {
            grain[l] = 0.23f * (float)l;
            shiftLow[l] = shiftSub[l] = 0.0f;
        }
        for (int k = 0; k < 2; ++k)
        {
            dc[k] = 0.0f;
            low[k] = high[k] = {};
        }
        at[kDecay] = c.decay;
        at[kGravity] = c.gravity;
        at[kTone] = c.tone;
        at[kSize] = c.size;
        at[kPredelay] = c.predelay;
        at[kDamping] = c.damping;
        at[kMod] = c.modDepth;
        at[kShimmer] = c.shimmer;
        at[kMixAt] = c.mix;
        at[kOut] = c.outputDb;
        at[kFreeze] = c.freeze ? 1.0 : 0.0;
        for (auto& v : by)
            v = 0.0;
        halve.clear ();
        twice.clear ();
        level = 1.0f;
        wetPeak = 0.0f;
        for (auto& v : seen)
            v = -1e9;
        update (0);
        keep (was, now);
    }

    // n: 4, 8 .. 32 samples. inR null: mono in (still stereo out). In place is fine.
    void chunk (const float* inL, const float* inR, float* outL, float* outR, int n)
    {
        const int m = n / 2;
        keep (was, now);
        update (m);
        const float per = 1.0f / (float)m, perOut = 1.0f / (float)n;
        const float* ins[2] = {inL, inR ? inR : inL};
        const int feeds = inR ? 2 : 1;

        float dry[2][kChunk], half[2][kCore], diffuse[2][kCore];
        for (int k = 0; k < 2; ++k)
            for (int i = 0; i < n; ++i)
            {
                const float x = ins[k][i];
                dry[k][i] = x > -4.0f && x < 4.0f ? x : x >= 4.0f ? 4.0f : x <= -4.0f ? -4.0f : 0.0f; // (a NaN: 0)
            }
        halve.down (dry, half, m);
        // into the long delay
        for (int k = 0; k < feeds; ++k)
        {
            float x[kCore];
            float d = dc[k];
            for (int i = 0; i < m; ++i)
            {
                d += (half[k][i] - d) * dcK;
                x[i] = half[k][i] - d;
            }
            dc[k] = d;
            for (int j = 0; j < kShort; ++j)
            {
                const float len = (float)shortLen[k][j];
                allPass (mem->brief[k][j], kShortSize - 1, len, len, x, m, 0.6f);
            }
            put (mem->tap[k], kTapSize - 1, x, m);
        }
        // Gravity's taps, and the smear that joins them up
        for (int k = 0; k < 2; ++k)
        {
            float* y = diffuse[k];
            for (int i = 0; i < m; ++i)
                y[i] = 0.0f;
            const float* from = mem->tap[feeds == 2 ? k : 0];
            const bool still = was.predelay == now.predelay && was.span == now.span;
            const float* at4[4];
            float g4[4];
            int held = 0;
            for (int t = 0; t < kTaps; ++t)
            {
                const float g0 = was.tap[t] * kTapSign[k][t], g1 = now.tap[t] * kTapSign[k][t];
                if (g0 * g0 + g1 * g1 < 1e-10f)
                    continue;
                if (still && g0 == g1)
                {
                    const uint32_t r = (pos - (uint32_t)(int)(now.predelay + now.span * (double)kTapAt[k][t] + 0.5)) & (kTapSize - 1);
                    if (r + (uint32_t)m <= kTapSize)
                    {
                        at4[held] = from + r;
                        g4[held] = g0;
                        if (++held == 4)
                        {
                            const float *a = at4[0], *b = at4[1], *c1 = at4[2], *d = at4[3];
                            const float ga = g4[0], gb = g4[1], gc = g4[2], gd = g4[3];
                            for (int i = 0; i < m; ++i)
                                y[i] += ga * a[i] + gb * b[i] + gc * c1[i] + gd * d[i];
                            held = 0;
                        }
                        continue;
                    }
                }
                addTap (from, was.predelay + was.span * (double)kTapAt[k][t], now.predelay + now.span * (double)kTapAt[k][t], g0, (g1 - g0) * per, y, m);
            }
            for (int j = 0; j < held; ++j)
                for (int i = 0; i < m; ++i)
                    y[i] += g4[j] * at4[j][i];
            for (int j = 0; j < kSmear; ++j)
                allPass (mem->smear[k][j], kSmearSize - 1, was.smear[k][j], now.smear[k][j], y, m, 0.62f);
        }

        // the loop
        float v[kLines][kCore], damped[kLines][kCore], wet[2][kCore];
        for (int l = 0; l < kLines; ++l)
        {
            float d0 = was.line[l], d1 = now.line[l];
            if (was.depth > 0.0f || now.depth > 0.0f)
            {
                d0 += was.depth * swing (phase[l]);
                phase[l] += modStep * (1.0f + 0.07f * (float)l) * (float)m;
                if (phase[l] >= 1.0f)
                    phase[l] -= 1.0f;
                d1 += now.depth * swing (phase[l]);
            }
            get (mem->line[l], kLineSize - 1, d0, d1, v[l], m);
            if (l < kShifted && (was.shift != 0.0f || now.shift != 0.0f))
                shimmer (l, (int)now.line[l], v[l], m);
            allPass (mem->loopAp[l], kLoopApSize - 1, was.loopAp[l], now.loopAp[l], v[l], m, 0.5f, now.apKeeps[l]);
        }
        const float dIn = (now.in - was.in) * per, dEarly = (now.early - was.early) * per;
        float in = was.in, early = was.early, peak = 0.0f;
        // each line's damping: a shelf, and the leveller
        for (int l = 0; l < kLines; ++l)
        {
            float *const x = v[l], *const y = damped[l], low = lp[l];
            const float g = shelfG, high = now.highs[l] * level * kSum, more = (now.lows[l] - now.highs[l]) * level * kSum;
            for (int i = 0; i < m; ++i)
            {
                const float step = (x[i] - low) * g, mid = low + step;
                low = mid + step;
                y[i] = high * x[i] + more * mid;
            }
            lp[l] = low;
        }
        for (int i = 0; i < m; ++i)
        {
            in += dIn;
            early += dEarly;
            {
                const float a = v[0][i] - v[6][i] + v[3][i] + v[7][i], b = v[2][i] - v[1][i], c1 = v[5][i] - v[4][i];
                wet[0][i] = kSum * (a + b + c1) + diffuse[0][i] * early;
                wet[1][i] = kSum * (a - b - c1) + diffuse[1][i] * early;
            }
            // every line into every other (a Hadamard matrix)
            const float a0 = damped[0][i], a1 = damped[1][i], a2 = damped[2][i], a3 = damped[3][i];
            const float b0 = a0 + a1, b1 = a0 - a1, b2 = a2 + a3, b3 = a2 - a3;
            const float c0 = b0 + b2, c1 = b1 + b3, c2 = b0 - b2, c3 = b1 - b3;
            const float a4 = damped[4][i], a5 = damped[5][i], a6 = damped[6][i], a7 = damped[7][i];
            const float b4 = a4 + a5, b5 = a4 - a5, b6 = a6 + a7, b7 = a6 - a7;
            const float c4 = b4 + b6, c5 = b5 + b7, c6 = b4 - b6, c7 = b5 - b7;
            const float left = in * diffuse[0][i], right = in * diffuse[1][i];
            v[0][i] = c0 + c4 + left;
            v[1][i] = c1 + c5 + right;
            v[2][i] = c2 + c6 - left;
            v[3][i] = c3 + c7 - right;
            v[4][i] = c0 - c4 + left;
            v[5][i] = c1 - c5 + right;
            v[6][i] = c2 - c6 - left;
            v[7][i] = c3 - c7 - right;
        }
        for (int l = 0; l < kLines; ++l)
        {
            float* const x = v[l];
            float top = 0.0f;
            for (int i = 0; i < m; ++i)
                top = maxf (top, absf (x[i]));
            peak = maxf (peak, top);
            if (top > 2.0f) // (straight to twice full scale: only a safety, the leveller comes first)
                for (int i = 0; i < m; ++i)
                    x[i] = 4.0f * softClip (0.25f * x[i]);
        }
        for (int l = 0; l < kLines; ++l)
            put (mem->line[l], kLineSize - 1, v[l], m);
        pos += (uint32_t)m;
        // sound that keeps coming into a loop without loss: let go of the oldest, rather than clip
        const float want = peak > kLoudest ? std::max (kLoudest / peak, 0.7f) : 1.0f;
        level += (want - level) * (want < level ? 0.44f : 0.004f);

        // Tone, Mix, Output
        float* outs[2] = {outL, outR};
        float top = 0.0f;
        const float dDry = (now.dry - was.dry) * perOut, dWet = (now.wet - was.wet) * per;
        for (int k = 0; k < 2; ++k)
        {
            float gw = was.wet;
            Svf lowF = low[k], highF = high[k];
            const SvfCoefs lowNow = lowC, highNow = highC;
            for (int i = 0; i < m; ++i)
            {
                gw += dWet;
                float a, b;
                lowF.tick (wet[k][i], lowNow, a);
                const float bp = highF.tick (a, highNow, b), w = a - highNow.k * bp - b;
                top = maxf (top, absf (w));
                wet[k][i] = w * gw;
            }
            low[k] = lowF;
            high[k] = highF;
        }
        float tail[2][kChunk];
        twice.up (wet, tail, m);
        for (int k = 0; k < 2; ++k)
        {
            float gd = was.dry;
            for (int i = 0; i < n; ++i)
            {
                gd += dDry;
                outs[k][i] = dry[k][i] * gd + tail[k][i];
            }
        }
        wetPeak = std::max (top, wetPeak * fall);
    }

private:
    static constexpr float kAhead = 64.0f, kSum = 0.35355339f, kLoudest = 0.9f;
    enum
    {
        kDecay,
        kGravity,
        kTone,
        kSize,
        kPredelay,
        kDamping,
        kMod,
        kShimmer,
        kMixAt,
        kOut,
        kFreeze,
        kSmoothed
    };
    struct State
    {
        double predelay, span; // samples, as all the delays
        float line[kLines], loopAp[kLines], smear[2][kSmear];
        float tap[kTaps], lows[kLines], highs[kLines], apKeeps[kLines], in, early, dry, wet, depth, shift, stay;
    };

    // a copy, word by word (a plain one would ask the module's firmware for memcpy)
    static void keep (State& to, const State& from)
    {
        typedef uint32_t __attribute__ ((may_alias)) Word;
        static_assert (sizeof (State) % 4 == 0);
        Word* a = (Word*)&to;
        const Word* b = (const Word*)&from;
        for (int i = 0; i < (int)(sizeof (State) / 4); ++i)
            a[i] = b[i];
    }

    // ---- the delays: pos is the first sample of this chunk in all of them

    void put (float* d, uint32_t mask, const float* x, int m) const
    {
        const uint32_t w = pos & mask;
        if (w + (uint32_t)m <= mask + 1)
        {
            float* const to = d + w;
            for (int i = 0; i < m; ++i)
                to[i] = x[i];
            return;
        }
        for (int i = 0; i < m; ++i)
            d[(w + (uint32_t)i) & mask] = x[i];
    }
    // m samples, the delay going from d0 to d1 (both at least kCore + 2)
    void get (const float* d, uint32_t mask, float d0, float d1, float* y, int m) const
    {
        const int whole = (int)d0;
        uint32_t r = pos - (uint32_t)whole;
        if (d0 == d1 && (float)whole == d0)
        {
            const uint32_t w = r & mask;
            if (w + (uint32_t)m <= mask + 1)
                for (int i = 0; i < m; ++i)
                    y[i] = d[w + (uint32_t)i];
            else
                for (int i = 0; i < m; ++i)
                    y[i] = d[(w + (uint32_t)i) & mask];
            return;
        }
        // between two samples: a cubic (Hermite) through the four around
        const float step = (d1 - d0) / (float)m;
        float place = d0 - (float)whole + kAhead; // (never below 0: a delay moves by far less than kAhead samples a chunk)
        r += (uint32_t)kAhead - 2;
        for (int i = 0; i < m; ++i)
        {
            place += step;
            const int past = (int)place;
            const float f = place - (float)past;
            const uint32_t n = (r + (uint32_t)i - (uint32_t)past) & mask;
            float a, b, c1, e;
            if (n + 3 <= mask)
            {
                const float* const p = d + n;
                e = p[0];
                c1 = p[1];
                b = p[2];
                a = p[3];
            }
            else
            {
                e = d[n];
                c1 = d[(n + 1) & mask];
                b = d[(n + 2) & mask];
                a = d[(n + 3) & mask];
            }
            const float s1 = 0.5f * (c1 - a), s2 = a - 2.5f * b + 2.0f * c1 - 0.5f * e, s3 = 0.5f * (e - a) + 1.5f * (b - c1);
            y[i] = ((s3 * f + s2) * f + s1) * f + b;
        }
    }
    void addTap (const float* d, double d0, double d1, float g, float dg, float* y, int m) const
    {
        constexpr uint32_t mask = kTapSize - 1;
        if (d0 == d1)
        {
            const uint32_t r = pos - (uint32_t)(int)(d0 + 0.5);
            for (int i = 0; i < m; ++i)
            {
                g += dg;
                y[i] += g * d[(r + (uint32_t)i) & mask];
            }
            return;
        }
        const float step = (float)((d1 - d0) / m);
        const int whole = (int)d0;
        float place = (float)(d0 - whole) + kAhead;
        const uint32_t r = pos - (uint32_t)whole + (uint32_t)kAhead;
        for (int i = 0; i < m; ++i)
        {
            place += step;
            const int past = (int)place;
            const float f = place - (float)past;
            g += dg;
            const uint32_t n = r + (uint32_t)i - (uint32_t)past;
            const float a = d[n & mask];
            y[i] += g * (a + f * (d[(n - 1) & mask] - a));
        }
    }
    // loss: what its delay keeps (in the loop: as much as any other delay of that length, so that every tone dies alike)
    void allPass (float* d, uint32_t mask, float d0, float d1, float* x, int m, float g, float loss = 1.0f) const
    {
        if (d0 == d1 && (float)(int)d0 == d0)
        {
            const uint32_t from = (pos - (uint32_t)(int)d0) & mask, to = pos & mask;
            if (from + (uint32_t)m <= mask + 1 && to + (uint32_t)m <= mask + 1)
            {
                // (in place: no delay is shorter than a chunk, so what is read is never what is written)
                const float* __restrict const r = d + from;
                float* __restrict const w = d + to;
                float* __restrict const y = x;
                for (int i = 0; i < m; ++i)
                {
                    const float old = r[i] * loss, v = y[i] + g * old;
                    y[i] = old - g * v;
                    w[i] = v;
                }
                return;
            }
        }
        float z[kCore];
        get (d, mask, d0, d1, z, m);
        for (int i = 0; i < m; ++i)
        {
            const float old = z[i] * loss, w = x[i] + g * old;
            x[i] = old - g * w;
            z[i] = w;
        }
        put (d, mask, z, m);
    }
    // Part of a line's sound, played an octave up or down: two heads run over the same line at twice or half its speed,
    // each faded out before it jumps back. What is added is taken from the line's own sound, so the loop can not grow.
    void shimmer (int l, int delay, float* x, int m)
    {
        constexpr uint32_t mask = kLineSize - 1;
        const float* d = mem->line[l];
        const bool up = now.shift > 0.0f || (now.shift == 0.0f && was.shift > 0.0f);
        const float size = window[l], step = (up ? 1.0f : 0.5f) / size, per = 1.0f / (float)m;
        const float amount0 = was.shift < 0.0f ? -was.shift : was.shift, amount1 = now.shift < 0.0f ? -now.shift : now.shift;
        const float dAmount = (amount1 - amount0) * per, dStay = (now.stay - was.stay) * per, start = (float)delay + (up ? size : 0.0f), way = up ? -size : size;
        const float lpK = shiftLp, hpK = shiftHp;
        float amount = amount0, stay = was.stay, g = grain[l], lowS = shiftLow[l], sub = shiftSub[l];
        for (int i = 0; i < m; ++i)
        {
            amount += dAmount;
            stay += dStay;
            g += step;
            if (g >= 1.0f)
                g -= 1.0f;
            float y = 0.0f;
            for (int h = 0; h < 2; ++h)
            {
                float p = g + 0.5f * (float)h;
                if (p >= 1.0f)
                    p -= 1.0f;
                const float back = start + way * p;
                const int whole = (int)back;
                const float f = back - (float)whole;
                const uint32_t n = pos + (uint32_t)i - (uint32_t)whole;
                const float a = d[n & mask], b = d[(n - 1) & mask];
                // (up: every other sample, so a half-band filter first: the highest tones would fold)
                y += swing (p) * (up ? 0.5f * b + 0.28125f * (a + d[(n - 2) & mask]) - 0.03125f * (d[(n + 2) & mask] + d[(n - 4) & mask]) : a + f * (b - a));
            }
            lowS += (y - lowS) * lpK;
            sub += (lowS - sub) * hpK;
            x[i] = x[i] * stay + (lowS - sub) * amount;
        }
        grain[l] = g;
        shiftLow[l] = lowS;
        shiftSub[l] = sub;
    }
    static float swing (float p) // 0 .. 1 .. 0, near enough a sine
    {
        const float t = p < 0.5f ? 4.0f * p - 1.0f : 3.0f - 4.0f * p;
        return 0.5f + 0.5f * t * (1.5f - 0.5f * t * t);
    }

    // ---- the controls

    // a length on its way: at most 0.4 samples a sample, so a move bends the pitch and does not chirp
    template <class T>
    void travel (T& x, double to, int m) const
    {
        // (and at least 0.001: a smaller step is lost in a float of this size, and the length would never arrive)
        const double d = to - (double)x, far = d < 0.0 ? -d : d, step = std::clamp (far * glideK[m], 0.001 * m, 0.4 * m);
        x = far <= step ? (T)to : (T)((double)x + (d < 0.0 ? -step : step));
    }
    void update (int m)
    {
        const bool snap = m == 0;
        const double set[kSmoothed] = {c.decay, c.gravity, c.tone, c.size, c.predelay, c.damping, c.modDepth, c.shimmer, c.mix, c.outputDb, c.freeze || mod.freeze ? 1.0 : 0.0};
        const double add[kSmoothed] = {mod.decay, mod.gravity, mod.tone, mod.size, mod.predelay, 0.0, mod.modDepth, mod.shimmer, mod.mix, 0.0, 0.0};
        bool resting = !snap && !lengthsMove && now.predelay == goal.predelay;
        for (int i = 0; i < kSmoothed && resting; ++i)
            resting = at[i] == set[i] && by[i] == add[i] && seenRaw[i] == at[i] + by[i];
        modStep = (float)(c.modHz / sr);
        if (resting)
            return;
        double x[kSmoothed];
        for (int i = 0; i < kSmoothed; ++i)
        {
            if (!snap)
            {
                glide (at[i], set[i], smooth[m]);
                glide (by[i], add[i], modSmooth[m]);
            }
            x[i] = seenRaw[i] = at[i] + by[i];
        }
        x[kDecay] = std::clamp (x[kDecay], 0.0, 1.0);
        x[kGravity] = std::clamp (x[kGravity], -1.0, 1.0);
        x[kTone] = std::clamp (x[kTone], -1.0, 1.0);
        x[kSize] = std::clamp (x[kSize], 0.0, 1.0);
        x[kPredelay] = std::clamp (x[kPredelay], 0.0, kPredelayMax);
        x[kMod] = std::clamp (x[kMod], 0.0, 1.0);
        x[kShimmer] = std::clamp (x[kShimmer], -1.0, 1.0);
        x[kMixAt] = std::clamp (x[kMixAt], 0.0, 1.0);
        decayNow = (float)x[kDecay];
        gravityNow = (float)x[kGravity];
        toneNow = (float)x[kTone];
        sizeNow = (float)x[kSize];
        predelayNow = (float)x[kPredelay];
        mixNow = (float)x[kMixAt];
        shimmerNow = (float)x[kShimmer];
        frozen = x[kFreeze] > 0.5;

        // the lengths
        if (x[kSize] != seen[kSize])
        {
            const double scale = std::min (sizeScale (x[kSize]), longest) * sr;
            auto whole = [] (double v) { return (float)std::max ((int)(v + 0.5), kCore + 4); };
            for (int l = 0; l < kLines; ++l)
            {
                goal.line[l] = whole (kLineSec[l] * scale);
                goal.loopAp[l] = whole (kLoopApSec[l] * scale);
            }
            for (int k = 0; k < 2; ++k)
                for (int j = 0; j < kSmear; ++j)
                    goal.smear[k][j] = whole (kSmearSec[k][j] * scale);
            goal.span = kSpanSec * scale;
        }
        goal.predelay = x[kPredelay] * std::min (longest, 1.0) * sr;
        if (snap)
        {
            keep (now, goal);
            lengthsMove = true;
        }
        else
        {
            travel (now.predelay, goal.predelay, m);
            if (x[kSize] != seen[kSize])
                lengthsMove = true;
        }
        const bool moved = lengthsMove;
        if (lengthsMove)
        {
            bool still = true;
            for (int l = 0; l < kLines && !snap; ++l)
            {
                travel (now.line[l], goal.line[l], m);
                travel (now.loopAp[l], goal.loopAp[l], m);
                still = still && now.line[l] == goal.line[l] && now.loopAp[l] == goal.loopAp[l];
            }
            for (int k = 0; k < 2 && !snap; ++k)
                for (int j = 0; j < kSmear; ++j)
                {
                    travel (now.smear[k][j], goal.smear[k][j], m);
                    still = still && now.smear[k][j] == goal.smear[k][j];
                }
            if (!snap)
                travel (now.span, goal.span, m);
            lengthsMove = !still || now.span != goal.span;
        }

        // what each trip round the loop keeps, lows and highs (the highs die sooner, by Damping)
        if (moved || x[kDecay] != seen[kDecay] || x[kDamping] != seen[kDamping] || x[kFreeze] != seen[kFreeze])
        {
            const double rate = decayRate (x[kDecay]) * (1.0 - x[kFreeze]), faster = 1.0 / (1.0 - 0.9 * x[kDamping]);
            double lossy = 0.0;
            for (int l = 0; l < kLines; ++l)
            {
                const double each = -9.96578428466209 * rate / sr, line = each * now.line[l], ap = each * now.loopAp[l];
                now.lows[l] = (float)exp2d (line);
                now.highs[l] = (float)exp2d (line * faster + ap * (faster - 1.0));
                now.apKeeps[l] = (float)exp2d (ap);
                lossy += (1.0 - (double)now.lows[l] * now.lows[l]) / kLines;
            }
            // a longer tail is fed less, so that it is not much louder
            const double open = 1.0 - x[kFreeze];
            now.in = (float)(kFeed * exp2d (0.36 * log2d (lossy + 0.02)) * open);
            now.early = (float)(kEarly * open);
        }
        if (x[kGravity] != seen[kGravity])
        {
            const double slope = gravitySlope (x[kGravity]);
            double sum = 0.0, g[kTaps];
            for (int t = 0; t < kTaps; ++t)
            {
                g[t] = dbToGain (slope * (slope > 0.0 ? kTapAt[0][t] - 1.0 : kTapAt[0][t]));
                sum += g[t] * g[t];
            }
            const double norm = 1.0 / __builtin_sqrt (sum);
            for (int t = 0; t < kTaps; ++t)
                now.tap[t] = (float)(g[t] * norm);
        }
        if (x[kTone] != seen[kTone])
        {
            const double t = x[kTone], hz = std::min (20000.0 * exp2d (6.3 * std::min (t, 0.0)), 0.49 * sr), lowHz = 20.0 * exp2d (7.0 * std::max (t, 0.0));
            lowC.set (tand (kPi * hz / sr), 1.41421356237309505);
            highC.set (tand (kPi * lowHz / sr), 1.41421356237309505);
        }
        if (x[kMixAt] != seen[kMixAt] || x[kOut] != seen[kOut])
        {
            // both at full level in the middle: they are not alike, so a plain crossfade would dip
            const double out = dbToGain (x[kOut]);
            now.dry = (float)(std::min (1.0, 2.0 - 2.0 * x[kMixAt]) * out);
            now.wet = (float)(std::min (1.0, 2.0 * x[kMixAt]) * out * kWet);
        }
        now.depth = (float)(x[kMod] * x[kMod] * kModSec * sr);
        const double shift = x[kShimmer] * (1.0 - x[kFreeze]); // (a frozen tail stays as it is)
        now.shift = (float)shift;
        now.stay = (float)__builtin_sqrt (1.0 - shift * shift);
        for (int i = 0; i < kSmoothed; ++i)
            seen[i] = x[i];
    }
    static void glide (double& x, double t, double k)
    {
        x += (t - x) * k;
        const double d = t - x;
        if (d < 1e-5 && d > -1e-5)
            x = t;
    }

    static constexpr double kFeed = 0.8, kEarly = 0.5, kWet = 1.0;
    Memory* mem;
    double host = 48000.0, sr = 24000.0, longest = 1.0, smooth[kCore + 1] {}, modSmooth[kCore + 1] {}, glideK[kCore + 1] {};
    double at[kSmoothed] {}, by[kSmoothed] {}, seen[kSmoothed] {}, seenRaw[kSmoothed] {};
    float window[kShifted] {}, grain[kShifted] {}, shiftLow[kShifted] {}, shiftSub[kShifted] {}, shiftLp = 0.5f, shiftHp = 0.0f;
    int shortLen[2][kShort] {};
    uint32_t pos = 0;
    State now {}, was {}, goal {};
    bool lengthsMove = false;
    float lp[kLines] {}, phase[kLines] {}, dc[2] {}, shelfG = 0.4f, dcK = 0.0f, fall = 0.9f, level = 1.0f, modStep = 0.0f;
    SvfCoefs lowC, highC;
    Svf low[2] {}, high[2] {};
    HalfBand halve, twice;
};

} // namespace
} // namespace voidr::nt
