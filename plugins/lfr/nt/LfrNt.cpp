// lfr, a disting NT plug-in (the C++ API of github.com/expertsleepersltd/distingNT_API). See README.md.
#include "LfrEngine.h"

#include "tapr/nt/NtPresets.h"

#include <distingnt/api.h>

#include <new>

namespace {

namespace nt = lfr::nt;

// The firmware refuses a plug-in built for a newer API than its own: 13 is firmware 1.15 (as tapr's).
constexpr uintptr_t kApiVersion = kNT_apiVersion13;

// Indices are saved in presets: only ever append.
enum
{
    kRateCv, // (first: a preset's settings end at parameter 0)
    kAmplitudeCv,
    kOffsetCv,
    kOut, // kLfos of an output and its mode
    kRate = kOut + 2 * nt::kLfos,
    kSpread,
    kSlew,
    kAmplitude,
    kOffset,
    kPreset,
    kNumParams
};

#define P(n, lo, hi, d, u, s, e) {.name = n, .min = lo, .max = hi, .def = d, .unit = u, .scaling = s, .enumStrings = e},

// What the Preset menu loads (its number is not saved, so the list can change). The inputs and outputs are left alone.
const tapr::nt::Preset kPresets[] = {
    {"Default", {}},
    {"Slow Drift", {{kRate, 200}, {kSpread, 40}}}, // (0.05 Hz)
    {"Small Wander", {{kRate, 380}, {kAmplitude, 10}}},
    {"Glide and Hold", {{kSlew, 40}}},
    {"Steps", {{kSlew, 0}}},
    {"0 to 5 V", {{kAmplitude, 25}, {kOffset, 25}}},
    {"0 to 10 V", {{kOffset, 50}}},
    {"Far Apart", {{kSpread, 100}}},
    {"Restless", {{kRate, 700}, {kSpread, 50}, {kAmplitude, 30}}}, // (2 Hz)
};
constexpr int kNumPresets = ARRAY_SIZE (kPresets);
constexpr bool presetCovers (int p) { return p >= kRate && p <= kOffset; }

#define LFO_OUT(n, bus) NT_PARAMETER_CV_OUTPUT_WITH_MODE ("LFO " n " output", 0, bus)
const _NT_parameter kParameters[] = {
    NT_PARAMETER_CV_INPUT ("Rate CV", 0, 0)
    NT_PARAMETER_CV_INPUT ("Amplitude CV", 0, 0)
    NT_PARAMETER_CV_INPUT ("Offset CV", 0, 0)
    // (the first two are off: outputs 1 and 2 are where the other plug-ins play)
    LFO_OUT ("1", 0) LFO_OUT ("2", 0) LFO_OUT ("3", 15) LFO_OUT ("4", 16) LFO_OUT ("5", 17) LFO_OUT ("6", 18)
    P ("Rate", 0, 1000, 446, kNT_unitHasStrings, kNT_scalingNone, nullptr) // 0.3 Hz
    P ("Spread", 0, 100, 20, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Slew", 0, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Amplitude", 0, 100, 50, kNT_unitVolts, kNT_scaling10, nullptr) // up and down
    P ("Offset", -100, 100, 0, kNT_unitVolts, kNT_scaling10, nullptr)
    PRESET_PARAMETER (kNumPresets)
};
static_assert (ARRAY_SIZE (kParameters) == kNumParams, "one definition for each index");

const uint8_t kPagePreset[] = {kPreset};
const uint8_t kPageLfos[] = {kRate, kAmplitude, kOffset, kSpread, kSlew};
const uint8_t kPageCv[] = {kRateCv, kAmplitudeCv, kOffsetCv};
#define OUT_ROW(i) kOut + 2 * i, kOut + 2 * i + 1
const uint8_t kPageRouting[] = {OUT_ROW (0), OUT_ROW (1), OUT_ROW (2), OUT_ROW (3), OUT_ROW (4), OUT_ROW (5)};
#define PAGE(n, p) {.name = n, .numParams = ARRAY_SIZE (p), .group = 0, .unused = {}, .params = p},
const _NT_parameterPage kPages[] = {PAGE ("Presets", kPagePreset) PAGE ("LFOs", kPageLfos) PAGE ("CV", kPageCv) PAGE ("Routing", kPageRouting)};
const _NT_parameterPages kParameterPages = {.numPages = ARRAY_SIZE (kPages), .pages = kPages};

struct LfrNt : _NT_algorithm
{
    explicit LfrNt (nt::LfrEngine* e) : engine (e) {}
    nt::LfrEngine* engine; // in the fast (DTC) memory
    uint8_t bank = 0;
    tapr::nt::PresetMenu presets;
};
using Plugin = LfrNt; // (for the tests and the simulation)

// The pots' banks: press any pot for the other.
constexpr uint8_t kBanks[2][3] = {{kRate, kAmplitude, kOffset}, {kSpread, kSlew, kOffset}};
int potParam (const LfrNt& self, int i) { return kBanks[self.bank][i]; }
[[maybe_unused]] inline float levellerGain (const LfrNt&) { return 1.0f; } // (for the simulation: there is none to show)

_NT_DRAM_SECTION
void calculateRequirements (_NT_algorithmRequirements& req, const int32_t*)
{
    req.numParameters = kNumParams;
    req.sram = sizeof (LfrNt);
    req.dram = 0;
    req.dtc = sizeof (nt::LfrEngine);
    req.itc = 0;
}

_NT_DRAM_SECTION
_NT_algorithm* construct (const _NT_algorithmMemoryPtrs& ptrs, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* self = new (ptrs.sram) LfrNt (new (ptrs.dtc) nt::LfrEngine);
    self->parameters = kParameters;
    self->parameterPages = &kParameterPages;
    return self;
}

void parameterChanged (_NT_algorithm* base, int p)
{
    auto* self = (LfrNt*)base;
    nt::Controls& c = self->engine->c;
    const int v = self->v[p];
    switch (p)
    {
        case kRate: c.rateHz = nt::rateAt (v); break;
        case kSpread: c.spread = v * 0.01f; break;
        case kSlew: c.slew = v * 0.01f; break;
        case kAmplitude: c.amplitude = v * 0.1f; break;
        case kOffset: c.offset = v * 0.1f; break;
        case kPreset: self->presets.choose (v, kNumPresets); break;
        default: break;
    }
}

void step (_NT_algorithm* base, float* busFrames, int numFramesBy4)
{
    auto* self = (LfrNt*)base;
    nt::LfrEngine& engine = *self->engine;
    constexpr int kChunk = nt::LfrEngine::kChunk;
    self->presets.step (self, kParameters, kNumParams, kPreset, kPresets, presetCovers);

    const int n = numFramesBy4 * 4;
    auto bus = [&] (int p) -> float* { return self->v[p] > 0 ? busFrames + (self->v[p] - 1) * n : nullptr; };
    for (int a = 0; a < n; a += kChunk)
    {
        const int m = std::min (kChunk, n - a);
        // the CV inputs' means (before the outputs, which may share a bus, are written)
        float cv[3] {};
        for (int k = 0; k < 3; ++k)
            if (const float* x = bus (kRateCv + k))
            {
                float sum = 0.0f;
                for (int i = 0; i < m; ++i)
                    sum += x[a + i];
                const float volts = sum / (float)m;
                cv[k] = volts > -20.0f && volts < 20.0f ? volts : 0.0f; // (not a NaN)
            }
        engine.mod.octaves = cv[0];
        engine.mod.amplitude = cv[1];
        engine.mod.offset = cv[2];
        float y[nt::kLfos][kChunk];
        engine.chunk (y, m, NT_globals.sampleRate);
        for (int l = 0; l < nt::kLfos; ++l)
            if (float* o = bus (kOut + 2 * l))
            {
                const bool replace = self->v[kOut + 2 * l + 1] != 0;
                for (int i = 0; i < m; ++i)
                    o[a + i] = (replace ? 0.0f : o[a + i]) + y[l][i];
            }
    }
}

_NT_DRAM_SECTION
int parameterString (_NT_algorithm* base, int p, int v, char* buff)
{
    if (p == kPreset)
        return ((LfrNt*)base)->presets.text (buff, v, kPresets, kNumPresets);
    if (p != kRate)
        return 0;
    const float hz = (float)nt::rateAt (v);
    int len = NT_floatToString (buff, hz, hz < 0.0995f ? 3 : hz < 9.95f ? 2 : 1);
    for (const char* s = " Hz"; *s;)
        buff[len++] = *s++;
    buff[len] = 0;
    return len;
}

// The display: the last few cycles of each LFO that has an output, -10 to 10 V, its number and where it is now.
_NT_DRAM_SECTION
bool draw (_NT_algorithm* base)
{
    auto* self = (LfrNt*)base;
    const nt::LfrEngine& e = *self->engine;
    constexpr int kMiddle = 34, kHalf = 20, kPoints = nt::LfrEngine::kPoints;
    static const char* const kNumbers[nt::kLfos] = {"1", "2", "3", "4", "5", "6"};
    auto height = [] (float volts) { return kMiddle - (int)(volts * (float)kHalf / nt::kMostVolts + (volts < 0.0f ? -0.5f : 0.5f)); };
    int used = 0, lane = 0;
    for (int l = 0; l < nt::kLfos; ++l)
        used += self->v[kOut + 2 * l] > 0;
    if (!used)
        NT_drawText (128, kMiddle, "No outputs chosen", 8, kNT_textCentre, kNT_textTiny);
    for (int l = 0; l < nt::kLfos; ++l)
    {
        if (self->v[kOut + 2 * l] <= 0)
            continue;
        const int left = 256 * lane / used, width = 256 / used - 5;
        ++lane;
        NT_drawShapeI (kNT_line, left, kMiddle, left + width, kMiddle, 2);
        int lastX = 0, lastY = 0;
        for (int i = 0; i < kPoints; ++i)
        {
            const int at = e.oldest + i < kPoints ? e.oldest + i : e.oldest + i - kPoints;
            const int x = left + width * i / (kPoints - 1), y = height ((float)e.trace[l][at] * (1.0f / 12.0f));
            if (i)
                NT_drawShapeI (kNT_line, lastX, lastY, x, y, 8);
            lastX = x;
            lastY = y;
        }
        const int y = height (e.now[l]);
        NT_drawShapeI (kNT_rectangle, left + width - 2, y - 1, left + width, y + 1, 15);
        NT_drawText (left, 54, kNumbers[l], 6, kNT_textLeft, kNT_textTiny);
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
    auto* self = (LfrNt*)base;
    const uint32_t pressed = data.controls & ~data.lastButtons;
    if (pressed & (kNT_potButtonL | kNT_potButtonC | kNT_potButtonR))
    {
        self->bank ^= 1;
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
    auto* self = (LfrNt*)base;
    for (int i = 0; i < 3; ++i)
    {
        const int p = potParam (*self, i);
        const _NT_parameter& d = kParameters[p];
        pots[i] = (float)(self->v[p] - d.min) / (float)(d.max - d.min);
    }
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR ('B', 'f', 'L', 'r'),
    .name = "lfr",
    .description = "Six random LFOs, each at its own rate",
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
    .tags = kNT_tagUtility,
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
