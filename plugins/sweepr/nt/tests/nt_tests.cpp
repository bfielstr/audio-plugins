// sweepr's disting NT plug-in, run on the desktop: SweeprNt.cpp itself behind a stand-in for the module's firmware
// (tapr/nt/tests/nt_host.h), held to the desktop engine, and what only the module has: the gain depth and clocks.
#define NT_PLUGIN "sweepr/nt/SweeprNt.cpp"
#include "tapr/nt/tests/nt_host.h"

#include "../../src/core/Engine.h"

using Values = std::vector<std::pair<int, int>>;
constexpr int A = kBandA, B = kBandB;

static std::unique_ptr<sweepr::Engine> desktop (Slot& s, double sr)
{
    auto e = std::make_unique<sweepr::Engine> ();
    e->prepare (sr, 512);
    for (int b = 0; b < 2; ++b)
    {
        const auto& c = s.engine ().c[b];
        const int base = b ? kBandB : kBandA;
        auto put = [&] (uint32_t f, double v) { e->setParam (sweepr::bandParam (b, f), v); };
        put (sweepr::kFreq, std::exp2 (c.log2Hz));
        put (sweepr::kQ, qAt (s.a->v[base + kQ]));
        put (sweepr::kGain, c.gainDb);
        put (sweepr::kLfoSync, c.sync);
        put (sweepr::kLfoDiv, c.div);
        put (sweepr::kLfoRate, c.rateHz);
        put (sweepr::kLfoShape, c.shape);
        put (sweepr::kLfoDepth, c.octaves);
        put (sweepr::kLfoPhase, c.phase * 360.0);
        e->setParam (sweepr::lfoOnParam (b), c.lfoOn);
    }
    const auto& t = s.engine ().tape.c;
    e->setParam (sweepr::kLink, s.engine ().link);
    e->setParam (sweepr::kTapeOn, t.tapeOn);
    e->setParam (sweepr::kDrive, t.drive);
    e->setParam (sweepr::kSpeed, t.speed);
    e->setParam (sweepr::kCompression, t.comp);
    e->setParam (sweepr::kMix, t.mix);
    e->setParam (sweepr::kOutput, t.outputDb);
    e->setParam (sweepr::kSoftClip, t.softClip);
    e->setParam (sweepr::kHardClip, t.hardClip);
    e->reset ();
    return e;
}

static void maths ()
{
    double e = 0.0;
    for (int shape = 0; shape < 7; ++shape)
        for (double pos = -3.0; pos < 40.0; pos += 0.0171)
            e = std::max (e, std::fabs (nt::lfoShape (shape, pos, 0x5EED0A11u) - sweepr::dsp::lfoShape (shape, pos, 0x5EED0A11u)));
    CHECK (e < 1e-9, "the LFO shapes: %g", e);
    e = 0.0;
    for (int q = 0; q <= 1000; q += 37)
        for (double hz : {30.0, 110.0, 3000.0, 16000.0})
            for (double g : {-18.0, -2.0, -0.1, 0.0, 5.0, 17.0})
            {
                const auto a = nt::bellFor (hz, nt::exp2d (nt::log2PoleQ (q / 1000.0)), g, 0.01, 48000.0);
                const auto b = bell::prototype (hz, qAt (q), g, 48000.0);
                e = std::max ({e, std::fabs (a.poleDamp / b.poleDamp - 1.0), std::fabs (a.zeroDamp / b.zeroDamp - 1.0)});
            }
    CHECK (e < 1e-6, "the bells: %g", e);
    for (int d = 0; d < nt::kNumDivs; ++d)
        CHECK (std::fabs (nt::kDivBeats[d] - sweepr::divisionBeats (d)) < 1e-12, "%s", kDivisions[d]);
}

