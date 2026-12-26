// crunchr's disting NT plug-in, run on the desktop: CrunchrNt.cpp itself behind a stand-in for the module's firmware
// (tapr/nt/tests/nt_host.h). What it should do, measured: Level drives the clipper all the bands share, Drive the
// band's own curve.
#define NT_PLUGIN "crunchr/nt/CrunchrNt.cpp"
#include "tapr/nt/tests/nt_host.h"

#include <complex>

using Values = std::vector<std::pair<int, int>>;
using Cplx = std::complex<double>;
using Signal = std::vector<float>;
constexpr double kPi = 3.14159265358979323846;
constexpr int kOff = -600;
constexpr int kLo = nt::kLow, kMd = nt::kMid, kHi = nt::kHigh;
constexpr size_t kLength = 96000, kFrom = 48000; // the measurements use the last second: whole cycles of every whole Hz

static double db (double x) { return 20.0 * std::log10 (std::max (x, 1e-12)); }
static Signal tones (const std::vector<std::pair<double, double>>& parts) // Hz, volts
{
    Signal x (kLength);
    for (size_t i = 0; i < x.size (); ++i)
        for (auto [hz, volts] : parts)
            x[i] += (float)(volts * std::sin (2.0 * kPi * hz * (double)i / 48000.0));
    return x;
}
// drives at 0 dB, then values
static void clean (Slot& s, const Values& values = {})
{
    for (int b = 0; b < nt::kBands; ++b)
        s.set (band (b, kDrive), 0);
    for (auto [p, v] : values)
        s.set (p, v);
    s.engine ().reset ();
}
static Signal through (const Values& values, const Signal& x)
{
    Slot s;
    clean (s, values);
    Signal yl, yr;
    s.run (x, x, yl, yr, 32);
    return yl;
}
static Cplx part (const Signal& x, double hz, size_t from = kFrom)
{
    const Cplx turn = std::polar (1.0, -2.0 * kPi * hz / 48000.0);
    Cplx sum = 0.0, w = 1.0;
    for (size_t i = from; i < x.size (); ++i, w *= turn)
        sum += (double)x[i] * w;
    return sum * 2.0 / (double)(x.size () - from);
}
static double volts (const Signal& x, double hz) { return std::abs (part (x, hz)); }
// the harmonics 2 to 12 against the tone itself, dB
static double harmonics (const Signal& x, double hz)
{
    double sum = 0.0;
    for (int n = 2; n <= 12 && n * hz < 20000.0; ++n)
        sum += std::norm (part (x, n * hz));
    return db (std::sqrt (sum) / volts (x, hz));
}

static void crossover ()
{
    // quiet, at 0 dB of Drive and Level: the bands add up flat (0.12 dB down at 30 Hz: the DC blocker), and each is a Linkwitz-Riley band
    const double f[2] = {120.0, 2500.0};
    double flat = 0.0, off = 0.0;
    const Values alone[3] = {{{band (kMd, kLevel), kOff}, {band (kHi, kLevel), kOff}}, {{band (kLo, kLevel), kOff}, {band (kHi, kLevel), kOff}}, {{band (kLo, kLevel), kOff}, {band (kMd, kLevel), kOff}}};
    for (double hz : {30.0, 60.0, 120.0, 250.0, 700.0, 1500.0, 2500.0, 4000.0, 9000.0})
    {
        const Signal x = tones ({{hz, 0.01}});
        flat = std::max (flat, std::fabs (db (volts (through ({}, x), hz) / 0.01) + (hz > 5000.0 ? 0.19 : 0.0)));
        auto low = [&] (double f0) { const double w = std::tan (kPi * hz / 192000.0) / std::tan (kPi * f0 / 192000.0); return 1.0 / (1.0 + w * w * w * w); };
        const double expect[3] = {low (f[0]), (1.0 - low (f[0])) * low (f[1]), (1.0 - low (f[0])) * (1.0 - low (f[1]))};
        for (int b = 0; b < 3; ++b)
            if (expect[b] > 0.003)
                off = std::max (off, std::fabs (db (volts (through (alone[b], x), hz) / 0.01 / expect[b]) + (hz > 5000.0 ? 0.19 : 0.0)));
    }
    std::printf ("    flat within %.3f dB, the bands within %.3f dB\n", flat, off);
    CHECK (flat < 0.15 && off < 0.15, "%g, %g", flat, off);
    const Signal top = tones ({{18000.0, 0.01}});
    CHECK (std::fabs (db (volts (through ({}, top), 18000.0) / 0.01)) < 1.0, "18 kHz: %g dB", db (volts (through ({}, top), 18000.0) / 0.01));
}

