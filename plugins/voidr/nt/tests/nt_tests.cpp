// voidr's disting NT plug-in, run on the desktop: VoidrNt.cpp itself behind a stand-in for the module's firmware
// (tapr/nt/tests/nt_host.h). What it should do, measured: how long it lasts, what Gravity does to its shape, that
// Infinite and Freeze hold, and that nothing moves by itself.
#define NT_PLUGIN "voidr/nt/VoidrNt.cpp"
#include "tapr/nt/tests/nt_host.h"

using Values = std::vector<std::pair<int, int>>;
using Signal = std::vector<float>;
constexpr double kPi = 3.14159265358979323846;
constexpr size_t kSec = 48000;

static double db (double x) { return 20.0 * std::log10 (std::max (x, 1e-12)); }
static double rmsOf (const Signal& x, size_t from, size_t to)
{
    double s = 0.0;
    for (size_t i = from; i < to; ++i)
        s += (double)x[i] * x[i];
    return std::sqrt (s / (double)(to - from));
}
struct Stereo
{
    Signal l, r;
};
static void setAll (Slot& s, const Values& values)
{
    s.set (kMix, 100);
    for (auto [p, v] : values)
        s.set (p, v);
    s.engine ().reset ();
}
static Stereo through (const Values& values, const Signal& x)
{
    Slot s;
    setAll (s, values);
    Stereo y;
    s.run (x, x, y.l, y.r, 32);
    return y;
}
static Signal silence (double seconds) { return Signal ((size_t)(seconds * kSec) / 64 * 64); }
static Signal noise (double seconds, double on, double volts, uint32_t seed = 5)
{
    Signal x = silence (seconds);
    for (size_t i = 0; i < x.size () && (double)i < on * kSec; ++i)
    {
        seed = seed * 1664525u + 1013904223u;
        x[i] = (float)(volts * ((int32_t)seed / 2147483648.0));
    }
    return x;
}
// one band of x: a band-pass (Q 2) twice
static Signal band (const Signal& x, double hz)
{
    Signal y = x;
    for (int pass = 0; pass < 2; ++pass)
    {
        const double g = std::tan (kPi * hz / 48000.0), k = 0.5, a1 = 1.0 / (1.0 + g * (g + k));
        double s1 = 0.0, s2 = 0.0;
        for (float& v : y)
        {
            const double v3 = v - s2, v1 = a1 * s1 + g * a1 * v3, v2 = s2 + g * v1;
            s1 = 2.0 * v1 - s1;
            s2 = 2.0 * v2 - s2;
            v = (float)(k * v1);
        }
    }
    return y;
}
// seconds for 60 dB, from the slope (Schroeder's backward sum) between -5 and -30 dB after from
static double rt60 (const Signal& x, size_t from)
{
    std::vector<double> e (x.size () - from + 1);
    for (size_t i = x.size () - from; i-- > 0;)
        e[i] = e[i + 1] + (double)x[from + i] * x[from + i];
    size_t a = 0, b = 0;
    while (a < e.size () - 1 && e[a] > e[0] * 0.31623)
        ++a;
    while (b < e.size () - 1 && e[b] > e[0] * 0.001)
        ++b;
    return 60.0 / 25.0 * (double)(b - a) / kSec;
}

static void decay ()
{
    for (int v : {200, 400, 600, 750})
        for (int size : {400, 650, 1000})
        {
            const double want = 1.0 / nt::decayRate (v * 0.001);
            const double got = rt60 (band (through ({{kDecay, v}, {kSize, size}, {kGravity, 100}, {kDamping, 0}}, noise (want * 1.6 + 3.0, 0.2, 5.0)).l, 700.0), kSec / 2);
            std::printf ("    Decay %d, Size %d: %.2f s, asked for %.2f\n", v, size, got, want);
            if (want > 1.5 * nt::sizeScale (size * 0.001)) // (shorter than the delays themselves, it can not be)
                CHECK (got > 0.8 * want && got < 1.25 * want, "%g for %g s", got, want);
        }
    const Stereo y = through ({{kDecay, 650}, {kGravity, 100}, {kDamping, 60}}, noise (16.0, 0.2, 5.0));
    const double low = rt60 (band (y.l, 300.0), kSec / 2), high = rt60 (band (y.l, 9000.0), kSec / 2);
    CHECK (high < 0.62 * low, "Damping: %g s low, %g s high", low, high);
}

