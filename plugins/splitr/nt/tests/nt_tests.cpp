// splitr's disting NT plug-in, run on the desktop: SplitrNt.cpp itself behind a stand-in for the module's firmware
// (tapr/nt/tests/nt_host.h), its filters measured and held to the Butterworth formulas.
#define NT_PLUGIN "splitr/nt/SplitrNt.cpp"
#include "tapr/nt/tests/nt_host.h"

#include <complex>

using Values = std::vector<std::pair<int, int>>;
using Cplx = std::complex<double>;
constexpr double kPi = 3.14159265358979323846;
constexpr int H = kHP, L = kLP;
constexpr int kOrders[] = {1, 2, 3, 4, 6, 8};
constexpr int kOff = -600;

static double db (double x) { return 20.0 * std::log10 (std::max (x, 1e-12)); }
static int freqValue (double hz) { return (int)std::lround (1300.0 * std::log2 (hz / 20.0) / std::log2 (1000.0)); }
static double hzOf (int v) { return 20.0 * std::pow (1000.0, v / 1300.0); }
static int qValue (double q) { return (int)std::lround (1000.0 * std::log2 (q / 0.3) / std::log2 (16.0 / 0.3)); }
static double qOf (int v) { return 0.3 * std::pow (16.0 / 0.3, v / 1000.0); }

// a plain slot: no clip, the LFOs off, two 12 dB/oct filters without a bump, at 250 Hz and 2.5 kHz
static void plain (Slot& s, const Values& values = {})
{
    s.set (kSoftClip, 0);
    for (auto [p, v] : Values {{H + kFreq, freqValue (2500.0)}, {L + kFreq, freqValue (250.0)}, {H + kQ, 216}, {L + kQ, 216}, {H + kSlope, 1}, {L + kSlope, 1}, {H + kLfo, 0}, {L + kLfo, 0}})
        s.set (p, v);
    for (auto [p, v] : values)
        s.set (p, v);
    s.engine ().reset ();
}
// the plug-in's response at hz, from an impulse
static std::vector<float> impulse (Slot& s, size_t length = 96000)
{
    std::vector<float> x (length), yl, yr;
    x[0] = 1.0f;
    s.run (x, x, yl, yr, 32);
    return yl;
}
static Cplx at (const std::vector<float>& h, double hz, double sr = 48000.0)
{
    const Cplx turn = std::polar (1.0, -2.0 * kPi * hz / sr);
    Cplx sum = 0.0, w = 1.0;
    for (size_t i = 0; i < h.size (); ++i, w *= turn)
        sum += (double)h[i] * w;
    return sum;
}
// The Butterworth filter of that order from its poles (independent of the plug-in's table), its broadest pole pair's Q
// scaled by q / 0.7071, at hz through the bilinear transform
static Cplx ideal (bool high, int order, double f0, double q, double hz, double sr = 48000.0)
{
    const Cplx s (0.0, std::tan (kPi * hz / sr) / std::tan (kPi * f0 / sr));
    Cplx h = 1.0;
    if (order & 1)
        h *= (high ? s : Cplx (1.0)) / (1.0 + s);
    std::vector<double> qs;
    for (int k = 0; k < order / 2; ++k)
        qs.push_back (0.5 / std::sin (kPi * (2 * k + 1) / (2.0 * order)));
    std::sort (qs.begin (), qs.end ());
    if (!qs.empty ())
        qs[0] *= q / std::sqrt (0.5);
    for (double each : qs)
        h *= (high ? s * s : Cplx (1.0)) / (s * s + s / each + 1.0);
    return h;
}