static void sameAsDesktop ()
{
    const Values cleanSweep = {{A + kSync, 1}, {A + kFreq, 413}, {A + kQ, 664}, {A + kGain, 120}, {A + kDivision, 13}, {A + kDepth, 200}, {B + kGain, 0}, {B + kDepth, 0}, {kTapeOn, 0}};
    const std::pair<const char*, Values> settings[] = {
        {"defaults", {}},
        {"desktop defaults", {{A + kFreq, 208}, {A + kQ, 332}, {B + kQ, 445}, {A + kGain, 130}, {B + kGain, -150}, {A + kSync, 1}, {B + kSync, 1}, {A + kDepth, 100}, {B + kDepth, 100}}},
        {"LFOs off", {{A + kSync, 1}, {B + kSync, 1}, {A + kLfo, 0}, {B + kLfo, 0}}},
        {"Clean Sweep", cleanSweep},
        {"Slow Wobble", {{A + kSync, 1}, {B + kSync, 1}, {A + kDivision, 13}, {A + kShape, 1}, {A + kDepth, 150}, {B + kDivision, 14}, {B + kShape, 1}, {B + kDepth, -100}, {kDrive, 600}}},
        {"Talking Mids", {{A + kSync, 1}, {B + kSync, 1}, {A + kFreq, 502}, {A + kQ, 552}, {A + kGain, 120}, {B + kFreq, 612}, {B + kQ, 595}, {B + kGain, -100}, {A + kDivision, 5}, {A + kShape, 6}, {A + kDepth, 150}, {B + kDepth, 150}, {B + kPhase, 180}, {kLink, 1}, {kDrive, 500}, {kComp, 200}}},
        {"Dark Tape", {{A + kSync, 1}, {B + kSync, 1}, {A + kDivision, 14}, {A + kDepth, 50}, {B + kDivision, 14}, {B + kDepth, 50}, {B + kPhase, 90}, {kDrive, 850}, {kSpeed, 250}, {kComp, 600}}},
        {"free, 5 Hz", {{A + kSync, 0}, {A + kRate, 749}, {B + kSync, 0}}},
        {"squares", {{A + kSync, 1}, {B + kSync, 1}, {A + kShape, 4}, {B + kShape, 4}, {A + kDivision, 5}}},
        {"Mix 50", {{A + kSync, 1}, {B + kSync, 1}, {kMix, 500}}},
    };
    for (double sr : {48000.0, 96000.0, 44100.0})
        for (const auto& [name, values] : settings)
        {
            gGlobals.sampleRate = (uint32_t)sr;
            Slot s;
            for (auto [p, v] : values)
                s.set (p, v);
            s.engine ().reset ();
            auto e = desktop (s, sr);
            const auto l = music (2.0, 0.7, sr, 1), r = music (2.0, 0.4, sr, 9);
            std::vector<float> vl (l), vr (r), yl, yr, dl (l.size ()), dr (l.size ());
            for (size_t i = 0; i < l.size (); ++i)
            {
                vl[i] *= 5.0f;
                vr[i] *= 5.0f;
            }
            s.run (vl, vr, yl, yr, 128);
            e->process (l.data (), r.data (), dl.data (), dr.data (), (int)l.size ());
            double err = 0.0, ref = 0.0;
            for (size_t i = 0; i < l.size (); ++i)
            {
                err += std::pow (yl[i] / 5.0 - dl[i], 2) + std::pow (yr[i] / 5.0 - dr[i], 2);
                ref += std::pow (dl[i], 2) + std::pow (dr[i], 2);
            }
            const double d = 10.0 * std::log10 (err / ref + 1e-30);
            if (sr == 48000.0)
                std::printf ("    %-14s %7.1f dB from the desktop\n", name, d);
            // (a step of a Square lands up to a chunk away)
            CHECK (d < (std::string (name) == "squares" ? -30.0 : -50.0), "%s at %g Hz: %g dB", name, sr, d);
        }
    gGlobals.sampleRate = 48000;
}

// the gain and the frequency a band sweeps between over a second and a half
struct Reach
{
    double dbLo = 1e9, dbHi = -1e9, hzLo = 1e9, hzHi = 0.0;
};
static Reach reach (Slot& s, int band)
{
    Reach r;
    std::vector<float> bus (64 * 32);
    for (int i = 0; i < 2250; ++i)
    {
        s.f->step (s.a, bus.data (), 8);
        r.dbLo = std::min (r.dbLo, (double)s.engine ().dbNow[band]);
        r.dbHi = std::max (r.dbHi, (double)s.engine ().dbNow[band]);
        r.hzLo = std::min (r.hzLo, (double)s.engine ().hzNow[band]);
        r.hzHi = std::max (r.hzHi, (double)s.engine ().hzNow[band]);
    }
    return r;
}