static void gravity ()
{
    // when the sound arrives: at once, spread out, swelling to the end
    double last = -1.0;
    for (int g : {100, 40, 0, -50, -100})
    {
        const Stereo y = through ({{kGravity, g}, {kDecay, 300}, {kSize, 1000}}, noise (6.0, 0.02, 5.0));
        double e = 0.0, t = 0.0;
        for (size_t i = 0; i < y.l.size (); ++i)
        {
            e += (double)y.l[i] * y.l[i];
            t += (double)y.l[i] * y.l[i] * (double)i / kSec;
        }
        double top = 0.0;
        size_t at = 0;
        for (size_t i = 0; i + 4800 < y.l.size (); i += 2400)
            if (const double v = rmsOf (y.l, i, i + 4800); v > top)
            {
                top = v;
                at = i;
            }
        std::printf ("    Gravity %+4d: centered at %.2f s, loudest at %.2f s, %.1f dB total\n", g, t / e, (double)at / kSec, 10.0 * std::log10 (e));
        CHECK (t / e > last + 0.05, "%g s", t / e);
        last = t / e;
        if (g == 100)
            CHECK (at < kSec / 2, "loudest at %g", (double)at / kSec);
        if (g == -100)
        {
            const double early = rmsOf (y.l, kSec / 5, kSec / 2), mid = rmsOf (y.l, kSec * 3 / 4, kSec), late = rmsOf (y.l, kSec * 3 / 2, kSec * 7 / 4);
            CHECK (at > kSec * 5 / 4 && early < mid && mid < late, "a swell: %g, %g, %g V", early, mid, late);
        }
    }
}

static void holds ()
{
    // Infinite: a burst is as loud after 30 s; Freeze: the same, and what is played then is not let in
    // (quiet enough for the leveller, which would let go of a loud one's peaks)
    const Signal x = noise (34.0, 0.5, 2.0);
    const Stereo y = through ({{kDecay, 1000}, {kGravity, 100}}, x);
    const double a = rmsOf (y.l, 3 * kSec, 5 * kSec), b = rmsOf (y.l, 31 * kSec, 33 * kSec);
    std::printf ("    Infinite: %.2f dB in 28 s, from %.2f V\n", db (b / a), a);
    CHECK (std::fabs (db (b / a)) < 0.5 && a > 0.02, "%g dB", db (b / a));
    Signal twice = noise (20.0, 0.5, 2.0);
    const Signal more = noise (20.0, 20.0, 5.0, 77);
    for (size_t i = 6 * kSec; i < twice.size (); ++i)
        twice[i] = more[i];
    Stereo f[2];
    for (int k = 0; k < 2; ++k)
    {
        Slot s;
        setAll (s, {{kGravity, 100}});
        s.run (k ? twice : noise (20.0, 0.5, 2.0), k ? twice : noise (20.0, 0.5, 2.0), f[k].l, f[k].r, 32, [&] (size_t t) { if (t == kSec) s.set (kFreeze, 1); });
    }
    double most = 0.0;
    for (size_t i = 0; i < f[0].l.size (); ++i)
        most = std::max (most, (double)std::fabs (f[0].l[i] - f[1].l[i]));
    const double held = db (rmsOf (f[0].l, 17 * kSec, 19 * kSec) / rmsOf (f[0].l, 3 * kSec, 5 * kSec));
    CHECK (std::fabs (held) < 0.5 && most < 1e-4, "Freeze: %g dB, new sound %g V", held, most);
    // Infinite with sound that never stops: it fills up to a ceiling and stays there, cleanly
    const Stereo full = through ({{kDecay, 1000}, {kGravity, 100}, {kDamping, 0}}, noise (60.0, 60.0, 5.0));
    double top = 0.0;
    for (float v : full.l)
        top = std::max (top, (double)std::fabs (v));
    std::printf ("    Infinite, noise for 60 s: %.2f V at 20 s, %.2f V at 60 s, %.2f V at most\n", rmsOf (full.l, 19 * kSec, 20 * kSec), rmsOf (full.l, 59 * kSec, 60 * kSec), top);
    CHECK (top < 12.0 && std::fabs (db (rmsOf (full.l, 59 * kSec, 60 * kSec) / rmsOf (full.l, 39 * kSec, 40 * kSec))) < 1.0, "%g V", top);
}

