// voidr, a disting NT plug-in (the C++ API of github.com/expertsleepersltd/distingNT_API). See README.md.
#include "VoidrEngine.h"

#include "tapr/nt/NtPresets.h"

#include <distingnt/api.h>

#include <new>

namespace {

namespace nt = voidr::nt;

// The firmware refuses a plug-in built for a newer API than its own: 13 is firmware 1.15 (as tapr's).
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
    kDecay,
    kGravity,
    kTone,
    kSize,
    kPredelay,
    kMix,
    kShimmer,
    kModDepth,
    kModRate,
    kOutput,
    kDamping,
    kFreeze,
    kCv, // kCvSlots of kCvFields
    kPreset = kCv + 24,
    kNumParams
};
enum
{
    kCvIn,
    kCvTo,
    kCvDepth,
    kCvFields,
    kCvSlots = 8
};
static_assert (kPreset == kCv + kCvSlots * kCvFields, "all the slots");

// Where a CV goes, and what a volt of it adds at a Depth of 100 % (saved in presets: only ever append).
enum
{
    kToOff,
    kToDecay,
    kToGravity,
    kToTone,
    kToSize,
    kToPredelay,
    kToMix,
    kToFreeze, // (a gate: over 1 V)
    kToShimmer,
    kToModDepth,
    kNumTo
};
const char* const kTo[] = {"Off", "Decay", "Gravity", "Tone", "Size", "Predelay", "Mix", "Freeze", "Shimmer", "Mod depth", nullptr};
constexpr float kPerVolt[kNumTo] = {0.0f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 0.2f, 1.0f, 0.2f, 0.2f};
const char* const kOffOn[] = {"Off", "On", nullptr};

constexpr int kRateSteps = 700; // 0.05 to 6.4 Hz, a hundred to the octave
double rateHz (int v) { return 0.05 * nt::exp2d (v * 0.01); }

#define P(n, lo, hi, d, u, s, e) {.name = n, .min = lo, .max = hi, .def = d, .unit = u, .scaling = s, .enumStrings = e},
#define CV_SLOT(n, bus, to)                                                 \
    NT_PARAMETER_CV_INPUT (n " input", 0, bus)                              \
    P (n " to", 0, kNumTo - 1, to, kNT_unitEnum, kNT_scalingNone, kTo)      \
    P (n " depth", -100, 100, 100, kNT_unitPercent, kNT_scalingNone, nullptr)

// What the Preset menu loads (its number is not saved, so the list can change). Routing, the CV inputs, the clock and the
// levels a patch is set up for are left alone.
const tapr::nt::Preset kPresets[] = {
    {"Default", {}},
    {"Falling In", {{kDecay, 800}, {kGravity, -100}, {kSize, 1000}, {kTone, -20}}},
    {"Backwards", {{kDecay, 150}, {kGravity, -100}, {kSize, 700}, {kDamping, 0}}},
    {"Wall", {{kDecay, 200}, {kGravity, 0}, {kSize, 850}}},
    {"Hall", {{kDecay, 420}, {kGravity, 100}, {kSize, 500}, {kDamping, 50}, {kMix, 35}}},
    {"Small Metal", {{kDecay, 450}, {kGravity, 100}, {kSize, 0}, {kDamping, 0}, {kMix, 40}}},
    {"Dark Matter", {{kDecay, 860}, {kGravity, -30}, {kTone, -55}, {kSize, 1000}, {kMix, 60}}},
    {"Thin Air", {{kDecay, 800}, {kGravity, 20}, {kTone, 45}, {kSize, 900}, {kDamping, 10}}},
    {"Shimmer Up", {{kDecay, 780}, {kGravity, 20}, {kSize, 800}, {kShimmer, 60}, {kDamping, 30}}},
    {"Shimmer Down", {{kDecay, 780}, {kGravity, -30}, {kSize, 900}, {kShimmer, -60}, {kDamping, 20}}},
    {"Rising Choir", {{kDecay, 880}, {kGravity, -100}, {kTone, 10}, {kSize, 1000}, {kShimmer, 100}, {kMix, 60}}},
    {"Seasick", {{kDecay, 720}, {kGravity, 0}, {kSize, 800}, {kModDepth, 70}, {kModRate, 300}}},
    {"Never Ends", {{kDecay, 1000}, {kGravity, -50}, {kSize, 1000}, {kDamping, 50}}},
};
constexpr int kNumPresets = ARRAY_SIZE (kPresets);
constexpr bool presetCovers (int p) { return p >= kDecay && p <= kFreeze; }