static void gainDepth ()
{
    Slot s;
    s.set (A + kGain, 20);
    s.set (A + kGainDepth, 100);
    s.set (A + kDepth, 0);
    s.engine ().reset ();
    const Reach a = reach (s, 0), b = reach (s, 1);
    CHECK (std::fabs (a.dbHi - 12.0) < 0.1 && std::fabs (a.dbLo + 8.0) < 0.1, "A's gain %g .. %g dB", a.dbLo, a.dbHi);
    CHECK (std::fabs (a.hzHi / a.hzLo - 1.0) < 1e-6, "A's frequency holds still");
    CHECK (std::fabs (b.dbHi - b.dbLo) < 1e-6 && std::fabs (b.hzHi / b.hzLo - 16.0) < 0.2, "B is left alone: %g .. %g Hz", b.hzLo, b.hzHi);
    // the gain is heard: a tone at the band's center swells by what the band does
    s.set (kTapeOn, 0);
    s.set (kSoftClip, 0);
    s.set (kOutput, 0);
    s.set (B + kGain, 0);
    std::vector<float> tone (96000), yl, yr;
    const double hz = std::exp2 (s.engine ().c[0].log2Hz);
    for (size_t i = 0; i < tone.size (); ++i)
        tone[i] = (float)std::sin (2.0 * 3.14159265358979 * hz * (double)i / 48000.0);
    s.engine ().reset ();
    s.run (tone, tone, yl, yr, 32);
    double most = 0.0, least = 1e9;
    for (size_t a0 = 24000; a0 + 960 < yl.size (); a0 += 240)
    {
        double p = 0.0;
        for (size_t i = a0; i < a0 + 960; ++i)
            p = std::max (p, (double)std::fabs (yl[i]));
        most = std::max (most, p);
        least = std::min (least, p);
    }
    CHECK (std::fabs (20.0 * std::log10 (most) - 12.0) < 0.7 && std::fabs (20.0 * std::log10 (least) + 8.0) < 1.5, "heard: %g .. %g dB", 20.0 * std::log10 (least), 20.0 * std::log10 (most));

    // swept through 0 dB, a narrow band does not ring on: 0.2 s after a 110 Hz tone stops it is over 90 dB down (-56 dB
    // at the first of these with cuts as narrow near 0 dB as a still one's: SweeprEngine::shape)
    for (auto [rate, depth] : Values {{400, 20}, {555, 20}, {900, 60}})
    {
        Slot q;
        for (auto [p, v] : Values {{kTapeOn, 0}, {kOutput, 0}, {A + kFreq, 208}, {A + kQ, 700}, {A + kGain, 0}, {A + kGainDepth, depth}, {A + kDepth, 0}, {A + kSync, 0}, {A + kRate, rate}, {B + kGain, 0}, {B + kLfo, 0}})
            q.set (p, v);
        q.engine ().reset ();
        std::vector<float> burst (192000);
        for (size_t i = 0; i < 96000; ++i)
            burst[i] = (float)std::sin (2.0 * 3.14159265358979 * 110.0 * (double)i / 48000.0);
        q.run (burst, burst, yl, yr, 32);
        double tail = 0.0;
        for (size_t i = 96000 + 9600; i < yl.size (); ++i)
            tail = std::max (tail, (double)std::fabs (yl[i]));
        CHECK (tail < 3e-5, "rate %d: a tail of %g V", rate, tail);
    }
}

