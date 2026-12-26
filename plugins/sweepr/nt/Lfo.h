// The LFOs of sweepr's and splitr's disting NT plug-ins: one for each of two bands, free or in time with a clock, with
// what a trigger does to them, and the names and ranges of their controls.
#pragma once

#include "tapr/nt/NtMath.h"

#include <algorithm>
#include <cstdint>

namespace sweepr::nt {
inline namespace {

using namespace tapr::nt;

// what a trigger does: restarts the LFOs, which go on running; or runs them for one cycle, after which they hold
// still; or runs one fall from the top to 0 instead of the LFO's shape
enum TriggerMode
{
    kRestart,
    kOneShot,
    kZap
};
// the zap's fall, 1 to 0 over f = 0 .. 1: fast, then settling
inline double zapShape (double f)
{
    constexpr double end = 0.00247875217666636; // e^-6
    return f >= 1.0 ? 0.0 : (expd (-6.0 * f) - end) / (1.0 - end);
}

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

// ---- the controls' names and ranges

const char* const kDivisions[] = {"1/32", "1/16T", "1/16", "1/16D", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2T", "1/2", "1/2D", "1 Bar", "2 Bars", "4 Bars", nullptr};
const char* const kShapes[] = {"Sine", "Triangle", "Saw Up", "Saw Down", "Square", "Random", "Smooth Random", nullptr};
const char* const kClocks[] = {"Tempo", "Clock input", "MIDI", nullptr};
enum
{
    kFromTempo,
    kFromInput,
    kFromMidi
};
const char* const kTriggerModes[] = {"Restart", "One shot", "Zap", nullptr}; // nt::TriggerMode
const char* const kPulses[] = {"24 PPQN", "1/16", "1/8", "1/4", "1 Bar", nullptr};
constexpr double kPulsesPerBeat[] = {24.0, 4.0, 2.0, 1.0, 0.25};
// the Rate control: 0 .. 1000 over 0.01 .. 40 Hz
inline double rateAt (int v) { return 0.01 * exp2d (11.9657842846621 * v / 1000); }

// ---- the two LFOs
struct LfoControls
{
    bool lfoOn = true, sync = true;
    int div = 8, shape = 0;
    double rateHz = 1.0, phase = 0.0; // (phase: cycles)
};

class Lfos
{
public:
    bool link = false; // the second follows the first
    int triggerMode = kRestart;
    Clock clock;
    // both LFOs faster or slower by this many octaves; the synced ones by whole octaves, so they stay in time
    void setSpeed (double octaves)
    {
        speed = octaves;
        syncSpeed = exp2d (floorInt (octaves + 0.5));
    }

    void resetLfos ()
    {
        for (auto& s : run)
            s = Run {};
    }
    // a reset pulse or MIDI Start: every LFO from its Phase
    void restartFree ()
    {
        for (auto& s : run)
            s.cycles = 0.0;
        syncFrom = 0.0;
    }
    // a trigger: every LFO, synced or free, starts its movement now
    void trigger ()
    {
        for (auto& s : run)
            s.cycles = s.shot = 0.0;
        syncFrom = lastBeat = clock.position (0.0, lfoSampleRate);
        shots = shots < 1000000 ? shots + 1 : 1;
    }
    void resetClock () { clock.reset (lfoSampleRate); }
    void midi (uint8_t byte)
    {
        if (byte == 0xF8)
            clock.pulse (0.0);
        else if (byte == 0xFA) // Start
        {
            clock.startOnNextPulse ();
            restartFree ();
        }
    }

protected:
    double lfoSampleRate = 48000.0;
    // both over the next m samples: v, -1 .. 1 (0 .. 1 in a zap); rateOctaves: what a CV adds to the free rates
    void runLfos (const LfoControls* const* c, const float* rateOctaves, int m, double* v)
    {
        const double sr = lfoSampleRate, middle = 0.5 * (m - 1), beatNow = clock.position (middle, sr);
        double rate[2];
        for (int b = 0; b < 2; ++b)
        {
            const double octaves = rateOctaves[b] + speed;
            rate[b] = octaves != 0.0 ? std::clamp (c[b]->rateHz * exp2d (octaves), 0.001, 100.0) : c[b]->rateHz;
            // how far its single run has come
            const double by = c[b]->sync ? std::max (0.0, beatNow - lastBeat) * syncSpeed / kDivBeats[c[b]->div] : rate[b] / sr * m;
            run[b].shot = std::min (1.0, run[b].shot + by);
        }
        lastBeat = beatNow;
        for (int b = 0; b < 2; ++b)
        {
            const int lead = b == 1 && link ? 0 : b;
            const LfoControls& l = *c[lead];
            if (triggerMode == kZap)
                v[b] = zapShape (run[lead].shot);
            else if (triggerMode == kOneShot) // (it holds the cycle's last value; the random shapes get new ones each time)
                v[b] = lfoShape (l.shape, shots + c[b]->phase + std::min (run[lead].shot, 1.0 - 1e-9), kSeed[lead]);
            else
            {
                const double at = l.sync ? (beatNow - syncFrom) * syncSpeed / kDivBeats[l.div] : run[lead].cycles + rate[lead] / sr * middle;
                v[b] = lfoShape (l.shape, at + c[b]->phase, kSeed[lead]);
            }
        }
        for (int b = 0; b < 2; ++b)
        {
            run[b].cycles += rate[b] / sr * m;
            if (run[b].cycles >= 1e9)
                run[b].cycles -= 1e9;
        }
        clock.advance (m, sr);
    }

private:
    static constexpr uint32_t kSeed[2] = {0x5EED0A11u, 0x5EED0B22u}; // the desktop's
    struct Run
    {
        double cycles = 0.0, shot = 1.0; // (shot: of one cycle since the trigger)
    };
    Run run[2];
    double speed = 0.0, syncSpeed = 1.0;
    double syncFrom = 0.0, lastBeat = 0.0; // beats: where a trigger restarted the synced LFOs; the last chunk
    int shots = 0;
};

// the clock, reset and trigger inputs: rising edges through 1 V (armed again below 0.5 V)
struct LfoInputs
{
    bool clockHigh = false, resetHigh = false, trigHigh = false;
    static bool edge (float x, bool& high)
    {
        if (high)
        {
            high = x > 0.5f;
            return false;
        }
        high = x > 1.0f;
        return high;
    }
    // m samples from a; null: not used
    void read (Lfos& lfos, const float* clock, const float* reset, const float* trig, int a, int m)
    {
        if (!clock && !reset && !trig)
            return;
        for (int i = 0; i < m; ++i)
        {
            if (reset && edge (reset[a + i], resetHigh))
            {
                lfos.resetClock ();
                lfos.restartFree ();
            }
            if (clock && edge (clock[a + i], clockHigh))
                lfos.clock.pulse (-i);
            if (trig && edge (trig[a + i], trigHigh))
                lfos.trigger ();
        }
    }
};

} // namespace
} // namespace sweepr::nt
