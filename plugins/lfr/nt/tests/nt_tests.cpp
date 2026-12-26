// lfr's disting NT plug-in, run on the desktop: LfrNt.cpp itself behind a stand-in for the module's firmware
// (tapr/nt/tests/nt_host.h).
#define NT_NO_AUDIO
#define NT_PLUGIN "lfr/nt/LfrNt.cpp"
#include "tapr/nt/tests/nt_host.h"

using Values = std::vector<std::pair<int, int>>;
using Signal = std::vector<float>;
constexpr int kLfos = nt::kLfos;

// LFO 1 and 2, which are off at first, on outputs 1 and 2
static void allOn (Slot& s)
{
    s.set (kOut, 13);
    s.set (kOut + 2, 14);
}
// the six outputs over a time, every sample; cv: volts into input 1
static std::vector<Signal> play (Slot& s, double seconds, float cv = 0.0f, int block = 32)
{
    std::vector<Signal> y (kLfos);
    Signal bus ((size_t)(64 * block));
    for (int n = (int)(seconds * gGlobals.sampleRate) / block; n-- > 0;)
    {
        std::fill (bus.begin (), bus.end (), 0.0f);
        std::fill_n (bus.begin (), block, cv);
        s.f->step (s.a, bus.data (), block / 4);
        for (int l = 0; l < kLfos; ++l)
            y[(size_t)l].insert (y[(size_t)l].end (), bus.begin () + (12 + l) * block, bus.begin () + (13 + l) * block);
    }
    return y;
}
static std::vector<Signal> with (const Values& values, double seconds, float cv = 0.0f)
{
    Slot s;
    allOn (s);
    for (auto [p, v] : values)
        s.set (p, v);
    play (s, 0.1, cv); // (the controls glide there)
    return play (s, seconds, cv);
}
// new voltages a second, from the jumps when Slew is 0
static double ratesOf (const Signal& y)
{
    int n = 0;
    size_t first = 0, last = 0;
    for (size_t i = 32; i < y.size (); i += 32)
        if (std::fabs (y[i] - y[i - 32]) > 1e-4f && i > last + 64)
        {
            first = n++ ? first : i;
            last = i;
        }
    return (n - 1) * (double)gGlobals.sampleRate / (double)(last - first);
}

static void rates ()
{
    std::vector<double> hz;
    for (const auto& y : with ({{kSlew, 0}, {kRate, 700}}, 60.0))
        hz.push_back (ratesOf (y));
    const double middle = nt::rateAt (700);
    for (int l = 0; l < kLfos; ++l)
    {
        const double want = middle * std::pow (2.0, 0.2 * nt::kApart[l]);
        std::printf ("    LFO %d: %.3f Hz, should be %.3f\n", l + 1, hz[(size_t)l], want);
        CHECK (std::fabs (hz[(size_t)l] / want - 1.0) < 0.02 && (l < 3 || hz[(size_t)l] > 1.01 * hz[(size_t)l - 1]), "LFO %d: %g", l, hz[(size_t)l]);
    }
    for (const auto& y : with ({{kSlew, 0}, {kRate, 700}, {kSpread, 0}}, 30.0))
        CHECK (std::fabs (ratesOf (y) / middle - 1.0) < 0.02, "Spread 0: %g", ratesOf (y));
    // 1 V into Rate CV doubles it; the sample rate and the block do not matter
    CHECK (std::fabs (ratesOf (with ({{kSlew, 0}, {kRate, 600}, {kSpread, 0}, {kRateCv, 1}}, 40.0, 1.0f)[0]) / nt::rateAt (600) - 2.0) < 0.04, "Rate CV");
    gGlobals.sampleRate = 96000;
    CHECK (std::fabs (ratesOf (with ({{kSlew, 0}, {kRate, 700}, {kSpread, 0}}, 20.0)[3]) / middle - 1.0) < 0.03, "at 96 kHz");
    gGlobals.sampleRate = 48000;
}