static void levels ()
{
    // under the clipper, Level is only a volume: the band's own harmonics stay in proportion
    const Signal lowTone = tones ({{60.0, 2.5}});
    auto alone = [&] (int level) { return through ({{band (kLo, kDrive), 240}, {band (kLo, kLevel), level}, {band (kMd, kLevel), kOff}, {band (kHi, kLevel), kOff}}, lowTone); };
    const Signal a = alone (-400), b = alone (-200);
    CHECK (std::fabs (db (volts (b, 60.0) / volts (a, 60.0)) - 20.0) < 0.1 && std::fabs (harmonics (a, 60.0) - harmonics (b, 60.0)) < 0.3, "harmonics %g and %g dB", harmonics (a, 60.0), harmonics (b, 60.0));
    // raised, it crunches: more at each step, up to nearly a square, and never past the ceiling
    double last = -200.0;
    for (int level : {0, 60, 120, 240, 360})
    {
        const Signal y = through ({{band (kLo, kLevel), level}}, lowTone);
        const double h = harmonics (y, 60.0);
        double top = 0.0;
        for (size_t i = kFrom; i < y.size (); ++i)
            top = std::max (top, (double)std::fabs (y[i]));
        std::printf ("    Low Level %+3d dB: harmonics %6.1f dB, peak %.2f V\n", level / 10, h, top);
        CHECK (h > last + 0.5 && top < 6.2, "%g dB", h);
        last = h;
    }
    CHECK (last > -9.0, "a square's are at -7.5 dB: %g", last);
    // the harmonics land above the low band
    const Signal y = through ({{band (kLo, kLevel), 240}}, lowTone);
    CHECK (db (volts (y, 180.0) / volts (y, 60.0)) > -12.0 && db (volts (y, 540.0) / volts (y, 60.0)) > -30.0, "180 Hz at %g dB, 540 Hz at %g dB", db (volts (y, 180.0) / volts (y, 60.0)), db (volts (y, 540.0) / volts (y, 60.0)));
}

static void together ()
{
    // a loud low band distorts the mids with it, as they share the clipper; its Drive alone does not
    const Signal both = tones ({{60.0, 1.5}, {1000.0, 0.25}});
    auto between = [] (const Signal& y) { return db (std::hypot (volts (y, 880.0), volts (y, 1120.0)) / volts (y, 1000.0)); };
    const Signal level = through ({{band (kLo, kLevel), 180}}, both), drive = through ({{band (kLo, kDrive), 300}}, both);
    std::printf ("    1000 +- 120 Hz: %.1f dB with Low Level +18, %.1f dB with Low Drive +30; the low's harmonics %.1f and %.1f dB\n", between (level), between (drive), harmonics (level, 60.0), harmonics (drive, 60.0));
    CHECK (between (level) > -6.0 && between (drive) < between (level) - 15.0 && harmonics (drive, 60.0) > -15.0, "%g, %g", between (level), between (drive));
    CHECK (db (volts (level, 1000.0) / volts (drive, 1000.0)) < -6.0, "and the bass squashes them: %g dB", db (volts (level, 1000.0) / volts (drive, 1000.0)));
    // the quiet distort much less
    const double loud = harmonics (through ({}, tones ({{440.0, 5.0}})), 440.0), quiet = harmonics (through ({}, tones ({{440.0, 0.5}})), 440.0);
    CHECK (loud > -30.0 && quiet < loud - 30.0, "%g and %g dB", loud, quiet);
    // the band's Mix does not avoid the clipper; the plug-in's Mix does
    const Signal hot = tones ({{60.0, 2.5}});
    const double bandMix = harmonics (through ({{band (kLo, kLevel), 240}, {band (kLo, kBandMix), 0}}, hot), 60.0), mix = harmonics (through ({{band (kLo, kLevel), 240}, {kMix, 0}}, hot), 60.0);
    CHECK (bandMix > -12.0 && mix < -90.0, "band Mix 0: %g dB, Mix 0: %g dB", bandMix, mix);
    // all three Levels down together: less clipping
    const Signal chord = tones ({{60.0, 2.0}, {1000.0, 2.0}});
    const double up = between (through ({}, chord)), down = between (through ({{band (kLo, kLevel), -120}, {band (kMd, kLevel), -120}, {band (kHi, kLevel), -120}}, chord));
    CHECK (down < up - 15.0, "%g, %g dB", up, down);
}