static void cvInputs ()
{
    // each default input moves its own control by its amount a volt, and no other's
    const float volts = 2.0f;
    auto settled = [&] (Slot& s, int input, float v) {
        std::vector<float> bus (64 * 32);
        for (int i = 0; i < 600; ++i)
        {
            std::fill (bus.begin (), bus.end (), 0.0f);
            if (input)
                std::fill_n (bus.begin () + (input - 1) * 32, 32, v);
            s.f->step (s.a, bus.data (), 8);
        }
        auto& e = s.engine ();
        return std::vector<double> {std::log2 (e.hzNow[0]), std::log2 (e.now[0].g / e.now[0].poleDamp), e.dbNow[0], std::log2 (e.hzNow[1]), std::log2 (e.now[1].g / e.now[1].poleDamp), e.dbNow[1]};
    };
    auto still = [] (Slot& s) {
        for (auto [p, v] : Values {{A + kLfo, 0}, {B + kLfo, 0}, {A + kGain, 30}, {B + kGain, -100}, {A + kQ, 200}, {B + kQ, 200}})
            s.set (p, v);
    };
    Slot zero;
    still (zero);
    const auto base = settled (zero, 0, 0.0f);
    const struct { int input, what; double by; } expect[] = {{5, 0, 2.0}, {6, 1, 2.0}, {7, 2, 7.2}, {9, 3, 2.0}, {10, 4, 2.0}, {11, 5, 7.2}};
    for (const auto& x : expect)
    {
        Slot s;
        still (s);
        const auto got = settled (s, x.input, volts);
        CHECK (std::fabs (got[(size_t)x.what] - base[(size_t)x.what] - x.by) < 0.03, "input %d: %g", x.input, got[(size_t)x.what] - base[(size_t)x.what]);
        for (int k : {0, 2, 3, 5})
            CHECK (k == x.what || std::fabs (got[(size_t)k] - base[(size_t)k]) < 1e-6, "input %d leaves %d", x.input, k);
    }
    // a depth below 0 turns it over; off, an unpatched jack and a NaN do nothing
    Slot down;
    still (down);
    down.set ((int)kCv + kCvDepth, -50);
    CHECK (std::fabs (settled (down, 5, volts)[0] - base[0] + 1.0) < 0.01, "depth -50 %%");
    down.set ((int)kCv + kCvTo, kToOff);
    CHECK (std::fabs (settled (down, 5, volts)[0] - base[0]) < 0.001, "off");
    CHECK (std::fabs (settled (zero, 5, std::numeric_limits<float>::quiet_NaN ())[0] - base[0]) < 0.001, "a NaN");
    // the LFO's rate: 1 V doubles it
    for (float v : {0.0f, 1.0f})
    {
        Slot s;
        double lo = 1e9, at = 0.0;
        std::vector<float> bus (64 * 32);
        for (int i = 0; i < 1800; ++i)
        {
            std::fill (bus.begin (), bus.end (), 0.0f);
            std::fill_n (bus.begin () + 7 * 32, 32, v);
            s.f->step (s.a, bus.data (), 8);
            if (s.engine ().hzNow[0] < lo)
            {
                lo = s.engine ().hzNow[0];
                at = i * 32 / 48000.0;
            }
        }
        CHECK (std::fabs (at - 0.75 / 0.7717 / (v > 0.0f ? 2.0 : 1.0)) < 0.02, "at %g V the sweep's lowest is at %g s", v, at);
    }
    // the tape's, held to their ranges, and back
    Slot t;
    t.set (kDrive, 750);
    t.set ((int)kCv + kCvTo, kToTape);
    settled (t, 5, -2.0f);
    CHECK (std::fabs (t.engine ().tape.c.drive - 0.35f) < 1e-5f, "Drive %g", t.engine ().tape.c.drive);
    settled (t, 5, 9.0f);
    CHECK (t.engine ().tape.c.drive == 1.0f, "Drive %g", t.engine ().tape.c.drive);
    settled (t, 0, 0.0f);
    CHECK (std::fabs (t.engine ().tape.c.drive - 0.75f) < 1e-6f, "Drive %g", t.engine ().tape.c.drive);

    // an LFO into A's Gain, through 0 dB, does not ring on; a 5 Hz one passes at nearly its full size
    std::vector<float> bus (64 * 32);
    Slot g;
    for (auto [p, v] : Values {{kTapeOn, 0}, {kOutput, 0}, {A + kFreq, 208}, {A + kQ, 700}, {A + kGain, 0}, {A + kLfo, 0}, {B + kGain, 0}, {B + kLfo, 0}})
        g.set (p, v);
    double tail = 0.0, most = 0.0;
    for (int at = 0; at < 192000; at += 32)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        for (int i = 0; i < 32; ++i)
        {
            const double s = (at + i) / 48000.0;
            bus[(size_t)i] = bus[(size_t)(32 + i)] = at < 96000 ? (float)std::sin (2.0 * 3.14159265358979 * 110.0 * s) : 0.0f;
            bus[(size_t)(6 * 32 + i)] = (float)(1.0 * std::sin (2.0 * 3.14159265358979 * 5.0 * s));
        }
        g.f->step (g.a, bus.data (), 8);
        most = std::max (most, (double)g.engine ().dbNow[0]);
        if (at > 96000 + 9600)
            for (int i = 0; i < 32; ++i)
                tail = std::max (tail, (double)std::fabs (bus[(size_t)(12 * 32 + i)]));
    }
    CHECK (tail < 3e-5 && most > 3.5 && most < 3.61, "a tail of %g V, up to %g dB", tail, most);

    // eight fast CVs at once into anything: no NaN, and Hard Clip holds
    Slot w;
    w.set (kHardClip, 1);
    uint32_t seed = 11;
    bool ok = true;
    for (int n = 0; n < 6000; ++n)
    {
        seed = seed * 1664525u + 1013904223u;
        if (n % 20 == 0)
            w.set (kCv + kCvFields * (int)((seed >> 8) % 8) + kCvTo, (int)((seed >> 16) % kNumTo));
        for (size_t i = 0; i < bus.size (); ++i)
            bus[i] = i < 12 * 32 ? 10.0f * (float)std::sin ((double)(n * 32 + (int)(i % 32)) * 0.0007 * (double)(1 + i / 32)) : 0.0f;
        w.f->step (w.a, bus.data (), 8);
        for (size_t i = 12 * 32; i < 14 * 32; ++i)
            ok = ok && std::fabs (bus[i]) <= 5.0001f;
    }
    CHECK (ok, "eight CVs at once");
}

// cycles A's LFO has made, from its place in beats
static double beats (Slot& s) { return s.engine ().clock.position (0.0, 48000.0); }