static void sound ()
{
    // about as loud as what goes in, whatever the Decay
    const Signal x = music (24.0, 5.0, 48000.0, 1);
    for (int v : {100, 300, 600, 800, 950})
    {
        const double loud = db (rmsOf (through ({{kDecay, v}}, x).l, 12 * kSec, 24 * kSec) / rmsOf (x, 12 * kSec, 24 * kSec));
        std::printf ("    Decay %d: %+.1f dB against the sound going in\n", v, loud);
        CHECK (loud > -9.0 && loud < 6.0, "%g dB", loud);
    }
    // wide, from one input too
    Slot s;
    s.set (kInR, 0);
    setAll (s, {});
    Stereo y;
    const Signal n = noise (4.0, 0.3, 5.0);
    s.run (n, silence (4.0), y.l, y.r, 32);
    double lr = 0.0, ll = 0.0, rr = 0.0;
    for (size_t i = kSec; i < 4 * kSec; ++i)
    {
        lr += (double)y.l[i] * y.r[i];
        ll += (double)y.l[i] * y.l[i];
        rr += (double)y.r[i] * y.r[i];
    }
    CHECK (std::fabs (lr / std::sqrt (ll * rr)) < 0.2 && std::fabs (10.0 * std::log10 (ll / rr)) < 2.0, "alike %g, balance %g dB", lr / std::sqrt (ll * rr), 10.0 * std::log10 (ll / rr));
    // smooth: a click's tail is like noise (a fifth of the samples or so past the rms: 0.317 for noise), without flutter
    for (int size : {200, 650, 1000})
    {
        Signal click = silence (6.0);
        click[0] = 5.0f;
        const Stereo t = through ({{kDecay, 650}, {kGravity, 40}, {kSize, size}}, click);
        std::string line;
        double at1 = 0.0;
        for (double from : {0.25, 0.5, 1.0, 2.0, 3.0})
        {
            const size_t a = (size_t)(from * kSec), w = 1200; // 25 ms windows, twenty of them
            double sum = 0.0;
            for (size_t j = 0; j < 20; ++j)
            {
                const double level = rmsOf (t.l, a + j * w, a + j * w + w);
                for (size_t i = a + j * w; i < a + j * w + w; ++i)
                    sum += std::fabs (t.l[i]) > level;
            }
            sum /= 20.0 * w * 0.3173;
            char b[16];
            std::snprintf (b, sizeof b, " %.2f", sum);
            line += b;
            if (from == 1.0)
                at1 = sum;
        }
        std::printf ("    Size %d: density at .25 .5 1 2 3 s:%s (1: like noise)\n", size, line.c_str ());
        CHECK (at1 > 0.8, "%g", at1);
    }
    // no single tone rings on: the late tail's spectrum, against the average around (the mean of four sounds: one alone
    // comes out anywhere from 14 to 20 dB)
    double strongest = 0.0;
    for (uint32_t seed : {5u, 77u, 1234u, 999u})
    {
        const Stereo late = through ({{kDecay, 700}, {kDamping, 0}}, noise (10.0, 0.5, 5.0, seed));
        std::vector<double> p;
        double mean = 0.0, worst = 0.0;
        for (double hz = 200.0; hz < 2000.0; hz += 0.5)
        {
            double re = 0.0, im = 0.0;
            const double w = 2.0 * kPi * hz / 48000.0, cw = std::cos (w), sw = std::sin (w);
            double c = 1.0, q = 0.0;
            for (size_t i = 8 * kSec; i < 10 * kSec; ++i)
            {
                const double h = 0.5 - 0.5 * std::cos (2.0 * kPi * (double)(i - 8 * kSec) / (2.0 * kSec));
                re += h * late.l[i] * c;
                im += h * late.l[i] * q;
                const double c2 = c * cw - q * sw;
                q = c * sw + q * cw;
                c = c2;
            }
            p.push_back (re * re + im * im);
            mean += p.back () / 3600.0;
        }
        for (double v : p)
            worst = std::max (worst, v / mean);
        strongest += 2.5 * std::log10 (worst);
    }
    std::printf ("    8 s in, the strongest tone is %.1f dB over the average (noise: about 9)\n", strongest);
    CHECK (strongest < 18.5, "%g dB", strongest);
    // the tail keeps its highs up to 9 kHz, and nothing folds back from above 14
    auto tone = [&] (double hz, double at) { Signal s = silence (3.0); for (size_t i = 0; i < s.size (); ++i) s[i] = (float)(5.0 * std::sin (2.0 * kPi * hz * (double)i / 48000.0)); return rmsOf (band (through ({{kDecay, 200}, {kGravity, 100}, {kDamping, 0}}, s).l, at), 2 * kSec, 3 * kSec); };
    const Signal hiss = noise (6.0, 6.0, 5.0);
    const Signal hissed = through ({{kDecay, 200}, {kGravity, 100}, {kDamping, 0}}, hiss).l;
    auto through1 = [&] (double hz) { return rmsOf (band (hissed, hz), 2 * kSec, 6 * kSec) / rmsOf (band (hiss, hz), 2 * kSec, 6 * kSec); };
    const double kept = through1 (9000.0) / through1 (1000.0), folded = tone (16000.0, 8000.0) / tone (8000.0, 8000.0);
    std::printf ("    9 kHz at %.1f dB against 1 kHz; from 16 kHz to 8: %.1f dB\n", db (kept), db (folded));
    CHECK (db (kept) > -4.0 && db (folded) < -50.0, "%g, %g dB", db (kept), db (folded));
    // Tone
    auto ratio = [&] (int tone) { const Stereo z = through ({{kTone, tone}, {kDamping, 0}}, noise (5.0, 1.0, 5.0)); return db (rmsOf (band (z.l, 6000.0), kSec, 3 * kSec) / rmsOf (band (z.l, 150.0), kSec, 3 * kSec)); };
    const double dark = ratio (-60), flat = ratio (0), thin = ratio (60);
    CHECK (dark < flat - 15.0 && thin > flat + 8.0, "%g, %g, %g dB", dark, flat, thin);
    // Mix 0: the sound itself; Predelay: nothing before it
    const Stereo d = through ({{kMix, 0}}, x);
    double off = 0.0;
    for (size_t i = 0; i < x.size (); ++i)
        off = std::max (off, (double)std::fabs (d.l[i] - x[i]));
    CHECK (off < 1e-4, "Mix 0: %g V off", off);
    const Stereo pre = through ({{kPredelay, 500}, {kGravity, 100}}, noise (2.0, 0.1, 5.0));
    CHECK (rmsOf (pre.l, 0, 23900) < 1e-6 && rmsOf (pre.l, 24000 + 4800, 48000) > 0.05, "Predelay: %g, %g V", rmsOf (pre.l, 0, 23900), rmsOf (pre.l, 28800, 48000));
}