static void filters ()
{
    double worst = 0.0, worstDraw = 0.0;
    for (bool high : {true, false})
        for (int slope = 0; slope < 6; ++slope)
            for (int f : {freqValue (90.0), freqValue (1000.0), freqValue (9000.0)})
                for (double wanted : {0.4, 0.7071, 3.0, 12.0})
                {
                    const int mine = high ? H : L, other = high ? L : H, qv = qValue (wanted);
                    Slot s;
                    plain (s, {{mine + kFreq, f}, {mine + kQ, qv}, {mine + kSlope, slope}, {other + kVolume, kOff}});
                    const auto h = impulse (s);
                    for (double hz : {30.0, 90.0, 250.0, 800.0, 1000.0, 1300.0, 4000.0, 9000.0, 15000.0})
                    {
                        const Cplx want = ideal (high, kOrders[slope], hzOf (f), qOf (qv), hz), got = at (h, hz);
                        const auto drawn = s.engine ().response (high ? nt::kHigh : nt::kLow, hz, false);
                        worst = std::max (worst, std::abs (got - want) / std::max (std::abs (want), 1e-3));
                        worstDraw = std::max (worstDraw, std::abs (Cplx (drawn.re, drawn.im) - want) / std::max (std::abs (want), 1e-3));
                    }
                }
    std::printf ("    144 filters: within %.4f of the formulas\n", worst);
    CHECK (worst < 0.005, "%g", worst);
    CHECK (worstDraw < 1e-4, "drawn: %g", worstDraw);

    // the slopes by name, measured an octave to two outside the band (further out 48 dB/oct is below single precision); Q is the gain at the frequency, at every slope that has one
    const double perOctave[] = {6, 12, 18, 24, 36, 48};
    for (int slope = 0; slope < 6; ++slope)
    {
        Slot hp, lp, peak;
        const int f = freqValue (1000.0), qv = qValue (4.0);
        plain (hp, {{H + kFreq, f}, {H + kSlope, slope}, {L + kVolume, kOff}});
        plain (lp, {{L + kFreq, f}, {L + kSlope, slope}, {H + kVolume, kOff}});
        plain (peak, {{L + kFreq, f}, {L + kSlope, slope}, {L + kQ, qv}, {H + kVolume, kOff}});
        const auto a = impulse (hp), b = impulse (lp), c = impulse (peak);
        const double up = db (std::abs (at (a, 500.0))) - db (std::abs (at (a, 250.0))), down = db (std::abs (at (b, 2000.0))) - db (std::abs (at (b, 4000.0)));
        CHECK (std::fabs (up - perOctave[slope]) < 0.8 && std::fabs (down - perOctave[slope]) < 1.6, "%s: %g, %g", kSlopeNames[slope], up, down);
        if (slope)
            CHECK (std::fabs (std::abs (at (c, hzOf (f))) / qOf (qv) - 1.0) < 0.01, "%s: a gain of %g at Q %g", kSlopeNames[slope], std::abs (at (c, hzOf (f))), qOf (qv));
    }
    // at other sample rates too
    for (double sr : {44100.0, 96000.0})
    {
        gGlobals.sampleRate = (uint32_t)sr;
        Slot s;
        const int f = freqValue (5000.0);
        plain (s, {{L + kFreq, f}, {L + kSlope, 3}, {H + kVolume, kOff}});
        const double g = std::abs (at (impulse (s), hzOf (f), sr));
        CHECK (std::fabs (db (g) + 3.01) < 0.05, "%g Hz: %g dB", sr, db (g));
    }
    gGlobals.sampleRate = 48000;
}