static void clocks ()
{
    // pulses every 1/16 at 140 BPM into input 3, a reset into input 4
    Slot s;
    for (auto [p, v] : Values {{kClock, kFromInput}, {kClockIn, 3}, {kResetIn, 4}, {kPulse, 1}})
        s.set (p, v);
    const double gap = 48000.0 * 60.0 / 140.0 / 4.0;
    std::vector<float> bus (64 * 32);
    int at = 0;
    double worst = 0.0;
    auto run = [&] (int samples, bool ticking, int resetAt, double from) {
        for (const int end = at + samples; at < end; at += 32)
        {
            std::fill (bus.begin (), bus.end (), 0.0f);
            for (int i = 0; i < 32; ++i)
            {
                const double t = at + i;
                bus[(size_t)(2 * 32 + i)] = ticking && std::fmod (t, gap) < 480.0 ? 5.0f : 0.0f;
                bus[(size_t)(3 * 32 + i)] = resetAt >= 0 && t >= resetAt && t < resetAt + 480 ? 5.0f : 0.0f;
            }
            s.f->step (s.a, bus.data (), 8);
            if (from >= 0.0)
                worst = std::max (worst, std::fabs (beats (s) - (at + 32 - from) / (4.0 * gap)));
        }
    };
    run (24000, true, -1, -1.0);
    worst = 0.0;
    run (96000, true, -1, 0.0);
    CHECK (worst < 0.004, "locked to the pulses within %g beats", worst);
    // a reset on a pulse: that pulse is the first (it is not counted twice)
    const int first = (int)std::ceil (std::ceil (at / gap) * gap);
    run (first - at + 64, true, first, -1.0);
    worst = 0.0;
    run (48000, true, first, first);
    CHECK (worst < 0.004, "after a reset within %g beats", worst);
    // the clock stops: so do the LFOs
    run (24000, false, -1, -1.0);
    const double held = beats (s);
    run (48000, false, -1, -1.0);
    CHECK (beats (s) == held, "stopped: %g, %g", held, beats (s));

    // MIDI: 24 a beat; Start makes the next one the first
    Slot m;
    m.set (kClock, kFromMidi);
    double next = 0.0;
    const double tick = 48000.0 * 60.0 / 100.0 / 24.0;
    std::fill (bus.begin (), bus.end (), 0.0f);
    worst = 0.0;
    double start = 0.0;
    for (int t = 0; t < 144000; t += 32)
    {
        if (t == 48000)
        {
            m.f->midiRealtime (m.a, 0xFA);
            start = -1.0;
        }
        for (; next <= t; next += tick)
        {
            m.f->midiRealtime (m.a, 0xF8);
            if (start < 0.0)
                start = t;
        }
        m.f->step (m.a, bus.data (), 8);
        if (t > 60000)
            worst = std::max (worst, std::fabs (beats (m) - (t + 32 - start) / (24.0 * tick)));
    }
    CHECK (worst < 0.01, "MIDI within %g beats", worst);
    // another source's ticks are not heard, and the tempo runs by itself
    Slot t;
    t.set (kTempo, 900);
    t.f->midiRealtime (t.a, 0xF8);
    for (int i = 0; i < 1500; ++i)
        t.f->step (t.a, bus.data (), 8);
    CHECK (std::fabs (beats (t) - 1.5) < 1e-6, "%g beats", beats (t));
}

