// A stand-in for the disting NT's firmware around a plug-in's real source (NT_PLUGIN: TaprNt.cpp,
// SweeprNt.cpp, SplitrNt.cpp, CrunchrNt.cpp, VoidrNt.cpp or LfrNt.cpp), compiled to WebAssembly for sim.html.
#include <algorithm>
#include <cstdint>
#include <new>
#define NT_globals gConstGlobals
#include <distingnt/api.h>
#undef NT_globals
#undef _NT_DRAM_SECTION
#define _NT_DRAM_SECTION
static _NT_globals gGlobals {48000, 128, nullptr, 0, 0, 0};
#define NT_globals gGlobals
#include NT_PLUGIN

#define EXPORT(name) extern "C" __attribute__ ((export_name (#name)))
extern "C" __attribute__ ((import_module ("env"), import_name ("text"))) void hostText (int x, int y, const char* s, int colour, int align, int size);

extern "C" {
uint8_t NT_screen[128 * 64];
void* memset (void* d, int c, size_t n)
{
    for (volatile uint8_t* p = (volatile uint8_t*)d; n--;)
        *p++ = (uint8_t)c;
    return d;
}
void* memcpy (void* d, const void* s, size_t n)
{
    volatile uint8_t* a = (volatile uint8_t*)d;
    for (const uint8_t* b = (const uint8_t*)s; n--;)
        *a++ = *b++;
    return d;
}
int NT_intToString (char* b, int32_t v)
{
    char t[12];
    int n = 0, len = 0;
    if (v < 0)
    {
        b[len++] = '-';
        v = -v;
    }
    do
        t[n++] = (char)('0' + v % 10);
    while (v /= 10);
    while (n)
        b[len++] = t[--n];
    b[len] = 0;
    return len;
}
int NT_floatToString (char* b, float v, int places)
{
    int len = 0, scale = 1;
    for (int i = 0; i < places; ++i)
        scale *= 10;
    if (v < 0.0f)
    {
        b[len++] = '-';
        v = -v;
    }
    const int all = (int)(v * (float)scale + 0.5f);
    len += NT_intToString (b + len, all / scale);
    if (places)
        b[len++] = '.';
    for (int d = scale / 10; d; d /= 10)
        b[len++] = (char)('0' + all / d % 10);
    b[len] = 0;
    return len;
}
int32_t NT_algorithmIndex (const _NT_algorithm*) { return 0; }
uint32_t NT_parameterOffset (void) { return 1; }
void NT_drawText (int x, int y, const char* s, int c, _NT_textAlignment a, _NT_textSize z) { hostText (x, y, s, c, a, z); }
static void dot (int x, int y, int c)
{
    if (x < 0 || y < 0 || x > 255 || y > 63)
        return;
    uint8_t& b = NT_screen[y * 128 + x / 2];
    b = (uint8_t)(x & 1 ? (b & 0xf0) | c : (b & 0x0f) | (c << 4));
}
void NT_drawShapeI (_NT_shape s, int x0, int y0, int x1, int y1, int c)
{
    if (s == kNT_line)
    {
        const int dx = x1 - x0, dy = y1 - y0, n = std::max (std::max (dx < 0 ? -dx : dx, dy < 0 ? -dy : dy), 1);
        for (int i = 0; i <= n; ++i)
            dot (x0 + dx * i / n, y0 + dy * i / n, c);
        return;
    }
    for (int y = y0; y <= y1; ++y)
        for (int x = x0; x <= x1; ++x)
            if (s == kNT_rectangle || y == y0 || y == y1 || x == x0 || x == x1)
                dot (x, y, c);
}
}

alignas (16) static uint8_t gSram[sizeof (Plugin)], gDtc[sizeof (*((Plugin*)nullptr)->engine)];
static int16_t gValues[kNumParams + 1];
static float gBus[64 * 128];
static char gText[64];
static _NT_algorithm* gAlg;
static const _NT_factory* gFactory;
static bool gSetup;
static _NT_float3 gPots;