static void parallel ()
{
    // the sum is the two side by side, each at its own volume, whichever way up the high-pass is
    for (int invert : {0, 1})
    {
        Slot s;
        const int fh = freqValue (700.0), fl = freqValue (400.0);
        plain (s, {{H + kFreq, fh}, {L + kFreq, fl}, {H + kSlope, 3}, {L + kSlope, 1}, {H + kVolume, -60}, {L + kVolume, 30}, {kInvert, invert}, {kOutput, -20}});
        const auto h = impulse (s);
        double worst = 0.0;
        for (double hz : {60.0, 300.0, 500.0, 900.0, 5000.0})
        {
            const Cplx want = std::pow (10.0, -0.1) * (std::pow (10.0, 0.15) * ideal (false, 2, hzOf (fl), qOf (216), hz) + (invert ? -1.0 : 1.0) * std::pow (10.0, -0.3) * ideal (true, 4, hzOf (fh), qOf (216), hz));
            worst = std::max (worst, std::abs (at (h, hz) - want));
        }
        CHECK (worst < 0.003, "invert %d: %g", invert, worst);
    }
    // both at one frequency, 12 dB/oct: a notch, and none inverted
    for (int invert : {0, 1})
    {
        Slot s;
        const int f = freqValue (1000.0);
        plain (s, {{H + kFreq, f}, {L + kFreq, f}, {kInvert, invert}});
        const double g = db (std::abs (at (impulse (s), hzOf (f))));
        CHECK (invert ? g > -0.1 && g < 3.1 : g < -50.0, "invert %d: %g dB", invert, g);
    }
    // the separate outputs: each filter alone, adding up to the sum; both off is silence
    Slot s;
    plain (s, {{kHighOutL, 15}, {kHighOutR, 16}, {kLowOutL, 17}, {kLowOutR, 18}});
    for (int p : {kHighOutLMode, kHighOutRMode, kLowOutLMode, kLowOutRMode})
        s.set (p, 1);
    const auto l = music (0.5, 2.0, 48000.0, 1), r = music (0.5, 2.0, 48000.0, 9);
    std::vector<float> bus (64 * 32);
    double worst = 0.0, high = 0.0, low = 0.0;
    for (size_t a = 0; a + 32 <= l.size (); a += 32)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        std::copy_n (l.begin () + (long)a, 32, bus.begin ());
        std::copy_n (r.begin () + (long)a, 32, bus.begin () + 32);
        s.f->step (s.a, bus.data (), 8);
        for (size_t i = 0; i < 64; ++i)
        {
            worst = std::max (worst, (double)std::fabs (bus[12 * 32 + i] - bus[14 * 32 + i] - bus[16 * 32 + i]));
            high += std::fabs (bus[14 * 32 + i]);
            low += std::fabs (bus[16 * 32 + i]);
        }
    }
    CHECK (worst < 1e-5 && high > 1.0 && low > 1.0, "the outputs add up within %g V", worst);
    Slot none;
    plain (none, {{H + kVolume, kOff}, {L + kVolume, kOff}});
    std::vector<float> yl, yr;
    none.run (l, r, yl, yr, 32);
    CHECK (rms (yl, 0) == 0.0, "both off");
    // Add mode adds
    Slot add;
    plain (add, {{kOutLMode, 0}, {L + kVolume, kOff}, {H + kVolume, kOff}});
    std::fill (bus.begin (), bus.end (), 0.0f);
    std::fill (bus.begin () + 12 * 32, bus.end (), 1.5f);
    add.f->step (add.a, bus.data (), 8);
    CHECK (bus[12 * 32 + 5] == 1.5f && bus[13 * 32 + 5] == 0.0f, "add %g, replace %g", bus[12 * 32 + 5], bus[13 * 32 + 5]);
}

