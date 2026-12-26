// The disting NT plug-in, run on the desktop: TaprNt.cpp itself behind a stand-in for the module's firmware
// (nt_host.h), held to the desktop engine (src/core/Engine.cpp) sample by sample over the settings that matter.
#define NT_PLUGIN "../TaprNt.cpp"
#include "nt_host.h"

#include "Engine.h"

static void maths ()
{
    double e = 0.0;
    for (double x = -20.0; x < 20.0; x += 0.0137)
        e = std::max (e, std::fabs (nt::exp2d (x) / std::exp2 (x) - 1.0));
    for (double x = 0.001; x < 30000.0; x *= 1.013)
        e = std::max (e, std::fabs (nt::log2d (x) - std::log2 (x)));
    for (double x = 0.0; x < 1.54; x += 0.0031)
        e = std::max (e, std::fabs (nt::tand (x) - std::tan (x)) / std::max (1.0, std::tan (x)));
    CHECK (e < 1e-8, "%g", e);
    double shape = 0.0;
    for (double s = 0.0; s <= 1.0; s += 0.013)
    {
        const auto a = nt::shelfAt (s), b = tape::shelfAt (s);
        shape = std::max ({shape, std::fabs (a.corner / b.corner - 1.0), std::fabs (a.gainDb - b.gainDb), std::fabs (a.b1 - b.b1), std::fabs (a.a1 - b.a1)});
    }
    for (double hz : {20.0, 126.0, 983.0, 9826.0, 20000.0})
        for (double g : {-18.0, -3.0, 0.0, 6.0, 18.0})
        {
            const auto a = nt::bellAt (hz, g, 48000.0);
            const auto b = cut::prototype (hz, g, 48000.0);
            shape = std::max ({shape, std::fabs (a.poleDamp / b.poleDamp - 1.0), std::fabs (a.zeroDamp / b.zeroDamp - 1.0), std::fabs (a.g / std::tan (3.14159265358979 * hz / 48000.0) - 1.0)});
        }
    CHECK (shape < 1e-7, "%g", shape);
    double c = 0.0;
    for (double a = -3.0; a < 3.0; a += 0.0371)
        for (double b = -3.0; b < 3.0; b += 0.0433)
            c = std::max (c, std::fabs (nt::curveMean ((float)a, (float)b) - tape::curveAa ((float)a, (float)b)));
    CHECK (c < 1e-6 /* (-120 dB: three terms, for speed) */, "the curve: %g", c);
    CHECK (std::fabs (nt::curveMean (1e5f, -1e5f)) < 1e-6 && nt::curveMean (1e5f, 1e5f) > 0.498f, "far out");
}

struct Setting
{
    const char* name;
    std::vector<std::pair<int, int>> nt; // the plug-in's parameters
};

static void sameAsDesktop ()
{
    const std::vector<Setting> settings = {
        {"defaults", {}},
        {"Hot Tape", {{kDrive, 950}, {kComp, 150}, {kSpeed, 900}}},
        {"Soft Tape", {{kDrive, 550}, {kComp, 800}, {kSpeed, 550}}},
        {"Square Clip", {{kDrive, 1000}, {kComp, 0}, {kSpeed, 1000}, {kMix, 500}}},
        {"Bus Glue", {{kDrive, 450}, {kComp, 600}, {kCompPlace, 1}, {kMix, 400}, {kOutput, -10}}},
        {"Mid Grit", {{kMid, 90}, {kLo, -40}, {kCutPlace, 0}, {kDrive, 700}}},
        {"Telephone", {{kLo, -180}, {kMid, 80}, {kHi, -120}, {kSpeed, 350}, {kDrive, 850}, {kOutput, 0}}},
        {"low bell, boosted", {{kLo, 180}, {kLoFreq, 0}, {kDrive, 300}}},
        {"Tape off", {{kTapeOn, 0}, {kLo, 60}, {kHi, 60}}},
        {"Drive 0, Speed 0", {{kDrive, 0}, {kSpeed, 0}}},
        {"both clips", {{kOutput, 120}, {kSoftClip, 1}, {kHardClip, 1}}},
        {"Mix 0", {{kMix, 0}, {kOutput, 0}}},
        {"0 dB at 8 V", {{kLevel, 80}}},
        {"Drive 200 %", {{kDrive, 2000}}},
    };
    for (double sr : {48000.0, 44100.0, 96000.0, 32000.0})
        for (const auto& s : settings)
        {
            gGlobals.sampleRate = (uint32_t)sr;
            Slot slot;
            for (auto [p, v] : s.nt)
                slot.set (p, v);
            slot.engine ().reset ();
            auto e = std::make_unique<tapr::Engine> ();
            e->prepare (sr, 512);
            const nt::Controls& c = slot.engine ().c;
            const double values[][2] = {
                {tapr::kTapeOn, (double)c.tapeOn}, {tapr::kDrive, c.drive}, {tapr::kSpeed, c.speed}, {tapr::kCompression, c.comp},
                {tapr::kCompPlace, (double)c.compPost}, {tapr::kCutOn, (double)c.cutOn}, {tapr::kCutLo, c.cutDb[0]}, {tapr::kCutMid, c.cutDb[1]},
                {tapr::kCutHi, c.cutDb[2]}, {tapr::kCutLoFreq, c.cutHz[0]}, {tapr::kCutMidFreq, c.cutHz[1]}, {tapr::kCutHiFreq, c.cutHz[2]},
                {tapr::kCutPlace, (double)c.cutPost}, {tapr::kMix, c.mix}, {tapr::kOutput, c.outputDb}, {tapr::kSoftClip, (double)c.softClip},
                {tapr::kHardClip, (double)c.hardClip}};
            for (const auto& v : values)
                e->setParam ((uint32_t)v[0], v[1]);
            e->reset ();
            CHECK (slot.engine ().latency () == e->latency (), "latency %d, %d", slot.engine ().latency (), e->latency ());

            const auto l = music (1.0, 0.7, sr, 1), r = music (1.0, 0.4, sr, 9);
            const float volts = slot.v[kLevel + 1] * 0.1f;
            std::vector<float> vl (l), vr (r), yl, yr, dl (l.size ()), dr (l.size ());
            for (auto& x : vl)
                x *= volts;
            for (auto& x : vr)
                x *= volts;
            slot.run (vl, vr, yl, yr, 128);
            e->process (l.data (), r.data (), dl.data (), dr.data (), (int)l.size ());
            double err = 0.0, ref = 0.0;
            for (size_t i = 0; i < l.size (); ++i)
            {
                const double a = yl[i] / volts - dl[i], b = yr[i] / volts - dr[i];
                err += a * a + b * b;
                ref += (double)dl[i] * dl[i] + (double)dr[i] * dr[i];
            }
            const double d = 10.0 * std::log10 (err / ref + 1e-30);
            if (sr == 48000.0)
                std::printf ("    %-20s %7.1f dB from the desktop\n", s.name, d);
            CHECK (d < -75.0, "%s at %g Hz: %g dB", s.name, sr, d);
        }
    gGlobals.sampleRate = 48000;
}

