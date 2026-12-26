// crunchr, a disting NT plug-in (the C++ API of github.com/expertsleepersltd/distingNT_API). See README.md.
#include "CrunchrEngine.h"

#include "tapr/nt/NtPresets.h"

#include <distingnt/api.h>

#include <new>

namespace {

namespace nt = crunchr::nt;

// The firmware refuses a plug-in built for a newer API than its own: 13 is firmware 1.15 (as tapr's).
constexpr uintptr_t kApiVersion = kNT_apiVersion13;

enum BandField
{
    kDrive,
    kLevel,
    kBandMix,
    kBandFields
};
// Indices are saved in presets: only ever append.
enum
{
    kInL,
    kInR,
    kOutL,
    kOutLMode,
    kOutR,
    kOutRMode,
    kBand, // kBands of kBandFields
    kSplitLow = kBand + (int)nt::kBands * (int)kBandFields,
    kSplitHigh,
    kMix,
    kOutput,
    kFullScale,
    kCv, // kCvSlots of kCvFields
    kPreset = kCv + 24,
    kNumParams
};
constexpr int kAll = nt::kBands, kBoth = nt::kSplits; // (after each one's own destination)
enum
{
    kCvIn,
    kCvTo,
    kCvDepth,
    kCvFields,
    kCvSlots = 8
};
static_assert (kPreset == kCv + kCvSlots * kCvFields, "all the slots");
constexpr int band (int b, int field) { return kBand + b * kBandFields + field; }

// Where a CV goes, and what a volt of it adds at a Depth of 100 % (saved in presets: only ever append).
enum
{
    kToOff,
    kToLevel, // low, mid, high, all
    kToDrive = kToLevel + 4,
    kToSplit = kToDrive + 4, // low, high, both
    kToMix = kToSplit + 3,
    kNumTo
};
const char* const kTo[] = {"Off", "Low Level", "Mid Level", "High Level", "All Levels", "Low Drive", "Mid Drive", "High Drive", "All Drives", "Low split", "High split", "Both splits", "Mix", nullptr};
constexpr float kPerVolt[kNumTo] = {0.0f, 6.0f, 6.0f, 6.0f, 6.0f, 6.0f, 6.0f, 6.0f, 6.0f, 1.0f, 1.0f, 1.0f, 0.2f};

constexpr int kFreqSteps = 1300; // (9 cents a step)
double log2HzAt (int v) { return nt::log2d (nt::kFreqMin) + nt::kFreqOctaves * v / kFreqSteps; }

#define P(n, lo, hi, d, u, s, e) {.name = n, .min = lo, .max = hi, .def = d, .unit = u, .scaling = s, .enumStrings = e},
#define BAND(b)                                                              \
    P (b " Drive", 0, 360, 60, kNT_unitDb, kNT_scaling10, nullptr)           \
    P (b " Level", -600, 360, 0, kNT_unitDb_minInf, kNT_scaling10, nullptr)  \
    P (b " Mix", 0, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)
#define CV_SLOT(n, bus, to)                                                 \
    NT_PARAMETER_CV_INPUT (n " input", 0, bus)                              \
    P (n " to", 0, kNumTo - 1, to, kNT_unitEnum, kNT_scalingNone, kTo)      \
    P (n " depth", -100, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)

// What the Preset menu loads (its number is not saved, so the list can change). Routing, the CV inputs, the clock and the
// levels a patch is set up for are left alone.
const tapr::nt::Preset kPresets[] = {
    {"Default", {}},
    {"Low Crunch", {{band (nt::kLow, kLevel), 180}}},
    {"Mid Crunch", {{band (nt::kMid, kLevel), 180}, {kOutput, -60}}},
    {"High Crunch", {{band (nt::kHigh, kLevel), 240}, {kOutput, -100}}},
    {"All Three Up", {{band (nt::kLow, kLevel), 150}, {band (nt::kMid, kLevel), 150}, {band (nt::kHigh, kLevel), 150}, {kOutput, -80}}},
    {"Square", {{band (nt::kLow, kLevel), 360}, {band (nt::kMid, kLevel), 360}, {band (nt::kHigh, kLevel), 360}, {kOutput, -130}}},
    {"Saturated Lows", {{band (nt::kLow, kDrive), 300}, {band (nt::kLow, kLevel), -30}, {band (nt::kMid, kDrive), 0}, {band (nt::kHigh, kDrive), 0}}},
    {"Hot Tape", {{band (nt::kLow, kDrive), 240}, {band (nt::kLow, kLevel), -30}, {band (nt::kMid, kDrive), 240}, {band (nt::kMid, kLevel), -30}, {band (nt::kHigh, kDrive), 240}, {band (nt::kHigh, kLevel), -30}}},
    {"Parallel Crunch", {{band (nt::kLow, kLevel), 240}, {band (nt::kMid, kLevel), 240}, {band (nt::kHigh, kLevel), 180}, {kMix, 35}, {kOutput, -40}}},
    {"Clean", {{band (nt::kLow, kDrive), 0}, {band (nt::kLow, kLevel), -60}, {band (nt::kMid, kDrive), 0}, {band (nt::kMid, kLevel), -60}, {band (nt::kHigh, kDrive), 0}, {band (nt::kHigh, kLevel), -60}}},
};
constexpr int kNumPresets = ARRAY_SIZE (kPresets);
constexpr bool presetCovers (int p) { return p >= kBand && p < kFullScale; }

const _NT_parameter kParameters[] = {
    NT_PARAMETER_AUDIO_INPUT ("Left input", 1, 1)
    NT_PARAMETER_AUDIO_INPUT ("Right input", 0, 2)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Left output", 0, 13)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Right output", 0, 14)
    BAND ("Low")
    BAND ("Mid")
    BAND ("High")
    P ("Low split", 0, kFreqSteps, 337, kNT_unitHasStrings, kNT_scalingNone, nullptr)  // 120 Hz
    P ("High split", 0, kFreqSteps, 909, kNT_unitHasStrings, kNT_scalingNone, nullptr) // 2.5 kHz
    P ("Mix", 0, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Output", -240, 120, 0, kNT_unitDb, kNT_scaling10, nullptr)
    P ("0 dB level", 10, 100, 50, kNT_unitVolts, kNT_scaling10, nullptr)
    CV_SLOT ("CV 1", 5, kToLevel)
    CV_SLOT ("CV 2", 6, kToLevel + 1)
    CV_SLOT ("CV 3", 7, kToLevel + 2)
    CV_SLOT ("CV 4", 8, kToLevel + 3)
    CV_SLOT ("CV 5", 9, kToDrive)
    CV_SLOT ("CV 6", 10, kToDrive + 1)
    CV_SLOT ("CV 7", 11, kToDrive + 2)
    CV_SLOT ("CV 8", 12, kToDrive + 3)
    PRESET_PARAMETER (kNumPresets)
};
static_assert (ARRAY_SIZE (kParameters) == kNumParams, "one definition for each index");

const uint8_t kPageBands[] = {(uint8_t)band (0, kLevel), (uint8_t)band (1, kLevel), (uint8_t)band (2, kLevel), (uint8_t)band (0, kDrive), (uint8_t)band (1, kDrive), (uint8_t)band (2, kDrive), (uint8_t)band (0, kBandMix), (uint8_t)band (1, kBandMix), (uint8_t)band (2, kBandMix)};
const uint8_t kPageMain[] = {kSplitLow, kSplitHigh, kMix, kOutput, kFullScale};
#define CV_ROW(i) kCv + 3 * i, kCv + 3 * i + 1, kCv + 3 * i + 2
const uint8_t kPageCv[] = {CV_ROW (0), CV_ROW (1), CV_ROW (2), CV_ROW (3), CV_ROW (4), CV_ROW (5), CV_ROW (6), CV_ROW (7)};
const uint8_t kPageRouting[] = {kInL, kInR, kOutL, kOutLMode, kOutR, kOutRMode};
const uint8_t kPagePreset[] = {kPreset};
#define PAGE(n, p) {.name = n, .numParams = ARRAY_SIZE (p), .group = 0, .unused = {}, .params = p},
const _NT_parameterPage kPages[] = {PAGE ("Presets", kPagePreset) PAGE ("Bands", kPageBands) PAGE ("Splits, Mix", kPageMain) PAGE ("CV", kPageCv) PAGE ("Routing", kPageRouting)};
const _NT_parameterPages kParameterPages = {.numPages = ARRAY_SIZE (kPages), .pages = kPages};

struct CrunchrNt : _NT_algorithm
{
    explicit CrunchrNt (nt::CrunchrEngine* e) : engine (e) {}
    nt::CrunchrEngine* engine; // in the fast (DTC) memory
    float level = 5.0f, invLevel = 0.2f; // volts at 0 dBFS
    uint8_t bank = 0;
    tapr::nt::PresetMenu presets;
};
using Plugin = CrunchrNt; // (for the tests and the simulation)

// The pots' banks, a pot for each band: press the left pot for the Levels, the center one for the Drives (again: the
// bands' Mixes), the right one for the splits and Mix.
enum
{
    kBankLevels,
    kBankDrives,
    kBankMixes,
    kBankSplits
};
int potParam (const CrunchrNt& self, int i)
{
    if (self.bank == kBankSplits)
        return kSplitLow + i;
    return band (i, self.bank == kBankLevels ? kLevel : self.bank == kBankDrives ? kDrive : kBandMix);
}
// (for the simulation: how far the sum goes over the clipper's ceiling, as a gain)
[[maybe_unused]] inline float levellerGain (const CrunchrNt& self) { return self.engine->sumPeak > 1.0f ? 1.0f / self.engine->sumPeak : 1.0f; }

_NT_DRAM_SECTION
void calculateRequirements (_NT_algorithmRequirements& req, const int32_t*)
{
    req.numParameters = kNumParams;
    req.sram = sizeof (CrunchrNt);
    req.dram = 0;
    req.dtc = sizeof (nt::CrunchrEngine);
    req.itc = 0;
}

_NT_DRAM_SECTION
_NT_algorithm* construct (const _NT_algorithmMemoryPtrs& ptrs, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* engine = new (ptrs.dtc) nt::CrunchrEngine ();
    engine->prepare (NT_globals.sampleRate);
    auto* self = new (ptrs.sram) CrunchrNt (engine);
    self->parameters = kParameters;
    self->parameterPages = &kParameterPages;
    return self;
}

void parameterChanged (_NT_algorithm* base, int p)
{
    auto* self = (CrunchrNt*)base;
    nt::CrunchrEngine& e = *self->engine;
    const int v = self->v[p];
    if (p >= kBand && p < kSplitLow)
    {
        nt::BandControls& c = e.c[(p - kBand) / kBandFields];
        switch ((p - kBand) % kBandFields)
        {
            case kDrive: c.driveDb = v * 0.1f; break;
            case kLevel: c.levelDb = v * 0.1f; break;
            case kBandMix: c.mix = v * 0.01f; break;
        }
        return;
    }
    switch (p)
    {
        case kSplitLow:
        case kSplitHigh: e.splitLog2[p - kSplitLow] = log2HzAt (v); break;
        case kMix: e.mix = v * 0.01f; break;
        case kOutput: e.outputDb = v * 0.1f; break;
        case kFullScale:
            self->level = v * 0.1f;
            self->invLevel = 1.0f / self->level;
            break;
        case kPreset: self->presets.choose (v, kNumPresets); break;
        default: break;
    }
}

// the CV inputs over m samples from a: their mean, times the depth, to where each goes
inline void readCvs (CrunchrNt& self, const float* const* cvs, int a, int m)
{
    float add[kNumTo] {};
    for (int s = 0; s < kCvSlots; ++s)
    {
        if (!cvs[s])
            continue;
        float sum = 0.0f;
        for (int i = 0; i < m; ++i)
            sum += cvs[s][a + i];
        const float volts = sum / (float)m;
        if (volts > -20.0f && volts < 20.0f) // (not a NaN)
            add[self.v[kCv + kCvFields * s + kCvTo]] += volts * 0.01f * self.v[kCv + kCvFields * s + kCvDepth];
    }
    for (int t = 0; t < kNumTo; ++t)
        add[t] *= kPerVolt[t];
    nt::Mods& mod = self.engine->mod;
    for (int b = 0; b < nt::kBands; ++b)
    {
        mod.level[b] = add[kToLevel + b] + add[kToLevel + kAll];
        mod.drive[b] = add[kToDrive + b] + add[kToDrive + kAll];
    }
    for (int i = 0; i < nt::kSplits; ++i)
        mod.split[i] = add[kToSplit + i] + add[kToSplit + kBoth];
    mod.mix = add[kToMix];
}

void step (_NT_algorithm* base, float* busFrames, int numFramesBy4)
{
    auto* self = (CrunchrNt*)base;
    nt::CrunchrEngine& engine = *self->engine;
    constexpr int kChunk = nt::CrunchrEngine::kChunk;
    if (engine.sampleRate () != (double)NT_globals.sampleRate)
        engine.prepare (NT_globals.sampleRate);
    self->presets.step (self, kParameters, kNumParams, kPreset, kPresets, presetCovers);

    const int n = numFramesBy4 * 4;
    auto bus = [&] (int p) -> float* { return self->v[p] > 0 ? busFrames + (self->v[p] - 1) * n : nullptr; };
    const float *inL = bus (kInL), *inR = bus (kInR);
    const float* cvs[kCvSlots];
    for (int s = 0; s < kCvSlots; ++s)
        cvs[s] = self->v[kCv + kCvFields * s + kCvTo] ? bus (kCv + kCvFields * s + kCvIn) : nullptr;
    const int channels = inR ? 2 : 1;

    for (int a = 0; a < n; a += kChunk)
    {
        const int m = std::min (kChunk, n - a);
        readCvs (*self, cvs, a, m); // (before the outputs, which may share a bus, are written)
        float x[2][kChunk];
        for (int i = 0; i < m; ++i)
            x[0][i] = inL[a + i] * self->invLevel;
        if (inR)
            for (int i = 0; i < m; ++i)
                x[1][i] = inR[a + i] * self->invLevel;
        const float* const ins[2] = {x[0], x[1]};
        float* const outs[2] = {x[0], x[1]};
        engine.chunk (ins, outs, channels, m);
        for (int side = 0; side < 2; ++side) // (mono in: the same on both)
            if (float* o = bus (kOutL + 2 * side))
            {
                const bool replace = self->v[kOutLMode + 2 * side] != 0;
                const float* y = x[channels == 2 ? side : 0];
                for (int i = 0; i < m; ++i)
                    o[a + i] = (replace ? 0.0f : o[a + i]) + y[i] * self->level;
            }
    }
}

_NT_DRAM_SECTION
int withUnit (char* buff, int len, const char* unit)
{
    while (*unit)
        buff[len++] = *unit++;
    buff[len] = 0;
    return len;
}

_NT_DRAM_SECTION
int parameterString (_NT_algorithm* base, int p, int v, char* buff)
{
    if (p == kPreset)
        return ((CrunchrNt*)base)->presets.text (buff, v, kPresets, kNumPresets);
    if (p != kSplitLow && p != kSplitHigh)
        return 0;
    const float hz = (float)nt::exp2d (log2HzAt (v));
    return hz < 999.5f ? withUnit (buff, NT_intToString (buff, (int)(hz + 0.5f)), " Hz") : withUnit (buff, NT_floatToString (buff, hz * 0.001f, 2), " kHz");
}

// The display: the bands between their splits, each with its Level (a line) and its peak after it (a bar); on the right
// the sum's. The line across is the clipper's ceiling: what rises over it is lit, and crunches.
_NT_DRAM_SECTION
bool draw (_NT_algorithm* base)
{
    auto* self = (CrunchrNt*)base;
    const nt::CrunchrEngine& engine = *self->engine;
    constexpr int kTop = 14, kBottom = 54, kZero = 34, kWidth = 224, kSumL = 234, kSumR = 253; // 1.8 dB a pixel, +36 dB at the top
    auto yAt = [&] (double db) { return std::clamp (kZero - (int)(db / 1.8 + (db < 0.0 ? -0.5 : 0.5)), kTop, kBottom); };
    auto bar = [&] (int x0, int x1, float peak) {
        if (peak < 0.016f || x1 < x0)
            return;
        const int y = yAt (6.02059991327962 * nt::log2d (peak));
        if (y < kBottom)
            NT_drawShapeI (kNT_rectangle, x0, std::max (y, kZero), x1, kBottom, 4);
        if (y < kZero)
            NT_drawShapeI (kNT_rectangle, x0, y, x1, kZero, 12);
    };
    int edge[nt::kBands + 1] = {0, 0, 0, kWidth};
    for (int i = 0; i < nt::kSplits; ++i)
        edge[i + 1] = std::clamp ((int)(nt::log2d (std::max (engine.hzNow[i], 20.0f) / nt::kFreqMin) / nt::kFreqOctaves * kWidth), 0, kWidth);
    for (int b = 0; b < nt::kBands; ++b)
        bar (edge[b] + 2, edge[b + 1] - 2, engine.bandPeak[b]);
    bar (kSumL, kSumR, engine.sumPeak);
    NT_drawShapeI (kNT_box, kSumL - 2, kTop, kSumR + 2, kBottom, 5);
    NT_drawShapeI (kNT_line, 0, kZero, kSumR, kZero, 8);
    for (int b = 0; b < nt::kBands; ++b)
    {
        const int x0 = edge[b] + 2, x1 = edge[b + 1] - 2;
        if (x1 >= x0 && engine.levelNow[b] > nt::kSilent)
            NT_drawShapeI (kNT_line, x0, yAt (engine.levelNow[b]), x1, yAt (engine.levelNow[b]), 15);
        if (b > 0)
            NT_drawShapeI (kNT_line, edge[b], kTop, edge[b], kBottom, 7);
    }
    const int potX[3] = {43, 128, 213};
    for (int i = 0; i < 3; ++i)
        NT_drawText (potX[i], 63, kParameters[potParam (*self, i)].name, 15, kNT_textCentre, kNT_textTiny);
    return false;
}

_NT_DRAM_SECTION
uint32_t hasCustomUi (_NT_algorithm*)
{
    return kNT_potL | kNT_potC | kNT_potR | kNT_potButtonL | kNT_potButtonC | kNT_potButtonR;
}

_NT_DRAM_SECTION
void customUi (_NT_algorithm* base, const _NT_uiData& data)
{
    auto* self = (CrunchrNt*)base;
    const uint32_t pressed = data.controls & ~data.lastButtons;
    if (pressed & (kNT_potButtonL | kNT_potButtonC | kNT_potButtonR))
    {
        self->bank = pressed & kNT_potButtonR   ? kBankSplits
                     : pressed & kNT_potButtonL ? kBankLevels
                                                : (self->bank == kBankDrives ? kBankMixes : kBankDrives);
        NT_requestSetupUi (); // (the pots pick the new bank's values up softly)
        return;
    }
    const uint16_t moved[3] = {kNT_potL, kNT_potC, kNT_potR};
    for (int i = 0; i < 3; ++i)
        if (data.controls & moved[i])
        {
            const int p = potParam (*self, i);
            const _NT_parameter& d = kParameters[p];
            int v = d.min + (int)(data.pots[i] * (float)(d.max - d.min) + 0.5f);
            const int detent = (d.max - d.min) / 70;
            if (d.min < 0 && v >= -detent && v <= detent)
                v = 0; // (a small detent at 0)
            NT_setParameterFromUi (NT_algorithmIndex (self), p + NT_parameterOffset (), v);
        }
}

_NT_DRAM_SECTION
void setupUi (_NT_algorithm* base, _NT_float3& pots)
{
    auto* self = (CrunchrNt*)base;
    for (int i = 0; i < 3; ++i)
    {
        const int p = potParam (*self, i);
        const _NT_parameter& d = kParameters[p];
        pots[i] = (float)(self->v[p] - d.min) / (float)(d.max - d.min);
    }
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR ('B', 'f', 'C', 'r'),
    .name = "crunchr",
    .description = "Three bands of tape saturation into one soft clipper",
    .numSpecifications = 0,
    .specifications = nullptr,
    .calculateStaticRequirements = nullptr,
    .initialise = nullptr,
    .calculateRequirements = calculateRequirements,
    .construct = construct,
    .parameterChanged = parameterChanged,
    .step = step,
    .draw = draw,
    .midiRealtime = nullptr,
    .midiMessage = nullptr,
    .tags = kNT_tagEffect,
    .hasCustomUi = hasCustomUi,
    .customUi = customUi,
    .setupUi = setupUi,
    .serialise = nullptr,
    .deserialise = nullptr,
    .midiSysEx = nullptr,
    .parameterUiPrefix = nullptr,
    .parameterString = parameterString,
    .stringParameterBuffer = nullptr,
    .audioWorkerStackSize = 0,
    .serialiseParameters = nullptr,
    .deserialiseParameters = nullptr,
};

} // namespace

_NT_DRAM_SECTION
uintptr_t pluginEntry (_NT_selector selector, uint32_t data)
{
    switch (selector)
    {
        case kNT_selector_version: return kApiVersion;
        case kNT_selector_numFactories: return 1;
        case kNT_selector_factoryInfo: return data == 0 ? (uintptr_t)&kFactory : 0;
    }
    return 0;
}