static void cvInputs ()
{
    // each default input moves its own control by its amount a volt, and no other's
    auto settled = [] (Slot& s, int input, float v) {
        std::vector<float> bus (64 * 32);
        for (int i = 0; i < 600; ++i)
        {
            std::fill (bus.begin (), bus.end (), 0.0f);
            if (input)
                std::fill_n (bus.begin () + (input - 1) * 32, 32, v);
            s.f->step (s.a, bus.data (), 8);
        }
        auto& e = s.engine ();
        std::vector<double> x;
        for (int b = 0; b < 2; ++b)
        {
            const auto h = e.response (b, e.hzNow[b], false); // (at its frequency the gain is Q times the volume)
            x.insert (x.end (), {std::log2 (e.hzNow[b]), std::log2 (std::hypot (h.re, h.im)) - e.dbNow[b] / 6.0206, (double)e.dbNow[b]});
        }
        return x;
    };
    Slot zero;
    plain (zero);
    const auto base = settled (zero, 0, 0.0f);
    const std::vector<std::vector<double>> by = {{2, 0, 0, 0, 0, 0}, {0, 2, 0, 0, 0, 0}, {0, 0, -12, 0, 0, 0}, {2, 0, 0, 2, 0, 0}, {0, 0, 0, 2, 0, 0}, {0, 0, 0, 0, 2, 0}, {0, 0, 0, 0, 0, -12}, {0, 0, -12, 0, 0, -12}};
    for (int input = 5; input <= 12; ++input)
    {
        Slot s;
        plain (s);
        const bool volume = input == 7 || input >= 11;
        const auto got = settled (s, input, volume ? -2.0f : 2.0f);
        for (size_t k = 0; k < 6; ++k)
            CHECK (std::fabs (got[k] - base[k] - by[(size_t)input - 5][k]) < 0.02, "input %d moves %d by %g", input, (int)k, got[k] - base[k]);
    }
    Slot down;
    plain (down, {{(int)kCv + kCvDepth, -50}});
    CHECK (std::fabs (settled (down, 5, 2.0f)[0] - base[0] + 1.0) < 0.01, "depth -50 %%");
    down.set ((int)kCv + kCvTo, kToOff);
    CHECK (std::fabs (settled (down, 5, 2.0f)[0] - base[0]) < 0.001, "off");
    CHECK (std::fabs (settled (zero, 5, std::numeric_limits<float>::quiet_NaN ())[0] - base[0]) < 0.001, "a NaN");
    // an envelope opens a filter that is off
    Slot shut;
    plain (shut, {{H + kVolume, kOff}});
    CHECK (std::fabs (settled (shut, 7, 8.0f)[2] + 12.0) < 0.05, "8 V: %g dB", settled (shut, 7, 8.0f)[2]);
}

// each filter's frequency (octaves from its setting) and volume (dB) over time, with volts at the inputs
struct Path
{
    std::vector<double> oct[2], db[2];
    double lo (const std::vector<double>& x) const { return *std::min_element (x.begin () + 300, x.end ()); }
    double hi (const std::vector<double>& x) const { return *std::max_element (x.begin () + 300, x.end ()); }
};
static Path follow (Slot& s, int samples, const std::function<float (int, int)>& input = {})
{
    Path p;
    std::vector<float> bus (64 * 32);
    for (int t = 0; t < samples; t += 32)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        if (input)
            for (int j = 3; j <= 12; ++j)
                for (int i = 0; i < 32; ++i)
                    bus[(size_t)((j - 1) * 32 + i)] = input (j, t + i);
        s.f->step (s.a, bus.data (), 8);
        for (int b = 0; b < 2; ++b)
        {
            p.oct[b].push_back (std::log2 (s.engine ().hzNow[b]) - s.engine ().c[b].log2Hz);
            p.db[b].push_back (s.engine ().dbNow[b]);
        }
    }
    return p;
}

// a slot with both LFOs on (they start off)
struct Moving : Slot
{
    Moving ()
    {
        set (H + kLfo, 1);
        set (L + kLfo, 1);
    }
};