// LFO speed: both bands' LFOs by the same factor; synced ones by whole octaves, so in time
static void lfoSpeed ()
{
    auto path = [] (const Values& values, int band, int steps) {
        Slot s;
        for (auto [p, v] : values)
            s.set (p, v);
        std::vector<float> bus (64 * 32);
        std::vector<double> hz;
        for (int i = 0; i < steps; ++i)
        {
            s.f->step (s.a, bus.data (), 8);
            hz.push_back (s.engine ().hzNow[band]);
        }
        return hz;
    };
    for (int band = 0; band < 2; ++band)
    {
        const double middle = band ? 320.0 : 128.0;
        double rate[3];
        for (int k = 0; k < 3; ++k)
        {
            const auto hz = path ({{kLfoSpeed, 100 * (k - 1)}}, band, 30000); // 20 s
            int first = -1, last = 0, n = 0;
            for (int i = 1; i < (int)hz.size (); ++i)
                if (hz[(size_t)i - 1] < middle && hz[(size_t)i] >= middle)
                {
                    first = first < 0 ? i : first;
                    last = i;
                    ++n;
                }
            rate[k] = (n - 1) * 1500.0 / (last - first);
        }
        std::printf ("    band %c at x0.5, x1, x2: %.3f, %.3f, %.3f Hz\n", 'A' + band, rate[0], rate[1], rate[2]);
        CHECK (std::fabs (rate[1] / rate[0] - 2.0) < 0.02 && std::fabs (rate[2] / rate[1] - 2.0) < 0.02 && std::fabs (rate[1] - (band ? 0.81 : 0.77)) < 0.01, "band %d", band);
        const int d = (band ? B : A) + kDivision;
        const Values sync = {{A + kSync, 1}, {B + kSync, 1}};
        auto with = [&] (std::pair<int, int> x, std::pair<int, int> y) { Values v = sync; v.push_back (x); v.push_back (y); return path (v, band, 6000); };
        CHECK (with ({d, 8}, {kLfoSpeed, 130}) == with ({d, 5}, {kLfoSpeed, 0}) && with ({d, 8}, {kLfoSpeed, 40}) == with ({d, 8}, {kLfoSpeed, 0}), "synced, band %d", band);
    }
    // Random: it wanders, and slowly
    int preset = 0;
    while (std::string (kPresets[preset].name) != "Random")
        ++preset;
    Values random;
    for (const auto& e : kPresets[preset].set)
        if (e.p)
            random.emplace_back (e.p, e.v);
    for (int band = 0; band < 2; ++band)
    {
        const auto hz = path (random, band, 45000);
        double lo = 1e9, hi = 0.0, fastest = 0.0;
        for (size_t i = 0; i < hz.size (); ++i)
        {
            lo = std::min (lo, hz[i]);
            hi = std::max (hi, hz[i]);
            if (i >= 600) // (past the glide from where it starts)
                fastest = std::max (fastest, std::fabs (std::log2 (hz[i] / hz[i - 150])));
        }
        std::printf ("    Random, band %c: over %.1f octaves, at most %.2f in a tenth of a second\n", 'A' + band, std::log2 (hi / lo), fastest);
        CHECK (std::log2 (hi / lo) > 2.5 && fastest < 0.25, "band %d", band);
    }
}
static void triggers ()
{
    // A's sweep in octaves from its setting, block by block, with triggers (10 ms, 5 V) into input 3
    auto sweep = [] (Slot& s, int samples, std::vector<int> at) {
        std::vector<float> bus (64 * 32);
        std::vector<double> octaves;
        for (int t = 0; t < samples; t += 32)
        {
            std::fill (bus.begin (), bus.end (), 0.0f);
            for (int i = 0; i < 32; ++i)
                for (int from : at)
                    if (t + i >= from && t + i < from + 480)
                        bus[(size_t)(2 * 32 + i)] = 5.0f;
            s.f->step (s.a, bus.data (), 8);
            octaves.push_back (std::log2 (s.engine ().hzNow[0]) - s.engine ().c[0].log2Hz);
        }
        return octaves;
    };
    auto when = [] (int samples) { return (size_t)(samples / 32); };
    const double hz = rateAt (524);
    auto sine = [&] (int since) { return 2.0 * std::sin (2.0 * 3.14159265358979 * hz * since / 48000.0); };

    // Restart: the sweep goes on, from its start at each trigger
    {
        Slot s;
        const auto o = sweep (s, 144000, {20000, 90000});
        double worst = 0.0;
        for (int t = 1024; t < 144000; t += 32)
            if (std::abs (t - 20500) > 600 && std::abs (t - 90500) > 600)
                worst = std::max (worst, std::fabs (o[when (t)] - sine (t + 16 - (t > 90000 ? 90000 : t > 20000 ? 20000 : 0))));
        CHECK (worst < 0.05, "restarted within %g octaves", worst);
    }
    // a synced one as well: 1/4 at 120 BPM is half a second
    {
        Slot s;
        s.set (A + kSync, 1);
        const auto o = sweep (s, 96000, {30000});
        CHECK (std::fabs (o[when (30000 + 6000)] - 2.0) < 0.05 && std::fabs (o[when (30000 + 18000)] + 2.0) < 0.05, "synced: %g, %g", o[when (36000)], o[when (48000)]);
        // and the Reset input still puts it back on the clock's own beat
        s.engine ().clock.reset (48000.0);
        s.engine ().restartFree ();
        const auto again = sweep (s, 48000, {});
        CHECK (std::fabs (again[when (6000)] - 2.0) < 0.05, "after a reset: %g", again[when (6000)]);
    }
    // One shot: still until the trigger, one cycle, still again; a trigger on the way starts it over
    for (int sync : {0, 1})
    {
        Slot s;
        s.set (kTrigMode, nt::kOneShot);
        s.set (A + kSync, sync);
        const double cycle = sync ? 24000.0 : 48000.0 / hz;
        const auto o = sweep (s, 240000, {48000, 48000 + (int)(cycle / 2), 160000});
        const int second = 48000 + (int)(cycle / 2);
        CHECK (std::fabs (o[when (40000)]) < 1e-3, "sync %d: still at first: %g", sync, o[when (40000)]);
        CHECK (std::fabs (o[when (48000 + (int)(cycle / 4))] - 2.0) < 0.05 && std::fabs (o[when (second + (int)(cycle / 4))] - 2.0) < 0.05 && std::fabs (o[when (second + (int)(0.75 * cycle))] + 2.0) < 0.05, "sync %d: the cycle", sync);
        CHECK (std::fabs (o[when (second + (int)(1.05 * cycle))]) < 0.01 && std::fabs (o[when (158000)]) < 1e-3, "sync %d: still after: %g", sync, o[when (158000)]);
        CHECK (std::fabs (o[when (160000 + (int)(cycle / 4))] - 2.0) < 0.05, "sync %d: and again", sync);
    }
    // the shape's last value is held; Random takes a new one at each trigger
    {
        Slot saw, random;
        saw.set (kTrigMode, nt::kOneShot);
        saw.set (A + kShape, 3);
        const auto o = sweep (saw, 144000, {9600});
        CHECK (o[when (9600 + 480)] > 1.8 && std::fabs (o.back () + 2.0) < 0.01, "Saw Down: %g to %g", o[when (9600 + 480)], o.back ());
        random.set (kTrigMode, nt::kOneShot);
        random.set (A + kShape, 5);
        const auto x = sweep (random, 48000, {9600, 19200, 28800});
        CHECK (x[when (19000)] != x[when (28000)] && x[when (28000)] != x[when (40000)] && std::fabs (x[when (31000)] - x[when (47000)]) < 1e-3, "Random: %g, %g, %g", x[when (19000)], x[when (28000)], x[when (40000)]);
    }
    // Zap: up at once and down to the setting, fast at first, whatever the Shape; a negative depth from below
    for (int depth : {200, -200})
    {
        Slot s;
        s.set (kTrigMode, nt::kZap);
        s.set (A + kShape, 4);
        s.set (A + kDepth, depth);
        const auto o = sweep (s, 144000, {9600});
        const double way = depth / 200.0, cycle = 48000.0 / hz;
        CHECK (std::fabs (o[when (9000)]) < 1e-3 && way * o[when (9600 + 480)] > 1.75, "depth %d: starts at %g", depth, o[when (9600 + 480)]);
        const double quarter = way * o[when (9600 + (int)(cycle / 4))];
        CHECK (quarter > 0.35 && quarter < 0.5, "a quarter through: %g", quarter);
        CHECK (std::fabs (o[when (9600 + (int)(1.05 * cycle))]) < 0.001, "ends at %g", o[when (9600 + (int)(1.05 * cycle))]);
        bool falls = true;
        for (size_t i = when (9600 + 960); i < o.size (); ++i)
            falls = falls && way * o[i] <= way * o[i - 1] + 1e-6;
        CHECK (falls, "one way only");
    }
    // the gain zaps too, and B linked to A goes with it
    {
        Slot s;
        for (auto [p, v] : Values {{kTrigMode, nt::kZap}, {A + kGain, 0}, {A + kGainDepth, 150}, {kLink, 1}, {B + kLfo, 1}, {B + kRate, 0}})
            s.set (p, v);
        sweep (s, 9600 + 480, {9600});
        CHECK (s.engine ().dbNow[0] > 13.0 && std::log2 (s.engine ().hzNow[1]) - s.engine ().c[1].log2Hz > 1.7, "gain %g dB, B at %g Hz", s.engine ().dbNow[0], s.engine ().hzNow[1]);
    }
    // nothing at the input, or no input: nothing happens
    Slot off;
    off.set (kTrigMode, nt::kZap);
    off.set (kTrigIn, 0);
    CHECK (std::fabs (sweep (off, 19200, {4800})[when (5400)]) < 1e-3, "no trigger input");
    // fast triggers into loud sound: Soft Clip, on by default, keeps it within 5 V
    Slot z;
    for (auto [p, v] : Values {{kTrigMode, nt::kZap}, {A + kDepth, 400}, {A + kRate, 850}, {A + kGainDepth, 180}, {kOutput, 120}})
        z.set (p, v);
    std::vector<float> bus (64 * 32);
    bool ok = true;
    for (int t = 0; t < 96000; t += 32)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        for (int i = 0; i < 32; ++i)
        {
            bus[(size_t)i] = bus[(size_t)(32 + i)] = 5.0f * (float)(2.0 * std::fmod ((t + i) * 43.65 / 48000.0, 1.0) - 1.0);
            bus[(size_t)(64 + i)] = (t + i) % 1600 < 200 ? 5.0f : 0.0f;
        }
        z.f->step (z.a, bus.data (), 8);
        for (size_t i = 12 * 32; i < 14 * 32; ++i)
            ok = ok && std::fabs (bus[i]) <= 5.0001f;
    }
    CHECK (ok, "zaps at 30 a second stay within 5 V");
}

