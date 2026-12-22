// A stand-in for the disting NT's firmware, for running a plug-in's own source on the desktop: include this with
// NT_PLUGIN naming the .cpp. (tapr's tests and sweepr's.)
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <limits>
#include <functional>
#include <memory>
#include <string>
#include <vector>

// (NT_globals is const to a plug-in; the tests change its sample rate, so it is a writable object under that name)
#define NT_globals gConstGlobals
#include <distingnt/api.h>
#undef NT_globals
#undef _NT_DRAM_SECTION // (an ELF section: not for the desktop)
#define _NT_DRAM_SECTION
static _NT_globals gGlobals {48000, 128, nullptr, 0, 0, 0};
#define NT_globals gGlobals
#include NT_PLUGIN

// ---- the stand-in firmware
extern "C" {
uint8_t NT_screen[128 * 64];
int NT_intToString (char* b, int32_t v) { return std::snprintf (b, 32, "%d", (int)v); }
int NT_floatToString (char* b, float v, int d) { return std::snprintf (b, 32, "%.*f", d, (double)v); }
int32_t NT_algorithmIndex (const _NT_algorithm*) { return 0; }
uint32_t NT_parameterOffset (void) { return 1; }
}
static int gSetups = 0, gOutside = 0, gLastParam = -1, gLastValue = 0;
extern "C" void NT_requestSetupUi (void) { ++gSetups; }
extern "C" void NT_setParameterFromUi (uint32_t, uint32_t p, int16_t v)
{
    gLastParam = (int)p - 1;
    gLastValue = v;
}
static void dot (int x, int y, int c)
{
    if (x < 0 || y < 0 || x > 255 || y > 63)
    {
        ++gOutside;
        return;
    }
    uint8_t& b = NT_screen[y * 128 + x / 2];
    b = (uint8_t)(x & 1 ? (b & 0xf0) | c : (b & 0x0f) | (c << 4));
}
extern "C" void NT_drawShapeI (_NT_shape s, int x0, int y0, int x1, int y1, int c)
{
    if (s == kNT_line)
    {
        const int n = std::max ({std::abs (x1 - x0), std::abs (y1 - y0), 1});
        for (int i = 0; i <= n; ++i)
            dot (x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, c);
        return;
    }
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (s == kNT_rectangle || y == y0 || y == y1 || x == x0 || x == x1)
                dot (x, y, c);
}
extern "C" void NT_drawText (int, int, const char*, int, _NT_textAlignment, _NT_textSize) {}

static int gFailures = 0, gChecks = 0;
#define CHECK(cond, ...)                                             \
    do                                                               \
    {                                                                \
        ++gChecks;                                                   \
        if (!(cond))                                                 \
        {                                                            \
            ++gFailures;                                             \
            std::printf ("    FAIL line %d: %s  ", __LINE__, #cond); \
            std::printf (__VA_ARGS__);                               \
            std::printf ("\n");                                      \
        }                                                            \
    } while (0)

// ---- one instance in a slot
struct Slot
{
    std::vector<uint64_t> sram, dtc;
    _NT_algorithm* a = nullptr;
    int16_t v[kNumParams + 1] {};
    const _NT_factory* f = (const _NT_factory*)pluginEntry (kNT_selector_factoryInfo, 0);

    Slot ()
    {
        _NT_algorithmRequirements r {};
        f->calculateRequirements (r, nullptr);
        sram.assign (r.sram / 8 + 1, 0xA5A5A5A5A5A5A5A5ull); // (the module's memory is not cleared)
        dtc.assign (r.dtc / 8 + 1, 0xA5A5A5A5A5A5A5A5ull);
        a = f->construct ({(uint8_t*)sram.data (), nullptr, (uint8_t*)dtc.data (), nullptr}, r, nullptr);
        a->vIncludingCommon = v;
        a->v = v + 1;
        for (int p = 0; p < kNumParams; ++p)
            set (p, a->parameters[p].def);
        set (kOutLMode, 1);
        set (kOutRMode, 1);
    }
    void set (int p, int value)
    {
        v[p + 1] = (int16_t)value;
        f->parameterChanged (a, p);
    }
    auto& engine () { return *((Plugin*)a)->engine; }
    void run (const std::vector<float>& l, const std::vector<float>& r, std::vector<float>& yl, std::vector<float>& yr, int block,
              const std::function<void (size_t)>& perBlock = {})
    {
        std::vector<float> bus ((size_t)(64 * block));
        yl.assign (l.size (), 0.0f);
        yr = yl;
        for (size_t at = 0; at + (size_t)block <= l.size (); at += (size_t)block)
        {
            if (perBlock)
                perBlock (at);
            std::fill (bus.begin (), bus.end (), 0.0f);
            std::copy_n (l.begin () + (long)at, block, bus.begin ());
            std::copy_n (r.begin () + (long)at, block, bus.begin () + block);
            f->step (a, bus.data (), block / 4);
            std::copy_n (bus.begin () + 12 * block, block, yl.begin () + (long)at);
            std::copy_n (bus.begin () + 13 * block, block, yr.begin () + (long)at);
        }
    }
};

static std::vector<float> music (double seconds, double gain, double sr, uint32_t seed)
{
    std::vector<float> x ((size_t)(seconds * sr) / 1920 * 1920);
    for (size_t i = 0; i < x.size (); ++i)
    {
        const double t = (double)i / sr, beat = t * 4.0 - std::floor (t * 4.0);
        const double p = (55.0 + seed) * t;
        seed = seed * 1664525u + 1013904223u;
        x[i] = (float)(gain * std::exp (-3.0 * beat) * (0.5 * (2.0 * (p - std::floor (p)) - 1.0) + 0.2 * std::sin (6.2831853 * 1900.0 * t) + 0.05 * ((int32_t)seed / 2147483648.0)));
    }
    return x;
}
static double rms (const std::vector<float>& x, size_t from)
{
    double s = 0.0;
    for (size_t i = from; i < x.size (); ++i)
        s += (double)x[i] * x[i];
    return std::sqrt (s / (double)(x.size () - from));
}

// the display as an image (PGM)
[[maybe_unused]] static void savePicture (Slot& s, const char* path)
{
    std::fill (std::begin (NT_screen), std::end (NT_screen), 0);
    s.f->draw (s.a);
    if (FILE* o = std::fopen (path, "wb"))
    {
        std::fprintf (o, "P5 256 64 15\n");
        for (int i = 0; i < 256 * 64; ++i)
            std::fputc (i & 1 ? NT_screen[i / 2] & 15 : NT_screen[i / 2] >> 4, o);
        std::fclose (o);
    }
}

static int runTests (const std::vector<std::pair<const char*, std::function<void ()>>>& tests, size_t dtc, size_t sram)
{
    for (const auto& t : tests)
    {
        const int before = gFailures;
        std::printf ("%s\n", t.first);
        t.second ();
        std::printf ("  %s\n", gFailures == before ? "ok" : "FAILED");
    }
    std::printf ("\n%d checks, %d failures; %u bytes of DTC, %u of SRAM\n", gChecks, gFailures, (unsigned)dtc, (unsigned)sram);
    return gFailures ? 1 : 0;
}