static void lfos ()
{
    auto near = [] (double a, double b, double by = 0.03) { return std::fabs (a - b) < by; };
    {
        // out of the box nothing moves, not even on a trigger; a CV still does
        Slot s;
        s.engine ().reset ();
        const Path p = follow (s, 96000, [] (int j, int t) { return j == 3 && t >= 48000 && t < 48480 ? 5.0f : 0.0f; });
        for (int b = 0; b < 2; ++b)
            CHECK (std::fabs (p.hi (p.oct[b])) < 1e-6 && std::fabs (p.lo (p.oct[b])) < 1e-6 && p.hi (p.db[b]) == 0.0 && p.lo (p.db[b]) == 0.0, "filter %d holds still", b);
        const Path q = follow (s, 48000, [] (int j, int) { return j == 5 ? 1.0f : 0.0f; });
        CHECK (near (q.oct[0].back (), 1.0) && std::fabs (q.oct[1].back ()) < 1e-6, "a volt into input 5: %g octaves", q.oct[0].back ());
    }
    {
        // turned on: an octave each way, each at its own rate, the volumes still
        Moving s;
        s.engine ().reset (); // (at its settings, not gliding there)
        const Path p = follow (s, 144000);
        CHECK (near (p.hi (p.oct[0]), 1.0) && near (p.lo (p.oct[0]), -1.0) && near (p.hi (p.oct[1]), 1.0) && near (p.lo (p.oct[1]), -1.0), "%g .. %g", p.lo (p.oct[0]), p.hi (p.oct[0]));
        double worst = 0.0;
        for (size_t i = 100; i < p.oct[0].size (); ++i)
            for (int b = 0; b < 2; ++b)
                worst = std::max (worst, std::fabs (p.oct[b][i] - std::sin (2.0 * kPi * sweepr::nt::rateAt (b ? 530 : 524) * ((double)i * 32 + 24 - 96) / 48000.0)));
        CHECK (worst < 0.03, "a sine at the rate: within %g octaves", worst);
        CHECK (p.lo (p.db[0]) == 0.0 && p.hi (p.db[1]) == 0.0, "the volumes hold still");
    }
    {
        // the volume, against each other when linked half a cycle apart; the Q; a filter that is off stays off
        Moving s;
        for (auto [p, v] : Values {{H + kDepth, 0}, {L + kDepth, 0}, {H + kVolumeDepth, 120}, {L + kVolumeDepth, 120}, {kLink, 1}, {L + kPhase, 180}, {L + kRate, 0}})
            s.set (p, v);
        s.engine ().reset ();
        const Path p = follow (s, 144000);
        double sum = 0.0;
        for (size_t i = 0; i < p.db[0].size (); ++i)
            sum = std::max (sum, std::fabs (p.db[0][i] + p.db[1][i]));
        CHECK (near (p.hi (p.db[0]), 12.0, 0.1) && near (p.lo (p.db[0]), -12.0, 0.1) && sum < 0.01, "%g .. %g dB, against each other within %g", p.lo (p.db[0]), p.hi (p.db[0]), sum);
        CHECK (std::fabs (p.hi (p.oct[0])) < 1e-6, "the frequency holds still");
        s.set (H + kVolume, kOff);
        s.engine ().reset ();
        const Path off = follow (s, 96000);
        CHECK (off.hi (off.db[0]) == -60.0, "off: %g dB", off.hi (off.db[0]));
        Moving q;
        q.set (H + kDepth, 0);
        q.set (H + kQDepth, 100);
        double lo = 1e9, hi = 0.0;
        for (int i = 0; i < 300; ++i)
        {
            follow (q, 320);
            const auto h = q.engine ().response (nt::kHigh, q.engine ().hzNow[0], false);
            lo = std::min (lo, std::hypot (h.re, h.im));
            hi = std::max (hi, std::hypot (h.re, h.im));
        }
        CHECK (near (lo, 0.65, 0.03) && near (hi, 2.6, 0.03), "Q %g .. %g", lo, hi);
        // and it is heard: a tone above the high-pass swells by the volume's depth
        Slot t;
        plain (t, {{H + kLfo, 1}, {H + kDepth, 0}, {H + kVolumeDepth, 60}, {H + kFreq, freqValue (100.0)}, {L + kVolume, kOff}});
        std::vector<float> tone (96000), yl, yr;
        for (size_t i = 0; i < tone.size (); ++i)
            tone[i] = (float)std::sin (2.0 * kPi * 4000.0 * (double)i / 48000.0);
        t.run (tone, tone, yl, yr, 32);
        double most = 0.0, least = 1e9;
        for (size_t a = 4800; a + 480 < yl.size (); a += 240)
        {
            double peak = 0.0;
            for (size_t i = a; i < a + 480; ++i)
                peak = std::max (peak, (double)std::fabs (yl[i]));
            most = std::max (most, peak);
            least = std::min (least, peak);
        }
        CHECK (near (db (most), 6.0, 0.2) && near (db (least), -6.0, 0.3), "heard: %g .. %g dB", db (least), db (most));
    }
    {
        // a trigger into input 3: a zap down to the setting; without one, still
        Moving s;
        s.set (kTrigMode, sweepr::nt::kZap);
        s.set (H + kDepth, 200);
        const double cycle = 48000.0 / sweepr::nt::rateAt (524);
        const Path p = follow (s, 144000, [] (int j, int t) { return j == 3 && t >= 48000 && t < 48480 ? 5.0f : 0.0f; });
        const auto& o = p.oct[0];
        CHECK (std::fabs (o[1400]) < 1e-3 && o[1515] > 1.75 && near (o[(size_t)((48000 + cycle / 4) / 32)], 0.44, 0.05) && std::fabs (o[(size_t)((48000 + 1.05 * cycle) / 32)]) < 1e-3, "still %g, up %g, back %g", o[1400], o[1515], o[(size_t)((48000 + 1.05 * cycle) / 32)]);
        Moving one;
        one.set (kTrigMode, sweepr::nt::kOneShot);
        const Path q = follow (one, 192000, [] (int j, int t) { return j == 3 && t >= 48000 && t < 48480 ? 5.0f : 0.0f; });
        CHECK (std::fabs (q.oct[1][1400]) < 1e-3 && near (q.hi (q.oct[1]), 1.0) && near (q.lo (q.oct[1]), -1.0) && std::fabs (q.oct[1].back ()) < 1e-3, "one sweep");
    }
    {
        // in time: 1/4 at 120 BPM from the tempo, from pulses at 1/16 and from MIDI
        for (int from : {0, 1, 2})
        {
            Moving s;
            for (auto [p, v] : Values {{H + kSync, 1}, {kClock, from}, {kClockIn, 4}, {kPulse, 1}})
                s.set (p, v);
            std::vector<double> peaks;
            Path p;
            if (from == 2)
                for (int t = 0; t < 1000; ++t) // (1000 samples a tick: 120 BPM)
                {
                    s.f->midiRealtime (s.a, 0xF8);
                    const Path one = follow (s, t % 4 ? 992 : 1024);
                    p.oct[0].insert (p.oct[0].end (), one.oct[0].begin (), one.oct[0].end ());
                }
            else
                p = follow (s, 480000, [] (int j, int t) { return j == 4 && t % 6000 < 480 ? 5.0f : 0.0f; });
            for (size_t i = 3001; i + 1 < p.oct[0].size (); ++i)
                if (p.oct[0][i - 1] < 0.0 && p.oct[0][i] >= 0.0)
                    peaks.push_back ((double)i * 32);
            const double each = peaks.size () > 2 ? (peaks.back () - peaks.front ()) / (double)(peaks.size () - 1) : 0.0;
            CHECK (std::fabs (each - 24000.0) < 60.0, "clock %d: a cycle of %g samples", from, each);
        }
    }
    {
        // CVs to the LFO: the rate, a volt an octave; the depths
        const std::vector<std::pair<int, double>> expect = {{(int)kToLfo + 1, 2.6}, {(int)kToLfo + 4, 2.6}};
        for (auto [to, reach] : expect)
        {
            Moving s;
            s.set ((int)kCv + kCvTo, to);
            const Path p = follow (s, 144000, [] (int j, int) { return j == 5 ? 2.0f : 0.0f; });
            const int b = to == kToLfo + 4;
            CHECK (near (p.hi (p.oct[b]), reach, 0.05) && near (p.hi (p.oct[1 - b]), 1.0), "to %d: %g", to, p.hi (p.oct[b]));
        }
        Moving s;
        s.set ((int)kCv + kCvTo, kToLfo);
        const Path p = follow (s, 96000, [] (int j, int) { return j == 5 ? 1.0f : 0.0f; });
        const size_t top = (size_t)(std::max_element (p.oct[0].begin (), p.oct[0].begin () + 900) - p.oct[0].begin ());
        CHECK (near ((double)top * 32 / 48000.0, 0.25 / (2.0 * sweepr::nt::rateAt (524)), 0.01), "twice as fast: the top at %g s", (double)top * 32 / 48000.0);
        Moving v;
        v.set ((int)kCv + kCvTo, kToLfo + 2);
        const Path d = follow (v, 144000, [] (int j, int) { return j == 5 ? 2.0f : 0.0f; });
        CHECK (near (d.hi (d.db[0]), 9.6, 0.1) && d.hi (d.db[1]) == 0.0, "a volume depth of %g dB", d.hi (d.db[0]));
    }
}