static void drives ()
{
    // Drive: more harmonics at much the same loudness, in its own band only
    const Signal mid = tones ({{440.0, 1.75}}); // (-9 dB)
    double last = -200.0;
    for (int d : {0, 60, 120, 240, 360})
    {
        const Signal y = through ({{band (kMd, kDrive), d}}, mid);
        const double h = harmonics (y, 440.0), loud = db (rms (y, kFrom) / (1.75 / std::sqrt (2.0)));
        std::printf ("    Mid Drive %2d dB: harmonics %6.1f dB, loudness %+.1f dB\n", d / 10, h, loud);
        CHECK (h > last + 1.0 && std::fabs (loud) < 3.2, "%g dB, %g dB", h, loud);
        last = h;
    }
    const Signal low = tones ({{60.0, 1.0}});
    CHECK (std::fabs (harmonics (through ({{band (kHi, kDrive), 360}}, low), 60.0) - harmonics (through ({}, low), 60.0)) < 3.0, "the high band's leaves the low alone");
    // Mix halfway: in phase (no comb), at both splits and high up
    for (double hz : {120.0, 2500.0, 10000.0})
        CHECK (std::fabs (db (volts (through ({{kMix, 50}}, tones ({{hz, 0.01}})), hz) / volts (through ({}, tones ({{hz, 0.01}})), hz))) < 0.3, "Mix at %g Hz", hz);
    for (double hz : {440.0, 10000.0})
        for (int b : {kMd, kHi})
            CHECK (std::fabs (db (volts (through ({{band (b, kBandMix), 50}}, tones ({{hz, 0.01}})), hz) / volts (through ({}, tones ({{hz, 0.01}})), hz))) < 0.1, "a band's Mix at %g Hz", hz);
    // aliasing: a 5 kHz tone into a hard clip; what is not a harmonic, up to 15 kHz
    const Signal y = through ({{band (kHi, kLevel), 240}}, tones ({{4999.0, 2.5}}));
    double worst = 0.0;
    for (int hz = 50; hz < 15000; hz += 1)
        if (hz % 4999 != 0 && (48000 * 4 - 4999 * 37 - hz) % 4999 != 1) // (every whole Hz)
        {
            if (hz % 7 && hz > 3000) // (a coarser look higher up, then the likeliest folds below)
                continue;
            worst = std::max (worst, volts (y, hz));
        }
    for (int n = 3; n < 80; n += 2)
    {
        const int fold = std::abs ((n * 4999 + 96000) % 192000 - 96000);
        if (fold < 15000 && fold % 4999)
            worst = std::max (worst, volts (y, fold));
    }
    std::printf ("    aliasing: %.1f dB under the tone\n", db (volts (y, 4999.0) / worst));
    CHECK (db (volts (y, 4999.0) / worst) > 45.0, "%g dB", db (volts (y, 4999.0) / worst));
}