const _NT_parameter kParameters[] = {
    NT_PARAMETER_AUDIO_INPUT ("Left input", 1, 1)
    NT_PARAMETER_AUDIO_INPUT ("Right input", 0, 2)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Left output", 0, 13)
    NT_PARAMETER_AUDIO_OUTPUT_WITH_MODE ("Right output", 0, 14)
    P ("Decay", 0, 1000, 600, kNT_unitHasStrings, kNT_scalingNone, nullptr)
    P ("Gravity", -100, 100, 40, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Tone", -100, 100, 0, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Size", 0, 1000, 650, kNT_unitPercent, kNT_scaling10, nullptr)
    P ("Predelay", 0, 1000, 0, kNT_unitMs, kNT_scalingNone, nullptr)
    P ("Mix", 0, 100, 50, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Shimmer", -100, 100, 0, kNT_unitPercent, kNT_scalingNone, nullptr) // an octave down .. an octave up
    P ("Mod depth", 0, 100, 0, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Mod rate", 0, kRateSteps, 332, kNT_unitHasStrings, kNT_scalingNone, nullptr) // 0.5 Hz
    P ("Output", -240, 120, 0, kNT_unitDb, kNT_scaling10, nullptr)
    P ("Damping", 0, 100, 35, kNT_unitPercent, kNT_scalingNone, nullptr)
    P ("Freeze", 0, 1, 0, kNT_unitEnum, kNT_scalingNone, kOffOn)
    CV_SLOT ("CV 1", 5, kToDecay)
    CV_SLOT ("CV 2", 6, kToGravity)
    CV_SLOT ("CV 3", 7, kToTone)
    CV_SLOT ("CV 4", 8, kToSize)
    CV_SLOT ("CV 5", 9, kToPredelay)
    CV_SLOT ("CV 6", 10, kToMix)
    CV_SLOT ("CV 7", 11, kToFreeze)
    CV_SLOT ("CV 8", 12, kToShimmer)
    PRESET_PARAMETER (kNumPresets)
};
static_assert (ARRAY_SIZE (kParameters) == kNumParams, "one definition for each index");

const uint8_t kPageReverb[] = {kDecay, kGravity, kTone, kSize, kPredelay, kMix, kShimmer, kFreeze};
const uint8_t kPageMore[] = {kDamping, kModDepth, kModRate, kOutput};
#define CV_ROW(i) kCv + 3 * i, kCv + 3 * i + 1, kCv + 3 * i + 2
const uint8_t kPageCv[] = {CV_ROW (0), CV_ROW (1), CV_ROW (2), CV_ROW (3), CV_ROW (4), CV_ROW (5), CV_ROW (6), CV_ROW (7)};
const uint8_t kPageRouting[] = {kInL, kInR, kOutL, kOutLMode, kOutR, kOutRMode};
const uint8_t kPagePreset[] = {kPreset};
#define PAGE(n, p) {.name = n, .numParams = ARRAY_SIZE (p), .group = 0, .unused = {}, .params = p},
const _NT_parameterPage kPages[] = {PAGE ("Presets", kPagePreset) PAGE ("Reverb", kPageReverb) PAGE ("Tail", kPageMore) PAGE ("CV", kPageCv) PAGE ("Routing", kPageRouting)};
const _NT_parameterPages kParameterPages = {.numPages = ARRAY_SIZE (kPages), .pages = kPages};

struct VoidrNt : _NT_algorithm
{
    explicit VoidrNt (nt::VoidrEngine* e) : engine (e) {}
    nt::VoidrEngine* engine; // in the fast (DTC) memory; its delays are in the DRAM
    uint8_t bank = 0;
    tapr::nt::PresetMenu presets;
};
using Plugin = VoidrNt; // (for the tests and the simulation)

// The pots' banks: press the left pot for the first, the center one for the second (again: the third). The right one is Freeze.
constexpr uint8_t kBanks[3][3] = {{kDecay, kGravity, kTone}, {kSize, kPredelay, kMix}, {kShimmer, kModDepth, kOutput}};
int potParam (const VoidrNt& self, int i) { return kBanks[self.bank][i]; }
[[maybe_unused]] inline float levellerGain (const VoidrNt&) { return 1.0f; } // (for the simulation: there is none to show)

_NT_DRAM_SECTION
void calculateRequirements (_NT_algorithmRequirements& req, const int32_t*)
{
    req.numParameters = kNumParams;
    req.sram = sizeof (VoidrNt);
    req.dram = sizeof (nt::Memory);
    req.dtc = sizeof (nt::VoidrEngine);
    req.itc = 0;
}

_NT_DRAM_SECTION
_NT_algorithm* construct (const _NT_algorithmMemoryPtrs& ptrs, const _NT_algorithmRequirements&, const int32_t*)
{
    auto* engine = new (ptrs.dtc) nt::VoidrEngine ((nt::Memory*)ptrs.dram);
    engine->prepare (NT_globals.sampleRate);
    auto* self = new (ptrs.sram) VoidrNt (engine);
    self->parameters = kParameters;
    self->parameterPages = &kParameterPages;
    return self;
}

void parameterChanged (_NT_algorithm* base, int p)
{
    auto* self = (VoidrNt*)base;
    nt::Controls& c = self->engine->c;
    const int v = self->v[p];
    switch (p)
    {
        case kDecay: c.decay = v * 0.001f; break;
        case kGravity: c.gravity = v * 0.01f; break;
        case kTone: c.tone = v * 0.01f; break;
        case kSize: c.size = v * 0.001f; break;
        case kPredelay: c.predelay = v * 0.001f; break;
        case kMix: c.mix = v * 0.01f; break;
        case kShimmer: c.shimmer = v * 0.01f; break;
        case kModDepth: c.modDepth = v * 0.01f; break;
        case kModRate: c.modHz = (float)rateHz (v); break;
        case kOutput: c.outputDb = v * 0.1f; break;
        case kDamping: c.damping = v * 0.01f; break;
        case kFreeze: c.freeze = v != 0; break;
        case kPreset: self->presets.choose (v, kNumPresets); break;
        default: break;
    }
}

// the CV inputs over m samples from a: their mean, times the depth, to where each goes
inline void readCvs (VoidrNt& self, const float* const* cvs, int a, int m)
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
    mod.decay = add[kToDecay];
    mod.gravity = add[kToGravity];
    mod.tone = add[kToTone];
    mod.size = add[kToSize];
    mod.predelay = add[kToPredelay];
    mod.mix = add[kToMix];
    mod.freeze = add[kToFreeze] > (mod.freeze ? 0.7f : 1.0f);
    mod.shimmer = add[kToShimmer];
    mod.modDepth = add[kToModDepth];
}

void step (_NT_algorithm* base, float* busFrames, int numFramesBy4)
{
    auto* self = (VoidrNt*)base;
    nt::VoidrEngine& engine = *self->engine;
    constexpr int kChunk = nt::VoidrEngine::kChunk;
    if (engine.sampleRate () != (double)NT_globals.sampleRate)
        engine.prepare (NT_globals.sampleRate);
    self->presets.step (self, kParameters, kNumParams, kPreset, kPresets, presetCovers);

    const int n = numFramesBy4 * 4;
    auto bus = [&] (int p) -> float* { return self->v[p] > 0 ? busFrames + (self->v[p] - 1) * n : nullptr; };
    const float *inL = bus (kInL), *inR = bus (kInR);
    const float* cvs[kCvSlots];
    for (int s = 0; s < kCvSlots; ++s)
        cvs[s] = self->v[kCv + kCvFields * s + kCvTo] ? bus (kCv + kCvFields * s + kCvIn) : nullptr;
    constexpr float kFull = 5.0f, kInvFull = 0.2f; // volts at 1

    for (int a = 0; a < n; a += kChunk)
    {
        const int m = std::min (kChunk, n - a);
        readCvs (*self, cvs, a, m); // (before the outputs, which may share a bus, are written)
        float x[2][kChunk];
        for (int i = 0; i < m; ++i)
            x[0][i] = inL[a + i] * kInvFull;
        if (inR)
            for (int i = 0; i < m; ++i)
                x[1][i] = inR[a + i] * kInvFull;
        engine.chunk (x[0], inR ? x[1] : nullptr, x[0], x[1], m);
        for (int side = 0; side < 2; ++side)
            if (float* o = bus (kOutL + 2 * side))
            {
                const bool replace = self->v[kOutLMode + 2 * side] != 0;
                for (int i = 0; i < m; ++i)
                    o[a + i] = (replace ? 0.0f : o[a + i]) + x[side][i] * kFull;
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
        return ((VoidrNt*)base)->presets.text (buff, v, kPresets, kNumPresets);
    if (p == kModRate)
        return withUnit (buff, NT_floatToString (buff, (float)rateHz (v), 2), " Hz");
    if (p != kDecay)
        return 0;
    const double rate = nt::decayRate (v * 0.001);
    if (rate <= 0.0)
        return withUnit (buff, 0, "Infinite");
    const float seconds = (float)(1.0 / rate);
    return withUnit (buff, NT_floatToString (buff, seconds, seconds < 9.95f ? 1 : 0), " s");
}

// The display: what one short sound turns into over the next eight seconds, from the controls as they are now (60 dB
// high), and on the right how loud the reverb is.
_NT_DRAM_SECTION
bool draw (_NT_algorithm* base)
{
    auto* self = (VoidrNt*)base;
    const nt::VoidrEngine& e = *self->engine;
    constexpr int kTop = 14, kBottom = 54, kColumns = 56, kPitch = 4, kMeterL = 236, kMeterR = 253;
    constexpr float kSeconds = 8.0f, kEach = kSeconds / kColumns;
    const float fallDb = e.frozen ? 0.0f : 60.0f * (float)nt::decayRate (e.decayNow) * kEach;
    const float span = (float)(nt::kSpanSec * nt::sizeScale (e.sizeNow)), slope = (float)nt::gravitySlope (e.gravityNow);
    float db = -100.0f;
    for (int i = 0; i < kColumns; ++i)
    {
        const float from = i * kEach, to = from + kEach;
        db -= fallDb;
        if (to > e.predelayNow && from <= e.predelayNow + span)
        {
            // the loudest the taps are in this column
            const float t = std::clamp (((slope > 0.0f ? to : from) - e.predelayNow) / span, 0.0f, 1.0f);
            db = std::max (db, slope > 0.0f ? slope * (t - 1.0f) : slope * t);
        }
        const int h = (int)((db + 60.0f) * (float)(kBottom - kTop) / 60.0f);
        if (h <= 0)
            continue;
        const int x = i * kPitch, y = std::max (kBottom - h, kTop);
        NT_drawShapeI (kNT_rectangle, x, y, x + kPitch - 2, kBottom, e.frozen ? 10 : 5);
        NT_drawShapeI (kNT_line, x, y, x + kPitch - 2, y, 15);
    }
    NT_drawShapeI (kNT_box, kMeterL - 2, kTop, kMeterR + 2, kBottom, 5);
    if (e.wetPeak > 0.001f)
    {
        const int h = (int)((6.0206f * (float)nt::log2d (e.wetPeak) + 54.0f) * (float)(kBottom - kTop) / 60.0f);
        if (h > 0)
            NT_drawShapeI (kNT_rectangle, kMeterL, std::max (kBottom - h, kTop + 1), kMeterR, kBottom - 1, 12);
    }
    if (e.frozen)
        NT_drawText (228, 21, "FROZEN", 15, kNT_textRight, kNT_textTiny);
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
    auto* self = (VoidrNt*)base;
    const uint32_t pressed = data.controls & ~data.lastButtons;
    if (pressed & kNT_potButtonR)
    {
        NT_setParameterFromUi (NT_algorithmIndex (self), kFreeze + NT_parameterOffset (), self->v[kFreeze] ? 0 : 1);
        return;
    }
    if (pressed & (kNT_potButtonL | kNT_potButtonC))
    {
        self->bank = pressed & kNT_potButtonL ? 0 : self->bank == 1 ? 2 : 1;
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
    auto* self = (VoidrNt*)base;
    for (int i = 0; i < 3; ++i)
    {
        const int p = potParam (*self, i);
        const _NT_parameter& d = kParameters[p];
        pots[i] = (float)(self->v[p] - d.min) / (float)(d.max - d.min);
    }
}

const _NT_factory kFactory = {
    .guid = NT_MULTICHAR ('B', 'f', 'V', 'o'),
    .name = "voidr",
    .description = "A huge reverb, forwards or swelling up",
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