static void robust ()
{
    // another slope while a tone plays: no step bigger than the tone's own by much
    const double hz = 200.0;
    std::vector<float> tone (48000), yl, yr;
    for (size_t i = 0; i < tone.size (); ++i)
        tone[i] = (float)std::sin (2.0 * kPi * hz * (double)i / 48000.0);
    Slot s;
    plain (s, {{H + kVolume, kOff}, {L + kFreq, freqValue (400.0)}});
    int to = 0;
    s.run (tone, tone, yl, yr, 32, [&] (size_t a) { if (a % 4800 == 0) s.set (L + kSlope, to++ % 6); });
    double step = 0.0;
    for (size_t i = 1; i < yl.size (); ++i)
        step = std::max (step, (double)std::fabs (yl[i] - yl[i - 1]));
    CHECK (step < 1.6 * 2.0 * kPi * hz / 48000.0 && s.engine ().c[nt::kLow].slope == (to - 1) % 6, "a step of %g V", step);

    // anything at any time, with fast CVs: Hard Clip holds, and it still plays
    Slot w;
    w.set (kHardClip, 1);
    uint32_t seed = 11;
    bool ok = true;
    double loud = 0.0;
    std::vector<float> bus (64 * 32);
    for (int n = 0; n < 12000; ++n)
    {
        seed = seed * 1664525u + 1013904223u;
        if (n % 4 == 0)
        {
            const int p = kHP + (int)((seed >> 8) % (kSoftClip - kHP));
            const auto& d = w.a->parameters[p];
            w.set (p, d.min + (int)((seed >> 16) % (uint32_t)(d.max - d.min + 1)));
        }
        for (size_t i = 0; i < bus.size (); ++i)
            bus[i] = i < 12 * 32 ? 10.0f * (float)std::sin ((double)(n * 32 + (int)(i % 32)) * 0.0007 * (double)(1 + i / 32)) : 0.0f;
        w.f->step (w.a, bus.data (), 8);
        for (size_t i = 12 * 32; i < 14 * 32; ++i)
        {
            ok = ok && std::fabs (bus[i]) <= 5.0001f;
            loud += std::fabs (bus[i]);
        }
    }
    CHECK (ok && loud > 1000.0, "Hard Clip holds");
    const auto l = music (1.0, 5.0, 48000.0, 1), r = music (1.0, 5.0, 48000.0, 3);
    Slot n;
    auto bad = l;
    bad[5000] = std::numeric_limits<float>::quiet_NaN ();
    bad[9000] = std::numeric_limits<float>::infinity ();
    n.run (bad, r, yl, yr, 32);
    CHECK (std::isfinite (rms (yl, 9600)) && rms (yl, 9600) > 0.1, "%g", rms (yl, 9600));
    // Soft Clip, on by default, keeps a hot input within 5 V
    Slot soft;
    soft.run (music (1.0, 20.0, 48000.0, 1), r, yl, yr, 32);
    double top = 0.0;
    for (float v : yl)
        top = std::max (top, (double)std::fabs (v));
    CHECK (soft.a->v[kSoftClip] == 1 && top <= 5.0001 && top > 4.5, "up to %g V", top);
    // any block size; mono as stereo with the same on both
    Slot a, b, mono;
    std::vector<float> zl, zr, ml, mr;
    a.run (l, l, yl, yr, 128);
    b.run (l, l, zl, zr, 64);
    mono.set (kInR, 0);
    mono.run (l, r, ml, mr, 128);
    double d = 0.0, dm = 0.0;
    for (size_t i = 0; i < l.size (); ++i)
    {
        d = std::max (d, (double)std::fabs (yl[i] - zl[i]));
        dm = std::max ({dm, (double)std::fabs (yl[i] - ml[i]), (double)std::fabs (ml[i] - mr[i])});
    }
    CHECK (d < 1e-3 && dm < 1e-4, "blocks %g V, mono %g V", d, dm);
}