// the engine's values after 100 ms with volts at one input
static Slot& settle (Slot& s, int input, double v)
{
    std::vector<float> bus (64 * 32);
    for (int n = 0; n < 150; ++n)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        for (int i = 0; i < 32; ++i)
            bus[(size_t)((input - 1) * 32 + i)] = (float)v;
        s.f->step (s.a, bus.data (), 8);
    }
    return s;
}
static void cvInputs ()
{
    // nothing moves on its own
    {
        Slot s;
        const auto& e = settle (s, 20, 0.0).engine ();
        CHECK (e.levelNow[0] == 0.0f && e.levelNow[1] == 0.0f && e.levelNow[2] == 0.0f && std::fabs (e.hzNow[0] - 120.0f) < 1.0f && std::fabs (e.hzNow[1] - 2500.0f) < 15.0f, "%g %g", e.hzNow[0], e.hzNow[1]);
    }
    // out of the box: 5 to 7 a Level each, 8 all
    for (int input = 5; input <= 8; ++input)
    {
        Slot s;
        const auto& e = settle (s, input, 2.0).engine ();
        for (int b = 0; b < 3; ++b)
            CHECK (std::fabs (e.levelNow[b] - (input == 8 || input == 5 + b ? 12.0f : 0.0f)) < 0.01f, "input %d: band %d at %g dB", input, b, e.levelNow[b]);
    }
    // 9 to 11 a Drive each, 12 all: heard as harmonics of a tone in the band
    for (int input = 9; input <= 12; ++input)
    {
        const double hz[3] = {60.0, 440.0, 4000.0};
        for (int b = 0; b < 3; ++b)
        {
            double h[2];
            for (int on : {0, 1})
            {
                Slot s;
                clean (s);
                const Signal x = tones ({{hz[b], 1.0}});
                Signal y (x.size ());
                std::vector<float> bus (64 * 32);
                for (size_t a = 0; a < x.size (); a += 32)
                {
                    std::fill (bus.begin (), bus.end (), 0.0f);
                    for (size_t i = 0; i < 32; ++i)
                    {
                        bus[i] = bus[32 + i] = x[a + i];
                        bus[(size_t)(input - 1) * 32 + i] = on ? 4.0f : 0.0f;
                    }
                    s.f->step (s.a, bus.data (), 8);
                    std::copy_n (bus.begin () + 12 * 32, 32, y.begin () + (long)a);
                }
                h[on] = harmonics (y, hz[b]);
            }
            const bool moved = input == 12 || input == 9 + b;
            // (a neighbor still hears a little of the tone)
            CHECK (moved ? h[1] > h[0] + 15.0 : h[1] < h[0] + 12.0, "input %d, band %d: %g to %g dB", input, b, h[0], h[1]);
        }
    }
    // the splits, a volt an octave; they meet and do not cross; the depth; a band that is off is opened by a CV
    Slot s;
    s.set ((int)kCv + kCvTo, kToSplit);
    CHECK (std::fabs (settle (s, 5, 1.0).engine ().hzNow[0] - 240.0f) < 2.0f, "%g Hz", s.engine ().hzNow[0]);
    CHECK (settle (s, 5, 7.0).engine ().hzNow[0] == s.engine ().hzNow[1] && s.engine ().hzNow[0] > 10000.0f, "%g, %g Hz", s.engine ().hzNow[0], s.engine ().hzNow[1]);
    s.set ((int)kCv + kCvTo, kToSplit + 2);
    s.set ((int)kCv + kCvDepth, -50);
    CHECK (std::fabs (settle (s, 5, 2.0).engine ().hzNow[0] - 60.0f) < 1.0f && std::fabs (s.engine ().hzNow[1] - 1250.0f) < 10.0f, "%g, %g Hz", s.engine ().hzNow[0], s.engine ().hzNow[1]);
    Slot o;
    o.set (band (kLo, kLevel), kOff);
    o.engine ().reset ();
    CHECK (std::fabs (settle (o, 5, 8.0).engine ().levelNow[0] + 12.0f) < 0.01f, "%g dB", o.engine ().levelNow[0]);
    // CV to Mix: 5 V takes it all the way
    Slot m;
    m.set (kMix, 0);
    m.set ((int)kCv + kCvTo, kToMix);
    m.set (band (kMd, kLevel), 300);
    const Signal x = tones ({{440.0, 1.0}});
    Signal y (x.size ());
    std::vector<float> bus (64 * 32);
    for (size_t a = 0; a < x.size (); a += 32)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        for (size_t i = 0; i < 32; ++i)
        {
            bus[i] = bus[32 + i] = x[a + i];
            bus[4 * 32 + i] = 5.0f;
        }
        m.f->step (m.a, bus.data (), 8);
        std::copy_n (bus.begin () + 12 * 32, 32, y.begin () + (long)a);
    }
    CHECK (harmonics (y, 440.0) > -12.0, "%g dB", harmonics (y, 440.0));
}