static void routing ()
{
    const auto l = music (0.5, 3.0, 48000.0, 1), zero = std::vector<float> (l.size (), 0.0f);
    std::vector<float> yl, yr, zl, zr;
    // any block size sounds the same
    Slot a;
    a.run (l, zero, yl, yr, 128);
    for (int block : {4, 12, 24, 32, 64})
    {
        Slot b;
        b.run (l, zero, zl, zr, block);
        double d = 0.0;
        for (size_t i = 0; i < l.size () / 1920 * 1920; ++i)
            d = std::max (d, (double)std::fabs (yl[i] - zl[i]));
        CHECK (d < 1e-3, "block %d: %g V", block, d);
    }
    CHECK (rms (yr, 0) < 1e-3, "a silent right input stays silent: %g", rms (yr, 0));
    // no right input: the left one on both outputs, as in stereo with the same on both
    Slot mono, both;
    mono.set (kInR, 0);
    mono.run (l, zero, yl, yr, 32);
    both.run (l, l, zl, zr, 32);
    double d = 0.0;
    for (size_t i = 0; i < l.size (); ++i)
        d = std::max ({d, (double)std::fabs (yl[i] - zl[i]), (double)std::fabs (yl[i] - yr[i])});
    CHECK (d < 1e-5, "mono: %g", d);
    // add mode adds, "none" writes nothing
    std::vector<float> bus (64 * 32, 0.0f);
    Slot add;
    add.set (kOutLMode, 0);
    add.set (kOutR, 0);
    std::fill_n (bus.begin () + 12 * 32, 32, 1.0f);
    add.f->step (add.a, bus.data (), 8);
    CHECK (std::fabs (bus[12 * 32 + 5] - 1.0f) < 1e-3f, "add: %g", (double)bus[12 * 32 + 5]);
    for (int b = 0; b < 64; ++b)
        CHECK (b == 12 || bus[(size_t)b * 32 + 3] == 0.0f, "bus %d written", b);
}