static void ui (const char* picture)
{
    Slot s;
    CHECK (pluginEntry (kNT_selector_version, 0) == 13 && pluginEntry (kNT_selector_numFactories, 0) == 1, "entry");
    int seen[kNumParams] {};
    for (uint32_t p = 0; p < s.a->parameterPages->numPages; ++p)
        for (int i = 0; i < s.a->parameterPages->pages[p].numParams; ++i)
            ++seen[s.a->parameterPages->pages[p].params[i]];
    for (int p = 0; p < kNumParams; ++p)
        CHECK (seen[p] == 1 && s.a->parameters[p].min <= s.a->parameters[p].def && s.a->parameters[p].def <= s.a->parameters[p].max, "%s", s.a->parameters[p].name);
    char b[64];
    auto text = [&] (int p) { return s.f->parameterString (s.a, p, s.a->v[p], b) ? std::string (b) : std::string ("-"); };
    CHECK (text (H + kFreq) == "600 Hz" && text (L + kFreq) == "100 Hz" && text (H + kQ) == "1.30" && text (L + kQ) == "1.70" && s.a->v[H + kSlope] == 3 && s.a->v[L + kSlope] == 3 && text (H + kRate) == "0.77 Hz" && text (L + kRate) == "0.81 Hz" && text (H + kDepth) == "1.00 oct" && text (kOutput) == "-", "the defaults: %s", b);
    auto press = [&] (uint16_t button) {
        _NT_uiData d {};
        d.controls = button;
        s.f->customUi (s.a, d);
    };
    CHECK (potParam (*(Plugin*)s.a, 0) == H + kFreq, "opens on the high-pass");
    press (kNT_potButtonL);
    CHECK (potParam (*(Plugin*)s.a, 0) == H + kRate && potParam (*(Plugin*)s.a, 1) == H + kDepth && potParam (*(Plugin*)s.a, 2) == H + kVolumeDepth, "its LFO");
    press (kNT_potButtonC);
    CHECK (potParam (*(Plugin*)s.a, 1) == L + kQ, "the low-pass");
    press (kNT_potButtonR);
    CHECK (potParam (*(Plugin*)s.a, 0) == H + kSlope && potParam (*(Plugin*)s.a, 1) == L + kSlope && gSetups == 3, "the slopes");
    _NT_uiData d {};
    d.controls = kNT_potL;
    d.pots[0] = 0.62f;
    s.f->customUi (s.a, d);
    CHECK (gLastParam == H + kSlope && gLastValue == 3, "a pot turned: %d to %d", gLastParam, gLastValue);

    std::vector<float> yl, yr;
    const auto l = music (0.05, 4.0, 48000.0, 1);
    for (int i = 0; i < 300; ++i)
    {
        for (int p = kHP; p < kCv; ++p)
            s.set (p, s.a->parameters[p].min + (int)((unsigned)(i * 7919 + p * 104729) % (unsigned)(s.a->parameters[p].max - s.a->parameters[p].min + 1)));
        s.run (l, l, yl, yr, 32);
        s.f->draw (s.a);
    }
    CHECK (gOutside == 0, "%d pixels", gOutside);
    if (picture)
    {
        Slot p;
        p.set (H + kSlope, 3);
        p.set (H + kQ, qValue (3.0));
        p.run (l, l, yl, yr, 32);
        savePicture (p, picture);
    }
}

int main (int argc, char** argv)
{
    return runTests ({{"filters", filters}, {"side by side", parallel}, {"CV inputs", cvInputs}, {"LFOs", lfos}, {"robust", robust}, {"presets", presetMenu}, {"ui", [&] { ui (argc > 1 ? argv[1] : nullptr); }}},
                     sizeof (nt::SplitrEngine), sizeof (SplitrNt));
}
