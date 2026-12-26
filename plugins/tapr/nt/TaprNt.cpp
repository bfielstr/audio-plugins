// tapr as a disting NT plug-in (the C++ API of github.com/expertsleepersltd/distingNT_API). See README.md.
#include "NtEngine.h"

#include "tapr/nt/NtPresets.h"

#include <distingnt/api.h>

#include <new>

namespace {

namespace cut = tapr::cut;
namespace tape = sweepr::tape;
namespace nt = tapr::nt;

// The firmware refuses a plug-in built for a newer API than its own. 13 (firmware 1.15) is the first with all
// 64 busses and has everything used here; the header's current version may be ahead of any released firmware.
constexpr uintptr_t kApiVersion = kNT_apiVersion13;

// Indices are saved in presets: only ever append.
enum
{
    kInL,
    kInR,
    kOutL,
    kOutLMode,
    kOutR,
    kOutRMode,
    kDrive,
    kSpeed,
    kComp,
    kCompPlace,
    kTapeOn,
    kLo,
    kMid,
    kHi,
    kLoFreq,
    kMidFreq,
    kHiFreq,
    kCutPlace,
    kCutOn,
    kMix,
    kOutput,
    kSoftClip,
    kHardClip,
    kLevel,
    kPreset,
    kNumParams
};

const char* const kPlaces[] = {"Pre", "Post", nullptr};
const char* const kOffOn[] = {"Off", "On", nullptr};

constexpr int kFreqSteps = 1000; // the frequencies are log: 0 .. 1000 over each band's range
constexpr double kFreqOctaves[cut::kBands] = {4.90689059560852, 5.32192809488736, 3.73696559416621}; // log2 (max / min)

float freqAt (int band, int v) { return (float)(cut::kFreqMin[band] * nt::exp2d (kFreqOctaves[band] * v / kFreqSteps)); }

#define TAPR_PARAM(n, lo, hi, d, u, s, e) {.name = n, .min = lo, .max = hi, .def = d, .unit = u, .scaling = s, .enumStrings = e},

// What the Preset menu loads (its number is not saved, so the list can change). Routing, the CV inputs, the clock and the
// levels a patch is set up for are left alone.
const tapr::nt::Preset kPresets[] = {
    {"Default", {}},
    {"Hot Tape", {{kDrive, 950}, {kComp, 150}, {kSpeed, 900}}},
    {"Soft Tape", {{kDrive, 550}, {kComp, 800}, {kSpeed, 550}}},
    {"Square Clip", {{kDrive, 1000}, {kComp, 0}, {kSpeed, 1000}, {kMix, 500}}},
    {"Bus Glue", {{kDrive, 450}, {kComp, 600}, {kCompPlace, 1}, {kMix, 400}, {kOutput, -10}}},
    {"Warm Body", {{kLo, 60}, {kHi, -60}}},
    {"Mid Grit", {{kMid, 90}, {kLo, -40}, {kCutPlace, 0}, {kDrive, 700}}},
    {"Telephone", {{kLo, -180}, {kMid, 80}, {kHi, -120}, {kSpeed, 350}, {kDrive, 850}, {kOutput, 0}}},
};
constexpr int kNumPresets = ARRAY_SIZE (kPresets);
constexpr bool presetCovers (int p) { return p >= kDrive && p < kLevel; }

const _NT_parameter kParameters[] = {
    NT_PARAMETER_AUDIO_INPUT ("Left input", 1, 1)
    NT_PARAMETER_AUDIO_INPUT ("Right input", 0, 2)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Left output", 1, 13)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Right output", 0, 14)
    TAPR_PARAM ("Drive", 0, 2000, 750, kNT_unitPercent, kNT_scaling10, nullptr)
    TAPR_PARAM ("Speed", 0, 1000, 800, kNT_unitPercent, kNT_scaling10, nullptr)
    TAPR_PARAM ("Compression", 0, 1000, 350, kNT_unitPercent, kNT_scaling10, nullptr)
    TAPR_PARAM ("Comp", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kPlaces)
    TAPR_PARAM ("Tape", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn)
    TAPR_PARAM ("Lo", -180, 180, 0, kNT_unitDb, kNT_scaling10, nullptr)
    TAPR_PARAM ("Mid", -180, 180, 0, kNT_unitDb, kNT_scaling10, nullptr)
    TAPR_PARAM ("Hi", -180, 180, 0, kNT_unitDb, kNT_scaling10, nullptr)
    TAPR_PARAM ("Lo Freq", 0, kFreqSteps, 542, kNT_unitHasStrings, kNT_scalingNone, nullptr)
    TAPR_PARAM ("Mid Freq", 0, kFreqSteps, 510, kNT_unitHasStrings, kNT_scalingNone, nullptr)
    TAPR_PARAM ("Hi Freq", 0, kFreqSteps, 726, kNT_unitHasStrings, kNT_scalingNone, nullptr)
    TAPR_PARAM ("Place", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kPlaces)
    TAPR_PARAM ("Cut", 0, 1, 1, kNT_unitEnum, kNT_scalingNone, kOffOn)
    TAPR_PARAM ("Mix", 0, 1000, 1000, kNT_unitPercent, kNT_scaling10, nullptr)
    TAPR_PARAM ("Output", -240, 120, -44, kNT_unitDb, kNT_scaling10, nullptr)
    TAPR_PARAM ("Soft Clip", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    TAPR_PARAM ("Hard Clip", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    TAPR_PARAM ("0 dB level", 10, 100, 50, kNT_unitVolts, kNT_scaling10, nullptr)
    PRESET_PARAMETER (kNumPresets)
};
static_assert (ARRAY_SIZE (kParameters) == kNumParams, "one definition for each index");

const uint8_t kPresetPage[] = {kPreset};
const uint8_t kTapePage[] = {kDrive, kSpeed, kComp, kCompPlace, kTapeOn};
const uint8_t kCutPage[] = {kLo, kMid, kHi, kLoFreq, kMidFreq, kHiFreq, kCutPlace, kCutOn};
const uint8_t kOutputPage[] = {kMix, kOutput, kSoftClip, kHardClip, kLevel};
const uint8_t kRoutingPage[] = {kInL, kInR, kOutL, kOutLMode, kOutR, kOutRMode};
const _NT_parameterPage kPages[] = {
    {.name = "Presets", .numParams = ARRAY_SIZE (kPresetPage), .group = 0, .unused = {}, .params = kPresetPage},
    {.name = "Tape", .numParams = ARRAY_SIZE (kTapePage), .group = 0, .unused = {}, .params = kTapePage},
    {.name = "Cut", .numParams = ARRAY_SIZE (kCutPage), .group = 0, .unused = {}, .params = kCutPage},
    {.name = "Output", .numParams = ARRAY_SIZE (kOutputPage), .group = 0, .unused = {}, .params = kOutputPage},
    {.name = "Routing", .numParams = ARRAY_SIZE (kRoutingPage), .group = 0, .unused = {}, .params = kRoutingPage},
};
const _NT_parameterPages kParameterPages = {.numPages = ARRAY_SIZE (kPages), .pages = kPages};

// the three pots: the tape's controls, or (after a press on any of them) the Cut's
const uint8_t kPots[2][3] = {{kDrive, kSpeed, kComp}, {kLo, kMid, kHi}};
const char* const kPotNames[2][3] = {{"Drive", "Speed", "Comp"}, {"Lo", "Mid", "Hi"}};

struct TaprNt : _NT_algorithm
{
    explicit TaprNt (nt::Engine* e) : engine (e) {}
    nt::Engine* engine; // in the fast (DTC) memory
    float level = 5.0f, invLevel = 0.2f; // volts at 0 dBFS
    float shownPeak = 0.0f;
    uint8_t bank = 0;
    tapr::nt::PresetMenu presets;
};
using Plugin = TaprNt; // (for the tests and the simulation)
inline int potParam (const TaprNt& self, int i) { return kPots[self.bank][i]; }
inline float levellerGain (const TaprNt& self) { return self.engine->levelNow; }

_NT_DRAM_SECTION
void calculateRequirements (_NT_algorithmRequirements& req, const int32_t*)
{
    req.numParameters = kNumParams;
    req.sram = sizeof (TaprNt);
    req.dram = 0;
    req.dtc = sizeof (nt::Engine);
    req.itc = 0;
}

_NT_DRAM_SECTION
_NT_algorithm* construct (const _NT_algorithmMemoryPtrs& ptrs, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* engine = new (ptrs.dtc) nt::Engine ();
    engine->prepare (NT_globals.sampleRate);
    auto* self = new (ptrs.sram) TaprNt (engine);
    self->parameters = kParameters;
    self->parameterPages = &kParameterPages;
    return self;
}

void parameterChanged (_NT_algorithm* base, int p)
{
    auto* self = (TaprNt*)base;
    nt::Controls& c = self->engine->c;
    const int v = self->v[p];
    switch (p)
    {
        case kDrive: c.drive = v * 0.001f; break;
        case kSpeed: c.speed = v * 0.001f; break;
        case kComp: c.comp = v * 0.001f; break;
        case kCompPlace: c.compPost = v != 0; break;
        case kTapeOn: c.tapeOn = v != 0; break;
        case kLo:
        case kMid:
        case kHi: c.cutDb[p - kLo] = v * 0.1f; break;
        case kLoFreq:
        case kMidFreq:
        case kHiFreq: c.cutHz[p - kLoFreq] = freqAt (p - kLoFreq, v); break;
        case kCutPlace: c.cutPost = v != 0; break;
        case kCutOn: c.cutOn = v != 0; break;
        case kMix: c.mix = v * 0.001f; break;
        case kOutput: c.outputDb = v * 0.1f; break;
        case kSoftClip: c.softClip = v != 0; break;
        case kHardClip: c.hardClip = v != 0; break;
        case kLevel:
            self->level = v * 0.1f;
            self->invLevel = 1.0f / self->level;
            break;
        case kPreset: self->presets.choose (v, kNumPresets); break;
        default: break;
    }
}

void step (_NT_algorithm* base, float* busFrames, int numFramesBy4)
{
    auto* self = (TaprNt*)base;
    nt::Engine& engine = *self->engine;
    if (engine.sampleRate () != (double)NT_globals.sampleRate)
        engine.prepare (NT_globals.sampleRate);
    self->presets.step (self, kParameters, kNumParams, kPreset, kPresets, presetCovers);

    const int n = numFramesBy4 * 4;
    auto bus = [&] (int p) -> float* { return self->v[p] > 0 ? busFrames + (self->v[p] - 1) * n : nullptr; };
    const float *inL = bus (kInL), *inR = bus (kInR);
    float* const outs[2] = {bus (kOutL), bus (kOutR)};
    const bool replace[2] = {self->v[kOutLMode] != 0, self->v[kOutRMode] != 0};

    for (int a = 0; a < n; a += nt::Engine::kChunk)
    {
        const int m = std::min (nt::Engine::kChunk, n - a);
        float x[2][nt::Engine::kChunk];
        for (int i = 0; i < m; ++i)
            x[0][i] = inL[a + i] * self->invLevel;
        if (inR)
            for (int i = 0; i < m; ++i)
                x[1][i] = inR[a + i] * self->invLevel;
        engine.chunk (x[0], inR ? x[1] : nullptr, x[0], x[1], m);
        for (int k = 0; k < 2; ++k)
        {
            if (!outs[k])
                continue;
            const float* y = x[inR ? k : 0]; // mono in: the same on both outputs
            float* o = outs[k] + a;
            if (replace[k])
                for (int i = 0; i < m; ++i)
                    o[i] = y[i] * self->level;
            else
                for (int i = 0; i < m; ++i)
                    o[i] += y[i] * self->level;
        }
    }
}

_NT_DRAM_SECTION
int parameterString (_NT_algorithm* base, int p, int v, char* buff)
{
    if (p == kPreset)
        return ((TaprNt*)base)->presets.text (buff, v, kPresets, kNumPresets);
    if (p < kLoFreq || p > kHiFreq)
        return 0;
    const float hz = freqAt (p - kLoFreq, v);
    int len = hz < 1000.0f ? NT_intToString (buff, (int)(hz + 0.5f)) : NT_floatToString (buff, hz * 0.001f, 2);
    for (const char* s = hz < 1000.0f ? " Hz" : " kHz"; *s; ++s)
        buff[len++] = *s;
    buff[len] = 0;
    return len;
}

// The display: the response of Speed's shelf and the Cut bells, the tape's curve with the level reaching it, the
// leveller's gain, and what the pots do.
_NT_DRAM_SECTION
bool draw (_NT_algorithm* base)
{
    auto* self = (TaprNt*)base;
    nt::Engine& engine = *self->engine;
    const nt::Controls& c = engine.c;
    const double sr = engine.sampleRate ();
    constexpr int kTop = 16, kBottom = 54;

    // the response: 20 Hz to 20 kHz over 150 pixels, +20 to -37 dB
    constexpr int kWidth = 150, kStep = 3;
    constexpr double kDbPixel = 1.5, kDbTop = 20.0;
    const int zero = kTop + (int)(kDbTop / kDbPixel);
    NT_drawShapeI (kNT_line, 0, zero, kWidth, zero, 3);
    const tape::Shelf shelf = nt::shelfAt (c.speed);
    const double shelfG = nt::tand (nt::kPi * std::min (shelf.corner, 0.45 * sr) / sr), high = nt::dbToGain (shelf.gainDb);
    nt::Bell bells[cut::kBands];
    for (int b = 0; b < cut::kBands; ++b)
        bells[b] = nt::bellAt (c.cutHz[b], c.cutDb[b], sr);
    int last = 0;
    for (int px = 0; px <= kWidth; px += kStep)
    {
        const double hz = 20.0 * nt::exp2d (9.96578428466209 * px / kWidth);
        const double t = nt::tand (nt::kPi * std::min (hz, 0.49 * sr) / sr);
        double power = 1.0;
        if (c.tapeOn)
        {
            const double s = t / shelfG, s2 = s * s, n1 = 1.0 - high * s2, d1 = 1.0 - s2;
            power *= (n1 * n1 + shelf.b1 * shelf.b1 * s2) / (d1 * d1 + shelf.a1 * shelf.a1 * s2);
        }
        if (c.cutOn)
            for (const auto& b : bells)
            {
                const double s = t / b.g, s2 = s * s, d = (1.0 - s2) * (1.0 - s2);
                power *= (d + b.zeroDamp * b.zeroDamp * s2) / (d + b.poleDamp * b.poleDamp * s2);
            }
        const double db = 3.01029995663981 * nt::log2d (std::max (power, 1e-12));
        const int y = std::clamp (kTop + (int)((kDbTop - db) / kDbPixel + 0.5), kTop, kBottom);
        if (px > 0)
            NT_drawShapeI (kNT_line, px - kStep, last, px, y, 15);
        last = y;
    }

    // the curve (from 0 to three times where it goes flat) and the level reaching it
    constexpr int kCurveX = 164, kCurveW = 60;
    const int colour = c.tapeOn ? 12 : 4;
    auto curveY = [&] (double u) { // u: 1 where the curve goes flat
        double s = 1.0, co;
        if (u < 1.0)
            nt::sinCos (u * nt::kPi * 0.5, s, co);
        return kBottom - (int)(s * (kBottom - kTop - 4) + 0.5);
    };
    last = curveY (0.0);
    for (int px = 4; px <= kCurveW; px += 4)
    {
        const int y = curveY (3.0 * px / kCurveW);
        NT_drawShapeI (kNT_line, kCurveX + px - 4, last, kCurveX + px, y, colour);
        last = y;
    }
    self->shownPeak = std::max (engine.peak, self->shownPeak * 0.85f);
    engine.peak = 0.0f;
    if (c.tapeOn)
    {
        const double u = std::min (3.0, self->shownPeak / (tape::kClip * nt::kPi * 0.5));
        const int x = kCurveX + (int)(u * kCurveW / 3.0), y = curveY (u);
        NT_drawShapeI (kNT_rectangle, x - 1, y - 1, x + 1, y + 1, 15);
    }

    // the leveller's gain, down from the top: 2 dB a pixel (at the defaults a 5 V signal is held about 35 dB down)
    const double down = c.tapeOn ? -3.01029995663981 * nt::log2d (std::max (engine.levelNow, 1e-6f)) : 0.0;
    NT_drawShapeI (kNT_box, 236, kTop, 242, kBottom, 4);
    const int bar = std::clamp ((int)(down + 0.5), 0, kBottom - kTop);
    if (bar > 0)
        NT_drawShapeI (kNT_rectangle, 236, kTop, 242, kTop + bar, 12);

    const int potX[3] = {43, 128, 213};
    for (int i = 0; i < 3; ++i)
        NT_drawText (potX[i], 63, kPotNames[self->bank][i], 15, kNT_textCentre, kNT_textTiny);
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
    auto* self = (TaprNt*)base;
    constexpr uint16_t kPress = kNT_potButtonL | kNT_potButtonC | kNT_potButtonR;
    if (data.controls & ~data.lastButtons & kPress)
    {
        self->bank ^= 1;
        NT_requestSetupUi (); // (the pots pick the other bank's values up softly)
        return;
    }
    const uint16_t moved[3] = {kNT_potL, kNT_potC, kNT_potR};
    for (int i = 0; i < 3; ++i)
        if (data.controls & moved[i])
        {
            const int p = potParam (*self, i);
            const _NT_parameter& d = kParameters[p];
            int v = d.min + (int)(data.pots[i] * (float)(d.max - d.min) + 0.5f);
            if (self->bank == 1 && v > -5 && v < 5)
                v = 0; // (a small detent at 0 dB)
            NT_setParameterFromUi (NT_algorithmIndex (self), p + NT_parameterOffset (), v);
        }
}

_NT_DRAM_SECTION
void setupUi (_NT_algorithm* base, _NT_float3& pots)
{
    auto* self = (TaprNt*)base;
    for (int i = 0; i < 3; ++i)
    {
        const int p = potParam (*self, i);
        const _NT_parameter& d = kParameters[p];
        pots[i] = (float)(self->v[p] - d.min) / (float)(d.max - d.min);
    }
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR ('B', 'f', 'T', 'p'),
    .name = "tapr",
    .description = "Tape saturator with a leveller and a three-band EQ",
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
    .tags = kNT_tagEffect | kNT_tagFilterEQ,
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