EXPORT (set) void simSet (int p, int v)
{
    gValues[p + 1] = (int16_t)std::clamp (v, (int)gAlg->parameters[p].min, (int)gAlg->parameters[p].max);
    gFactory->parameterChanged (gAlg, p);
}
extern "C" void NT_setParameterFromUi (uint32_t, uint32_t p, int16_t v) { simSet ((int)p - 1, v); }
extern "C" void NT_setParameterFromAudio (uint32_t, uint32_t p, int16_t v) { simSet ((int)p - 1, v); }
extern "C" void NT_requestSetupUi (void) { gSetup = true; }

EXPORT (init) void simInit (int sampleRate)
{
    gGlobals.sampleRate = (uint32_t)sampleRate;
    gFactory = (const _NT_factory*)pluginEntry (kNT_selector_factoryInfo, 0);
    _NT_algorithmRequirements r {};
    gFactory->calculateRequirements (r, nullptr);
    uint8_t* dram = nullptr; // (new pages at the end of the memory, for a plug-in that asks for some)
    if (r.dram)
        dram = (uint8_t*)(__builtin_wasm_memory_grow (0, (r.dram + 65535) / 65536) * 65536);
    gAlg = gFactory->construct ({gSram, dram, gDtc, nullptr}, r, nullptr);
    gAlg->vIncludingCommon = gValues;
    gAlg->v = gValues + 1;
    for (int p = 0; p < kNumParams; ++p)
        simSet (p, gAlg->parameters[p].def);
    gFactory->setupUi (gAlg, gPots);
}
EXPORT (bus) float* simBus () { return gBus; }
EXPORT (screen) uint8_t* simScreen () { return NT_screen; }
EXPORT (pots) float* simPots () { return gPots; }
// 128 frames; the outputs' busses are cleared first, as the module does
EXPORT (step) void simStep ()
{
    for (int i = 12 * 128; i < 64 * 128; ++i)
        gBus[i] = 0.0f;
    gFactory->step (gAlg, gBus, 32);
}
EXPORT (draw) void simDraw ()
{
    for (auto& b : NT_screen)
        b = 0;
    gFactory->draw (gAlg);
}
// a pot moved (i: 0 .. 2) or, press, pushed
EXPORT (pot) void simPot (int i, float value, int press)
{
    _NT_uiData d {};
    gPots[i] = value;
    for (int k = 0; k < 3; ++k)
        d.pots[k] = gPots[k];
    d.controls = (uint16_t)((press ? kNT_potButtonL : kNT_potL) << i);
    gFactory->customUi (gAlg, d);
    if (gSetup)
        gFactory->setupUi (gAlg, gPots);
    gSetup = false;
}
EXPORT (syncPots) void simSyncPots () { gFactory->setupUi (gAlg, gPots); }
EXPORT (value) int simValue (int p) { return gValues[p + 1]; }
EXPORT (valueText) const char* simValueText (int p) { return gFactory->parameterString (gAlg, p, gValues[p + 1], gText) ? gText : nullptr; }
EXPORT (presetCount) int simPresetCount () { return kNumPresets; }
EXPORT (presetName) const char* simPresetName (int i) { return kPresets[i].name; }
EXPORT (pageCount) int simPageCount () { return (int)gAlg->parameterPages->numPages; }
EXPORT (pageName) const char* simPageName (int g) { return gAlg->parameterPages->pages[g].name; }
EXPORT (pageSize) int simPageSize (int g) { return gAlg->parameterPages->pages[g].numParams; }
EXPORT (pageParam) int simPageParam (int g, int i) { return gAlg->parameterPages->pages[g].params[i]; }
EXPORT (name) const char* simName (int p) { return gAlg->parameters[p].name; }
EXPORT (info) int simInfo (int p, int what)
{
    const auto& d = gAlg->parameters[p];
    return what == 0 ? d.min : what == 1 ? d.max : what == 2 ? d.unit : what == 3 ? d.scaling : d.def;
}
EXPORT (choice) const char* simChoice (int p, int v) { return gAlg->parameters[p].enumStrings[v]; }
EXPORT (gainDb) float simGainDb () { return (float)(6.0206 * nt::log2d (std::max (levellerGain (*(Plugin*)gAlg), 1e-6f))); }
EXPORT (potParam) int simPotParam (int i) { return potParam (*(Plugin*)gAlg, i); }