static void robust ()
{
    // every control thrown about at every block: finite, and no louder than its output allows
    Slot s;
    uint32_t seed = 7;
    const auto l = music (4.0, 5.0, 48000.0, 1), r = music (4.0, 5.0, 48000.0, 3);
    std::vector<float> yl, yr;
    s.set (kHardClip, 1);
    s.set (kLevel, 50);
    s.run (l, r, yl, yr, 32, [&] (size_t) {
        seed = seed * 1664525u + 1013904223u;
        const int p = kDrive + (int)((seed >> 8) % (kOutput - kDrive + 1));
        const auto& d = s.a->parameters[p];
        s.set (p, d.min + (int)((seed >> 16) % (uint32_t)(d.max - d.min + 1)));
    });
    bool ok = true;
    for (size_t i = 0; i < yl.size (); ++i)
        ok = ok && std::fabs (yl[i]) <= 5.0001f && std::fabs (yr[i]) <= 5.0001f;
    CHECK (ok, "Hard Clip holds 5 V");
    // a NaN does not stick
    Slot n;
    auto bad = l;
    bad[5000] = std::numeric_limits<float>::quiet_NaN ();
    bad[9000] = std::numeric_limits<float>::infinity ();
    n.run (bad, r, yl, yr, 32);
    CHECK (std::isfinite (rms (yl, 9600)) && rms (yl, 9600) > 0.1, "%g", rms (yl, 9600));
    // Drive's sweep and the Tape switch do not click: on a slow sine no step beyond the settled one's by much
    Slot c;
    std::vector<float> sine (48000 / 1920 * 1920);
    for (size_t i = 0; i < sine.size (); ++i)
        sine[i] = (float)(0.5 * std::sin (6.2831853 * 50.0 * (double)i / 48000.0));
    c.run (sine, sine, yl, yr, 32, [&] (size_t at) {
        if (at == 9600)
            c.set (kDrive, 400);
        if (at == 19200)
            c.set (kTapeOn, 0);
        if (at == 28800)
            c.set (kLo, 120);
    });
    double step = 0.0;
    for (size_t i = 2000; i < yl.size (); ++i)
        step = std::max (step, (double)std::fabs (yl[i] - yl[i - 1]));
    CHECK (step < 0.12, "%g V in a sample", step);
}

static void ui (const char* picture)
{
    Slot s;
    CHECK (pluginEntry (kNT_selector_version, 0) == 13 && pluginEntry (kNT_selector_numFactories, 0) == 1 && !pluginEntry (kNT_selector_factoryInfo, 1), "entry");
    int seen[kNumParams] {};
    for (uint32_t p = 0; p < s.a->parameterPages->numPages; ++p)
        for (int i = 0; i < s.a->parameterPages->pages[p].numParams; ++i)
            ++seen[s.a->parameterPages->pages[p].params[i]];
    for (int p = 0; p < kNumParams; ++p)
    {
        const auto& d = s.a->parameters[p];
        CHECK (seen[p] == 1, "%s is on %d pages", d.name, seen[p]);
        CHECK (d.min <= d.def && d.def <= d.max, "%s", d.name);
    }
    char b[64];
    CHECK (s.f->parameterString (s.a, kLoFreq, 542, b) == 6 && std::string (b) == "126 Hz", "%s", b);
    CHECK (s.f->parameterString (s.a, kHiFreq, 726, b) > 0 && std::string (b) == "9.84 kHz", "%s", b);
    CHECK (s.f->parameterString (s.a, kLoFreq, 1000, b) > 0 && std::string (b) == "600 Hz", "%s", b);
    CHECK (s.f->parameterString (s.a, kHiFreq, 1000, b) > 0 && std::string (b) == "20.00 kHz", "%s", b);
    // the pots, and a press for the other bank
    _NT_uiData d {};
    d.pots[1] = 1.0f;
    d.controls = kNT_potC;
    s.f->customUi (s.a, d);
    CHECK (gLastParam == kSpeed && gLastValue == 1000, "%d %d", gLastParam, gLastValue);
    d.controls = kNT_potButtonR;
    s.f->customUi (s.a, d);
    d.lastButtons = kNT_potButtonR; // (held: no second change)
    s.f->customUi (s.a, d);
    CHECK (gSetups == 1, "%d", gSetups);
    d.pots[0] = 0.505f;
    d.controls = kNT_potL;
    s.f->customUi (s.a, d);
    CHECK (gLastParam == kLo && gLastValue == 0, "%d %d", gLastParam, gLastValue);
    _NT_float3 pots;
    s.f->setupUi (s.a, pots);
    CHECK (std::fabs (pots[2] - 0.5f) < 1e-6f, "%g", (double)pots[2]);

    // the display stays on the screen whatever the settings
    std::vector<float> yl, yr;
    const auto l = music (0.05, 4.0, 48000.0, 1);
    for (int i = 0; i < 200; ++i)
    {
        for (int p = kDrive; p < kNumParams; ++p)
            s.set (p, s.a->parameters[p].min + (int)((unsigned)(i * 7919 + p * 104729) % (unsigned)(s.a->parameters[p].max - s.a->parameters[p].min + 1)));
        s.run (l, l, yl, yr, 32);
        s.f->draw (s.a);
    }
    CHECK (gOutside == 0, "%d pixels", gOutside);
    if (picture)
    {
        Slot p;
        p.set (kLo, 60);
        p.set (kMid, -50);
        p.set (kSpeed, 600);
        p.run (music (0.2, 2.0, 48000.0, 1), music (0.2, 2.0, 48000.0, 1), yl, yr, 32);
        savePicture (p, picture);
    }
}

int main (int argc, char** argv)
{
    return runTests ({{"maths", maths}, {"same as the desktop", sameAsDesktop}, {"routing", routing}, {"robust", robust}, {"presets", presetMenu}, {"ui", [&] { ui (argc > 1 ? argv[1] : nullptr); }}},
                     sizeof (nt::Engine), sizeof (TaprNt));
}