static void shimmer ()
{
    // a tone comes back an octave away, more of it the further the control is turned, and none with it off
    Signal tone = silence (8.0);
    for (size_t i = 0; i < 2 * kSec; ++i)
        tone[i] = (float)(3.0 * std::sin (2.0 * kPi * 440.0 * (double)i / 48000.0) * std::min (1.0, (double)std::min (i, 2 * kSec - i) / 4800.0));
    auto part = [&] (const Stereo& y, double hz) { return rmsOf (band (band (y.l, hz), hz), 3 * kSec, 5 * kSec); };
    double last[2] = {-200.0, -200.0};
    for (int amount : {0, 30, 60, 100})
    {
        const Stereo up = through ({{kShimmer, amount}, {kDecay, 700}}, tone), down = through ({{kShimmer, -amount}, {kDecay, 700}}, tone);
        const double u = db (part (up, 880.0) / part (up, 440.0)), d = db (part (down, 220.0) / part (down, 440.0));
        std::printf ("    Shimmer %3d: the octave up at %+.1f dB, down at %+.1f dB against the tone\n", amount, u, d);
        CHECK (u > last[0] + 1.0 && d > last[1] + 1.0, "%g, %g dB", u, d);
        last[0] = u;
        last[1] = d;
    }
    CHECK (last[0] > -3.0 && last[1] > -3.0, "%g, %g dB", last[0], last[1]);
    // it never runs away, not even with a Decay that never ends and sound that never stops; and a frozen tail holds
    for (int amount : {-100, -50, 50, 100})
    {
        const Stereo y = through ({{kShimmer, amount}, {kDecay, 1000}, {kDamping, 0}}, noise (24.0, 24.0, 5.0));
        double top = 0.0;
        for (float v : y.l)
            top = std::max (top, (double)std::fabs (v));
        CHECK (top < 12.0 && db (rmsOf (y.l, 23 * kSec, 24 * kSec) / rmsOf (y.l, 15 * kSec, 16 * kSec)) < 1.0, "Shimmer %d: %g V", amount, top);
        Slot s;
        setAll (s, {{kShimmer, amount}});
        Stereo f;
        const Signal x = noise (14.0, 0.5, 2.0);
        s.run (x, x, f.l, f.r, 32, [&] (size_t t) { if (t == kSec) s.set (kFreeze, 1); });
        const double held = db (rmsOf (f.l, 11 * kSec, 13 * kSec) / rmsOf (f.l, 3 * kSec, 5 * kSec));
        CHECK (std::fabs (held) < 0.7, "frozen with Shimmer %d: %g dB", amount, held);
    }
}