static void levels ()
{
    const struct { int amplitude, offset; double lo, hi; } cases[] = {{50, 0, -5.0, 5.0}, {25, 25, 0.0, 5.0}, {100, 100, 0.0, 10.0}, {0, -30, -3.0, -3.0}};
    for (const auto& c : cases)
        for (const auto& y : with ({{kRate, 1000}, {kAmplitude, c.amplitude}, {kOffset, c.offset}}, 20.0))
        {
            const auto [lo, hi] = std::minmax_element (y.begin (), y.end ());
            const double room = 0.05 * (c.hi - c.lo) + 1e-3;
            CHECK (*lo >= c.lo - 1e-3 && *hi <= c.hi + 1e-3 && *lo < c.lo + room && *hi > c.hi - room, "%d, %d: %g to %g V", c.amplitude, c.offset, *lo, *hi);
        }
    CHECK (std::fabs (with ({{kAmplitude, 0}, {kOffset, 10}, {kOffsetCv, 1}}, 0.1, 2.0f)[0].back () - 3.0f) < 1e-3f, "Offset CV");
    const auto still = with ({{kAmplitude, 20}, {kAmplitudeCv, 1}}, 5.0, -2.0f)[0];
    CHECK (std::fabs (still.back ()) < 1e-3f, "Amplitude CV down to 0: %g", still.back ());
    CHECK (std::isfinite (with ({{kRateCv, 1}, {kAmplitudeCv, 1}, {kOffsetCv, 1}}, 0.2, std::numeric_limits<float>::quiet_NaN ())[0].back ()), "a NaN");
}

static void movement ()
{
    // the six are not alike
    const auto y = with ({{kRate, 800}, {kSpread, 0}}, 120.0);
    double most = 0.0;
    for (size_t a = 0; a < kLfos; ++a)
        for (size_t b = 0; b < a; ++b)
        {
            double ab = 0.0, aa = 0.0, bb = 0.0;
            for (size_t i = 0; i < y[a].size (); i += 480)
            {
                ab += (double)y[a][i] * y[b][i];
                aa += (double)y[a][i] * y[a][i];
                bb += (double)y[b][i] * y[b][i];
            }
            most = std::max (most, std::fabs (ab) / std::sqrt (aa * bb));
        }
    std::printf ("    alike by at most %.2f\n", most);
    CHECK (most < 0.2, "%g", most);
    // Slew: the fastest a full glide moves is the height times pi/2 a cycle; at 0 it steps; half way it holds
    auto fastest = [] (const Signal& x) { double m = 0.0; for (size_t i = 1; i < x.size (); ++i) m = std::max (m, (double)std::fabs (x[i] - x[i - 1]) * 48000.0); return m; };
    auto held = [] (const Signal& x) { size_t n = 0; for (size_t i = 32; i < x.size (); i += 32) n += std::fabs (x[i] - x[i - 32]) < 1e-6f; return 32.0 * (double)n / (double)x.size (); };
    const auto glide = with ({}, 60.0)[5], half = with ({{kSlew, 50}, {kRate, 700}}, 30.0)[0], step = with ({{kSlew, 0}, {kRate, 700}}, 30.0)[0];
    std::printf ("    at most %.1f V a second by default; holding %.0f %%, at Slew 50 %.0f %%, at 0 %.0f %% of the time\n", fastest (glide), 100.0 * held (glide), 100.0 * held (half), 100.0 * held (step));
    CHECK (fastest (glide) < 10.0 * 1.5708 * 0.3 * 1.16 && held (glide) < 0.02, "%g V/s", fastest (glide));
    CHECK (std::fabs (held (half) - 0.5) < 0.03 && held (step) > 0.98, "%g, %g", held (half), held (step));
    // the slowest still moves, and the same at any block
    Slot slow;
    allOn (slow);
    slow.set (kRate, 0);
    const auto crawl = play (slow, 20.0)[0];
    CHECK (std::fabs (crawl.back () - crawl.front ()) > 1e-3f, "%g", crawl.back () - crawl.front ());
    Slot a, b;
    const auto big = play (a, 10.0, 0.0f, 128), small = play (b, 10.0, 0.0f, 4);
    CHECK (std::fabs (big[2].back () - small[2].back ()) < 0.02f, "%g, %g V", big[2].back (), small[2].back ());
}