static void robust ()
{
    Slot s;
    uint32_t seed = 7;
    const auto l = music (4.0, 5.0, 48000.0, 1), r = music (4.0, 5.0, 48000.0, 3);
    std::vector<float> yl, yr;
    s.set (kHardClip, 1);
    s.run (l, r, yl, yr, 32, [&] (size_t) {
        seed = seed * 1664525u + 1013904223u;
        const int p = kBandA + (int)((seed >> 8) % (kOutput - kBandA + 1));
        const auto& d = s.a->parameters[p];
        s.set (p, d.min + (int)((seed >> 16) % (uint32_t)(d.max - d.min + 1)));
    });
    bool ok = true;
    for (size_t i = 0; i < yl.size (); ++i)
        ok = ok && std::fabs (yl[i]) <= 5.0001f && std::fabs (yr[i]) <= 5.0001f;
    CHECK (ok && rms (yl, 100000) > 0.01, "Hard Clip holds 5 V, and it still plays: %g", rms (yl, 100000));
    Slot n;
    auto bad = l;
    bad[5000] = std::numeric_limits<float>::quiet_NaN ();
    bad[9000] = std::numeric_limits<float>::infinity ();
    n.run (bad, r, yl, yr, 32);
    CHECK (std::isfinite (rms (yl, 9600)) && rms (yl, 9600) > 0.1, "%g", rms (yl, 9600));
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
    auto text = [&] (int p, int v) { return s.f->parameterString (s.a, p, v, b) ? std::string (b) : std::string ("-"); };
    CHECK (text (A + kFreq, 208) == "110 Hz" && text (B + kFreq, 378) == "320 Hz" && text (A + kFreq, 1000) == "16.00 kHz", "%s", b);
    CHECK (text (A + kQ, 332) == "1.00" && text (B + kQ, 445) == "1.60" && text (A + kQ, 1000) == "16.25", "%s", b);
    CHECK (text (A + kRate, 555) == "1.00 Hz" && text (A + kRate, 0) == "0.010 Hz" && text (B + kRate, 1000) == "40.00 Hz", "%s", b);
    CHECK (text (A + kRate, s.a->v[A + kRate]) == "0.77 Hz" && text (B + kRate, s.a->v[B + kRate]) == "0.81 Hz" && text (A + kQ, s.a->v[A + kQ]) == "2.00" && text (A + kFreq, s.a->v[A + kFreq]) == "128 Hz" && text (B + kFreq, s.a->v[B + kFreq]) == "320 Hz" && text (B + kQ, s.a->v[B + kQ]) == "2.25" && s.a->v[A + kGain] == 180 && s.a->v[B + kGain] == -180 && s.a->v[A + kDepth] == 200
               && s.a->v[B + kDepth] == 200 && !s.a->v[A + kSync] && !s.a->v[B + kSync] && s.a->v[kSoftClip] == 1 && s.a->v[kTrigIn] == 3 && s.a->v[kTrigMode] == nt::kRestart,
           "the defaults");
    CHECK (text (A + kDepth, -150) == "-1.50 oct" && text (kDrive, 5) == "-", "%s", b);
    // the pots' banks
    auto press = [&] (uint16_t button) {
        _NT_uiData d {};
        d.controls = button;
        s.f->customUi (s.a, d);
    };
    auto pots = [&] (int l, int c, int r) { return potParam (*(Plugin*)s.a, 0) == l && potParam (*(Plugin*)s.a, 1) == c && potParam (*(Plugin*)s.a, 2) == r; };
    CHECK (pots (A + kFreq, kLfoSpeed, B + kFreq), "opens on both bands");
    CHECK (s.a->v[kDrive] == 1000 && s.a->v[kSpeed] == 1000 && s.a->v[kComp] == 200, "the tape's defaults");
    CHECK (text (kLfoSpeed, 0) == "x1.00" && text (kLfoSpeed, 100) == "x2.00" && text (kLfoSpeed, 400) == "x16.0" && text (kLfoSpeed, -400) == "x0.06", "%s", b);
    press (kNT_potButtonL);
    CHECK (pots (A + kFreq, A + kQ, A + kGain), "band A");
    press (kNT_potButtonL);
    CHECK (potParam (*(Plugin*)s.a, 1) == A + kDepth && potParam (*(Plugin*)s.a, 2) == A + kGainDepth, "A's LFO");
    s.set (A + kSync, 1);
    CHECK (potParam (*(Plugin*)s.a, 0) == A + kDivision, "synced: the division");
    s.set (A + kSync, 0);
    CHECK (potParam (*(Plugin*)s.a, 0) == A + kRate, "free: the rate");
    press (kNT_potButtonC);
    CHECK (potParam (*(Plugin*)s.a, 0) == B + kFreq, "band B");
    press (kNT_potButtonC);
    s.set (kLink, 1);
    CHECK (potParam (*(Plugin*)s.a, 0) == A + kRate && potParam (*(Plugin*)s.a, 1) == B + kDepth, "linked: A's rate, B's depths");
    press (kNT_potButtonR);
    CHECK (pots (A + kFreq, kLfoSpeed, B + kFreq), "both bands again");
    press (kNT_potButtonR);
    CHECK (pots (kDrive, kSpeed, kComp) && gSetups == 6, "the tape");
    press (kNT_potButtonR);
    CHECK (pots (A + kFreq, kLfoSpeed, B + kFreq), "and back");

    std::vector<float> yl, yr;
    const auto l = music (0.05, 4.0, 48000.0, 1);
    for (int i = 0; i < 300; ++i)
    {
        for (int p = kBandA; p < kClockIn; ++p)
            s.set (p, s.a->parameters[p].min + (int)((unsigned)(i * 7919 + p * 104729) % (unsigned)(s.a->parameters[p].max - s.a->parameters[p].min + 1)));
        s.run (l, l, yl, yr, 32);
        s.f->draw (s.a);
    }
    CHECK (gOutside == 0, "%d pixels", gOutside);
    if (picture)
    {
        Slot p;
        p.run (music (0.24, 2.0, 48000.0, 1), music (0.24, 2.0, 48000.0, 1), yl, yr, 32);
        savePicture (p, picture);
    }
}

int main (int argc, char** argv)
{
    return runTests ({{"maths", maths}, {"same as the desktop", sameAsDesktop}, {"gain depth", gainDepth}, {"CV inputs", cvInputs}, {"clocks", clocks}, {"LFO speed", lfoSpeed}, {"trigger", triggers}, {"robust", robust}, {"presets", presetMenu}, {"ui", [&] { ui (argc > 1 ? argv[1] : nullptr); }}},
                     sizeof (nt::SweeprEngine), sizeof (SweeprNt));
}