static Slot& settle (Slot& s, int input, double v)
{
    Signal bus (64 * 32);
    for (int n = 0; n < 300; ++n)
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
    // nothing moves on its own: the same sound three seconds later gives the same tail, to the sample
    {
        const Signal burst = noise (3.0, 0.2, 5.0);
        Signal later = silence (6.0);
        std::copy (burst.begin (), burst.end (), later.begin () + 3 * (long)kSec);
        const Stereo a = through ({}, burst), b = through ({}, later), m = through ({{kModDepth, 60}}, burst), n = through ({{kModDepth, 60}}, later);
        double same = 0.0, moved = 0.0;
        for (size_t i = 0; i < burst.size (); ++i)
        {
            same = std::max (same, (double)std::fabs (a.l[i] - b.l[i + 3 * kSec]));
            moved = std::max (moved, (double)std::fabs (m.l[i] - n.l[i + 3 * kSec]));
        }
        CHECK (same < 1e-5 && moved > 0.05, "%g V; with Mod depth %g V", same, moved);
    }
    auto now = [] (const nt::VoidrEngine& e) { return std::vector<double> {e.decayNow, e.gravityNow, e.toneNow, e.sizeNow, e.predelayNow, e.mixNow, e.shimmerNow}; };
    Slot rest;
    const auto base = now (settle (rest, 20, 0.0).engine ());
    for (int input = 5; input <= 12; ++input)
    {
        Slot s;
        const auto got = now (settle (s, input, 1.5).engine ());
        for (int i = 0; i < 7; ++i)
            CHECK (std::fabs (got[(size_t)i] - base[(size_t)i] - (input == (i == 6 ? 12 : 5 + i) ? 0.3 : 0.0)) < 0.002, "input %d, control %d: %g to %g", input, i, base[(size_t)i], got[(size_t)i]);
        CHECK (s.engine ().frozen == (input == 11), "input %d: Freeze", input);
    }
    Slot s;
    CHECK (!settle (s, 11, 0.5).engine ().frozen && settle (s, 11, 5.0).engine ().frozen && !settle (s, 11, 0.0).engine ().frozen, "the gate");
    s.set (kCv + 3 + kCvDepth, -50);
    CHECK (std::fabs (settle (s, 6, 5.0).engine ().gravityNow + 0.1f) < 0.002f && settle (s, 6, -5.0).engine ().gravityNow > 0.89f, "a depth: %g", s.engine ().gravityNow);
    CHECK (settle (s, 5, 10.0).engine ().decayNow == 1.0f && settle (s, 5, -10.0).engine ().decayNow == 0.0f, "and the ends");
}