static void robust ()
{
    // anything at any time, with fast CVs: it holds the ceiling (and the filter's overshoot), and still plays
    Slot w;
    uint32_t seed = 11;
    bool ok = true;
    double loud = 0.0, top = 0.0;
    std::vector<float> bus (64 * 32);
    for (int n = 0; n < 12000; ++n)
    {
        seed = seed * 1664525u + 1013904223u;
        if (n % 4 == 0)
        {
            const int p = kBand + (int)((seed >> 8) % (kMix - kBand));
            const auto& d = w.a->parameters[p];
            w.set (p, d.min + (int)((seed >> 16) % (uint32_t)(d.max - d.min + 1)));
        }
        for (size_t i = 0; i < bus.size (); ++i)
            bus[i] = i < 12 * 32 ? 10.0f * (float)std::sin ((double)(n * 32 + (int)(i % 32)) * 0.0007 * (double)(1 + i / 32)) : 0.0f;
        w.f->step (w.a, bus.data (), 8);
        for (size_t i = 12 * 32; i < 14 * 32; ++i)
        {
            ok = ok && std::isfinite (bus[i]);
            top = std::max (top, (double)std::fabs (bus[i]));
            loud += std::fabs (bus[i]);
        }
    }
    CHECK (ok && top < 7.5 && loud > 1000.0, "up to %g V", top);
    Signal yl, yr;
    const auto l = music (1.0, 5.0, 48000.0, 1), r = music (1.0, 5.0, 48000.0, 3);
    Slot n;
    auto bad = l;
    bad[5000] = std::numeric_limits<float>::quiet_NaN ();
    bad[9000] = std::numeric_limits<float>::infinity ();
    n.run (bad, r, yl, yr, 32);
    CHECK (std::isfinite (rms (yl, 9600)) && rms (yl, 9600) > 0.1, "%g", rms (yl, 9600));
    // silence in, silence out, even wide open
    Slot q;
    for (int b = 0; b < 3; ++b)
    {
        q.set (band (b, kDrive), 360);
        q.set (band (b, kLevel), 360);
    }
    q.run (Signal (48000), Signal (48000), yl, yr, 32);
    CHECK (rms (yl, 24000) < 1e-3, "%g V", rms (yl, 24000));
    // any block size; mono as stereo with the same on both; other sample rates
    Slot a, b, mono;
    Signal zl, zr, ml, mr;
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
    for (uint32_t rate : {32000u, 44100u, 96000u})
    {
        gGlobals.sampleRate = rate;
        Slot t;
        t.run (l, l, yl, yr, 32);
        CHECK (std::isfinite (rms (yl, 9600)) && std::fabs (db (rms (yl, 9600) / rms (l, 9600))) < 6.0, "%u Hz: %g dB", rate, db (rms (yl, 9600) / rms (l, 9600)));
    }
    gGlobals.sampleRate = 48000;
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
    CHECK (text (kSplitLow) == "120 Hz" && text (kSplitHigh) == "2.50 kHz" && text (kOutput) == "-", "the defaults: %s, %s", text (kSplitLow).c_str (), text (kSplitHigh).c_str ());
    auto press = [&] (uint16_t button) {
        _NT_uiData d {};
        d.controls = button;
        s.f->customUi (s.a, d);
    };
    auto pots = [&] (int x, int y, int z) { const auto& a = *(Plugin*)s.a; return potParam (a, 0) == x && potParam (a, 1) == y && potParam (a, 2) == z; };
    CHECK (pots (band (0, kLevel), band (1, kLevel), band (2, kLevel)), "opens on the Levels");
    press (kNT_potButtonC);
    CHECK (pots (band (0, kDrive), band (1, kDrive), band (2, kDrive)), "the Drives");
    press (kNT_potButtonC);
    CHECK (pots (band (0, kBandMix), band (1, kBandMix), band (2, kBandMix)), "the Mixes");
    press (kNT_potButtonR);
    CHECK (pots (kSplitLow, kSplitHigh, kMix), "the splits");
    press (kNT_potButtonL);
    _NT_uiData d {};
    d.controls = kNT_potL;
    d.pots[0] = 1.0f;
    s.f->customUi (s.a, d);
    CHECK (gLastParam == band (0, kLevel) && gLastValue == 360 && gSetups == 4, "a pot turned: %d to %d", gLastParam, gLastValue);

    Signal yl, yr;
    const auto l = music (0.05, 4.0, 48000.0, 1);
    for (int i = 0; i < 300; ++i)
    {
        for (int p = kBand; p < kCv; ++p)
            s.set (p, s.a->parameters[p].min + (int)((unsigned)(i * 7919 + p * 104729) % (unsigned)(s.a->parameters[p].max - s.a->parameters[p].min + 1)));
        s.run (l, l, yl, yr, 32);
        s.f->draw (s.a);
    }
    CHECK (gOutside == 0, "%d pixels", gOutside);
    if (picture)
    {
        Slot p;
        p.set (band (kLo, kLevel), 180);
        p.run (l, l, yl, yr, 32);
        savePicture (p, picture);
    }
}

int main (int argc, char** argv)
{
    return runTests ({{"crossover", crossover}, {"Level", levels}, {"the shared clipper", together}, {"Drive", drives}, {"CV inputs", cvInputs}, {"robust", robust}, {"presets", presetMenu}, {"ui", [&] { ui (argc > 1 ? argv[1] : nullptr); }}},
                     sizeof (nt::CrunchrEngine), sizeof (CrunchrNt));
}