static void menu ()
{
    for (int n = 1; n <= kNumPresets; ++n)
    {
        Slot s;
        for (int p = 0; p < kPreset; ++p)
            s.set (p, s.a->parameters[p].def < s.a->parameters[p].max ? s.a->parameters[p].def + 1 : s.a->parameters[p].min);
        s.set (kPreset, n);
        CHECK (s.settle () > 0, "%s", kPresets[n - 1].name);
        for (int p = 0; p < kPreset; ++p)
        {
            const auto& d = s.a->parameters[p];
            int want = presetCovers (p) ? d.def : d.def < d.max ? d.def + 1 : d.min;
            for (const auto& e : kPresets[n - 1].set)
                if (e.p && e.p == p)
                {
                    want = e.v;
                    CHECK (presetCovers (p) && e.v >= d.min && e.v <= d.max && e.v != d.def, "%s: %s at %d", kPresets[n - 1].name, d.name, e.v);
                }
            CHECK (s.v[p + 1] == want, "%s: %s at %d, not %d", kPresets[n - 1].name, d.name, s.v[p + 1], want);
        }
    }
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
    for (int l = 0; l < kLfos; ++l)
        CHECK (s.v[kOut + 2 * l + 1] == (l < 2 ? 0 : 13 + l), "LFO %d's output", l + 1);
    {
        Slot fresh;
        const auto y = play (fresh, 5.0);
        for (int l = 0; l < kLfos; ++l)
        {
            const auto [lo, hi] = std::minmax_element (y[(size_t)l].begin (), y[(size_t)l].end ());
            CHECK (l < 2 ? *lo == 0.0f && *hi == 0.0f : *hi - *lo > 0.5f, "output %d at first: %g to %g V", l + 1, *lo, *hi);
        }
    }
    char b[64];
    auto text = [&] (int p, int v) { return s.f->parameterString (s.a, p, v, b) ? std::string (b) : std::string ("-"); };
    CHECK (text (kRate, s.v[kRate + 1]) == "0.30 Hz" && text (kRate, 0) == "0.010 Hz" && text (kRate, 1000) == "20.5 Hz", "%s", b);
    auto pots = [&] (int l, int c, int r) { return potParam (*(Plugin*)s.a, 0) == l && potParam (*(Plugin*)s.a, 1) == c && potParam (*(Plugin*)s.a, 2) == r; };
    CHECK (pots (kRate, kAmplitude, kOffset), "the pots");
    _NT_uiData d {};
    d.controls = kNT_potButtonC;
    s.f->customUi (s.a, d);
    CHECK (pots (kSpread, kSlew, kOffset) && gSetups == 1, "pressed");
    s.f->customUi (s.a, d);
    CHECK (pots (kRate, kAmplitude, kOffset), "and back");
    d.controls = kNT_potR;
    d.pots[2] = 0.75f;
    s.f->customUi (s.a, d);
    CHECK (gLastParam == kOffset && gLastValue == 50, "Offset by its pot: %d", gLastValue);
    // the display: a middle line for each LFO that has an output, and no more
    auto lanes = [] (Slot& slot) {
        std::fill (std::begin (NT_screen), std::end (NT_screen), 0);
        slot.engine () = nt::LfrEngine (); // (its traces are flat, over the middle line)
        slot.f->draw (slot.a);
        int n = 0;
        for (int i = 1, before = NT_screen[34 * 128] >> 4; i < 256; ++i)
        {
            const int c = i & 1 ? NT_screen[34 * 128 + i / 2] & 15 : NT_screen[34 * 128 + i / 2] >> 4;
            n += (before != 0) && !c;
            before = c;
        }
        return n;
    };
    for (int n = 0; n <= kLfos; ++n)
    {
        Slot some;
        for (int l = 0; l < kLfos; ++l)
            some.set (kOut + 2 * l, l < n ? 13 + l : 0);
        CHECK (lanes (some) == n, "%d LFOs on the display, not %d", lanes (some), n);
    }
    Slot first;
    CHECK (lanes (first) == 4, "%d LFOs on the display at first", lanes (first));
    // off, replacing, and any settings, over a short run
    allOn (s);
    s.set (kOut + 3, 1);
    for (int i = 0; i < 300; ++i)
    {
        for (int p = kRate; p < kPreset; ++p)
            s.set (p, s.a->parameters[p].min + (int)((unsigned)(i * 7919 + p * 104729) % (unsigned)(s.a->parameters[p].max - s.a->parameters[p].min + 1)));
        for (const auto& y : play (s, 0.02))
            for (float v : y)
                CHECK (v >= -10.001f && v <= 10.001f, "%g V", v);
        s.f->draw (s.a);
    }
    CHECK (gOutside == 0, "%d pixels", gOutside);
    if (picture)
    {
        Slot p;
        play (p, 30.0);
        savePicture (p, picture);
    }
}

int main (int argc, char** argv)
{
    return runTests ({{"rates", rates}, {"levels", levels}, {"movement", movement}, {"presets", menu}, {"ui", [&] { ui (argc > 1 ? argv[1] : nullptr); }}}, sizeof (nt::LfrEngine), sizeof (LfrNt));
}