static void robust ()
{
    // anything at any time, with fast CVs
    Slot w;
    uint32_t seed = 11;
    bool ok = true;
    double top = 0.0, loud = 0.0;
    Signal bus (64 * 32);
    for (int n = 0; n < 30000; ++n)
    {
        seed = seed * 1664525u + 1013904223u;
        if (n % 40 == 0)
        {
            const int p = kDecay + (int)((seed >> 8) % (kCv - kDecay));
            const auto& d = w.a->parameters[p];
            if (p != kOutput)
                w.set (p, d.min + (int)((seed >> 16) % (uint32_t)(d.max - d.min + 1)));
        }
        for (size_t i = 0; i < bus.size (); ++i)
            bus[i] = i < 12 * 32 ? (i < 64 ? 5.0f : 10.0f) * (float)std::sin ((double)(n * 32 + (int)(i % 32)) * 0.0007 * (double)(1 + i / 32)) : 0.0f;
        w.f->step (w.a, bus.data (), 8);
        for (size_t i = 12 * 32; i < 14 * 32; ++i)
        {
            ok = ok && std::isfinite (bus[i]);
            top = std::max (top, (double)std::fabs (bus[i]));
            loud += std::fabs (bus[i]);
        }
    }
    CHECK (ok && top < 30.0 && loud > 1000.0, "up to %g V", top);
    // a slow turn of each control does not click: no jump in a tail of low sine
    for (int p : {(int)kDecay, (int)kGravity, (int)kSize, (int)kPredelay, (int)kMix, (int)kTone, (int)kShimmer})
    {
        Signal x = silence (4.0);
        for (size_t i = 0; i < x.size (); ++i)
            x[i] = (float)(4.0 * std::sin (2.0 * kPi * 110.0 * (double)i / 48000.0));
        Slot s;
        setAll (s, {});
        Stereo y;
        const auto d = s.a->parameters[p];
        s.run (x, x, y.l, y.r, 32, [&] (size_t t) { if (t > 2 * kSec && t % 960 == 0) s.set (p, d.min + (int)((double)(d.max - d.min) * (double)(t - 2 * kSec) / (2.0 * kSec))); });
        double still = 0.0, turning = 0.0;
        for (size_t i = 2; i < y.l.size (); ++i)
        {
            const double jump = std::fabs (y.l[i] - 2.0 * y.l[i - 1] + y.l[i - 2]);
            (i < 2 * kSec ? still : turning) = std::max (i < 2 * kSec ? still : turning, jump);
        }
        std::printf ("    %s turned: bends of %.4f V, %.4f V at rest\n", d.name, turning, still);
        CHECK (turning < 0.12, "%s: %g V", d.name, turning);
    }
    const auto l = music (1.0, 5.0, 48000.0, 1), r = music (1.0, 5.0, 48000.0, 3);
    Slot n;
    auto bad = l;
    bad[5000] = std::numeric_limits<float>::quiet_NaN ();
    bad[9000] = std::numeric_limits<float>::infinity ();
    Signal yl, yr, zl, zr;
    n.run (bad, r, yl, yr, 32);
    CHECK (std::isfinite (rms (yl, 9600)) && rms (yl, 9600) > 0.1, "%g", rms (yl, 9600));
    Slot q;
    q.set (kDecay, 1000);
    q.run (silence (1.0), silence (1.0), yl, yr, 32);
    CHECK (rms (yl, 0) == 0.0, "silence: %g V", rms (yl, 0));
    Slot a, b;
    a.run (l, r, yl, yr, 128);
    b.run (l, r, zl, zr, 32);
    double diff = 0.0;
    for (size_t i = 0; i < l.size (); ++i)
        diff = std::max (diff, (double)std::fabs (yl[i] - zl[i]));
    CHECK (diff < 1e-5, "blocks: %g V", diff);
    for (uint32_t rate : {32000u, 44100u, 96000u})
    {
        gGlobals.sampleRate = rate;
        for (int size : {0, 1000})
        {
            Slot t;
            t.set (kSize, size);
            t.set (kPredelay, 1000);
            t.set (kModDepth, 100);
            t.run (l, l, yl, yr, 32);
            CHECK (std::isfinite (rms (yl, 9600)) && std::fabs (db (rms (yl, 9600) / rms (l, 9600))) < 8.0, "%u Hz: %g dB", rate, db (rms (yl, 9600) / rms (l, 9600)));
        }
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
    auto text = [&] (int p, int v) { return s.f->parameterString (s.a, p, v, b) ? std::string (b) : std::string ("-"); };
    CHECK (text (kDecay, 600) == "7.2 s" && text (kDecay, 1000) == "Infinite" && text (kDecay, 0) == "0.3 s" && text (kModRate, 332) == "0.50 Hz" && text (kTone, 0) == "-", "%s, %s", text (kDecay, 600).c_str (), text (kModRate, 332).c_str ());
    auto press = [&] (uint16_t button) {
        _NT_uiData d {};
        d.controls = button;
        s.f->customUi (s.a, d);
    };
    auto pots = [&] (int x, int y, int z) { const auto& a = *(Plugin*)s.a; return potParam (a, 0) == x && potParam (a, 1) == y && potParam (a, 2) == z; };
    CHECK (pots (kDecay, kGravity, kTone), "opens on the FX Aid's three");
    press (kNT_potButtonC);
    CHECK (pots (kSize, kPredelay, kMix), "the second bank");
    press (kNT_potButtonC);
    CHECK (pots (kShimmer, kModDepth, kOutput), "the third");
    press (kNT_potButtonR);
    CHECK (gLastParam == kFreeze && gLastValue == 1 && pots (kShimmer, kModDepth, kOutput), "Freeze on");
    s.set (kFreeze, 1);
    press (kNT_potButtonR);
    CHECK (gLastValue == 0, "and off");
    press (kNT_potButtonL);
    _NT_uiData d {};
    d.controls = kNT_potL;
    d.pots[0] = 1.0f;
    s.f->customUi (s.a, d);
    CHECK (gLastParam == kDecay && gLastValue == 1000 && gSetups == 3, "a pot turned: %d to %d", gLastParam, gLastValue);

    Signal yl, yr;
    const auto l = music (0.05, 4.0, 48000.0, 1);
    for (int i = 0; i < 300; ++i)
    {
        for (int p = kDecay; p < kCv; ++p)
            s.set (p, s.a->parameters[p].min + (int)((unsigned)(i * 7919 + p * 104729) % (unsigned)(s.a->parameters[p].max - s.a->parameters[p].min + 1)));
        s.run (l, l, yl, yr, 32);
        s.f->draw (s.a);
    }
    CHECK (gOutside == 0, "%d pixels", gOutside);
    if (picture)
    {
        Slot p;
        p.set (kGravity, -60);
        p.set (kSize, 1000);
        const auto x = music (2.0, 5.0, 48000.0, 1);
        p.run (x, x, yl, yr, 32);
        savePicture (p, picture);
    }
}

// After Size has moved, every delay arrives at a whole number of samples, and stays: reading between samples for good
// would cost more and dull the tail.
static void arrives ()
{
    const auto x = music (6.0, 5.0, 48000.0, 1);
    for (int size : {0, 300, 500, 850, 1000})
    {
        Slot s;
        std::vector<float> l, r;
        s.set (kSize, size);
        s.run (x, x, l, r, 32);
        CHECK (!s.engine ().gliding (), "Size %d is still on its way", size);
        std::printf ("    Size %4d: %s\n", size, s.engine ().gliding () ? "still gliding" : "there");
    }
}

int main (int argc, char** argv)
{
    std::printf ("%u bytes of DRAM\n", (unsigned)sizeof (nt::Memory));
    return runTests ({{"Decay", decay}, {"Gravity", gravity}, {"Infinite and Freeze", holds}, {"the sound", sound}, {"Shimmer", shimmer}, {"CV inputs", cvInputs}, {"robust", robust}, {"arrives", arrives}, {"presets", presetMenu}, {"ui", [&] { ui (argc > 1 ? argv[1] : nullptr); }}},
                     sizeof (nt::VoidrEngine), sizeof (VoidrNt));
}
